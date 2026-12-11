# Phase 1 Implementation Report — `BetterSolitaire.app`

**Branch:** `phase1/macos-appkit`  
**Implementation:** Gemini 4 Hydrogen  
**Plan Reference:** `docs/PHASE1-PLAN.md` (Sol 6.2 High `APPROVED_WITH_AMENDMENTS`, all 6 amendments incorporated)

---

## 1. Architecture Summary

### 1.1 Pure-C Layout, Hit-Testing & Catalog Core (`include/bs_layout.h`, `include/bs_catalog.h`, `src/ui_core/`)
- **Canonical 91-Game Catalog (`scripts/gen_catalog.py`, `src/ui_core/bs_catalog.c`):** Parses `upstream/aisleriot/games/meson.build` at build time into `build/bs_games_catalog.h` (`91` games) and shares the exact same list for bundle packaging and the searchable Game Picker, alongside `bs_catalog_format_display_name()` (`freecell` → `FreeCell`, `auld-lang-syne` → `Auld Lang Syne`, etc.).
- **UI-Independent Board Layout (`src/ui_core/bs_layout.c`):**
  - Enumerates `bs_engine_get_slot(engine, idx)` separately from `slot->id` (`slot_index` and `slot_id` stored independently).
  - Preserves fractional slot coordinates (`slot->x`, `slot->y`) and fractional custom expansions (`dx_set`/`dx`, `dy_set`/`dy`).
  - Supports `(hidden_slot_id, hidden_suffix_count)` during active drags so cards beneath lifted suffixes are exposed for rendering, hit-testing, and drop targeting (enabling Treize same-pile drops).
  - Computes visible card suffixes for `BS_EXPAND_NONE`, `BS_EXPAND_DOWN`, `BS_EXPAND_RIGHT`, `BS_EXPAND_PARTIAL_DOWN`, and `BS_EXPAND_PARTIAL_RIGHT`, sizing the board from logical `board_w × board_h` while marking off-board slots (`x >= board_w + 1.0`, `x < -1.0`, `y >= board_h + 1.0`, `y < -1.0`, e.g., `fourteen`'s DECK at `x=3006`) non-visible and skipped in draw, hit-testing, and drop-candidate selection, and relaxing step size smoothly when needed so zero visible slot or card rects ever overflow `[0, view_w] × [0, view_h]` (verified across all 91 games at `1280×800`, `800×560`, and `800×460`, including `fourteen` `card_w=156.24` at `1280×800` and Golf's 26-card right-expanded waste fan at `800×460`).
- **Hit-Testing & Drop Candidate Selection:**
  - `bs_layout_hit_test()` evaluates exact drawn card rects in reverse draw order before empty slot placeholder rects.
  - `bs_layout_find_drop_candidates()` ranks overlapping slots by lead-card intersection area (with center distance tie-breaker) and keeps `src_slot` eligible (required for Treize same-pile pairings).

### 1.2 Build-Time Uniform Deck Pipeline & Icon (`scripts/build_decks.py`, `scripts/build_icon.py`)
- Rasterizes 4 curated GPL/LGPL/CC0 decks from `upstream/aisleriot/cards/` at build time via `rsvg-convert` using exact per-card SVG `viewBox` grid viewports (avoiding `--export-id` bounding-box anomalies such as `anglo_poker` `club_queen` `240×9861` and neighbor bleed):
  - `anglo_poker` (default): 55 PNGs @ `240×336` (`aspect = 0.714286`)
  - `simplistic`: 55 PNGs @ `240×372` (`aspect = 0.645161`)
  - `tango_nuevo`: 55 PNGs @ `240×325` (`aspect = 0.738462`)
  - `minimum`: 55 PNGs @ `240×336` (`aspect = 0.714286`)
- Pure-Python PNG RGBA validator decodes all **220 PNGs** (`4 × 55`), verifying exact uniform dimensions (`width == 240`, `0.55 <= w/h <= 0.80`), non-blank RGBA pixel variance, and generates `deck.json` + `contact_sheet.png` per deck (visually verified).
- `scripts/build_icon.py` builds `build/AppIcon.icns` (`385,102` bytes) from `anglo_poker`'s `spade_1` on an emerald squircle backdrop using `rsvg-convert`, `sips`, and `iconutil`.

### 1.3 Embedded `s7` Isolation & Self-Contained `.app` Bundle (`src/engine/bs_backend_s7.c`, `Makefile`)
- Added `#if defined(BS_FORCE_EMBEDDED_SHIM) && BS_FORCE_EMBEDDED_SHIM` in `src/engine/bs_backend_s7.c` so the app archive (`libbettersolitaire_app.a`) always loads the compiled-in embedded Scheme shim (`s7_guile_shim_embed.h`) and never reads CWD or checkout paths.
- `build/BetterSolitaire.app` packages `Contents/MacOS/BetterSolitaire`, `Info.plist` (`NSHighResolutionCapable=true`), `AppIcon.icns`, all **91 games + `api.scm`** (`92` `.scm` files), all **4 decks** (`55` PNGs + `deck.json` each), and **12** license/attribution files in `Contents/Resources/Licenses/`.

### 1.4 Native macOS AppKit Frontend (`src/macos/`)
- **`BSGameController`:** Single main-thread controller owning `bs_engine_t *`, `dealGen`, `winRecordedForDeal`, one-shot `60ms` `NSTimer` bound to `dealGen` (incremented on new/restart/switch/undo) for `delayed-call` chains (pausing new board moves while keeping Undo/New/Restart/Switch active and canceling cleanly), deal clock timer, `NSUserDefaults` persistence (skipped cleanly in `headlessTestMode`), `releasedWhenClosed = NO` under ARC, gesture cancellation across all state-changing actions (`dealAction:`, `undoAction:`, `redoAction:`, `newDeal:`, `restartDeal:`, `loadGame:`, `selectDeckAction:`, modal prompts), dynamic Options menu (unified deal-boundary redeal policy with no-op guard on already-selected `BS_OPTION_RADIO` items), and full HUD/banner updates after every engine action (including `BS_REJECTED`).
- **`BSBoardView`:** Flipped (`isFlipped = YES`) high-quality CoreGraphics (`kCGInterpolationHigh`) card renderer with 3 felt themes (`Emerald Felt`, `Deep Navy`, `Warm Slate`), Ace-high (`rank 14` → Ace art), Jokers, face-down `back`, crisp rounded card shadows, off-board slot skipping (`!ls->visible`), and an explicit gesture state machine (`BSGestureIdle` / `BSGesturePressed` / `BSGestureDragging` with `>= 4pt` threshold, qualified `(slot_id, card_index, card_value)` double-click guard that falls through to normal single-press on non-qualifying `clickCount == 2` events, same-`slot_id` click release check, and single `bs_engine_move_cards` commit).
- **`BSGamePickerController` & Menus:** Searchable 91-game picker with pinned Flagships (`Klondike`, `FreeCell`, `Spider`) and played/won stats, plus full native menu bar (`About`, `New`, `Restart`, `Seeded Deal`, `Select Game`, `Quick Switch`, `Recent Games`, `Deal`, `Undo`, `Redo`, `Hint`, dynamic `Options`, `View → Card Deck / Table Felt`).

---

## 2. Verification & Gate Results

All gates ran cleanly after final code edits (`upstream/aisleriot/` untouched, `0` warnings under `-std=c11 -Wall -Wextra -Werror` and `-fobjc-arc -Wall -Wextra -Werror`):

1. **`make test-all` (Phase 0 Regression Suite): PASS**
   - `test-manifest`: `168 / 168` upstream files `OK`
   - `test-invariants`: `14` checks run, `0` failed
   - `test-oracle`: `91 / 91` games, `273 / 273` seeded sessions (`3459` actions, `2178` transitions, `273` rejections), `9 / 9` flagship fixtures `PASS`
   - `test-gc-stress`: `91` sequential games + `200` `delayed-call` chain/cancel cycles `PASS`
   - `test-asan`: `7` host invariant checks, `s7` smoke (`91` games), and GC stress `PASS` under ASan+UBSan
   - `test-leaks`: `0` leaks (`0` leaked bytes) on both `test_host_invariants` and `bs_oracle_runner --s7-smoke`
   - `test-win32-pe`: `x86_64-windows-gnu` cross-compile & PE import audit `PASS`

2. **`make test-layout` (Normal + ASan/UBSan, side-effect-free `CHECK(...)` macro safe under `-DNDEBUG`): PASS**
   - Catalog (`91` games + display names)
   - Card-over-empty-slot hit priority & `slot_index != slot_id` separation
   - All `91` games at `1280×800` (`card_w >= 24.0`), `800×560` (`card_w >= 18.0`), and `800×460` (`card_w >= 18.0`) (`fractional_slots = 299`, zero overflow, finite positive card sizes)
   - `fourteen` off-board deck ignored (`card_w = 156.24 > 80.0` at `1280×800`, slot `12` non-visible, visible slots `0..11` strictly inside bounds)
   - Klondike draw-3 waste fan, Ten Across `dy = 0.25` & fractional coordinates, Golf horizontal fan clamped at `800×460`, Treize same-pile drop eligibility with hidden lifted suffix

3. **`otool -L build/BetterSolitaire.app/Contents/MacOS/BetterSolitaire`: PASS**
   - Only Apple system frameworks and `/usr/lib/` libraries linked:
     - `/System/Library/Frameworks/Cocoa.framework/Versions/A/Cocoa`
     - `/System/Library/Frameworks/CoreGraphics.framework/Versions/A/CoreGraphics`
     - `/System/Library/Frameworks/QuartzCore.framework/Versions/A/QuartzCore`
     - `/System/Library/Frameworks/Foundation.framework/Versions/C/Foundation`
     - `/System/Library/Frameworks/AppKit.framework/Versions/C/AppKit`
     - `/System/Library/Frameworks/CoreFoundation.framework/Versions/A/CoreFoundation`
     - `/usr/lib/libSystem.B.dylib`
     - `/usr/lib/libobjc.A.dylib`
   - Zero `/opt/homebrew/` or `@rpath` dylib dependencies.

4. **`make test-app`: PASS**
   - Bundle contents verified (`Info.plist`, `AppIcon.icns`, `92` `.scm` files, `4 × 55` deck PNGs + `deck.json`, `12` license files).
   - Isolated `/tmp` copy verified via `--verify-bundle-game athena` (`VERIFY BUNDLE OK: athena ... slots=13`), proving `primitive-load-path` (`athena` → `klondike`), embedded shim, and bundled decks work outside the repository checkout.
   - Live AppKit `--smoke-test` verified with observable deltas and non-blank screenshots (`build/smoke/{klondike,freecell,spider,specials}.png`):
     - Klondike: stock click + rapid `clickCount=2` fallthrough (`2` cards dealt), qualified Ace double-click (`bs_engine_double_click` with trailing `mouseUp` consumed), drag-drop, concrete non-fallback hint (`Hint: ...` without `"No hint available"`), controller-routed `BS_REJECTED` move + HUD refresh, undo/redo, draw-3 option redeal
     - FreeCell: legal move + real `60ms` chained `delayed-call` `NSTimer` (`foundations 0 -> 1`)
     - Spider: stock click + rapid `clickCount=2` fallthrough (`20` cards dealt), independent of disabled Deal menu, already-selected radio option no-op guard, controller-routed occupied tableau → foundation `BS_REJECTED` drag + statusbar refresh, 2-suit option redeal verified with `104` cards and strictly `2` distinct suits
     - Treize: same-pile drag-drop pairing (`4 -> 2` cards)
     - Card specials strip (`rank 14` Ace-high, `joker_black`, `joker_red`, face-down `back`)
