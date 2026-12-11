# Phase 2 Plan — Full-Catalog UX Polish, Keyboard Navigation, Statistics & 7 Card Decks

**Author (Planning):** Gemini 4 Neon High  
**Supervisor:** Sol 6.2 High  
**Implementation:** Gemini 4 Hydrogen High (`agy --model gemini-4-hydrogen-high`)  
**Independent Review:** Opus 5.5 High (`claude`)  
**Repository:** `/Users/lee/projects/bettersolitaire` (base: `main` post-Phase 1 `33b4d5b`)

---

## 1. Objective & Scope
Elevate **BetterSolitaire.app** from a solid Phase 1 macOS application to a polished daily-driver desktop solitaire suite across all **91 upstream AisleRiot games**, adding rich statistics & favorites, full keyboard navigation, 3 additional curated vector card decks (including a **4-color deck** and **dark-mode deck**), subtle toggleable sound feedback, and deep multi-game layout verification — while preserving 100% of Phase 0 and Phase 1 invariants.

**Hard architectural invariants:**
1. **Zero regressions:** `make test-all` (Phase 0: `168/168` manifest, `14/14` invariants, `91/91` Guile vs `s7` oracle, ASan, leaks, Windows PE) and `make test-layout` / `make test-app` pass 100%.
2. **Self-contained bundle:** `otool -L build/BetterSolitaire.app/Contents/MacOS/BetterSolitaire` references **only** Apple system frameworks and `/usr/lib` — zero `/opt/homebrew` or third-party dylibs.
3. **Zero user-defaults pollution during automated verification:** `headlessTestMode` (`--smoke-test`, `--verify-bundle-game`) never writes to Lee's real `NSUserDefaults` (`com.bettersolitaire.app`) and never emits audio.

---

## 2. Deliverables

### 2.1 Pure-C Keyboard Focus Navigation & Extended Layout Audit (`include/bs_layout.h`, `src/ui_core/bs_layout.c`, `tests/test_layout.c`)
- Add deterministic pure-C spatial focus navigation (`bs_nav_dir_t`: `BS_NAV_LEFT`, `BS_NAV_RIGHT`, `BS_NAV_UP`, `BS_NAV_DOWN`) tested headlessly in `tests/test_layout.c`:
  - `bs_layout_nav_move(const bs_layout_t *layout, int cur_slot_id, int cur_card_index, bs_nav_dir_t dir, int *out_slot_id, int *out_card_index)`:
    - Strictly ignores off-board (`!visible`) slots (e.g., `fourteen` slot 12).
    - `UP` / `DOWN`: moves card-by-card within a down-expanded slot's visible cards (`first_visible .. effective_card_count - 1`); at the top/bottom boundary of the slot (or on non-down-expanded slots), jumps to the nearest visible slot strictly above/below by center geometry.
    - `LEFT` / `RIGHT`: moves card-by-card within a right-expanded slot's visible cards, or jumps to the nearest visible slot strictly left/right by center geometry (preferring same-row slots before diagonal slots).
    - If no current focus (`cur_slot_id < 0`), initializes focus to the first visible slot's top card (or `-1` if empty).
- Extended full-catalog layout verification in `tests/test_layout.c`:
  - Verifies **all 91 games** after initial deal AND after up to 10 real moves/deals on wide/multi-deck/complex-layout games (`spider-three-decks`, `gay-gordons`, `ten-across`, `golf`, `fourteen`, `wall`, `plait`, `camelot`, `klondike` draw-3) at `1280×800`, `1024×700`, and `800×460` — zero out-of-bounds rects, zero NaN/Inf, readable card widths.
  - Unit-tests `bs_layout_nav_move` across empty slots, down-expanded tableau piles, right-expanded waste fans, off-board `fourteen` deck skipping, and boundary wrap/clamp behavior (both normal and ASan/UBSan).

### 2.2 Expanded Card Deck Catalog (4 → 7 Decks = 385 Validated PNGs) (`scripts/build_decks.py`)
Add 3 verified upstream decks from `upstream/aisleriot/cards/` using the same uniform per-card `viewBox` grid pipeline + full RGBA decode validation + `contact_sheet.png`:
1. `anglo_poker` *(existing default)*
2. `simplistic` *(existing)*
3. `tango_nuevo` *(existing)*
4. `minimum` *(existing)*
5. **`neoclassical`** *(new — LGPL-3.0-or-later, CC-BY 3.0/4.0 + OFL 1.1)*
6. **`neoclassical_4_color`** *(new — 4-color deck: black spades, red hearts, blue diamonds, green clubs; LGPL-3.0-or-later)*
7. **`minimum_dark`** *(new — dark-mode high-contrast minimalist cards; LGPL-3.0-or-later)*
- Bundle `README.neoclassical` and `COPYING.CC-BY-4.0` inside `BetterSolitaire.app/Contents/Resources/Licenses/` alongside existing attribution files.
- Validate all **7 decks × 55 cards = 385 PNGs** at build time (uniform dimensions per deck, non-blank alpha & RGB variance, visually verified contact sheets).

### 2.3 Statistics Store, Statistics Panel & Favorites (`src/macos/BSStatsStore.{h,m}`, `BSStatsWindowController.{h,m}`, `BSGamePickerController.{h,m}`)
- **`BSStatsStore`** (testable in isolation & persisted via `NSUserDefaults` when `!headlessTestMode`):
  - Per-game record: `played` (`uint32_t`), `won` (`uint32_t`), `currentStreak` (`int32_t`), `bestStreak` (`uint32_t`), `bestTimeSeconds` (`int32_t`, `-1` if none), `bestScore` (`int32_t`, `INT32_MIN` if none), `lastPlayedEpoch` (`int64_t`).
  - **Strict once-per-deal invariants:**
    - `recordDealStartedForGame:dealGen:` increments `played` **at most once per `dealGen`** upon the first gameplay move (`BEGIN → RUNNING`).
    - `recordDealWonForGame:dealGen:elapsedSeconds:score:` increments `won`, updates `currentStreak` / `bestStreak` / `bestTimeSeconds` / `bestScore` **at most once per `dealGen`** (so Undo + Redo across a winning move never double-counts!).
    - Starting a new deal / switching games after a started, un-won deal resets `currentStreak` to `0` (once per `dealGen`).
  - **Favorites:** `NSSet<NSString *>` of starred game IDs (default empty or user-toggled), persisted in `NSUserDefaults`.
- **Statistics Window (`Cmd+I` / Game → Statistics…):**
  - Summary header for the currently loaded game (Played, Won, Win %, Current Streak, Best Streak, Best Time).
  - Scrollable table of all games with `played > 0` (Name, Played, Won, Win %, Best Streak, Best Time).
  - Buttons: **Reset Current Game** and **Reset All Statistics** (both guarded by confirmation alert).
- **Enhanced Game Picker (`Cmd+G`):**
  - Segmented filter tabs: **All (91)** | **Flagships** | **Favorites** | **Recent**.
  - Interactive favorite toggle (`★` / `☆`) column or button + live search + Won/Played, Win %, Best Time columns.

### 2.4 Keyboard Navigation, Sound Effects & Visual Polish (`src/macos/BSBoardView.m`, `BSGameController.m`, `BSSoundEngine.{h,m}`)
- **Keyboard Navigation in `BSBoardView` (`acceptsFirstResponder = YES`):**
  - Arrow keys (`Left`/`Right`/`Up`/`Down`): call `bs_layout_nav_move`, activate visible gold/cyan focus ring on the focused slot/card (auto-hidden when mouse interaction occurs).
  - `Space` or `Return`:
    - If no keyboard selection active: if focused card is draggable (`bs_engine_drag_valid`), select `(slot_id, card_index, drag_count)` with a distinct selection highlight; otherwise execute `bs_engine_click(slot_id)`.
    - If keyboard selection is active: if focused slot is the exact same card, cancel selection; otherwise attempt `bs_engine_move_cards(sel_slot_id, focused_slot_id, sel_drag_count)` (supporting Treize same-pile pairing when focusing a different card in the same slot!) and clear selection.
  - `Shift+Return` or `Cmd+Return`: execute `bs_engine_double_click(focused_slot_id)` and clear selection.
  - `Escape`: clear keyboard selection and focus ring (and cancel any active drag).
  - Paused during pending `delayed-call` autoplay chains (just like mouse moves), while `Cmd+Z` / `Cmd+N` / `Cmd+R` remain active.
- **Synthesized Sound Effects (`BSSoundEngine.{h,m}`):**
  - Pure in-memory 16-bit PCM WAV buffers synthesized at init (zero external audio files, zero third-party deps) played via `NSSound`:
    - Soft crisp card snap on legal move/click/deal
    - Muted low thud on rejected move
    - Gentle major-triad arpeggio chime on win
  - Toggleable via **View → Sound Effects** (persisted in `NSUserDefaults`, always silent in `headlessTestMode`).
- **Visual & Accessibility Polish:**
  - Win banner displays final elapsed time, score (when visible), and `"New Best Time!"` badge when beating prior record.
  - Clean `NSAccessibility` labels on board view, toolbar buttons, and HUD labels.
  - Add Game → **Toggle Favorite** (`Cmd+Shift+F`) and **Statistics…** (`Cmd+I`), plus all 7 decks under **View → Card Deck**.

---

## 3. Definition of Done & Acceptance Gates (Phase 2)
- **Outcome:** Polished, keyboard-accessible, 7-deck macOS `BetterSolitaire.app` with accurate statistics, favorites, sound effects, and verified layout stability across all 91 games.
- **Accountable Owner:** Chief of Staff (supervised by **Sol 6.2 High**).
- **Acceptance Authority:** Independent code & evidence review by **Opus 5.5 High** (`claude`), plus Chief visual inspection of new deck contact sheets & rendered screenshots.
- **Hard Acceptance Checks:**
  1. **Zero regressions:** `make test-all` passes 100% (`168/168` manifest, `14/14` invariants, `91/91` Guile vs `s7` oracle, ASan, leaks, GC stress, Windows PE).
  2. **7 Decks × 55 Cards = 385 PNGs (`make decks`):** All 385 PNGs pass uniform-dimension + non-blank RGBA validation; new contact sheets (`neoclassical`, `neoclassical_4_color`, `minimum_dark`) visually inspected with zero clipping.
  3. **Extended Layout & Keyboard Nav Suite (`make test-layout`):** Normal and ASan/UBSan builds pass all 91-game multi-viewport checks + post-move complex-game checks + `bs_layout_nav_move` unit tests.
  4. **Clean Objective-C / AppKit build (`make app`):** Zero warnings under `clang -fobjc-arc -Wall -Wextra -Werror`.
  5. **Extended Bundle & Smoke Verification (`make test-app`):**
     - `otool -L` confirms **zero** non-system dylibs.
     - Relocated `/tmp` bundle passes `--verify-bundle-game athena` and contains all 7 decks × 55 PNGs + `README.neoclassical` + `COPYING.CC-BY-4.0` in `Licenses/`.
     - `--smoke-test` asserts: all Phase 1 flagship/Treize checks PLUS **keyboard navigation** (arrow focus movement, Space/Return selection & legal move, Shift+Return Ace double-click, Esc clear), **once-per-deal stats invariants** (played/won/streak/best-time across Undo+Redo without double-counting), **favorites toggle & picker tab filtering**, **switching to `neoclassical_4_color` and `minimum_dark` decks** (saving rendered `build/smoke/klondike_4color.png` and `build/smoke/freecell_dark.png`), **sound engine synthesis self-test** (silent in headless mode), and **zero writes to real `NSUserDefaults`**.
  6. **Phase 2 Report (`docs/PHASE2-REPORT.md`).**
