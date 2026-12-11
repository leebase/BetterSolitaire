# BetterSolitaire Headless Engine Contract (`bs_engine.h`)

**Status:** Draft for Sol 6.2 High Supervisor review (Phase 0)  
**Reference Implementation:** Upstream `GNOME/aisleriot` `src/game.c`, `src/game.h`, `src/lib/ar-card.h`, `games/api.scm` (commit `51e1d770ceddfa7ee0fd775f7d59bbe4858ab87a`).

## 1. Architectural Boundary
The core library `libbettersolitaire` is a **pure C11 headless solitaire engine** with **zero UI, GTK, GLib, or OS-windowing dependencies**.

Two interchangeable Scheme runtime backends implement the exact same C ABI:
1. **`bs_backend_s7`** — Portable single-file `s7` Scheme backend + Guile compatibility shim (target shipping backend).
2. **`bs_backend_guile`** — GNU Guile 3.0 backend (permanent macOS regression oracle). **Critical Guile 3.0 note:** Upstream `games/meson.build` disables `letrectify` (`-Ono-letrectify`) on Guile >= 3.0 because `api.scm`'s `save-variables`/`restore-variables` uses `eval` on top-level bindings; the Guile oracle must either disable auto-compilation (`GUILE_AUTO_COMPILE=0`) or compile with `-Ono-letrectify` so `undo`/`redo` mutations work identically to upstream.

Both backends share the **exact same C deterministic PRNG, slot storage, card encoding, and state machine** so that identical `(game_id, seed, action_sequence)` inputs must yield identical observable engine states.

## 2. Card & Slot Data Representation

### 2.1 Card Encoding (`uint8_t`, matching `ar-card.h`)
A single card is stored in a `bs_card_t` (1 byte, packed bitfield or explicit bitmask helpers — **use explicit shift/mask helpers in C11 for compiler/endian portability**):
- `rank` (4 bits, `0..14`): `0`=Joker, `1`=Ace (low), `2..10`, `11`=Jack, `12`=Queen, `13`=King, `14`=Ace (high)
- `suit` (2 bits, `0..3`): `0`=Club, `1`=Diamond, `2`=Heart, `3`=Spade
- `face_up` (1 bit): `1` = face-up, `0` = face-down (note: upstream `ar-card.h` stores `face_down`; Scheme always uses `(list rank suit face-up?)` where `#t` = face-up!)

### 2.2 Card Ordering Invariant (CRITICAL)
Matching upstream `src/game.c` (`c2scm_deck` & `cscmi_slot_set_cards`):
- **C slot array (`slot->cards`):** Stored **bottom-to-top** (`cards[0]` is bottom of pile, `cards[n-1]` is top card).
- **Scheme card list:** Always **top-to-bottom** (`(car cards)` is top card, last element is bottom card).
- Conversion between C and Scheme reverses order consistently on every `get-slot`, `set-cards-c!`, `add-slot`, `button-pressed`, `droppable`, `button-released`, and `record-move` call.

### 2.3 Slot Representation (`bs_slot_t`)
- `int id` (0-based integer slot ID assigned by Scheme)
- `bs_slot_type_t type`: `BS_SLOT_UNKNOWN`, `BS_SLOT_CHOOSER`, `BS_SLOT_FOUNDATION`, `BS_SLOT_RESERVE`, `BS_SLOT_STOCK`, `BS_SLOT_TABLEAU`, `BS_SLOT_WASTE`
- `bs_expansion_mode_t expansion_mode`: `BS_EXPAND_NONE`, `BS_EXPAND_DOWN`, `BS_EXPAND_RIGHT`, `BS_EXPAND_PARTIAL_DOWN`, `BS_EXPAND_PARTIAL_RIGHT`
- `int expansion_depth` (non-zero for `partially-expanded*`)
- `double x, y` (board coordinates in card units from Scheme)
- `double dx, dy` + `bool dx_set, dy_set` (optional custom expansion spacing via `set-slot-x-expansion!` / `set-slot-y-expansion!`)
- `bs_card_t *cards`, `size_t card_count`, `size_t card_cap`

## 3. Deterministic Seeded PRNG Contract
- Both `s7` and `guile` backends link the **identical** C PRNG (`bs_rng_t`, e.g., explicit SplitMix64/xoshiro256** seeded from `uint64_t seed`).
- `bs_rng_int_range(bs_rng_t *rng, uint32_t bound)` returns a uniform integer in `[0, bound)` using unbiased rejection sampling (never `%` modulo bias). If `bound <= 1`, return `0`.
- `aisleriot-random` calls `bs_rng_int_range(&engine->rng, (uint32_t)n)`.
- `bs_engine_new_game(engine, seed)` saves `saved_rng` right before the winning/continuable deal succeeds so `bs_engine_restart_game(engine)` replays the **exact same initial deal**.
- **Redeal safety cap:** Matching `game_scm_new_game`, if `(game-over)` returns `#f` immediately after `(new-game)` + `(start-game)`, retry up to a fixed cap (e.g., 64 redeals) before returning an explicit error (avoiding infinite loops).

## 4. Exact 20 `(aisleriot interface)` Host Functions
Every backend must export these exact 20 primitives into `(aisleriot interface)` with upstream semantics:
1. `(set-feature-word! mask)` / 2. `(get-feature-word)` — bitmask: `1`=`DROPPABLE`, `2`=`SCORE_HIDDEN`, `4`=`DEALABLE`
3. `(set-statusbar-message-c msg)` — stores latest statusbar UTF-8 string on engine
4. `(reset-surface)` — clears all slots
5. `(add-slot slot-data)` — only valid when `state <= BS_STATE_BEGIN`; parses `(id cards (mode (x y) [depth]) [slot-type])`
6. `(get-slot slot-id)` — returns `(list slot-id card-list)` or `'()` if missing
7. `(set-cards-c! slot-id card-list)` — replaces slot cards, returns `#t`
8. `(set-slot-x-expansion! slot-id val)` / 9. `(set-slot-y-expansion! slot-id val)` — sets custom spacing
10. `(set-lambda new-game pressed released clicked dbl-clicked game-over winning hint get-opts apply-opts timeout [droppable] [dealable])`
11. `(set-lambda! symbol proc)` — sets one named lambda (`new-game`, `button-pressed`, `button-released`, `button-clicked`, `button-double-clicked`, `game-over`, `winning-game`, `hint`, `get-options`, `apply-options`, `timeout`, `droppable`, `dealable`)
12. `(aisleriot-random n)` — calls shared deterministic C PRNG `[0, n)`
13. `(click-to-move?)` — always returns `#f` (matching upstream `src/game.c:929`!)
14. `(update-score str)` — updates `engine->score` UTF-8 string, returns `str`
15. `(get-timeout)` / 16. `(set-timeout! val)` — stores integer timeout value
17. `(delayed-call thunk)` — queues at most 1 pending delayed callback (throws/errors if one is already pending); headless caller drains it explicitly via `bs_engine_run_delayed_call()`
18. `(undo-set-sensitive flag)` — sets `engine->can_undo`
19. `(redo-set-sensitive flag)` — sets `engine->can_redo`
20. `(dealable-set-sensitive flag)` — sets `engine->can_deal`

## 5. Public Headless C Engine API (`bs_engine.h`)
Core lifecycle and action operations:
- `bs_engine_create(bs_backend_t backend, const char *games_dir)` / `bs_engine_destroy(engine)`
- `bs_engine_load_game(engine, const char *game_id, char *err_buf, size_t err_cap)` — loads `<game_id>.scm` into a **clean isolated game environment** (preventing variable leakage across games!)
- `bs_engine_new_game(engine, uint64_t seed)` / `bs_engine_restart_game(engine)`
- **State queries:** `bs_engine_get_state()` (`UNINITIALISED`, `LOADED`, `BEGIN`, `RUNNING`, `OVER`, `WON`), `bs_engine_get_features()`, `bs_engine_get_geometry(&w, &h)`, `bs_engine_get_slot_count()`, `bs_engine_get_slot(idx)`, `bs_engine_get_score()`, `bs_engine_get_statusbar()`, `bs_engine_can_undo()`, `bs_engine_can_redo()`, `bs_engine_can_deal()`, `bs_engine_has_delayed_call()`
- **Gameplay actions (with exact upstream transaction semantics verified against `src/board-noclutter.c`):**
  - `bs_engine_drag_valid(engine, slot_id, card_count)` — validates `1 <= card_count <= src_slot->card_count`, then calls `button-pressed(slot_id, top_card_count_cards)` with `src_slot` **unmodified** (matching `board-noclutter.c:1478,2627`).
  - `bs_engine_drop_valid(engine, src_slot, dst_slot, card_count)` — returns `false` if `(features & BS_FEATURE_DROPPABLE) == 0`; otherwise temporarily pops top `card_count` cards from `src_slot`, calls `droppable(src_slot, dragged_cards, dst_slot)` (matching active-drag `board-noclutter.c:943`), and immediately restores `dragged_cards` onto `src_slot`.
  - `bs_engine_move_cards(engine, src_slot, dst_slot, card_count)` — full drag-and-drop transaction (matching `board-noclutter.c:853,1173-1210`):
    1. Validate `1 <= card_count <= src_slot->card_count` and call `button-pressed(src_slot, dragged_cards)` with `src_slot` still intact; if `#f`, return `false` with zero state mutation.
    2. Call `record-move(src_slot, FULL src_slot->cards)` **before** popping (so `undo` restores the entire pre-drag source pile!).
    3. Copy and pop the top `card_count` cards off `src_slot->cards`.
    4. Call `button-released(src_slot, dragged_cards, dst_slot)`.
    5. If `#t`: transition `BEGIN -> RUNNING`, call `end-move`, update `dealable`, check `game-over` / `winning-game`.
    6. If `#f`: call `discard-move` and push `dragged_cards` back onto `src_slot->cards`.
  - `bs_engine_click(engine, slot_id)` — `record-move(-1, empty)`, call `button-clicked(slot_id)`; if `#t`, transition `BEGIN -> RUNNING`, `end-move`, `test_end_of_game`; else `discard-move` (matching `board-noclutter.c:2699-2707`).
  - `bs_engine_double_click(engine, slot_id)` — same transaction around `button-double-clicked(slot_id)` (matching `board-noclutter.c:2566-2573`).
  - `bs_engine_deal(engine)` — requires `BS_FEATURE_DEALABLE` and `can_deal`; transition `BEGIN -> RUNNING`, `record-move(-1, empty)`, call `(do-deal-next-cards)`, `end-move`, `test_end_of_game` (matching `src/game.c:2508-2520`).
  - `bs_engine_undo(engine)` / `bs_engine_redo(engine)` — calls `(undo)` / `(redo)` and updates state/dealable/end-of-game matching `src/game.c:1608-1635`.
  - `bs_engine_run_delayed_call(engine)` — clears pending flag before invoking callback (so callback may chain another `delayed-call`), then calls `test_end_of_game` (matching `src/game.c:985-1000`).
  - `bs_engine_get_hint(engine, char *buf, size_t cap)` — formats `#f`, `(0 msg)`, `(1 a b)` -> `"Move %s onto %s."`, `(2 a b)` -> `"Move %s onto %s."` (matching `src/game.c:2116-2218`).
  - `bs_engine_get_options(engine, ...)` / `bs_engine_change_options(engine, uint32_t mask, uint32_t value)` — parses CHECK/RADIO option groups, mutates the returned options list in place, and calls `apply-options` (matching `src/game.c:2243-2358`).

## 6. Canonical Snapshot Serialization (for Oracle Diffing)
`bs_engine_snapshot_json(engine)` (or canonical text format) dumps deterministic state for bit-for-bit oracle comparison:
- `game_id`, `state`, `features`, `width`, `height`, `score`, `statusbar`, `can_undo`, `can_redo`, `can_deal`, `has_delayed_call`
- Every slot: `id`, `type`, `x`, `y`, `expansion_mode`, `expansion_depth`, `dx`, `dy`, ordered list of cards `(rank, suit, face_up)`
- Current `hint` string and `options` list (name, type, bit, value)
