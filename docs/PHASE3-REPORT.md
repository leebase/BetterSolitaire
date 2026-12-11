# Phase 3 Implementation Report — Native Win32 Desktop Frontend (`BetterSolitaire.exe`)

**Branch:** `phase3/win32-frontend`  
**Implementation:** Gemini 4 Hydrogen High  
**Plan Reference:** `docs/PHASE3-PLAN.md` (incorporating all 6 Sol 6.2 High `APPROVED_WITH_AMENDMENTS` requirements)

---

## 1. Architecture & Implementation Summary

### 1.1 End-to-End UTF-8 Windows Paths & Embedded Shim Isolation (`include/bs_engine.h`, `src/engine/bs_engine_internal.h`, `src/engine/bs_engine.c`, `Makefile`)
- Documented `games_dir` in `bs_engine_create` as a UTF-8 directory path.
- Added `bs_fopen_utf8(const char *utf8_path, const char *mode)` in `src/engine/bs_engine.c` (`_WIN32` converts UTF-8 → UTF-16 via `MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, ...)` and calls `_wfopen`; POSIX calls `fopen`). Used in **both** `bs_engine_load_game` existence probe and `bs_read_text_file` (covering `api.scm`, the loaded game `.scm`, and nested `primitive-load-path` calls such as `athena` → `klondike`).
- Updated `Makefile` so `$(WIN32_DIR)/bs_backend_s7.o` compiles with **both** `-DBS_HAVE_EMBEDDED_SHIM=1` and `-DBS_FORCE_EMBEDDED_SHIM=1` and zero `BS_SHIM_PATH` host path macros.

### 1.2 Shared Pure-C11 Controller, Gesture, Stats & INI Core (`include/bs_controller_core.h`, `src/ui_core/bs_controller_core.c`, `tests/test_win32_core.c`)
- Zero OS headers, zero filesystem I/O, compiled cleanly under `-std=c11 -Wall -Wextra -Werror`.
- Integrates `bs_board_layout_t` (`slot_id` kept distinct from `slot_index`), `bs_layout_find_drop_candidates`, and feature-gated `bs_engine_drop_valid` before committing `bs_engine_move_cards`.
- Full Phase 1/2 behavioral parity:
  - **Mouse gestures:** `bs_ctrl_on_mouse_down` / `bs_ctrl_on_mouse_move` / `bs_ctrl_on_mouse_up` / `bs_ctrl_on_capture_lost` with qualified `(slot_id, card_index, card_value)` double-click + `consume_next_mouseup`, non-qualifying `click_count == 2` fallthrough to single-press, `4px` drag threshold, lifted suffix hiding during drag (Treize same-pile pairing), and same-slot release requirement for single click.
  - **Keyboard gameplay:** `bs_ctrl_on_key` supporting Arrow keys (`bs_layout_nav_move`), `Return` (click), `Space` (pickup/drop including Treize `sel_card_index - 1` same-pile rule and wrong-card refusal), `Shift+Return` (double-click), and `Escape` (cancels pickup/drag and clears focus even when blocked).
  - **Monotonic timer IDs:** Strictly increasing `uint64_t` `active_timer_id` allocated on every autoplay arm (including chained `delayed-call` callbacks), disarmed before dispatch in `bs_ctrl_on_timer`, and strictly ignoring stale `timer_id` values.
  - **Stats & deal boundaries:** `scored_deal_id` decoupled from `deal_gen`, injectable monotonic clock (`bs_clock_fn`) anchored strictly on the first accepted `BS_OK` move, `Restart` preserving `scored_deal_id` and elapsed clock, first-win stats/best-time freeze, abandoning started un-won deals resetting outgoing `current_streak = 0`, already-selected radio options treated as no-op, and option changes starting a new deal.
  - **Pure-C UTF-8 INI:** `bs_ctrl_serialize_ini` and staged, atomic `bs_ctrl_parse_ini` (validating UTF-8 and syntax without mutating state on malformed input, clamping/filtering semantic anomalies cleanly).

### 1.3 Thin Native Win32 + GDI+ Frontend (`src/win32/`, `scripts/build_win32_ico.py`)
- **`src/win32/bs_win32_decks.{h,c}`:** Loads all 55 PNGs for the active deck from wide `<exe_dir>\decks\<deck>\*.png` via GDI+ C flat API (`GdipCreateBitmapFromFile` / `GdipDrawImageRectI` / `GdipDisposeImage`), mapping `rank 14` → Ace art, jokers, and card back, with a GDI fallback renderer.
- **`src/win32/bs_win32_dialogs.{h,c}`:** In-memory native Win32 modal dialogs (zero `.rc` dependency) for **Select Game (`Ctrl+G`)** (All/Flagships/Favorites/Recent filter tabs, live search, favorite star toggle, Won/Played, Win %, Best Time), **Seeded Deal (`Ctrl+Shift+N`)**, **Statistics (`Ctrl+I`)** (with confirmed Reset Current Game / Reset All), **Win / Game Over** prompt, and **About**.
- **`src/win32/bs_win32_main.c`:** `WinMain` (`UNICODE`/`_UNICODE`, `SetProcessDPIAware`, `InitCommonControlsEx`, `GdiplusStartup`/`GdiplusShutdown`), truncation-checked dynamic `GetModuleFileNameW` path resolution (up to `32768` wide chars), `WS_OVERLAPPEDWINDOW` + `CS_DBLCLKS`, `WM_GETMINMAXINFO` converting `800×560` client minimum via `AdjustWindowRectEx`, single shared board rect (client minus `STATUSCLASSNAMEW`) for painting & hit-testing, double-buffered GDI+ `WM_PAINT` (`WM_ERASEBKGND` returns `1`), `WM_LBUTTONDBLCLK` + `GET_X_LPARAM`/`GET_Y_LPARAM`, capture release discipline (`releasing_capture` guard + `WM_CAPTURECHANGED` → `bs_ctrl_on_capture_lost`), monotonic `UINT_PTR` `SetTimer`/`KillTimer`, dynamic Options/Recent/Deck/Felt menus, and atomic `%APPDATA%\BetterSolitaire\BetterSolitaire.ini` persistence via unique sibling temp file + `FlushFileBuffers` + `MoveFileExW(..., MOVEFILE_REPLACE_EXISTING)`.
- **`scripts/build_win32_ico.py`:** Generates multi-size `BetterSolitaire.ico` (16/32/48/256px PNG-in-ICO) from `build/decks/anglo_poker/spade_1.png`, loaded via `LoadImageW` for `WM_SETICON`.

### 1.4 PE32+ GUI Verification & Portable Package (`tests/check_win32_pe.py`, `Makefile`)
- Updated `tests/check_win32_pe.py` with `--gui` mode (preserving default Phase 0 console check untouched): bounds import and delay-load parsing strictly to file-backed sections, asserts `Subsystem == 2`, GUI system DLL allowlist only, zero delay-load imports, and scans binary bytes for `/Users/`, `C:\Users\`, and checkout path leaks in both ASCII and UTF-16LE.
- Added `Makefile` targets `test-win32-core`, `win32`, and `test-win32` producing `build/win32-dist/BetterSolitaire/` and `build/BetterSolitaire-win64.zip`.

---

## 2. Verification & Gate Results

All checks ran from a clean build (`make clean && make test-all && make test-layout && make app && make test-app && make test-win32-core && make win32 && make test-win32`) after the final code edit, with `0` compiler warnings under `-std=c11 -Wall -Wextra -Werror` on both `clang` and `zig cc -target x86_64-windows-gnu`, and `upstream/aisleriot/` untouched:

1. **`make test-all` (Phase 0 Regression Suite): PASS**
   - `test-manifest`: `168 / 168` `OK`
   - `test-invariants`: `14` checks run, `0` failed
   - `test-oracle`: `91 / 91` games, `273 / 273` seeded sessions (`3459` actions, `2178` transitions, `273` rejections), `9 / 9` flagship fixtures `PASS`
   - `test-gc-stress`: `91` sequential games + `200` `delayed-call` chain/cancel cycles `PASS`
   - `test-asan`: `7` host invariants, `91`-game `s7` smoke, and GC stress `PASS` under ASan+UBSan
   - `test-leaks`: `0` leaks (`0` leaked bytes) on both `test_host_invariants` and `bs_oracle_runner --s7-smoke`
   - `test-win32-pe`: `build/win32/bs_win32_consumer.exe` console PE import check `PASS`

2. **`make test-layout` (Phase 1/2 Layout + Navigation, Normal + ASan/UBSan): PASS**
   - `91` games across `1280×800`, `800×560`, `800×460` (`fractional_slots = 299`), `9` post-move complex fixtures, and keyboard navigation/revalidation unit tests `PASS`

3. **`make app && make test-app` (Phase 2 macOS Bundle): PASS**
   - `otool -L`: Apple system frameworks and `/usr/lib/` only
   - Isolated `/tmp` `--verify-bundle-game athena` (`slots=13, writes=0, audio=0`) and live AppKit `--smoke-test`: `ALL SMOKE TESTS PASSED`

4. **`make test-win32-core` (Normal + ASan/UBSan with `-DBS_FORCE_EMBEDDED_SHIM=1`): PASS**
   - Klondike gestures, capture loss, draw-3, keyboard
   - FreeCell chained timer IDs (`foundations 0->2`), stale timer ID guard after Undo & rearm, autoplay block
   - Spider stock click (independent of `can_deal`), radio no-op, occupied-tableau rejection, 2-suit redeal (`104` cards, `2` suits)
   - Treize same-pile drag + keyboard `sel_card_index - 1` pairing & wrong-card refusal, Fourteen off-board slot `12` skip
   - Clock anchoring on first accepted move + deterministic `eliminator` win stats lifecycle across Restart, Undo/Redo, and Switch Game
   - Valid + malformed + clamped UTF-8 INI round-trips

5. **`make win32 && make test-win32`: PASS**
   - `BetterSolitaire.ico`: `25533` bytes (`[16, 32, 48, 256]` PNG-in-ICO)
   - `tests/check_win32_pe.py --gui`: PE32+ `x86_64`, `Subsystem=2` (GUI), imports ONLY `GDI32.dll`, `USER32.dll`, `COMCTL32.dll`, `gdiplus.dll`, `SHELL32.dll`, `KERNEL32.dll`, and `api-ms-win-crt-*.dll`; `0` delay-load imports; `0` leaked `/Users/` or checkout path substrings in ASCII or UTF-16LE.
   - Package & ZIP audit (`build/BetterSolitaire-win64.zip`, `7330267` bytes): exact `501` files matched identically between `build/win32-dist/BetterSolitaire/` and ZIP (`BetterSolitaire.exe`, `BetterSolitaire.ico`, `README-WINDOWS.txt`, `92` `.scm` files, `385` card PNGs + `7` `deck.json`, `14` `Licenses/` files).

---

## 3. Pending Windows Runtime Verification Checklist

Because ARM64 macOS cannot execute x86_64 Windows GUI binaries interactively, the following live checks remain to be run on a Windows 10/11 x86_64 host:

- [ ] **Non-ASCII / Unicode extraction path:** Unzip `BetterSolitaire-win64.zip` into a directory containing spaces and non-ASCII Unicode characters (e.g., `C:\Temp\Tést_Solitaire\`) and verify `BetterSolitaire.exe` launches cleanly with all card PNGs and `.scm` scripts loaded.
- [ ] **Independent CWD launch:** Launch `BetterSolitaire.exe` from a different working directory (e.g., via shortcut or `cmd /c` from `C:\Windows\System32`) and verify `<exe_dir>\games`, `<exe_dir>\decks`, and `<exe_dir>\BetterSolitaire.ico` resolve cleanly.
- [ ] **Nested `primitive-load-path` (`athena`):** Switch to **Athena** (`Ctrl+G` → `athena`) to confirm nested `primitive-load-path` (`klondike`) loads over UTF-8 → `_wfopen` on Windows.
- [ ] **Mouse capture, double-click, autoplay & DPI sizing:** Verify dragging cards across window edges and releasing outside/losing focus (`Alt+Tab` mid-drag triggers `WM_CAPTURECHANGED`), rapid stock clicking vs Ace double-clicking, FreeCell chained `WM_TIMER` auto-foundation, and minimum client window sizing (`800×560`) across DPI scaling factors (`100%`, `125%`, `150%`).
- [ ] **150% DPI dialog layout & initial keyboard focus:** Open **Select Game** (`Ctrl+G`), **New Seeded Deal** (`Ctrl+Shift+N`), **Statistics** (`Ctrl+I`), and **Win / Game Over** dialogs at 150% Windows DPI scaling to confirm title-bar text renders cleanly, controls/labels do not clip or overlap, and initial keyboard focus lands on the expected primary control.
- [ ] **Atomic INI persistence & reopen:** Play/favorite/change deck & felt theme, close the app, verify `%APPDATA%\BetterSolitaire\BetterSolitaire.ini` exists and is valid UTF-8, and relaunch `BetterSolitaire.exe` to confirm restored game, deck, theme, favorites, recents, and stats.
