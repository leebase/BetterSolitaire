# Phase 2 Implementation Report — UX Polish, Keyboard Navigation, Statistics & 7 Card Decks

**Branch:** `phase2/ux-polish`  
**Implementation:** Gemini 4 Hydrogen High  
**Plan Reference:** `docs/PHASE2-PLAN.md` (incorporating all 6 Sol 6.2 High `APPROVED_WITH_AMENDMENTS` requirements)

---

## 1. Architecture & Implementation Summary

### 1.1 Pure-C Keyboard Focus Navigation & Extended Layout Verification (`include/bs_layout.h`, `src/ui_core/bs_layout.c`, `tests/test_layout.c`)
- **Deterministic Spatial Navigation (`bs_nav_dir_t`, `bs_layout_nav_move()`, `bs_layout_revalidate_focus()`):**
  - Strictly ignores `!visible` off-board slots (e.g., `fourteen` slot `12`).
  - Operates on engine `slot_id` values and actual visible `card_index` values (`first_visible .. effective_cards - 1`, or `-1` for empty slots).
  - Supports card-by-card intra-slot traversal along expanded fans (`BS_EXPAND_DOWN` / `BS_EXPAND_PARTIAL_DOWN` for `Up`/`Down`; `BS_EXPAND_RIGHT` / `BS_EXPAND_PARTIAL_RIGHT` for `Left`/`Right`), jumping at slot boundaries to the nearest visible slot strictly in the requested direction (preferring same-row / same-column alignment within half card dimensions before diagonal slots, with deterministic `slot_id` tie-breaking), landing on the target slot's top card (or `-1` if empty), and clamping at board edges.
  - `bs_layout_revalidate_focus()` preserves still-visible `(slot_id, card_index)` coordinates across rebuilds and falls back cleanly to the slot's top card, empty slot (`-1`), or initial visible slot when a card or slot disappears.
- **Extended Layout Test Suite (`tests/test_layout.c`):**
  - Retained all Phase 1 gates across all 91 games at `1280×800`, `800×560`, and `800×460` with width floors.
  - Added post-move complex-layout fixtures (`spider-three-decks`, `gay-gordons`, `ten-across`, `golf`, `fourteen`, `wall`, `plait`, `camelot`, and `klondike` draw-3) across `1280×800`, `1024×700`, and `800×460`, each asserting `accepted_actions >= 1` (`6` accepted actions observed per fixture) and zero out-of-bounds/NaN/Inf rects.
  - Added unit tests for `bs_layout_nav_move` and `bs_layout_revalidate_focus` including synthetic non-identity `slot_id != slot_index` tie-breaking and `fourteen` off-board slot exclusion (run in both normal and ASan/UBSan builds).

### 1.2 Expanded 7-Deck Catalog & License Hygiene (`scripts/build_decks.py`, `Makefile`, `docs/LICENSE-AUDIT.md`, `src/macos/BSDeckCache.m`)
- Added 3 curated upstream vector decks with pinned uniform grid viewports:
  - `minimum_dark`: `(0, 0)`, `100×140` cells → `240×336` (`aspect = 0.714286`)
  - `neoclassical`: `(0, 0)`, `145×216` cells → `240×358` (`aspect = 0.670391`)
  - `neoclassical_4_color`: `(0, 0)`, `145×216` cells → `240×358` (`aspect = 0.670391`)
- Validated **7 decks × 55 cards = 385 PNGs** (uniform width `240`, bounded aspect, non-blank RGBA variance) and visually inspected `contact_sheet.png` for `neoclassical`, `neoclassical_4_color`, and `minimum_dark`.
- Updated `Makefile` deck dependencies (all 7 SVGs), bundled `README.neoclassical` + `COPYING.CC-BY-4.0` + `README.minimum` into `BetterSolitaire.app/Contents/Resources/Licenses/` (`14` license files total), documented attribution in `docs/LICENSE-AUDIT.md`, and fixed the `test-app` deck verification loop with `|| exit 1` so failed PNG counts fail immediately.
- Updated `BSDeckCache` to expose all 7 decks under **View → Card Deck**.

### 1.3 Statistics Store, Statistics Panel & Enhanced Game Picker (`src/macos/BSStatsStore.{h,m}`, `BSStatsWindowController.{h,m}`, `BSGamePickerController.{h,m}`)
- **`BSStatsStore` (`scoredDealId` decoupled from `dealGen`):**
  - `scoredDealId` increments only on `beginDealForGame:` (New Deal, Switch Game, Option Redeal) and Reset Stats — never on `Undo`, `Redo`, or `Restart`.
  - `played` increments once per `scoredDealId` on the first accepted gameplay action (`BS_OK`), never on `BS_REJECTED`.
  - `Restart` preserves `scoredDealId` and monotonic elapsed time via an injectable `clockProvider`.
  - First transition to `BS_STATE_WON` records `won += 1`, increments `currentStreak`, updates `bestStreak`, freezes elapsed time / `bestTimeSeconds` / `bestScore` / `isNewBestTimeForDeal`, and sets `dealWon = YES` so post-win `Undo`/`Redo` or `Restart` never double-counts.
  - Abandoning a started, un-won deal (`New Deal`, `Switch Game`, `Option Redeal`, or normal `Quit`) resets only the outgoing game's `currentStreak = 0` once per `scoredDealId`.
  - Migrates Phase 1 `BSGameStats` (`played`/`won`, clamping `played >= won`) cleanly and ensures `Reset Current Game` / `Reset All` advances `scoredDealId` safely so `won` can never exceed `played`.
  - `headlessMode` performs zero reads/writes against `NSUserDefaults` (`defaultsWriteCount == 0`).
- **`BSStatsWindowController` (`Cmd+I` / Game → Statistics…):** Displays current-game summary header, played-games table (`Game`, `Played`, `Won`, `Win %`, `Best Streak`, `Best Time`), and **Reset Current Game** / **Reset All** actions with `NSAlert` confirmations.
- **`BSGamePickerController` (`Cmd+G`):** Segmented filter tabs (**All (91)** | **Flagships** | **Favorites** | **Recent**), `★`/`☆` favorite toggle column + footer button, live search filter, and **Won / Played**, **Win %**, and **Best Time** columns, paired with **Game → Toggle Favorite (`Cmd+Shift+F`)**.

### 1.4 Keyboard Gameplay, Bounded Sound Engine & Accessibility Polish (`src/macos/BSBoardView.m`, `BSGameController.m`, `BSSoundEngine.{h,m}`, `BSAppDelegate.m`)
- **`BSBoardView` Keyboard Responder:**
  - `acceptsFirstResponder = YES` with window `initialFirstResponder` & `autorecalculatesKeyViewLoop = YES`, keeping normal Tab and `Cmd`-menu shortcuts intact.
  - Arrow keys move focus ring (`bs_layout_nav_move`); **`Return`** dispatches single click; **`Space`** picks up draggable suffix or drops onto target slot (permitting same-slot drop only on `sel_card_index - 1` for Treize, refusing any other card in the same slot); **`Shift+Return`** / **`Cmd+Return`** dispatches double-click; **`Escape`** cancels pickup/drag and clears focus.
  - Clears pickup on mouse takeover or any board mutation (`Undo`, `Redo`, `delayed-call` autoplay, `Restart`, `New`, `Switch Game`), preserves valid focus/pickup across window resize alone, and pauses keyboard gameplay while `delayed-call` autoplay is pending.
- **`BSSoundEngine`:** Synthesizes short, quiet in-memory 16-bit little-endian PCM WAV clips (`BSSoundCueMove`, `BSSoundCueDeal`, `BSSoundCueRejected`, `BSSoundCueWin`) with attack/release envelopes and clamped `int16_t` samples, enforcing at most one active `NSSound`, prioritizing first win chime, suppressing repeated move cues during chained `delayed-call` autoplay, toggling via **View → Sound Effects**, exposing `playbackSpy`, and issuing zero `NSSound` playback calls in headless verification.
- **Win Banner & Accessibility:** Win banner renders final elapsed time, score (when visible), and `★ New Best Time!` badge; added `NSAccessibility` labels across board, toolbar buttons, HUD labels, picker controls, and win banner.

---

## 2. Verification & Gate Results

All checks ran cleanly after the final code edit (`upstream/aisleriot/` unmodified, `0` compiler warnings under `-std=c11 -Wall -Wextra -Werror` and `-fobjc-arc -Wall -Wextra -Werror`):

1. **`make test-all` (Phase 0 Regression Suite): PASS**
   - `test-manifest`: `168 / 168` `OK`
   - `test-invariants`: `14` checks run, `0` failed
   - `test-oracle`: `91 / 91` games, `273 / 273` seeded sessions (`3459` actions, `2178` transitions, `273` rejections), `9 / 9` flagship fixtures `PASS`
   - `test-gc-stress`: `91` sequential games + `200` `delayed-call` chain/cancel cycles `PASS`
   - `test-asan`: `7` host invariants, `91`-game `s7` smoke, and GC stress `PASS` under ASan+UBSan
   - `test-leaks`: `0` leaks (`0` leaked bytes) on both `test_host_invariants` and `bs_oracle_runner --s7-smoke`
   - `test-win32-pe`: `x86_64-windows-gnu` cross-compile & PE import check `PASS`

2. **`make test-layout` (Normal + ASan/UBSan): PASS**
   - All Phase 1 gates across `91` games at `1280×800`, `800×560`, and `800×460` (`fractional_slots = 299`)
   - All `9` post-move complex-layout fixtures (`6` accepted actions each) at `1280×800`, `1024×700`, and `800×460`
   - Keyboard focus navigation & focus revalidation unit tests (real layouts + synthetic non-identity IDs)

3. **`make app` & `otool -L`: PASS**
   - Zero compiler warnings under `-fobjc-arc -Wall -Wextra -Werror`
   - `otool -L build/BetterSolitaire.app/Contents/MacOS/BetterSolitaire` references only Apple system frameworks and `/usr/lib/` (`0` non-system dylibs)

4. **`make test-app`: PASS**
   - Bundle contents verified: `Info.plist`, `AppIcon.icns`, `92` `.scm` files (`91` games + `api.scm`), `7` decks × `55` PNGs (`385` PNGs) + `deck.json`, and `14` license files (explicitly checking `README.neoclassical`, `COPYING.CC-BY-4.0`, `README.minimum`).
   - Isolated `/tmp` execution (`--verify-bundle-game athena`): `VERIFY BUNDLE OK: athena ... slots=13, writes=0, audio=0`.
   - Live AppKit `--smoke-test` verified:
     - All Phase 1 checks (`klondike`, `freecell`, `spider`, `treize`, `specials`)
     - Synthetic `NSEvent` responder-chain keyboard tests: Klondike `Return` click, `Space` pickup/drop + resize preservation, `Shift+Return` Ace double-click, stale focus recovery, `Escape`, Treize `Left x2` wrong-card same-pile refusal + `Right` `sel_card_index - 1` pairing (`4 -> 2`), and blocked keyboard gameplay during FreeCell autoplay
     - Deterministic win (`eliminator`) driven through controller with injected clock asserting `played`, `won`, `currentStreak`, `bestStreak`, `bestTimeSeconds`, `bestScore`, banner badge/time/score across `Restart`, `Undo`/`Redo`, and abandoning un-won deal streak break
     - Picker tabs (`All=91` unique games, `Flagships=3`, `Favorites=2`, `Recent`) and Stats window
     - Active deck switching & rendered screenshots `build/smoke/klondike_4color.png` and `build/smoke/freecell_dark.png` (visually inspected)
     - Sound WAV header/sample-bound checks and `playbackSpy` routing (including mute suppression) with `0` actual `NSSound` playbacks
     - `0` writes to real `NSUserDefaults` verified
