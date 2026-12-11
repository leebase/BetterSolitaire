# BetterSolitaire Headless Engine Contract (`bs_engine.h`)

**Status:** Revised for Sol 6.2 High Supervisor re-review (Phase 0)  
**Pinned Reference Implementation:** `upstream/aisleriot/reference/` (`game.c`, `game.h`, `ar-card.h`, `board-noclutter.c`) + `upstream/aisleriot/games/api.scm` from `GNOME/aisleriot` commit `51e1d770ceddfa7ee0fd775f7d59bbe4858ab87a`.

---

## 1. Architectural Boundary
`libbettersolitaire` is a **pure C11 headless solitaire engine** with **zero UI, GTK, GLib, or OS-windowing dependencies**.

Two interchangeable Scheme runtime backends implement the exact same C ABI:
1. **`bs_backend_s7`** — Portable single-file `s7` Scheme backend + Guile compatibility shim (`src/scheme/s7_guile_shim.scm`).
2. **`bs_backend_guile`** — GNU Guile 3.0 backend (permanent macOS regression oracle).
   - **Guile 3.0 compilation & stale-`.go` isolation:** Must disable auto-compilation (`GUILE_AUTO_COMPILE=0` / `scm_c_eval_string` or `guile` flags) AND clear/pin `%load-compiled-path` to empty so stale `.go` files can never load (upstream `games/meson.build` requires `-Ono-letrectify` because `api.scm` reflects over top-level bindings via `eval`).

Both backends share the **identical** C PRNG, slot storage, card encoding, state machine, and passive snapshot serializer.

---

## 2. Card, Slot & Feature Representations

### 2.1 Card Encoding (`bs_card_t`, `uint8_t`)
Use explicit C11 bitmasks/shifts (never compiler-dependent bitfields) with exact upstream polarity (`reference/ar-card.h` + `reference/game.c:503-526`):
- `rank` (`0..14`): `0`=Joker, `1`=Ace (low), `2..10`, `11`=Jack, `12`=Queen, `13`=King, `14`=Ace (high)
- `suit` (`0..3`): `0`=Club, `1`=Diamond, `2`=Heart, `3`=Spade
- `face_up` (`bool`): `true` = face-up, `false` = face-down
  - Scheme card representation is always `(list rank suit face-up?)` where `#t` = face-up and `#f` = face-down.
  - Note polarity inversion vs upstream C struct `face_down`: `face_up = !face_down`.

### 2.2 Card Ordering Invariant (CRITICAL)
Matching `reference/game.c:529-578`:
- **C slot array (`slot->cards`):** Stored **bottom-to-top** (`cards[0]` = bottom of pile, `cards[card_count - 1]` = top card).
- **Scheme card list:** Always **top-to-bottom** (`(car cards)` = top card, last element = bottom card).
- Every C ↔ Scheme conversion reverses order consistently (`add-slot`, `get-slot`, `set-cards-c!`, `button-pressed`, `droppable`, `button-released`, `record-move`).

### 2.3 Slot Representation (`bs_slot_t`)
- `int id` (integer slot ID assigned by Scheme)
- `bs_slot_type_t type`: `BS_SLOT_UNKNOWN`, `BS_SLOT_CHOOSER`, `BS_SLOT_FOUNDATION`, `BS_SLOT_RESERVE`, `BS_SLOT_STOCK`, `BS_SLOT_TABLEAU`, `BS_SLOT_WASTE`
- `bs_expansion_mode_t expansion_mode`: `BS_EXPAND_NONE`, `BS_EXPAND_DOWN`, `BS_EXPAND_RIGHT`, `BS_EXPAND_PARTIAL_DOWN`, `BS_EXPAND_PARTIAL_RIGHT`
- `int expansion_depth` (non-zero for `partially-expanded` / `partially-expanded-right`)
- `double x, y` (board coordinates in card units from Scheme)
- `double dx, dy` + `bool dx_set, dy_set` (custom spacing via `set-slot-x-expansion!` / `set-slot-y-expansion!`; both flags included in snapshots)
- `const bs_card_t *cards`, `size_t card_count`

### 2.4 Feature Bits & Game States
- Features (`uint32_t`): `BS_FEATURE_DROPPABLE = 1u << 0`, `BS_FEATURE_SCORE_HIDDEN = 1u << 1`, `BS_FEATURE_DEALABLE = 1u << 2`.
- States (`bs_game_state_t`): `BS_STATE_UNINITIALISED`, `BS_STATE_LOADED`, `BS_STATE_BEGIN`, `BS_STATE_RUNNING`, `BS_STATE_OVER`, `BS_STATE_WON`.

---

## 3. Pinned Deterministic PRNG & Replay Rules

### 3.1 Algorithm (Bit-Exact Across Both Backends)
`bs_rng_t` holds a single `uint64_t state` seeded directly from `uint64_t seed` and advances via **SplitMix64**:
```c
static inline uint64_t bs_rng_next_u64(bs_rng_t *rng) {
    uint64_t z = (rng->state += UINT64_C(0x9e3779b97f4a7c15));
    z = (z ^ (z >> 30)) * UINT64_C(0xbf58476d1ce4e5b9);
    z = (z ^ (z >> 27)) * UINT64_C(0x94d049bb133111eb);
    return z ^ (z >> 31);
}
```
Bounded integer draw `bs_rng_int_range(bs_rng_t *rng, uint32_t bound)` returns a uniform integer in `[0, bound)`:
- If `bound <= 1`, return `0` without consuming RNG state (or define exact consumption: **do not consume** when `bound <= 1`, returning `0`).
- Otherwise use unbiased rejection sampling over the top 32 bits (`uint32_t r = (uint32_t)(bs_rng_next_u64(rng) >> 32)`):
  ```c
  uint32_t threshold = (uint32_t)(0u - bound) % bound;
  for (;;) {
      uint32_t r = (uint32_t)(bs_rng_next_u64(rng) >> 32);
      if (r >= threshold) return r % bound;
  }
  ```
- `(aisleriot-random n)` requires integer `n > 0` (throws/errors if `n <= 0`) and returns `bs_rng_int_range(&engine->rng, (uint32_t)n)`.
- For fixed-fixture independent host tests, the engine also supports an optional injected deterministic RNG callback (or deterministic sequence override) in test builds.

### 3.2 New Game, Redeal Cap & Restart Semantics (`reference/game.c:1752-1917`)
- `bs_engine_new_game(engine, seed)`:
  1. Requires `state >= BS_STATE_LOADED` (else `BS_ERR_STATE`).
  2. Cancels and unroots any pending delayed call; resets `had_exception = false`, `can_undo = false`, `can_redo = false`, `can_deal = false`; clears Scheme `FUTURE` to `'()` (preventing stale redo leakage across restarts, since `initialize-playing-area` clears `HISTORY` but not `FUTURE`); sets `state = BS_STATE_BEGIN`.
  3. Initializes `engine->rng` from `seed`.
  4. **Redeal loop (cap: `BS_MAX_REDEALS = 64` attempts):**
     - **Before each attempt**, copy `engine->saved_rng = engine->rng` (so `saved_rng` captures the exact RNG state immediately preceding the accepted deal attempt, matching `reference/game.c:1769`!).
     - Call `(new-game)` -> read `(width height)` as doubles.
     - Call `(start-game)` in the active game environment.
     - Call `(game-over)` -> if Scheme truthy (`!= #f`), the deal is continuable: break!
     - If `#f`, continue loop up to `BS_MAX_REDEALS`. If all 64 attempts return `#f`, set `state = BS_STATE_LOADED` and return `BS_ERR_REDEAL_LIMIT`.
  5. If `(features & BS_FEATURE_DEALABLE) != 0`, call `dealable` lambda and set `can_deal = scheme_is_truthy(retval)` (note: Wall returns a hint list from `dealable?`, which is truthy in Scheme!).
- `bs_engine_restart_game(engine)`:
  - Requires a prior successful deal (`has_saved_rng == true`, else `BS_ERR_STATE`).
  - Restores `engine->rng = engine->saved_rng` and executes the exact same deal sequence above (preserving any option changes applied via `bs_engine_change_options`, clearing `can_undo`/`can_redo` and `FUTURE`, and cancelling any pending delayed call).

---

## 4. Per-Game Isolation, Callback Registration & 20 Host Primitives

### 4.1 Per-Game Module Isolation (Mandatory on BOTH Guile and s7)
Every `bs_engine_load_game(engine, game_id)` creates a **brand-new isolated game module/environment** containing its own fresh instance of `api.scm`'s mutable bindings (`DECK`, `HISTORY`, `FUTURE`, `MOVE`, `SLOTS`, `FLIP-COUNTER`, `SCORE`, `STATUSBAR-MESSAGE`, `variable-list`, etc.).
- Reflective `eval` calls inside `save-variables` and `restore-variables` (`api.scm:848-862`) MUST evaluate against the **active game's environment/module**.
- `primitive-load-path` (used by 9 variant games: `athena`, `aunt-mary`, `bakers-game`, `gold-mine`, `peek`, `saratoga`, `spider-three-decks`, `spiderette`, `will-o-the-wisp`) MUST load the base game into the **same active game module/environment** so variant redefinitions override the base game cleanly.

### 4.2 Exact 20 `(aisleriot interface)` Primitives (`reference/game.c:1030-1075`)
1. `(set-feature-word! mask)` / 2. `(get-feature-word)`
3. `(set-statusbar-message-c msg)` — updates `engine->statusbar` if `msg` is a string; returns `'()`.
4. `(reset-surface)` — frees/clears all slots; returns `'()`.
5. `(add-slot slot-data)` — valid only when `state <= BS_STATE_BEGIN` (throws Scheme error otherwise); parses `(id cards (mode (x y) [depth]) [slot-type])`; returns `'()`.
6. `(get-slot slot-id)` — returns `(list slot-id top-to-bottom-card-list)` or `'()` if `slot-id` not found.
7. `(set-cards-c! slot-id card-list)` — replaces cards on `slot-id`; returns `#t`.
8. `(set-slot-x-expansion! slot-id val)` — requires `slot->expansion_mode` is right-expanded and `!slot->dy_set`; sets `dx = val`, `dx_set = true`.
9. `(set-slot-y-expansion! slot-id val)` — requires `slot->expansion_mode` is down-expanded and `!slot->dx_set`; sets `dy = val`, `dy_set = true`.
10. `(set-lambda new-game pressed released clicked dbl-clicked game-over winning hint . rest)`:
    - Consumes 3 required rest elements: `get-options`, `apply-options`, `timeout`.
    - Then, iff `(features & BS_FEATURE_DROPPABLE) != 0`, consumes next rest element as `droppable`.
    - Then, iff `(features & BS_FEATURE_DEALABLE) != 0`, consumes next rest element as `dealable`.
    - **Tolerates any additional trailing arguments** (e.g., `hamilton.scm:347` passes a 14th argument `do-deal-next-cards`), matching `reference/game.c:844-889`!
    - All stored lambdas must be GC-rooted until next `load_game` or `destroy`.
11. `(set-lambda! symbol proc)` — updates one named lambda (`new-game`, `button-pressed`, `button-released`, `button-clicked`, `button-double-clicked`, `game-over`, `winning-game`, `hint`, `get-options`, `apply-options`, `timeout`, `droppable`, `dealable`); throws Scheme error on unknown symbol.
12. `(aisleriot-random n)` — calls shared deterministic C PRNG `[0, n)`.
13. `(click-to-move?)` — always returns `#f` (`reference/game.c:929`).
14. `(update-score str)` — stores UTF-8 string in `engine->score`, returns `str`.
15. `(get-timeout)` / 16. `(set-timeout! val)` — reads/stores `int timeout` (initial default `3600`).
17. `(delayed-call thunk)` — if a delayed callback is already pending, throws Scheme error (`aisleriot-invalid-call`); otherwise GC-roots `thunk`, marks `has_delayed_call = true`, and **returns `#t`** (`reference/game.c:1003-1025`).
18. `(undo-set-sensitive flag)` — sets `engine->can_undo = scheme_is_truthy(flag)`.
19. `(redo-set-sensitive flag)` — sets `engine->can_redo = scheme_is_truthy(flag)`.
20. `(dealable-set-sensitive flag)` — sets `engine->can_deal = scheme_is_truthy(flag)`.

**Scheme truthiness invariant:** Everywhere C converts a Scheme return value to `bool`, **only `#f` is false**; every other Scheme object (`#t`, numbers, strings, lists including `'()`, symbols) is **true**!

---

## 5. Public ABI, Return Codes, Action State Table & Memory Ownership

### 5.1 Status Codes (`bs_status_t`)
- `BS_OK = 0` — action succeeded (or valid move accepted)
- `BS_REJECTED = 1` — valid call, but game rules rejected the move/click/drag
- `BS_UNAVAILABLE = 2` — action not currently applicable (e.g. `deal` when `!FEATURE_DEALABLE` or `!can_deal`, `undo` when `!can_undo`, `redo` when `!can_redo`, `run_delayed_call` when no delayed call pending, `drop_valid` when `!FEATURE_DROPPABLE`)
- `BS_ERR_INVALID_ARG = 3` — invalid `slot_id`, `card_count == 0` or `> slot->card_count`, NULL pointer, invalid `game_id`
- `BS_ERR_STATE = 4` — wrong lifecycle state (e.g. gameplay action before `new_game`, or after Scheme exception without reset)
- `BS_ERR_SCHEME = 5` — uncaught Scheme exception (error message written to `engine->last_error`; pending delayed call cancelled/unrooted; `state` transitions to `BS_STATE_LOADED` matching `reference/game.c:474`)
- `BS_ERR_REDEAL_LIMIT = 6` — exceeded `BS_MAX_REDEALS` without a continuable deal
- `BS_ERR_IO = 7` — game file missing/unreadable or OOM

### 5.2 Action & Delayed-Call State Transition Table
All gameplay actions (`move_cards`, `click`, `double_click`, `deal`) require `state == BS_STATE_BEGIN || state == BS_STATE_RUNNING` (else `BS_ERR_STATE`).

| Action | Precondition | `BEGIN -> RUNNING` | Exact Upstream Callback Order & Side-Effect Rules |
|---|---|---|---|
| `bs_engine_drag_valid(slot_id, n, &out_valid)` | `state in {BEGIN, RUNNING}`, valid `slot_id`, `1 <= n <= slot.len` | **No** (pure query) | Calls `button-pressed(slot_id, top_n)` with `slot` **unmodified**. Sets `*out_valid`. Note: some games (e.g. `spider.scm:142`) may update statusbar inside `button-pressed`; this is permitted and preserved. Returns `BS_OK` (or `BS_ERR_SCHEME`). |
| `bs_engine_drop_valid(src, dst, n, &out_valid)` | `state in {BEGIN, RUNNING}`, valid `src`/`dst`, `1 <= n <= src.len` | **No** (pure query) | If `!FEATURE_DROPPABLE`, sets `*out_valid = false`, returns `BS_UNAVAILABLE`. Otherwise temporarily pops top `n` cards from `src`, calls `droppable(src, dragged, dst)`, restores `dragged` onto `src`. Returns `BS_OK`. |
| `bs_engine_move_cards(src, dst, n)` | `state in {BEGIN, RUNNING}`, valid `src`/`dst`, `1 <= n <= src.len` | **Yes, on entry** (`board-noclutter.c:2515`) | 1. Call `button-pressed(src, top_n)` with `src` intact. If `#f`, return `BS_REJECTED` (statusbar changes emitted by `button-pressed`, if any, remain; board unchanged).<br>2. Call `record-move(src, FULL src.cards)` **before** popping (`board-noclutter.c:853,1173`).<br>3. Copy and pop top `n` cards from `src`.<br>4. Call `button-released(src, dragged, dst)`.<br>5. If truthy: `end-move()`, then `test_end_of_game()` (note `test_end_of_game` calls `end-move()` idempotently, updates `dealable`, checks `game-over` & `winning-game`). Return `BS_OK`.<br>6. If `#f`: call `discard-move()` (clears `MOVE` only; does **not** roll back statusbar/globals), push `dragged` back onto `src`. Return `BS_REJECTED`. |
| `bs_engine_click(slot_id)` | `state in {BEGIN, RUNNING}`, valid `slot_id` | **Yes, on entry** | 1. Call `record-move(-1, '())`.<br>2. Call `button-clicked(slot_id)`.<br>3. If truthy: `end-move()`, then `test_end_of_game()`, return `BS_OK`.<br>4. If `#f`: `discard-move()`, then `test_end_of_game()` (matching `board-noclutter.c:2707` — note a refused click may emit a status message!), return `BS_REJECTED`. |
| `bs_engine_double_click(slot_id)` | `state in {BEGIN, RUNNING}`, valid `slot_id` | **Yes, on entry** | Same exact sequence as `click`, calling `button-double-clicked(slot_id)` (`board-noclutter.c:2566-2573`). |
| `bs_engine_deal()` | `state in {BEGIN, RUNNING}` | **Yes, on entry** (`game.c:2511`) | If `!FEATURE_DEALABLE || !can_deal`, return `BS_UNAVAILABLE`. Otherwise `record-move(-1, '())`, look up and invoke `do-deal-next-cards` by symbol name in the active game module (`game.c:2515`), then `end-move()`, then `test_end_of_game()`. Return `BS_OK`. |
| `bs_engine_undo()` | `state in {RUNNING, OVER, WON}` | `OVER/WON -> RUNNING` | If `!can_undo`, return `BS_UNAVAILABLE`. Cancel & unroot any pending delayed call. If `state >= BS_STATE_OVER`, set `state = BS_STATE_RUNNING`. Call `(undo)`. Update `dealable`. Return `BS_OK`. |
| `bs_engine_redo()` | `state in {RUNNING, OVER, WON}` | May re-enter `OVER/WON` | If `!can_redo`, return `BS_UNAVAILABLE`. Cancel & unroot any pending delayed call. Call `(redo)`. Call `test_end_of_game()`. Return `BS_OK`. |
| `bs_engine_run_delayed_call()` | `state in {BEGIN, RUNNING, OVER, WON}` | Preserved | If `!has_delayed_call`, return `BS_UNAVAILABLE`. Extract pending thunk and **clear `has_delayed_call = false` BEFORE calling** (so thunk may schedule a chained `delayed-call`, matching `game.c:992`). Invoke thunk, unroot the executed thunk, then call `test_end_of_game()` (which calls `end-move()` + updates `dealable` + checks `game-over`/`winning-game`). Note: a chained `delayed-call` (e.g., FreeCell autoplay or Wall removal) executes one step per `run_delayed_call()`; undo restores whatever `HISTORY` entries the game's `record-move`/`end-move` calls produced, matching upstream `src/game.c` identically. Return `BS_OK`. |
| `bs_engine_get_hint(&out_str)` | `state >= BS_STATE_BEGIN` | **No** | Calls `hint` lambda; formats `#f` -> `NULL` (or standard "no hint" code), `(0 msg)` -> `msg`, `(1 a b)` / `(2 a b)` -> `"Move %s onto %s."` (`game.c:2116-2218`). Caller frees `*out_str` via `bs_free()`. **Warning:** `freecell.scm`'s hint mutates `board-hash`, so `get_hint` is NEVER called inside passive snapshotting! |
| `bs_engine_get_options(&out_opts, &out_count)` | `state >= BS_STATE_LOADED` | **No** | Calls `get-options` lambda; parses list of `(name bool)` pairs with non-list atoms toggling `CHECK <-> RADIO` mode (`game.c:2243-2308`). Bit `1u << idx` assigned sequentially (`idx < 31`). Caller frees via `bs_options_free()`. |
| `bs_engine_change_options(mask, value, &out_new_value)` | `state >= BS_STATE_LOADED` | **No** | Calls `get-options`, validates radio-group mutual exclusion (if any bit in a radio group is set in `mask & value`, clears sibling bits in that radio group), mutates `(name bool)` pairs in place, invokes `apply-options` with the mutated list, returns resulting bitmask in `*out_new_value`. Does **not** auto-redeal; updated options take effect on the next `new_game` or `restart_game` (matching upstream `game.c:2321-2358`). |

### 5.3 Memory Ownership Rules
- **Borrowed read-only pointers** (valid until next mutating engine call or `bs_engine_destroy`): `bs_engine_get_score()`, `bs_engine_get_statusbar()`, `bs_engine_get_last_error()`, `bs_engine_get_game_id()`, `bs_engine_get_slot()`.
- **Caller-owned allocations** (freed via `bs_free()` / `bs_options_free()`): `bs_engine_get_hint()` output string, `bs_engine_snapshot_json()` output string, `bs_engine_get_options()` array.

---

## 6. Passive Canonical Snapshot Serialization
`bs_engine_snapshot_json(engine)` is **strictly passive** (reads C engine struct fields ONLY; **zero** Scheme invocations, never calls `get-hint` or `get-options`). It serializes deterministically:
- `game_id`, `state`, `features`, `width`, `height`, `score`, `statusbar`, `can_undo`, `can_redo`, `can_deal`, `has_delayed_call`, `had_exception`
- Every slot in slot-array order: `id`, `type`, `x`, `y`, `expansion_mode`, `expansion_depth`, `dx_set`, `dy_set`, `dx`, `dy`, ordered `cards` array `[[rank, suit, face_up], ...]` (bottom-to-top).
