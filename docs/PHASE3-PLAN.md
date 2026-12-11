# Phase 3 Plan — Native Win32 Desktop Frontend (`BetterSolitaire.exe`)

**Author (Planning):** Gemini 4 Neon High  
**Supervisor:** Sol 6.2 High  
**Implementation:** Gemini 4 Hydrogen High (`agy --model gemini-4-hydrogen-high`)  
**Independent Review:** Opus 5.5 High (`claude`)  
**Repository:** `/Users/lee/projects/bettersolitaire` (base: `main` post-Phase 2 `fc94d2d`)

---

## 1. Objective & Scope
Deliver **BetterSolitaire.exe** — a clean, portable, native **x86_64 Windows (Win32 + GDI+)** desktop solitaire application cross-compiled directly on macOS via `zig cc -target x86_64-windows-gnu`, powered by the **exact same portable C11 headless engine** (`libbettersolitaire`, `s7` backend with `-DBS_FORCE_EMBEDDED_SHIM=1`), `bs_layout.c`, `bs_catalog.c`, all **91 unmodified upstream AisleRiot games**, and all **7 validated card decks** (`385` PNGs).

**Hard architectural invariants:**
1. **Zero regressions:** Phase 0 (`make test-all`), Phase 1/2 (`make test-layout`, `make app`, `make test-app`), and upstream immutability (`168/168` `MANIFEST.sha256`) remain 100% green.
2. **Zero non-system Windows DLLs:** `BetterSolitaire.exe` must be a **PE32+ x86_64 Windows GUI subsystem executable (`Subsystem == 2`)** importing **ONLY standard Windows system DLLs** (`KERNEL32.dll`, `USER32.dll`, `GDI32.dll`, `gdiplus.dll`, `COMCTL32.dll`, `SHELL32.dll` / `ADVAPI32.dll` / `OLE32.dll` / `WINMM.dll` if used, and standard Windows UCRT `api-ms-win-crt-*.dll`) — **ZERO** GTK, GLib, Guile, MSYS, `libgcc`, `libstdc++`, or `libwinpthread` DLLs!
3. **Zero macOS checkout paths baked into the binary:** `strings` on `BetterSolitaire.exe` must contain no `/Users/` or checkout paths; runtime locates `games/` and `decks/` strictly relative to `GetModuleFileNameW(NULL, ...)`.
4. **Honest environmental boundary:** ARM64 macOS cannot natively execute the Win32 GUI interactively. Therefore, **all Win32 controller logic, gesture state machine, keyboard navigation, options, statistics, and INI persistence live in a pure-C11 OS-independent module (`bs_controller_core.c`) that is 100% compiled, unit-tested, and ASan/UBSan-verified natively on macOS**, while `src/win32/` remains a thin, audited Win32/GDI+ presentation & message shell whose compilation, PE32+ GUI/import closure, and distribution packaging are verified automatically on macOS. Live interactive execution on Windows is recorded explicitly as a pending environmental check (never falsely claimed).

---

## 2. Architecture & Deliverables

### 2.1 Shared Portable Controller, Gesture, Stats & INI Core (`include/bs_controller_core.h`, `src/ui_core/bs_controller_core.c`)
Pure C11 (`-std=c11 -Wall -Wextra -Werror`), zero OS headers, shared cleanly for Win32 (and reusable across future frontends):
- Owns `bs_engine_t *`, `bs_layout_t`, active game ID, seed, `deal_gen` (timer invalidation), `scored_deal_id` (stats accounting), monotonic elapsed clock (with injectable clock callback for deterministic testing), active deck ID, table theme ID, sound-enabled flag, favorites list, recents list, and per-game stats table (`played`, `won`, `current_streak`, `best_streak`, `best_time_s`, `best_score`).
- Implements the **exact Phase 1/2 behavioral invariants** in pure C:
  - **Mouse gesture state machine:**
    - `on_mouse_down(x, y, click_count)` / `on_mouse_move(x, y)` / `on_mouse_up(x, y)`:
    - Qualified double-click requires matching `(slot_id, card_index, card_value)` on `click_count == 2` and consumes trailing `mouse_up`; non-qualifying `click_count == 2` falls through to single-press (so rapid Klondike/Spider stock clicking deals every click!).
    - `4px` drag threshold, hides lifted suffix on source slot during drag (enabling Treize same-pile pairing!), single `bs_engine_move_cards` on drop, same-slot release requirement for single click.
  - **Keyboard navigation & actions (`bs_ctrl_on_key`):**
    - Arrow keys → `bs_layout_nav_move`, `Return` → click, `Space` → pickup/drop (with Treize `sel_card_index - 1` same-pile rule!), `Shift+Return` → double-click, `Esc` → clear focus/pickup.
    - Blocked during pending `delayed-call` autoplay while Undo/New/Restart/Switch remain available and cancel active gestures/timers cleanly.
  - **Delayed-call reconciliation:** Exposes `bs_ctrl_needs_timer(&out_deal_gen)` and `bs_ctrl_on_timer(expected_deal_gen)` so Win32 simply wires `SetTimer` / `KillTimer` (`60ms` one-shot) with zero timer-race logic duplicated in Win32!
  - **Stats & Option Deal-Boundary Policy:** Exact `scored_deal_id` semantics (first `BS_OK` move counts `played`, `Restart` keeps `scored_deal_id` + monotonic clock, first win freezes stats/best-time, abandoning started un-won deal breaks outgoing streak, already-selected radio option is a no-op, option change starts a new deal).
  - **Portable UTF-8 INI Persistence (`bs_ctrl_load_ini` / `bs_ctrl_save_ini`):** Safe atomic-ish read/write of preferences, favorites, recents, and per-game stats using plain ASCII/UTF-8 INI format (escaping/validating cleanly, immune to malformed lines).
- **Native macOS Unit & ASan/UBSan Test Suite (`tests/test_win32_core.c`):**
  - Thoroughly exercises `bs_controller_core.c` against real `libbettersolitaire.a` (`s7` + all 91 games) on macOS (both normal and `-fsanitize=address,undefined`):
    - Klondike (stock click, rapid `clickCount==2` stock fallthrough, qualified Ace double-click + consumed `mouse_up`, drag-drop, controller rejection, hint, undo/redo, draw-3 option redeal).
    - FreeCell (legal move + real multi-step chained `delayed-call` timer firing + blocked gesture during autoplay + Undo cancelling timer).
    - Spider (stock click independent of `can_deal`, radio no-op, occupied-tableau rejection, 2-suit redeal verifying strictly 2 suits across 104 cards).
    - Treize (same-pile drag-drop AND keyboard `Space` pairing on `sel_card_index - 1` + refusal on wrong card).
    - Fourteen (off-board deck skipped in layout & keyboard nav).
    - Deterministic win (`eliminator`) with injected clock asserting `played`/`won`/`current_streak`/`best_streak`/`best_time_s` across `Restart`, `Undo`/`Redo`, `Switch Game`, and INI save → fresh controller reload round-trip!

### 2.2 Thin Native Win32 + GDI+ Frontend (`src/win32/`)
Pure C11 (`zig cc -target x86_64-windows-gnu -std=c11 -Wall -Wextra -Werror`), linking ONLY against standard Windows libraries (`-lgdi32 -luser32 -lcomctl32 -lgdiplus -lshell32 -lole32 -lm -Wl,--subsystem,windows`):
- **`src/win32/bs_win32_main.c`:**
  - `WinMain` (`UNICODE` / `_UNICODE`, `SetProcessDPIAware()`, `InitCommonControlsEx`, `GdiplusStartup` / `GdiplusShutdown`).
  - Resolves `games/` and `decks/` relative to `GetModuleFileNameW(NULL, ...)` (portable directory layout) and persists config/stats in `%APPDATA%\BetterSolitaire\config.ini` (falling back to `<exe_dir>\bettersolitaire.ini` if `%APPDATA%` unavailable).
  - Main window (`WS_OVERLAPPEDWINDOW`, `CS_DBLCLKS`, `minSize` `800×560`, default `1180×780`, accelerator table for `Ctrl+N`, `Ctrl+R`, `Ctrl+Shift+N`, `Ctrl+G`, `Ctrl+D`, `Ctrl+Z`, `Ctrl+Y`/`Ctrl+Shift+Z`, `Ctrl+H`, `Ctrl+I`, `Ctrl+Shift+F`, `F1`).
  - **Double-buffered GDI+ rendering (`WM_PAINT` + `WM_ERASEBKGND` returning 1):** Offscreen DIB/memory DC -> GDI+ `Graphics` with high-quality bilinear/bicubic scaling (`InterpolationModeHighQualityBicubic`), radial/linear emerald/navy/slate felt, crisp empty-slot frames, drop shadows, card bitmaps (`anglo_poker` default, all 7 decks), dragged floating card stack, keyboard focus/pickup rings, and clean bottom Win32 status bar (`STATUSCLASSNAMEW`) showing Score (hidden when `SCORE_HIDDEN`), Elapsed Time, Seed `#`, and Engine Status / Hint!
  - Routes `WM_LBUTTONDOWN` / `WM_LBUTTONDBLCLK` / `WM_MOUSEMOVE` / `WM_LBUTTONUP` (with `SetCapture` / `ReleaseCapture` + `WM_CAPTURECHANGED` cancel!), `WM_KEYDOWN`, `WM_TIMER` (`60ms` one-shot reconciled with `bs_ctrl_needs_timer`), `WM_SIZE`, `WM_COMMAND`, and `WM_CLOSE` (recording streak break on quit + saving INI) directly into `bs_controller_core`.
  - Dynamic Win32 menu bar: **Game** (New, Restart, Seeded Deal…, Select Game…, Quick Switch Klondike/FreeCell/Spider, Toggle Favorite, Statistics…, Deal, Undo, Redo, Hint, Exit), **Options** (rebuilt dynamically from `bs_engine_get_options()` with native checkmarks and `CheckMenuRadioItem`), **View** (7 Card Decks + 3 Felt Themes), **Help** (About BetterSolitaire with GPLv3+/AisleRiot attribution).
- **`src/win32/bs_win32_decks.c`:**
  - Loads all 55 PNGs for the active deck from `<exe_dir>\decks\<deck>\*.png` using GDI+ Flat API (`GdipCreateBitmapFromFile` / `GdipDisposeImage`) with clean GDI fallback card drawing if any file is missing, mapping `rank 14` → Ace art, `joker_black`, `joker_red`, and face-down `back`.
- **`src/win32/bs_win32_dialogs.c`:**
  - Lightweight native Win32 modal dialogs (built cleanly via in-memory `DLGTEMPLATE` or Win32 child-control modal windows — zero external `.rc` compiler fragility!):
    - **Select Game dialog (`Ctrl+G`):** Filter buttons (All 91 / Flagships / Favorites / Recent), live search `EDIT` box, `LISTVIEW`/`LISTBOX` of games with Won/Played & Best Time, Favorite star toggle, OK/Cancel.
    - **New Seeded Deal dialog (`Ctrl+Shift+N`):** Shows current seed, accepts `uint64_t` decimal seed.
    - **Statistics dialog (`Ctrl+I`):** Current game summary + played games list + Reset Current / Reset All with `MessageBoxW` confirmation.
    - **Win / Game Over dialog (`MessageBoxW` / custom prompt):** Shows elapsed time, score, `"New Best Time!"` when applicable, and New Deal / Restart / Undo options.
- **Windows Icon (`scripts/build_win32_ico.py`):**
  - Generates standard multi-resolution Windows `BetterSolitaire.ico` (16×16, 32×32, 48×48, 256×256 PNG-in-ICO) from `build/decks/anglo_poker/spade_1.png`, bundled in `build/win32-dist/BetterSolitaire/BetterSolitaire.ico` and loaded via `LoadImageW` for `WM_SETICON` (`ICON_BIG` & `ICON_SMALL`).

### 2.3 Portable Windows Distribution Package (`Makefile` targets `win32`, `test-win32-core`, `test-win32`)
Builds `build/win32-dist/BetterSolitaire/` AND `build/BetterSolitaire-win64.zip`:
- `BetterSolitaire.exe` (`x86_64` PE32+ GUI subsystem)
- `BetterSolitaire.ico`
- `games/` (all 91 playable `.scm` games + `api.scm`)
- `decks/` (all 7 decks × 55 PNGs + `deck.json`)
- `Licenses/` (all 14 license & attribution files)
- `README-WINDOWS.txt`

---

## 3. Definition of Done & Acceptance Gates (Phase 3)
- **Outcome:** Clean, zero-third-party-DLL native Win32 `BetterSolitaire.exe` + portable zip package built on macOS via `zig cc`, backed by a 100% natively unit-tested & ASan-verified pure-C Win32 controller core.
- **Accountable Owner:** Chief of Staff (supervised by **Sol 6.2 High**).
- **Acceptance Authority:** Independent code & evidence review by **Opus 5.5 High** (`claude`), plus Chief clean-build verification.
- **Hard Acceptance Checks:**
  1. **Zero regressions:** `make test-all` (Phase 0), `make test-layout` (Phase 1/2), and `make app && make test-app` (Phase 2 macOS app) all pass 100%.
  2. **Shared Win32 Controller Core Suite (`make test-win32-core`):** Passes 100% on macOS under both normal and ASan/UBSan builds (`-std=c11 -Wall -Wextra -Werror`), covering Klondike, FreeCell (chained `delayed-call` timer), Spider (2-suit redeal, radio no-op, rejection), Treize (drag + keyboard same-pile pairing), Fourteen (off-board skip), deterministic win stats + Restart/Undo/Redo/Switch + INI round-trip persistence.
  3. **Clean Win32 Cross-Compile (`make win32`):** Zero compiler warnings under `zig cc -target x86_64-windows-gnu -std=c11 -Wall -Wextra -Werror` on all project C sources (`s7.c` isolated in its own TU).
  4. **Strict PE32+ & Package Audit (`make test-win32`):**
     - `tests/check_win32_pe.py --gui build/win32-dist/BetterSolitaire/BetterSolitaire.exe` verifies: PE32+ `x86_64` machine, **`Subsystem == 2` (Windows GUI)**, **ONLY standard Windows system DLLs** (`KERNEL32`, `USER32`, `GDI32`, `gdiplus`, `COMCTL32`, `SHELL32`, `ADVAPI32`, `OLE32`, `WINMM`, `api-ms-win-crt-*` — zero MinGW runtime/GTK/Guile/MSYS DLLs), and **zero `/Users/` or checkout path strings** inside the binary.
     - Distribution directory `build/win32-dist/BetterSolitaire/` and `build/BetterSolitaire-win64.zip` verified to contain `BetterSolitaire.exe`, `BetterSolitaire.ico`, `92` `.scm` files, `7 × 55 = 385` PNGs + `7` `deck.json` files, `14` `Licenses/` files, and `README-WINDOWS.txt`.
  5. **Phase 3 Report (`docs/PHASE3-REPORT.md`):** Summarizes Win32 architecture, `test-win32-core` results, PE32+ subsystem/import audit, zip package manifest, and explicitly notes the macOS environmental limit (interactive Windows GUI execution pending verification on a Windows PC).
