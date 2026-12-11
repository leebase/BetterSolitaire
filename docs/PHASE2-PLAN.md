# Phase 2 Plan — Full-Catalog UX Polish, Keyboard Navigation, Statistics & 7 Card Decks

**Author (Planning):** Gemini 4 Neon High  
**Supervisor:** Sol 6.2 High (`APPROVED_WITH_AMENDMENTS` — all 6 amendments incorporated below)  
**Implementation:** Gemini 4 Hydrogen High (`agy --model gemini-4-hydrogen-high`)  
**Independent Review:** Opus 5.5 High (`claude`)  
**Repository:** `/Users/lee/projects/bettersolitaire` (base: `main` post-Phase 1 `33b4d5b`)

---

## 1. Objective & Scope
Elevate **BetterSolitaire.app** from a solid Phase 1 macOS application to a polished daily-driver desktop solitaire suite across all **91 upstream AisleRiot games**, adding rich statistics & favorites, full keyboard navigation, 3 additional curated vector card decks (including a **4-color deck** and **dark-mode deck**), subtle toggleable sound feedback, and deep multi-game layout verification — while preserving 100% of Phase 0 and Phase 1 invariants.

**Hard architectural invariants:**
1. **Zero regressions:** `make test-all` (Phase 0: `168/168` manifest, `14/14` invariants, `91/91` Guile vs `s7` oracle, ASan, leaks, Windows PE) and `make test-layout` / `make test-app` pass 100%.
2. **Self-contained bundle:** `otool -L build/BetterSolitaire.app/Contents/MacOS/BetterSolitaire` references **only** Apple system frameworks and `/usr/lib` — zero `/opt/homebrew` or third-party dylibs.
3. **Zero user-defaults or audio side effects in headless verification:** Both `--smoke-test` and `--verify-bundle-game` make zero writes to real `NSUserDefaults` (`com.bettersolitaire.app`) and zero audio playback calls.

---

## 2. Deliverables

### 2.1 Pure-C Keyboard Focus Navigation & Extended Layout Audit (`include/bs_layout.h`, `src/ui_core/bs_layout.c`, `tests/test_layout.c`)
- Deterministic pure-C spatial focus navigation (`bs_nav_dir_t`: `BS_NAV_LEFT`, `BS_NAV_RIGHT`, `BS_NAV_UP`, `BS_NAV_DOWN`) tested headlessly in `tests/test_layout.c`:
  - `bs_layout_nav_move(const bs_layout_t *layout, int cur_slot_id, int cur_card_index, bs_nav_dir_t dir, int *out_slot_id, int *out_card_index)`:
    - Strictly ignores off-board (`!visible`) slots (e.g., `fourteen` slot 12).
    - Operates on **engine slot IDs** and **actual visible card indices** (`first_visible .. effective_card_count - 1`, or `-1` for an empty slot).
    - `UP` / `DOWN`: moves card-by-card within a down-expanded slot's visible cards; at the boundary (or on non-down-expanded slots), jumps to the nearest visible slot strictly above/below by center geometry, landing on that slot's **top card** (or `-1` if empty), clamping at board edges with deterministic slot-ID tie-breakers.
    - `LEFT` / `RIGHT`: moves card-by-card within a right-expanded slot's visible cards, or jumps to the nearest visible slot strictly left/right (preferring same-row alignment before diagonal, deterministic slot-ID tie-breakers), landing on the top card (or `-1` if empty).
    - If `cur_slot_id < 0` or no longer visible, initializes focus to the first visible slot's top card (or `-1` if empty).
  - `bs_layout_revalidate_focus(const bs_layout_t *layout, int cur_slot_id, int cur_card_index, int *out_slot_id, int *out_card_index)`: revalidates a focused `(slot_id, card_index)` after layout rebuilds, falling back to that slot's valid top card, empty slot (`-1`), or initial visible focus.
- Extended full-catalog layout verification in `tests/test_layout.c`:
  - Retains **all Phase 1 gates** (`1280×800`, `800×560`, `800×460` with explicit width floors across all 91 games).
  - Adds post-move complex-layout fixtures (`spider-three-decks`, `gay-gordons`, `ten-across`, `golf`, `fourteen`, `wall`, `plait`, `camelot`, `klondike` draw-3) at `1280×800`, `1024×700`, and `800×460`: each fixture MUST observe **≥ 1 accepted state-changing action** (logging the count) and assert zero out-of-bounds rects, zero NaN/Inf, and readable card widths.
  - Unit-tests `bs_layout_nav_move` and `bs_layout_revalidate_focus` (normal + ASan/UBSan).

### 2.2 Expanded Card Deck Catalog (4 → 7 Decks = 385 Validated PNGs) (`scripts/build_decks.py`, `Makefile`, `docs/LICENSE-AUDIT.md`)
Add 3 verified upstream decks from `upstream/aisleriot/cards/` with pinned uniform grid viewports (pre-verified by Sol 6.2 High):
1. `anglo_poker` (`240×336`)
2. `simplistic` (`240×372`)
3. `tango_nuevo` (`240×325`)
4. `minimum` (`240×336`)
5. **`neoclassical`:** origin `(0, 0)`, `145×216` cells → **`240×358`** uniform PNG output
6. **`neoclassical_4_color`:** origin `(0, 0)`, `145×216` cells → **`240×358`** uniform PNG output (4-color deck: black spades, red hearts, blue diamonds, green clubs)
7. **`minimum_dark`:** origin `(0, 0)`, `100×140` cells → **`240×336`** uniform PNG output
- **Attribution & build hygiene:**
  - Document and bundle explicit notices in `BetterSolitaire.app/Contents/Resources/Licenses/` (and `docs/LICENSE-AUDIT.md`): `README.neoclassical` (covering both `neoclassical` & `neoclassical_4_color`: LGPL-3.0-or-later, Girassol OFL-1.1, court/joker artwork under CC-BY-4.0), `COPYING.CC-BY-4.0`, and `README.minimum` (explicitly noting Barlow OFL attribution applies to both `minimum` and `minimum_dark`).
  - Wire all 7 upstream SVGs into `Makefile` deck dependencies, and fix the `Makefile` `test-app` deck verification loop so a failed PNG count exits non-zero immediately (cannot be masked by a subsequent `deck.json` check).
  - Validate all **7 decks × 55 cards = 385 PNGs** (uniform dimensions per deck, non-blank RGBA variance) and emit `contact_sheet.png` per deck for visual verification.

### 2.3 Statistics Store, Statistics Panel & Favorites (`src/macos/BSStatsStore.{h,m}`, `BSStatsWindowController.{h,m}`, `BSGamePickerController.{h,m}`)
- **Separate `scoredDealId` from `dealGen` (CRITICAL):**
  - `dealGen` increments on Undo, Restart, New, Switch, and Option Redeal (used strictly to invalidate stale one-shot delayed-call timers).
  - `scoredDealId` identifies a single logical deal for statistics:
    - Increments ONLY on `New Game`, `Switch Game`, `Option Redeal`, or `Reset Stats` — **NOT on `Undo`, `Redo`, or `Restart`**!
    - **`played += 1`:** Recorded on the **first accepted gameplay action (`BS_OK`)** for the active `scoredDealId` (not on `BS_REJECTED` even if a rejected click transitioned `BEGIN → RUNNING`).
    - **`Restart`:** Keeps the same `scoredDealId` and continues accumulating its monotonic elapsed time (using an injectable clock so tests are 100% deterministic!).
    - **First Win freeze:** On the first transition to `BS_STATE_WON` for `scoredDealId`, record `won += 1`, increment `currentStreak`, update `bestStreak`, freeze final elapsed time / `bestTimeSeconds` / `bestScore` / `isNewBestTime`, and mark `dealWon = YES` so Undo + Redo or Restart-after-Win can NEVER double-count wins or improve best time!
    - **Streak break:** On abandoning a started, un-won `scoredDealId` (New Game, Option Redeal, Switch Game, or normal app Quit), reset ONLY the outgoing game's `currentStreak = 0` (once per `scoredDealId`).
    - **Phase 1 migration:** Preserve any existing Phase 1 per-game `played`/`won` counts on first load.
    - **Reset Stats safety:** Resetting stats clears persisted records AND marks the currently open deal with a fresh `scoredDealId` (if already in progress, starts fresh counting on next accepted move or ensures `won` can never increment without a corresponding `played`!).
- **Statistics Window (`Cmd+I` / Game → Statistics…):** Current-game summary header + table of played games (Name, Played, Won, Win %, Best Streak, Best Time) + **Reset Current Game** and **Reset All** with confirmation alerts.
- **Enhanced Game Picker (`Cmd+G`):** Segmented filter tabs (**All (91)** | **Flagships** | **Favorites** | **Recent**), favorite star toggle (`★`/`☆`), search filter, and Won/Played, Win %, Best Time columns.

### 2.4 Keyboard Navigation, Bounded Sound Effects & Visual Polish (`src/macos/BSBoardView.m`, `BSGameController.m`, `BSSoundEngine.{h,m}`)
- **Distinct Keyboard Actions in `BSBoardView` (`acceptsFirstResponder = YES`, reachable as first responder while preserving normal Tab and Cmd-menu shortcuts):**
  - **Arrow keys (`Left`/`Right`/`Up`/`Down`):** Call `bs_layout_nav_move`, show visible focus ring on focused slot/card (hidden automatically when mouse takes over).
  - **`Return`:** Execute single click (`bs_engine_click(focused_slot_id)`) — distinct from pickup so games like **Golf** (`golf.scm:69`, where tableau cards support both click and drag) work unambiguously!
  - **`Space`:** Pickup / Drop:
    - If no keyboard pickup active: if focused card (`focused_card_index >= 0`) is draggable (`bs_engine_drag_valid`), pick up `(slot_id, card_index, drag_count = card_count - card_index)` with clear pickup highlight.
    - If keyboard pickup active:
      - Dropping onto the exact same `(sel_slot_id, sel_card_index)` cancels pickup.
      - Dropping onto a **different slot** executes `bs_engine_move_cards(sel_slot_id, focused_slot_id, sel_drag_count)` and clears pickup.
      - Dropping within the **same slot** (e.g., **Treize** [`treize.scm:223`]) is permitted **only when focus is on `sel_card_index - 1`** (the card immediately beneath the lifted suffix), executing `bs_engine_move_cards(sel_slot_id, sel_slot_id, sel_drag_count)` and clearing pickup.
  - **`Shift+Return` (or `Cmd+Return`):** Execute `bs_engine_double_click(focused_slot_id)` and clear pickup.
  - **`Escape`:** Cancel active pickup/drag and clear focus ring.
  - **Focus & pickup invalidation:** Clear pickup on mouse takeover or any board mutation (`Undo`, `Redo`, `delayed-call` autoplay, `Restart`, `New`, `Switch Game`); revalidate focused card after layout rebuilds (preserving valid focus/selection across window resize alone!). Pause keyboard gameplay actions while `delayed-call` autoplay is pending (while `Cmd+Z` / `Cmd+N` / `Cmd+R` stay active).
- **Bounded Synthesized Sound Effects (`BSSoundEngine.{h,m}`):**
  - Short, quiet in-memory 16-bit signed PCM WAV clips with smooth attack & release envelopes, explicit little-endian RIFF/WAVE headers, and clamped `int16_t` samples (zero external audio files, zero third-party deps).
  - At most **one active `NSSound` playing at a time** (stop previous before starting new).
  - Triggered strictly from controller action results: first win chime takes priority; repeated move cues suppressed during chained `delayed-call` autoplay; toggleable via **View → Sound Effects** (persisted in `NSUserDefaults`).
  - Supports an injectable **playback spy** callback for automated unit/smoke verification, and makes **zero** playback calls in both `--smoke-test` and `--verify-bundle-game`.
- **Visual & Accessibility Polish:** Win banner shows final elapsed time, score (when visible), and `"New Best Time!"` badge; clean `NSAccessibility` labels on board, toolbar buttons, and HUD labels; **Game → Toggle Favorite (`Cmd+Shift+F`)**, **Game → Statistics… (`Cmd+I`)**, and all **7 decks** under **View → Card Deck**.

---

## 3. Definition of Done & Acceptance Gates (Phase 2)
- **Outcome:** Polished, keyboard-accessible, 7-deck macOS `BetterSolitaire.app` with exact once-per-deal statistics, favorites, bounded sound effects, and verified layout stability across all 91 games.
- **Accountable Owner:** Chief of Staff (supervised by **Sol 6.2 High**).
- **Acceptance Authority:** Independent code & evidence review by **Opus 5.5 High** (`claude`), plus Chief visual inspection of new deck contact sheets & rendered screenshots.
- **Hard Acceptance Checks:**
  1. **Zero regressions:** `make test-all` passes 100% (`168/168` manifest, `14/14` invariants, `91/91` Guile vs `s7` oracle, ASan, leaks, GC stress, Windows PE).
  2. **7 Decks × 55 Cards = 385 PNGs (`make decks`):** All 385 PNGs validated with uniform dimensions & non-blank RGBA; contact sheets for `neoclassical`, `neoclassical_4_color`, and `minimum_dark` visually inspected with zero clipping.
  3. **Extended Layout & Keyboard Nav Suite (`make test-layout`):** Normal + ASan/UBSan builds pass all 91 games at `1280×800`, `800×560`, and `800×460` with explicit width floors, plus ≥ 1 accepted state-changing action on each complex-layout fixture, plus `bs_layout_nav_move` & `bs_layout_revalidate_focus` tests.
  4. **Clean Objective-C / AppKit build (`make app`):** Zero warnings under `clang -fobjc-arc -Wall -Wextra -Werror`.
  5. **Falsifiable AppKit, Stats, Sound & Isolated Bundle Gates (`make test-app`):**
     - `otool -L` confirms **zero** non-system dylibs.
     - Strict bundle check (no masked PNG failures) confirms all 7 decks × 55 PNGs, all 91 games + `api.scm`, `Info.plist`, `AppIcon.icns`, and `Licenses/` (including `README.neoclassical`, `COPYING.CC-BY-4.0`, `README.minimum`).
     - Relocated `/tmp` bundle passes `--verify-bundle-game athena` with zero real preference writes and zero audio playback calls.
     - `--smoke-test` routes synthetic `NSEvent` key events through the window responder chain and asserts exact card/slot/score deltas for: keyboard `Return` click, `Space` pickup/drop move, `Shift+Return` Ace double-click, **Treize** same-pile keyboard pairing (and refusal when focused on wrong card), stale-focus recovery, blocked keyboard actions during autoplay, deterministic win driven through controller with injected clock asserting exact `played`/`won`/`currentStreak`/`bestStreak`/`bestTime` across `Restart`, `Undo`/`Redo`, and `Switch Game`, picker tab row IDs & Favorites filtering, active deck switch to `neoclassical_4_color` & `minimum_dark` (writing verified `build/smoke/klondike_4color.png` & `build/smoke/freecell_dark.png`), sound WAV header/bounds + spy routing tests with zero actual audio playback in headless mode, and **zero writes to real `NSUserDefaults`**.
  6. **Phase 2 Report (`docs/PHASE2-REPORT.md`).**
