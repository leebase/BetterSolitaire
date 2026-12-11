# BetterSolitaire Headless Engine Contract (`bs_engine.h`)

**Status:** Revised for Sol 6.2 High Supervisor re-review (Phase 0)  
**Pinned Reference Implementation:** `upstream/aisleriot/reference/` (`game.c`, `game.h`, `ar-card.h`, `board-noclutter.c`) + `upstream/aisleriot/games/api.scm` from `GNOME/aisleriot` commit `51e1d770ceddfa7ee0fd775f7d59bbe4858ab87a`.

---

## 1. Architectural Boundary
`libbettersolitaire` is a **pure C11 headless solitaire engine** with **zero UI, GTK, GLib, or OS-windowing dependencies**.

Two interchangeable Scheme runtime backends implement the exact same C ABI:
1. **`bs_backend_s7`** — Portable single-file `s7` Scheme backend + Guile compatibility shim (`src/scheme/s7_guile_shim.scm`).
2. **`bs_backend_guile`** — GNU Guile 3.0 backend (permanent macOS regression oracle).
   - **Guile 3.0 compilation & stale-`.go` isolation:** Must disable auto-compilation (`GUILE_AUTO_COMPILE=0` / `scm_c_eval_string`), clear `%load-compiled-path` to `'()`, AND disable `%compile-fallback-path` (`#f`) / load game scripts via explicit source path loading (`primitive-load` rather than compiled-cache lookup) so pre-existing stale `.go` files in `~/.cache/guile/ccache/` can **never** load (upstream `games/meson.build` requires `-Ono-letrectify` because `api.scm` reflects over top-level bindings via `eval`).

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
- `(aisleriot-random n)` validates that `n` is an exact integer in `[1, UINT32_MAX]` **before narrowing to `uint32_t`** (throws a Scheme error if non-integer, `<= 0`, or `> UINT32_MAX`), then returns `bs_rng_int_range(&engine->rng, (uint32_t)n)`.
- For fixed-fixture independent host tests, the engine also supports an optional injected deterministic RNG callback (or deterministic sequence override) in test builds.

### 3.2 New Game, Redeal Cap & Restart Semantics (`reference/game.c:1752-1917`)
- **Saved RNG checkpoint lifetime (`has_saved_rng`):** Initialized to `false` on `bs_engine_create`; cleared to `false` on `bs_engine_load_game` and at entry to `bs_engine_new_game` (so if `new_game` fails before accepting a deal, `has_saved_rng` remains `false`). Set to `true` once a deal succeeds, and preserved across `bs_engine_restart_game` and `BS_ERR_SCHEME` recovery until the next `load_game` or `new_game`.
- `bs_engine_new_game(engine, seed)`:
  1. Requires `state >= BS_STATE_LOADED` (else `BS_ERR_STATE`).
  2. Clears `has_saved_rng = false`; cancels and unroots any pending delayed call; resets `had_exception = false`, `can_undo = false`, `can_redo = false`, `can_deal = false`; clears Scheme `FUTURE` to `'()` (preventing stale redo leakage across restarts, since `initialize-playing-area` clears `HISTORY` but not `FUTURE`); sets `state = BS_STATE_BEGIN`.
  3. Initializes `engine->rng` from `seed`.
  4. **Redeal loop (cap: `BS_MAX_REDEALS = 64` attempts):**
     - **Before each attempt**, copy `candidate_saved_rng = engine->rng` (so the saved checkpoint captures the exact RNG state immediately preceding the accepted deal attempt, matching `reference/game.c:1769`!).
     - Call `(new-game)` -> read `(width height)` as doubles.
     - Call `(start-game)` in the active game environment.
     - Call `(game-over)` -> if Scheme truthy (`!= #f`), the deal is continuable: commit `engine->saved_rng = candidate_saved_rng`, `engine->has_saved_rng = true`, and break!
     - If `#f`, continue loop up to `BS_MAX_REDEALS`. If all 64 attempts return `#f`, set `state = BS_STATE_LOADED` and return `BS_ERR_REDEAL_LIMIT`.
  5. If `(features & BS_FEATURE_DEALABLE) != 0`, call `dealable` lambda and set `can_deal = scheme_is_truthy(retval)` (note: Wall returns a hint list from `dealable?`, which is truthy in Scheme!).
- `bs_engine_restart_game(engine)`:
  - Requires `state >= BS_STATE_LOADED` and `has_saved_rng == true` (else `BS_ERR_STATE`).
  - **Does NOT clear `has_saved_rng`** (the existing checkpoint must survive even if the restart fails due to `BS_ERR_SCHEME` or `BS_ERR_REDEAL_LIMIT`).
  - Cancels and unroots any pending delayed call; resets `had_exception = false`, `can_undo = false`, `can_redo = false`, `can_deal = false`; clears Scheme `FUTURE` to `'()`; sets `state = BS_STATE_BEGIN`.
  - Restores `engine->rng = engine->saved_rng` and executes the redeal loop (steps 4–5 of `new_game`, committing `engine->saved_rng = candidate_saved_rng` only if a deal succeeds, and preserving any option changes applied via `bs_engine_change_options`).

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
    - **Load-time validation (`reference/game.c:1648-1668`):** Immediately after evaluating `<game_id>.scm` inside `bs_engine_load_game`, verify that all 11 mandatory lambdas (`new-game`, `button-pressed`, `button-released`, `button-clicked`, `button-double-clicked`, `game-over`, `winning-game`, `hint`, `get-options`, `apply-options`, `timeout`), plus `droppable` (if `FEATURE_DROPPABLE`) and `dealable` (if `FEATURE_DEALABLE`), are valid callable Scheme procedures. If any required callback is missing or non-callable, `bs_engine_load_game` fails with `BS_ERR_SCHEME`, resets `state = BS_STATE_UNINITIALISED`, and records the diagnostic in `last_error`.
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
- `BS_ERR_SCHEME = 5` — uncaught Scheme exception:
  - Writes error message to `engine->last_error`, sets `had_exception = true`, cancels and unroots any pending delayed call (including any successor thunk queued before the throw), and transitions `state` to `BS_STATE_LOADED` (matching `reference/game.c:474`, requiring `new_game`, `restart_game`, or `load_game` to resume gameplay).
  - If an exception occurs while cards were temporarily popped off `src_slot` (during `drop_valid` or `move_cards` before `button-released` completes), restores the popped cards back onto `src_slot` and clears `MOVE` before returning `BS_ERR_SCHEME` so no cards are silently lost in memory.
- `BS_ERR_REDEAL_LIMIT = 6` — exceeded `BS_MAX_REDEALS` without a continuable deal
- `BS_ERR_IO = 7` — game file missing/unreadable or OOM

### 5.2 Action & Delayed-Call State Transition Table
**Terminal check invariant (`test_end_of_game`, matching `reference/game.c:2439-2462`):**
1. Call `(end-move)` (idempotent when `MOVE` is empty).
2. If `(features & BS_FEATURE_DEALABLE) != 0`, call `dealable` lambda and update `can_deal`.
3. **Only when `state < BS_STATE_OVER`:** call `(game-over)`. **Only when `(game-over)` returns `#f`** (not continuable), call `(winning-game)` and transition `state = scheme_is_truthy(winning) ? BS_STATE_WON : BS_STATE_OVER`. (When `state >= BS_STATE_OVER`, do not re-run `game-over` or `winning-game`.)

All gameplay actions (`move_cards`, `click`, `double_click`, `deal`) require `state == BS_STATE_BEGIN || state == BS_STATE_RUNNING` (else `BS_ERR_STATE`).

| Action | Precondition | `BEGIN -> RUNNING` | Exact Upstream Callback Order & Side-Effect Rules |
|---|---|---|---|
| `bs_engine_drag_valid(slot_id, n, &out_valid)` | `state in {BEGIN, RUNNING}`, valid `slot_id`, `1 <= n <= slot.len` | **No** (pure query) | Calls `button-pressed(slot_id, top_n)` with `slot` **unmodified**. Sets `*out_valid`. Note: some games (e.g. `spider.scm:142`) may update statusbar inside `button-pressed`; this is permitted and preserved. Returns `BS_OK` (or `BS_ERR_SCHEME` with `*out_valid = false`). |
| `bs_engine_drop_valid(src, dst, n, &out_valid)` | `state in {BEGIN, RUNNING}`, valid `src`/`dst`, `1 <= n <= src.len` | **No** (pure query) | If `!FEATURE_DROPPABLE`, sets `*out_valid = false`, returns `BS_UNAVAILABLE`. Otherwise temporarily pops top `n` cards from `src`, calls `droppable(src, dragged, dst)`, and **always** restores `dragged` onto `src` (even on `BS_ERR_SCHEME`). Returns `BS_OK` (or `BS_ERR_SCHEME` with `*out_valid = false`). |
| `bs_engine_move_cards(src, dst, n)` | `state in {BEGIN, RUNNING}`, valid `src`/`dst`, `1 <= n <= src.len` | **Yes, on entry** (`board-noclutter.c:2515`) | 1. Call `button-pressed(src, top_n)` with `src` intact. If `#f`, return `BS_REJECTED` (statusbar changes emitted by `button-pressed`, if any, remain; board unchanged).<br>2. Call `record-move(src, FULL src.cards)` **before** popping (`board-noclutter.c:853,1173`).<br>3. Copy and pop top `n` cards from `src`.<br>4. Call `button-released(src, dragged, dst)`. On throw: restore `dragged` onto `src`, cancel delayed calls, transition to `LOADED`, return `BS_ERR_SCHEME`.<br>5. If truthy: `end-move()`, then `test_end_of_game()`. Return `BS_OK`.<br>6. If `#f`: call `discard-move()` (clears `MOVE` only; does **not** roll back statusbar/globals), push `dragged` back onto `src`. Return `BS_REJECTED`. |
| `bs_engine_click(slot_id)` | `state in {BEGIN, RUNNING}`, valid `slot_id` | **Yes, on entry** | 1. Call `record-move(-1, '())`.<br>2. Call `button-clicked(slot_id)`.<br>3. If truthy: `end-move()`, then `test_end_of_game()`, return `BS_OK`.<br>4. If `#f`: `discard-move()`, then `test_end_of_game()` (matching `board-noclutter.c:2707` — note a refused click may emit a status message!), return `BS_REJECTED`. |
| `bs_engine_double_click(slot_id)` | `state in {BEGIN, RUNNING}`, valid `slot_id` | **Yes, on entry** | Same exact sequence as `click`, calling `button-double-clicked(slot_id)` (`board-noclutter.c:2566-2573`). |
| `bs_engine_deal()` | `state in {BEGIN, RUNNING}` | **Yes, on entry** (`game.c:2511`) | If `!FEATURE_DEALABLE || !can_deal`, return `BS_UNAVAILABLE`. Otherwise `record-move(-1, '())`, look up and invoke `do-deal-next-cards` by symbol name in the active game module (`game.c:2515`; return value ignored per upstream), then `end-move()`, then `test_end_of_game()`. Return `BS_OK`. |
| `bs_engine_undo()` | `state >= BS_STATE_BEGIN` | `OVER/WON -> RUNNING` | If `!can_undo`, return `BS_UNAVAILABLE` (including in `BEGIN` right after deal/restart). Cancel & unroot any pending delayed call. If `state >= BS_STATE_OVER`, set `state = BS_STATE_RUNNING`. Call `(undo)`. Update `dealable`. Return `BS_OK`. |
| `bs_engine_redo()` | `state >= BS_STATE_BEGIN` | May re-enter `OVER/WON` | If `!can_redo`, return `BS_UNAVAILABLE` (including in `BEGIN` right after deal/restart). Cancel & unroot any pending delayed call. Call `(redo)`. Call `test_end_of_game()`. Return `BS_OK`. |
| `bs_engine_run_delayed_call()` | `state >= BS_STATE_BEGIN` | Preserved | If `!has_delayed_call`, return `BS_UNAVAILABLE`. Extract pending thunk and **clear `has_delayed_call = false` BEFORE calling** (so thunk may schedule a chained `delayed-call`, matching `game.c:992`). Invoke thunk; unroot the executed thunk (even on exception; if thunk threw after queuing a successor thunk, cancel & unroot the successor too). Then call `test_end_of_game()`. Return `BS_OK`. |
| `bs_engine_get_hint(&out_str)` | `state >= BS_STATE_BEGIN` | **No** | On error or no hint, sets `*out_str = NULL`. Calls `hint` lambda; if `#f`, returns **`BS_UNAVAILABLE`** (`*out_str = NULL`); else formats `(0 msg)` -> `msg`, `(1 a b)` / `(2 a b)` -> `"Move %s onto %s."` (`game.c:2116-2218`), returns `BS_OK`. Caller frees `*out_str` via `bs_free()`. **Warning:** `freecell.scm`'s hint mutates `board-hash`, so `get_hint` is NEVER called inside passive snapshotting! |
| `bs_engine_get_options(&out_opts, &out_count)` | `state >= BS_STATE_LOADED` | **No** | On error, sets `*out_opts = NULL, *out_count = 0`. Calls `get-options` lambda; if `#f` or `'()`, returns `BS_OK` with `*out_opts = NULL, *out_count = 0`. Otherwise parses `(name bool)` pairs with non-list atoms toggling `CHECK <-> RADIO` mode (`game.c:2243-2308`), assigning `bit = 1u << idx` (`idx < 31`) and `group_id` per contiguous radio run. Caller frees via `bs_options_free()`. |
| `bs_engine_change_options(mask, value, &out_new_value)` | `state >= BS_STATE_LOADED` | **No** | Calls `get-options`. If `mask & value` sets **more than one bit within the same radio group**, returns `BS_ERR_INVALID_ARG` without mutating options (`*out_new_value = 0`). Otherwise, if a single bit in a radio group is set in `mask & value`, clears sibling bits in that radio group; mutates `(name bool)` pairs in place; invokes `apply-options` with the mutated list; writes resulting bitmask to `*out_new_value`. Note: `apply-options` updates Scheme option bindings **immediately** (e.g., Klondike's stock click immediately observes `deal-three`), while layout/deal-time options take full board effect on the next `new_game` or `restart_game` (matching `game.c:2321-2358` and `klondike.scm:145`). |

### 5.3 Complete Public C11 Declarations & Memory Ownership (`include/bs_engine.h`)
All functions with output parameters initialize out-params to `NULL` / `0` / `false` on any non-`BS_OK` return (except `bs_engine_get_options` which returns `BS_OK` with `NULL, 0` when a game has no options).
```c
typedef enum {
    BS_BACKEND_S7 = 0,
    BS_BACKEND_GUILE = 1
} bs_backend_t;

typedef enum {
    BS_OPTION_CHECK = 0,
    BS_OPTION_RADIO = 1
} bs_option_type_t;

typedef struct {
    char            *display_name; /* heap-allocated UTF-8, freed by bs_options_free */
    bs_option_type_t type;
    uint32_t         bit;          /* 1u << idx (idx < 31) */
    uint32_t         group_id;     /* 0 for CHECK; >= 1 for contiguous RADIO group */
    bool             set;
} bs_option_t;

bs_engine_t *bs_engine_create(bs_backend_t backend, const char *games_dir, char *err_buf, size_t err_cap);
void         bs_engine_destroy(bs_engine_t *engine);

bs_status_t  bs_engine_load_game(bs_engine_t *engine, const char *game_id);
bs_status_t  bs_engine_new_game(bs_engine_t *engine, uint64_t seed);
bs_status_t  bs_engine_restart_game(bs_engine_t *engine);

bs_game_state_t bs_engine_get_state(const bs_engine_t *engine);
uint32_t        bs_engine_get_features(const bs_engine_t *engine);
void            bs_engine_get_geometry(const bs_engine_t *engine, double *out_w, double *out_h);
size_t          bs_engine_get_slot_count(const bs_engine_t *engine);
const bs_slot_t *bs_engine_get_slot(const bs_engine_t *engine, size_t index);
const char     *bs_engine_get_game_id(const bs_engine_t *engine);
const char     *bs_engine_get_score(const bs_engine_t *engine);
const char     *bs_engine_get_statusbar(const bs_engine_t *engine);
const char     *bs_engine_get_last_error(const bs_engine_t *engine);
bool            bs_engine_can_undo(const bs_engine_t *engine);
bool            bs_engine_can_redo(const bs_engine_t *engine);
bool            bs_engine_can_deal(const bs_engine_t *engine);
bool            bs_engine_has_delayed_call(const bs_engine_t *engine);
bool            bs_engine_had_exception(const bs_engine_t *engine);

bs_status_t  bs_engine_drag_valid(bs_engine_t *engine, int slot_id, size_t card_count, bool *out_valid);
bs_status_t  bs_engine_drop_valid(bs_engine_t *engine, int src_slot, int dst_slot, size_t card_count, bool *out_valid);
bs_status_t  bs_engine_move_cards(bs_engine_t *engine, int src_slot, int dst_slot, size_t card_count);
bs_status_t  bs_engine_click(bs_engine_t *engine, int slot_id);
bs_status_t  bs_engine_double_click(bs_engine_t *engine, int slot_id);
bs_status_t  bs_engine_deal(bs_engine_t *engine);
bs_status_t  bs_engine_undo(bs_engine_t *engine);
bs_status_t  bs_engine_redo(bs_engine_t *engine);
bs_status_t  bs_engine_run_delayed_call(bs_engine_t *engine);

bs_status_t  bs_engine_get_hint(bs_engine_t *engine, char **out_hint);
bs_status_t  bs_engine_get_options(bs_engine_t *engine, bs_option_t **out_opts, size_t *out_count);
bs_status_t  bs_engine_change_options(bs_engine_t *engine, uint32_t mask, uint32_t value, uint32_t *out_new_value);

char        *bs_engine_snapshot_json(const bs_engine_t *engine); /* strictly passive, zero Scheme calls */
void         bs_free(void *ptr);
void         bs_options_free(bs_option_t *opts, size_t count);
```
- **Borrowed pointers** (valid until next mutating engine call or `bs_engine_destroy`): `bs_engine_get_score`, `bs_engine_get_statusbar`, `bs_engine_get_last_error`, `bs_engine_get_game_id`, `bs_engine_get_slot`.
- **Caller-owned allocations**: free `bs_engine_get_hint` and `bs_engine_snapshot_json` outputs with `bs_free()`; free `bs_engine_get_options` outputs with `bs_options_free()`.

---

## 6. Passive Canonical Snapshot Serialization
`bs_engine_snapshot_json(engine)` is **strictly passive** (reads C engine struct fields ONLY; **zero** Scheme invocations, never calls `get-hint` or `get-options`). It serializes deterministically:
- `game_id`, `state`, `features`, `width`, `height`, `score`, `statusbar`, `can_undo`, `can_redo`, `can_deal`, `has_delayed_call`, `had_exception`
- Every slot in slot-array order: `id`, `type`, `x`, `y`, `expansion_mode`, `expansion_depth`, `dx_set`, `dy_set`, `dx`, `dy`, ordered `cards` array `[[rank, suit, face_up], ...]` (bottom-to-top).
