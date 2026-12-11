# Phase 1 Plan — Native macOS AppKit Application (`BetterSolitaire.app`)

**Author (Planning):** Gemini 4 Neon High  
**Supervisor:** Sol 6.2 High (`APPROVED_WITH_AMENDMENTS` — all 6 amendments incorporated below)  
**Implementation:** Gemini 4 Hydrogen High (`agy --model gemini-4-hydrogen-high`)  
**Independent Review:** Opus 5.5 High (`claude`)  
**Repository:** `/Users/lee/projects/bettersolitaire` (base: `main` post-Phase 0 `525636b`)

---

## 1. Objective & Scope
Build **BetterSolitaire.app**, a fast, responsive, self-contained native macOS (`arm64`) desktop solitaire application powered by our Phase 0 headless C11 engine (`libbettersolitaire.a`, `s7` backend), delivering all **91 verified upstream AisleRiot games** with flagship polish on **Klondike**, **FreeCell**, and **Spider**.

**Hard architectural invariants:**
1. **Phase 0 engine & oracle stay clean and green:** Zero regressions in `make test-all` (`168/168` upstream manifest, `14/14` host invariants, `91/91` Guile vs `s7` differential oracle, ASan, leaks, Windows PE). `upstream/aisleriot/` remains 100% unmodified.
2. **Self-contained macOS `.app` bundle (zero third-party runtime dylibs, runs outside checkout):**
   - `otool -L build/BetterSolitaire.app/Contents/MacOS/BetterSolitaire` must reference **only** Apple system frameworks (`/System/Library/Frameworks/...`) and `/usr/lib/...` — **no** `/opt/homebrew/` libraries.
   - The shipped `.app` must explicitly use the **compiled-in embedded s7 shim** (never reading `src/scheme/s7_guile_shim.scm` from CWD or checkout paths; e.g., build the `.app`'s `s7` archive with `-DBS_FORCE_EMBEDDED_SHIM=1` so `bs_backend_s7.c` skips filesystem shim lookups).
   - Relocating `BetterSolitaire.app` to an isolated temp directory outside the repository checkout must still launch and load games including `primitive-load-path` variants (e.g., `athena` → `klondike`).
3. **UI-independent layout core:** Board scaling, slot geometry, card compression, partial expansion, and hit-testing live in a pure C11 library (`include/bs_layout.h`, `src/ui_core/bs_layout.c`) tested headlessly across all 91 games before AppKit rendering.

---

## 2. Architecture & Deliverables

### 2.1 Pure-C Board Layout & Hit-Test Core (`include/bs_layout.h`, `src/ui_core/bs_layout.c`)
Mirroring upstream `upstream/aisleriot/reference/board-noclutter.c:568-669` without GTK:
- **Slot indexing vs engine slot IDs:** Enumerate slots via `bs_engine_get_slot(engine, idx)` (`0..slot_count-1`) and store both `slot_index` and `slot_id = slot->id` separately (never assume `slot_index == slot_id`).
- **Inputs:** Viewport `(view_w, view_h)`, logical geometry `(board_w, board_h)` from `bs_engine_get_geometry()`, card aspect ratio (`card_aspect`), and an optional `(hidden_slot_id, hidden_suffix_count)` pair so the view can re-layout a source pile with the dragged suffix hidden!
- **Geometry rules (identical for drawing AND hit-testing):**
  - Preserve **fractional slot coordinates** (`slot->x`, `slot->y`) and interpret custom expansion steps (`dx_set`/`dx`, `dy_set`/`dy`) as **fractions of `card_w` / `card_h`**.
  - Derive the **visible suffix** from `effective_card_count` (`card_count - hidden_suffix_count`), expansion mode, and `expansion_depth`:
    - `BS_EXPAND_NONE` exposes at most `1` card (the top card, index `effective_card_count - 1`).
    - `BS_EXPAND_PARTIAL_DOWN` / `BS_EXPAND_PARTIAL_RIGHT` exposes `visible_count = min(effective_card_count, expansion_depth > 0 ? expansion_depth : effective_card_count)`, starting at `first_visible = effective_card_count - visible_count`. Cards below `first_visible` stack at offset `0`.
    - `BS_EXPAND_DOWN` / `BS_EXPAND_RIGHT` exposes all `effective_card_count` cards.
  - **Overflow clamping:** Compute default/custom step (`max_step = custom_set ? custom : DEFAULT_CARD_STEP`), compress against remaining viewport space (`(available_span - card_span) / (visible_count - 1)`), and if even `MIN_DELTA` would overflow the viewport bounds, **relax the step floor (or shrink the uniform card size)** so **every slot and every visible card rect stays strictly inside `[0, view_w] × [0, view_h]`**, including at minimum window size (`800x560`) and on long horizontal fans like **Golf** (`golf.scm:34`)!
- **Hit-testing (`bs_layout_hit_test`):**
  - Uses the **exact same computed card and slot rects** as drawing.
  - **Cards take priority over overlapping empty slot placeholders:** first check all visible cards (reverse slot draw order, top card down to bottom visible card); only if no card rect contains `(px, py)`, check empty-slot placeholder rects.
  - Returns `(slot_index, slot_id, card_index)` where `card_index` is the true index in `slot->cards` (`0..card_count-1`), or `-1` for an empty slot.
- **Drop-target selection (`bs_layout_find_drop_candidates`, matching `board-noclutter.c:950`):**
  - Given the **lead dragged card's rect** (`lead_rect`), compute candidate destination slots sorted by largest intersection area (with lead-card center tie-breaker).
  - **Keep `src_slot` eligible** (do NOT unconditionally exclude `src_slot`, because games such as **Treize** [`treize.scm:308`] legally pair the top two waste cards within the same pile when the lifted suffix is hidden!).
- **Display-name & catalog helpers:** Generate the 91-game canonical catalog list directly from `upstream/aisleriot/games/meson.build` at build time (shared by both bundle packaging and the Game Picker), plus display-name formatting (`freecell` → `FreeCell`, `auld-lang-syne` → `Auld Lang Syne`, etc.).

### 2.2 Build-Time Card Deck Pipeline (`scripts/build_decks.py`)
- Uses Homebrew `rsvg-convert` strictly at **build time** to rasterize **4 curated GPL/LGPL/CC0 decks** from `upstream/aisleriot/cards/`:
  1. `anglo_poker` (**default**, LGPL-3.0-or-later / CC0 base)
  2. `simplistic` (LGPL-3.0-or-later / CC0 base)
  3. `tango_nuevo` (GPL-3.0-or-later)
  4. `minimum` (LGPL-3.0-or-later)
- **Defined uniform card viewport (fixes `anglo_poker` `club_queen` `240x9861` & mixed-height export traps):**
  - Rather than relying on raw `rsvg-convert --export-id` bounding boxes (which expand on hidden transform/clip paths such as `anglo_poker`'s `club_queen`), render each deck into a **defined uniform card viewport per deck** — e.g., rendering the deck's full 13×5 SVG atlas at exact target dimensions (`13 * card_w × 5 * card_h`, verifying alignment via each deck's card grid / viewBox) OR clipping/rendering each SVG object into the exact canonical card bbox — and write all **55 uniform-dimension RGBA PNGs** (`{club,diamond,heart,spade}_{1..10,jack,queen,king}`, `joker_black`, `joker_red`, `back`) plus `deck.json` (`card_width`, `card_height`, `aspect_ratio`).
  - **Strict build-time validation:** Fully decode every generated PNG (all 4 decks × 55 = 220 PNGs), assert **exact uniform `(width, height)` within each deck** (`width == 240`, `0.55 <= w/h <= 0.80`), assert non-blank RGBA pixel content (non-zero alpha & color variance) on every card including **face-down `back`, Ace-high (`rank 14` → Ace art), `joker_black`, and `joker_red`**, and emit a `build/decks/<deck>/contact_sheet.png` for visual clipping inspection (not shipped in `.app`, verified during review).
- **App icon (`AppIcon.icns`):** Generated cleanly at build time from `anglo_poker`'s Ace of Spades (`spade_1`) + rounded macOS squircle backdrop via Python/CoreGraphics + `iconutil`.

### 2.3 Native macOS AppKit Frontend (`src/macos/`)
Compiled with `clang -fobjc-arc -Wall -Wextra -Werror` against `-framework Cocoa -framework CoreGraphics -framework QuartzCore` + `libbettersolitaire_app.a` (`s7`-only, `-DBS_FORCE_EMBEDDED_SHIM=1`, zero Guile dependency):
- **Single main-thread controller (`BSGameController`):**
  - Sole owner of `bs_engine_t *`, active gesture state, deal generation counter (`uint64_t deal_gen`), `bool win_recorded_for_deal`, and the one-shot delayed-call `NSTimer`.
  - **Buffer lifetime discipline:** Never holds borrowed pointers (`bs_engine_get_slot`, `bs_engine_get_score`, `bs_engine_get_statusbar`) across any mutating engine call — copies any card data / strings needed for UI/drag state immediately.
  - **After EVERY engine action (including `BS_REJECTED`):** Refreshes board layout, redraws view, updates HUD (score, statusbar text — preserving Spider's rejected-action status updates — and toolbar/menu enablement for Deal/Undo/Redo), checks win/game-over state (recording a win **at most once per deal** via `win_recorded_for_deal` so Undo+Redo cannot inflate stats), and reconciles the one-shot delayed-call timer!
  - **Delayed-call timer discipline:**
    - While `bs_engine_has_delayed_call()` is true, **pause new move/click gestures** on the board while keeping **Undo**, **New Game**, **Restart**, and **Switch Game** available (cancelling and invalidating the timer immediately via `deal_gen` increment!).
    - One-shot `60ms` `NSTimer` bound to `deal_gen`: when it fires, ignores stale `deal_gen`, calls `bs_engine_run_delayed_call()`, refreshes board/HUD, and re-arms one-shot timer if `bs_engine_has_delayed_call()` is still true (cleanly supporting FreeCell's chained auto-foundation callbacks without ever triggering a concurrent `delayed-call` Scheme error).
  - **Spider stock clicks vs Deal command:** Toolbar/menu `Deal` (`Cmd+D`) is strictly bound to `bs_engine_can_deal()` / `bs_engine_deal()`; clicking the stock slot on the board always routes through `bs_engine_click(slot_id)` so Spider (which advertises only `DROPPABLE`) deals cleanly via stock click!
  - **Option changes (unified Phase 1 deal-boundary policy):** Changing any game option in the **Options** menu informs the player (or confirms when a game is `RUNNING`) that changing options starts a new deal, calls `bs_engine_change_options()`, and immediately starts a fresh deal (`bs_engine_new_game`) and rebuilds the board so layout-time options (Klondike draw-3 waste fan, Spider suit count) always stay visually and logically consistent. **Restart** stays tied to `bs_engine_restart_game()` (the engine's saved deal checkpoint).
- **Explicit Gesture State Machine (`BSBoardView`):**
  - `mouseDown`: If delayed-call autoplay is pending, ignore board gesture. Hit-test using `bs_layout_hit_test`.
    - **Double-click (`event.clickCount == 2`):** Qualify by matching `(slot_id, card_index / card_value)` against the first click; execute `bs_engine_double_click(slot_id)` and set `consumeNextMouseUp = YES` so the second release **cannot** also fire a single click!
    - **Single press (`clickCount == 1`):** Record press point, pressed `slot_id`, `hit_index`, and card identity. If a card was hit (`hit_index >= 0`), compute `drag_count = card_count - hit_index`, copy the lifted card bytes for rendering, and query `bs_engine_drag_valid(slot_id, drag_count)` (refreshing HUD if statusbar changed, e.g. Spider).
  - `mouseDragged`: Once pointer distance ≥ `4pt` and `drag_valid` was true, enter active drag: re-layout board with `(src_slot_id, drag_count)` hidden so cards beneath the lifted suffix are exposed (enabling Treize same-pile drops!), draw the floating dragged stack smoothly with shadow, and compute best valid drop highlight via `bs_layout_find_drop_candidates` + `bs_engine_drop_valid` (when `BS_FEATURE_DROPPABLE` is set).
  - `mouseUp`:
    - If `consumeNextMouseUp`: clear flag and return (do NOT fire click).
    - If active drag: pick the single best destination candidate — when `BS_FEATURE_DROPPABLE` is set, the highest-overlap candidate for which `bs_engine_drop_valid` is true; when `BS_FEATURE_DROPPABLE` is not set, the single highest-overlap geometric candidate — and execute **one** `bs_engine_move_cards(src_slot_id, dst_slot_id, drag_count)` call. Cancel drag & refresh board/HUD.
    - If not dragged (click): require release hit-test to land on the **same `slot_id`** that was pressed (matching `board-noclutter.c:2695`), then execute `bs_engine_click(slot_id)`.
- **Native Menus, Window Chrome & Game Picker:**
  - Menu bar: **BetterSolitaire** (About with GPLv3+/AisleRiot/deck attribution, Quit), **Game** (New `Cmd+N`, Restart `Cmd+R`, New Seeded Deal… `Cmd+Shift+N`, Select Game… `Cmd+G`, Quick Switch Klondike/FreeCell/Spider + Recents, Deal `Cmd+D`, Undo `Cmd+Z`, Redo `Cmd+Shift+Z`, Hint `Cmd+H`), **Options** (dynamic checkmarks & radio groups from `bs_engine_get_options()`), **View** (Card Deck switcher across all 4 decks, Table Felt switcher).
  - Toolbar/HUD: Game title, New, Restart, Deal, Undo, Redo, Hint, Score (hidden when `BS_FEATURE_SCORE_HIDDEN`), Elapsed Timer (pauses on `WON`/`OVER`), bottom statusbar (engine message + seed `#` + transient hint banner), and Win/Game-Over banner with New Deal / Restart / Undo.
  - Searchable **Game Picker** across all 91 games (generated from `meson.build`) with pinned Flagships (Klondike, FreeCell, Spider), search filter, and per-game played/won counts persisted in `NSUserDefaults`.
- **Deterministic AppKit Verification Modes:**
  - `--smoke-test <out_dir>`: Runs deterministic controller + live AppKit `NSEvent` / menu action verification offscreen:
    - Asserts observable board/HUD state changes across: **Klondike** (stock click, legal move, explicit rejected move, hint, undo/redo, draw-3 option redeal), **FreeCell** (legal move + real chained `delayed-call` autoplay stepped through the controller timer!), **Spider** (stock click independent of disabled Deal menu, statusbar update, suit option redeal), and **Treize** (same-pile drag-drop pairing via gesture/controller!).
    - Exercises actual synthetic AppKit mouse events (`mouseDown`/`mouseDragged`/`mouseUp`, double-click not firing trailing single-click) and menu item validation (`validateMenuItem:` / `enabled` state for Deal/Undo/Redo).
    - Renders PNG screenshots (`klondike.png`, `freecell.png`, `spider.png`) into `<out_dir>` and also renders a card-specials test strip (`rank 14` Ace-high, `joker_black`, `joker_red`, face-down `back`).
  - `--verify-bundle-game <game_id>`: Launches from any directory (used to verify the relocated `.app` copied to `/tmp` loads `athena` — which requires `primitive-load-path` of `klondike` — plus `api.scm` and active deck PNGs with zero checkout paths!).

### 2.4 Self-Contained `.app` Bundle (`Makefile` target `app`)
Builds `build/BetterSolitaire.app`:
- `Contents/MacOS/BetterSolitaire`
- `Contents/Info.plist` (`NSHighResolutionCapable=YES`, bundle ID, version, `CFBundleIconFile=AppIcon`)
- `Contents/Resources/AppIcon.icns`
- `Contents/Resources/games/*.scm` (all 91 playable games from `meson.build` + `api.scm`)
- `Contents/Resources/decks/{anglo_poker,simplistic,tango_nuevo,minimum}/` (55 uniform PNGs + `deck.json` each)
- `Contents/Resources/Licenses/` (`LICENSE`, `AUTHORS`, `COPYING.GPL3`, `COPYING.LGPL3`, `COPYING.CC0`, `COPYING.OFL1.1`, `COPYING.README`, `README.anglo_poker`, `README.simplistic`, `README.tango_nuevo`, `README.minimum`, `s7-LICENSE`)

---

## 3. Definition of Done & Acceptance Gates (Phase 1)
- **Outcome:** Playable, self-contained, polished native macOS `BetterSolitaire.app` running all 91 upstream AisleRiot games on `libbettersolitaire.a` (`s7`), with verified flagship UX and clean visual & behavioral evidence.
- **Accountable Owner:** Chief of Staff (supervised by **Sol 6.2 High**).
- **Acceptance Authority:** Independent code & evidence review by **Opus 5.5 High** (`claude`), plus Chief visual inspection of contact sheets & screenshots and clean-build verification.
- **Hard Acceptance Checks:**
  1. **Zero Phase 0 regressions:** `make test-all` passes 100% (`168/168` manifest, `14/14` invariants, `91/91` Guile vs `s7` oracle, ASan, leaks, GC stress, Windows PE).
  2. **Pure-C Layout & Hit-Test suite (`make test-layout`):** Passes 100% AND passes ASan/UBSan, covering:
     - All **91 bundled games** opened & laid out at `1280x800` and `800x560` (minimum window size): finite positive card size, zero NaN/Inf, every slot & visible card rect strictly inside viewport bounds.
     - Klondike draw-3 waste fan after multiple deals, Ten Across `dy=0.25`, Golf long horizontal fan, fractional coordinates, card-over-empty-slot hit priority, Treize same-pile drop eligibility with hidden lifted suffix, and `slot_index` ≠ `slot_id` separation.
  3. **Asset pipeline & uniform deck audit (`make decks`):** All 4 decks × 55 PNGs (220 images) decoded and verified for exact uniform dimensions per deck, non-blank pixel content, and contact sheets (`build/decks/*/contact_sheet.png`) visually verified with zero clipping.
  4. **Clean Objective-C / AppKit build (`make app`):** Zero warnings under `clang -fobjc-arc -Wall -Wextra -Werror`.
  5. **Isolated bundle & live AppKit verification (`make test-app`):**
     - `otool -L` confirms **zero** non-system dylibs.
     - Bundle copied to a fresh `/tmp` directory outside the checkout passes `--verify-bundle-game athena` (proving embedded shim + bundled `api.scm` + `primitive-load-path` + bundled deck loading work with zero repo dependency).
     - `--smoke-test` exits `0` with asserted observable board/HUD deltas across Klondike, FreeCell (real chained `delayed-call` timer), Spider (stock click + statusbar + suit redeal), Treize (same-pile drop), synthetic mouse/double-click/menu events, and produces crisp screenshots `build/smoke/{klondike,freecell,spider,specials}.png` verified visually.
  6. **Phase 1 Report (`docs/PHASE1-REPORT.md`):** Records all gate results, deck audit summary, bundle `otool -L`, and smoke verification evidence.
