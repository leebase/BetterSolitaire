# Phase 1 Plan — Native macOS AppKit Application (`BetterSolitaire.app`)

**Author (Planning):** Gemini 4 Neon High  
**Supervisor:** Sol 6.2 High  
**Implementation:** Gemini 4 Hydrogen High (`agy --model gemini-4-hydrogen-high`)  
**Independent Review:** Opus 5.5 High (`claude`)  
**Repository:** `/Users/lee/projects/bettersolitaire` (base: `main` post-Phase 0 `525636b`)

---

## 1. Objective & Scope
Build **BetterSolitaire.app**, a fast, responsive, self-contained native macOS (`arm64`) desktop solitaire application powered by our Phase 0 headless C11 engine (`libbettersolitaire.a`, `s7` backend), delivering all **91 verified upstream AisleRiot games** with flagship polish on **Klondike**, **FreeCell**, and **Spider**.

**Hard architectural invariants:**
1. **Phase 0 engine & oracle stay clean and green:** Zero regressions in `make test-all` (`168/168` upstream manifest, `14/14` host invariants, `91/91` Guile vs `s7` differential oracle, ASan, leaks, Windows PE). `upstream/aisleriot/` remains 100% unmodified.
2. **Self-contained macOS `.app` bundle (zero third-party runtime dylibs):** `otool -L build/BetterSolitaire.app/Contents/MacOS/BetterSolitaire` must reference **only** Apple system frameworks (`/System/Library/Frameworks/...`) and `/usr/lib/...` — **no** `/opt/homebrew/` libraries (`librsvg`, `guile`, `glib`, `cairo`, etc.).
3. **UI-independent layout core:** Board scaling, slot geometry, card compression, partial expansion, and hit-testing live in a pure C11 library (`include/bs_layout.h`, `src/ui_core/bs_layout.c`) tested headlessly across all 91 games before AppKit rendering.

---

## 2. Architecture & Deliverables

### 2.1 Pure-C Board Layout & Hit-Test Core (`include/bs_layout.h`, `src/ui_core/bs_layout.c`)
Mirroring upstream `upstream/aisleriot/reference/board-noclutter.c:568-669` without GTK:
- Inputs: viewport size `(view_w, view_h)`, board logical geometry `(board_w, board_h)` from `bs_engine_get_geometry()`, card aspect ratio (`card_aspect`, e.g. `240.0 / 336.0` for `anglo_poker`), and the engine's `bs_slot_t` array.
- Computes:
  - Optimal uniform card size `(card_w, card_h)` + board origin `(origin_x, origin_y)` with margins so the logical board `(board_w, board_h)` fits centered inside `(view_w, view_h)` with exact card aspect ratio.
  - Per-slot pixel rect + per-card `(x, y)` positions in top-left origin coordinates (`NSView isFlipped = YES`):
    - Respects `BS_EXPAND_NONE`, `BS_EXPAND_DOWN`, `BS_EXPAND_RIGHT`, `BS_EXPAND_PARTIAL_DOWN`, `BS_EXPAND_PARTIAL_RIGHT`, `expansion_depth`, and custom `dx_set`/`dx`, `dy_set`/`dy` (e.g., `ten-across`).
    - Applies automatic step compression (`CLAMP(compressed_step, MIN_DELTA, max_step)`) so tall tableau piles or wide right-expanded piles stay inside the viewport bounds instead of clipping off-screen.
    - Respects `exposed` card count for `partially-expanded` slots (e.g., Klondike draw-3 waste shows the top 3 cards fanned cleanly while earlier waste cards stack underneath).
- Hit-testing helpers:
  - `bs_layout_hit_test(layout, px, py, &out_slot_index, &out_card_index)` — checks slots in reverse draw order and cards top-to-bottom (`card_count - 1` down to `0`) so overlapping/fanned cards always pick the visually topmost card under the pointer (or `card_index = -1` on an empty slot).
  - `bs_layout_find_drop_target(layout, dragged_rect, src_slot_index, ...)` — returns candidate destination slots ordered by largest intersection area with `dragged_rect` (excluding `src_slot_index`), matching AisleRiot's forgiving drag-drop feel.
- Display-name formatting helper (`bs_game_display_name(game_id)`): turns `auld-lang-syne` → `Auld Lang Syne`, `freecell` → `FreeCell`, `klondike` → `Klondike`, `spider-three-decks` → `Spider Three Decks`, etc.

### 2.2 Build-Time Card Deck Pipeline (`scripts/build_decks.py`)
- Uses Homebrew `rsvg-convert` strictly at **build time** to rasterize **4 verified clean upstream decks** from `upstream/aisleriot/cards/`:
  1. `anglo_poker` (**default**, LGPL-3.0-or-later / CC0 base, uniform `240x336`)
  2. `simplistic` (LGPL-3.0-or-later / CC0 base, uniform `240x372`)
  3. `tango_nuevo` (GPL-3.0-or-later, crisp modern vector)
  4. `minimum` (LGPL-3.0-or-later, minimalist high-contrast)
- Exports all **55 card IDs** (`{club,diamond,heart,spade}_{1..10,jack,queen,king}`, `joker_black`, `joker_red`, `back`) per deck at `240px` width (sharp at 2x Retina for standard macOS card sizes) into `build/decks/<deck>/<id>.png`, plus a `deck.json` metadata file with canonical card aspect ratio.
- Validates every exported PNG at build time: exact count 55/55, valid PNG header, non-zero dimensions, sane card aspect ratio (`0.50 <= w/h <= 0.85`).
- Generates a clean `AppIcon.icns` at build time using `rsvg-convert` + macOS `iconutil`.

### 2.3 Native macOS AppKit Frontend (`src/macos/`)
Compiled with `clang -fobjc-arc -Wall -Wextra -Werror` against `-framework Cocoa -framework CoreGraphics -framework QuartzCore` + `libbettersolitaire.a` (`s7`-only archive, zero Guile dependency in `.app`):
- **`BSAppDelegate.m` / `main.m`:**
  - Builds native macOS menu bar cleanly in code (no fragile XIB/Storyboard dependency):
    - **BetterSolitaire:** About (with GPLv3+ & AisleRiot attribution), Preferences/Settings, Quit (`Cmd+Q`)
    - **Game:** New Game (`Cmd+N`), Restart Deal (`Cmd+R`), New Seeded Deal… (`Cmd+Shift+N`), Select Game… (`Cmd+G`), separator, Quick Switch submenu (**Klondike**, **FreeCell**, **Spider** + Recent Games), separator, Deal (`Cmd+D`), Undo (`Cmd+Z`), Redo (`Cmd+Shift+Z`), Hint (`Cmd+H`)
    - **Options:** Dynamically populated per loaded game from `bs_engine_get_options()` (check items + radio groups); clicking an option calls `bs_engine_change_options()` and refreshes menu state immediately (with an inline prompt/banner or automatic notice when a new deal applies layout-time options).
    - **View:** Card Deck submenu (`Anglo Poker`, `Simplistic`, `Tango Nuevo`, `Minimum`), Table Felt submenu (`Classic Green`, `Deep Navy`, `Warm Slate`).
  - Persists user preferences in `NSUserDefaults`: last game (default `klondike`), deck (`anglo_poker`), table felt, window frame, recent games, and per-game basic played/won counts.
- **`BSMainWindowController.m`:**
  - Clean native window (`minSize` `800x560`, default `1180x780`, resizable) with:
    - Compact native **top bar / toolbar** (Game Picker button, New, Restart, Deal [enabled iff `can_deal`], Undo [enabled iff `can_undo`], Redo [enabled iff `can_redo`], Hint; plus right-aligned **Score** [hidden when `BS_FEATURE_SCORE_HIDDEN`] and **Elapsed Timer**).
    - Main **`BSBoardView`** taking full remaining window area.
    - Subtle **bottom status bar** displaying engine statusbar messages (`bs_engine_get_statusbar()`), current seed `#`, and transient hint feedback (auto-cleared on next move).
  - **Game Picker sheet/panel (`BSGamePickerController.m`):** Searchable list of all **91 games** with pinned Flagship section (**Klondike**, **FreeCell**, **Spider**), instant filter-as-you-type search field, win/played counts, and double-click / Enter to switch.
  - **Win / Game Over sheet or overlay banner:** Shown cleanly when engine enters `BS_STATE_WON` or `BS_STATE_OVER`, offering **New Deal**, **Restart Deal**, and **Undo Last Move** (which cleanly transitions back to `BS_STATE_RUNNING`).
- **`BSBoardView.m` & `BSDeckStore.m`:**
  - `BSDeckStore`: Loads & caches `CGImageRef` card bitmaps for the active deck from `BetterSolitaire.app/Contents/Resources/decks/<deck>/`, with clean Core Graphics fallback rendering if any image is unavailable.
  - `BSBoardView` (`isFlipped = YES`):
    - Draws rich radial-gradient felt background, subtle rounded empty-slot outlines (with subtle stock/foundation motifs), crisp card drop shadows, and high-quality scaled card images (`kCGInterpolationHigh`).
    - **Responsive interaction:**
      - `mouseDown`: Hit-tests slot & card. On `clickCount == 2`, invokes `bs_engine_double_click(slot_id)`. On `clickCount == 1`, records press point and checks `bs_engine_drag_valid(slot_id, card_count)` (if a card was hit) so drag can begin smoothly once pointer moves ≥ `4pt`.
      - `mouseDragged`: Smoothly tracks the lifted card stack under cursor at native display refresh rate, hiding those cards from the source pile during drag and subtly highlighting the best valid drop target when `BS_FEATURE_DROPPABLE` is enabled (`bs_engine_drop_valid`).
      - `mouseUp`:
        - If dragging: Finds best drop target (trying candidates in overlap-area order until one accepts or falling back to top overlap) and executes `bs_engine_move_cards(src, dst, count)`. On rejection, returns cards cleanly to source slot.
        - If not dragged (click): Executes `bs_engine_click(slot_id)`.
      - **Delayed-call stepping (`NSTimer`):** Whenever `bs_engine_has_delayed_call()` is true, schedules a `60ms` non-blocking timer to call `bs_engine_run_delayed_call()`, update HUD/state, and re-arm if chained. Cancels timer on `undo`, `redo`, `new_game`, `restart_game`, `load_game`, or window close.
- **Deterministic Offscreen Smoke Mode (`--smoke-render` / `--smoke-test`):**
  - Supports running `BetterSolitaire --smoke-test <out_dir>` from the command line: creates the real AppKit board/controller offscreen, loads & renders **Klondike**, **FreeCell**, and **Spider** (fixed seeds), exercises real controller actions (click/deal/move/hint/undo/redo + delayed-call drain), asserts zero engine errors, and writes actual rendered PNG screenshots (`klondike.png`, `freecell.png`, `spider.png`) into `<out_dir>` for visual inspection, then exits `0`.

### 2.4 Self-Contained `.app` Bundle (`Makefile` target `app`)
Builds `build/BetterSolitaire.app`:
- `Contents/MacOS/BetterSolitaire`
- `Contents/Info.plist`
- `Contents/Resources/AppIcon.icns`
- `Contents/Resources/games/*.scm` (all 91 playable games + `api.scm`)
- `Contents/Resources/decks/{anglo_poker,simplistic,tango_nuevo,minimum}/`
- `Contents/Resources/Licenses/` (`LICENSE`, `AUTHORS`, `COPYING.*`, bundled deck `README.*`, `s7-LICENSE`)

---

## 3. Definition of Done & Acceptance Gates (Phase 1)
- **Outcome:** Playable, self-contained, polished native macOS `BetterSolitaire.app` running all 91 upstream AisleRiot games on `libbettersolitaire.a` (`s7`), with verified flagship UX on Klondike, FreeCell, and Spider.
- **Accountable Owner:** Chief of Staff (supervised by **Sol 6.2 High**).
- **Acceptance Authority:** Independent code & evidence review by **Opus 5.5 High** (`claude`), plus Chief visual screenshot & clean-build verification.
- **Hard Acceptance Checks:**
  1. **Zero Phase 0 regressions:** `make test-all` passes 100% (`168/168` manifest, `14/14` invariants, `91/91` Guile vs `s7` oracle, ASan, leaks, GC stress, Windows PE).
  2. **Pure-C Layout & Hit-Test suite (`make test-layout`):** Passes with 0 failures AND passes ASan/UBSan (`-fsanitize=address,undefined`), including:
     - Layout sanity across **all 91 playable games** at both `1280x800` and `960x640` (finite positive card size, zero NaN/Inf, all slot/card rects within viewport bounds).
     - Exact tests for `BS_EXPAND_DOWN`, `BS_EXPAND_RIGHT`, `BS_EXPAND_PARTIAL_DOWN`, `BS_EXPAND_PARTIAL_RIGHT`, Klondike draw-3 waste fan, Ten Across custom `dy=0.25`, tall-pile compression clamping, top-to-bottom hit-testing, and drop-target overlap ordering.
  3. **Clean Objective-C / AppKit build (`make app`):** Zero warnings under `clang -fobjc-arc -Wall -Wextra -Werror`.
  4. **Self-contained bundle & dylib check (`make test-app`):**
     - `otool -L build/BetterSolitaire.app/Contents/MacOS/BetterSolitaire` lists **zero** non-system (`/opt/homebrew`, `/usr/local`, `@rpath`) dylibs.
     - Bundle contains `Info.plist`, `AppIcon.icns`, all 91 `.scm` games + `api.scm`, all 4 decks × 55 valid PNGs, and `Licenses/`.
     - Offscreen AppKit `--smoke-test` exits `0`, exercises controller actions (click, deal, move, hint, undo/redo, delayed-call drain, game switching, option toggle), and writes non-blank rendered screenshots `build/smoke/{klondike,freecell,spider}.png` verified visually by Chief & Opus.
  5. **Phase 1 Report (`docs/PHASE1-REPORT.md`):** Summarizes architecture, bundle audit, test outputs, and smoke verification.
