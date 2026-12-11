# Phase 3 Plan — Native Win32 Desktop Frontend (`BetterSolitaire.exe`)

**Author (Planning):** Gemini 4 Neon High  
**Supervisor:** Sol 6.2 High (`APPROVED_WITH_AMENDMENTS` — all 6 amendments incorporated below)  
**Implementation:** Gemini 4 Hydrogen High (`agy --model gemini-4-hydrogen-high`)  
**Independent Review:** Opus 5.5 High (`claude`)  
**Repository:** `/Users/lee/projects/bettersolitaire` (base: `main` post-Phase 2 `fc94d2d`)

---

## 1. Objective & Scope
Deliver **BetterSolitaire.exe** — a clean, portable, native **x86_64 Windows (Win32 + GDI+)** desktop solitaire application cross-compiled directly on macOS via `zig cc -target x86_64-windows-gnu`, powered by the **exact same portable C11 headless engine** (`libbettersolitaire`, `s7` backend with `BS_HAVE_EMBEDDED_SHIM=1` + `BS_FORCE_EMBEDDED_SHIM=1`), `bs_layout.c`, `bs_catalog.c`, all **91 unmodified upstream AisleRiot games**, and all **7 validated card decks** (`385` PNGs).

**Hard architectural invariants:**
1. **Zero regressions:** Phase 0 (`make test-all`), Phase 1/2 (`make test-layout`, `make app`, `make test-app`), and upstream immutability (`168/168` `MANIFEST.sha256`) remain 100% green.
2. **Unicode Windows paths end-to-end:** Document `games_dir` as UTF-8 and provide a single `_WIN32` UTF-8 → UTF-16 `_wfopen` helper shared by both `bs_engine_load_game`'s existence probe and `bs_read_text_file` (covering `api.scm`, the loaded game, and nested `primitive-load-path` calls like `athena` → `klondike` even from non-ASCII extraction paths). Keep shell paths wide (`wchar_t`), dynamically grow/check `GetModuleFileNameW` against truncation (supporting paths up to `32768` wide chars or rejecting truncation cleanly), and compile the Windows `bs_backend_s7.o` with **both** `-DBS_HAVE_EMBEDDED_SHIM=1` AND `-DBS_FORCE_EMBEDDED_SHIM=1`.
3. **Zero non-system Windows DLLs & zero leaked host paths:** `BetterSolitaire.exe` must be a **PE32+ x86_64 Windows GUI subsystem executable (`Subsystem == 2`)** importing **ONLY standard Windows system DLLs** (`KERNEL32.dll`, `USER32.dll`, `GDI32.dll`, `gdiplus.dll`, `COMCTL32.dll`, `SHELL32.dll` / `ADVAPI32.dll` / `OLE32.dll` / `WINMM.dll` if used, and standard Windows UCRT `api-ms-win-crt-*.dll`), with **zero unexpected delay-load imports** and **zero `/Users/` or checkout path substrings in either ASCII or UTF-16LE**.
4. **Honest environmental boundary:** ARM64 macOS cannot natively execute the Win32 GUI interactively. All Win32 controller logic, gesture state machine, keyboard navigation, options, statistics, and INI parsing/serialization live in a **pure-C11 OS-independent module (`bs_controller_core.c`) that is 100% compiled, unit-tested, and ASan/UBSan-verified natively on macOS**, while `src/win32/` remains a thin, audited Win32/GDI+ presentation & message shell whose compilation, PE32+ GUI/import closure, and distribution packaging are verified automatically on macOS. Live interactive execution on a Windows host is documented separately as a pending Windows runtime verification checklist.

---

## 2. Architecture & Deliverables

### 2.1 Shared Portable Controller, Gesture, Stats & INI Core (`include/bs_controller_core.h`, `src/ui_core/bs_controller_core.c`)
Pure C11 (`-std=c11 -Wall -Wextra -Werror`), zero OS headers, zero filesystem I/O:
- Uses the exact Phase 2 layout types (`bs_board_layout_t`), keeping engine `slot_id` distinct from layout `slot_index` and using `bs_layout_find_drop_candidates` + feature-gated `bs_engine_drop_valid` before committing a single `bs_engine_move_cards`!
- Owns `bs_engine_t *`, `bs_board_layout_t`, active game ID, seed, `deal_gen`, `scored_deal_id`, monotonic elapsed clock (anchored on the **first accepted move** `BS_OK`, with injectable clock callback for deterministic tests), active deck ID, table theme ID, favorites list, recents list, and per-game stats table (`played`, `won`, `current_streak`, `best_streak`, `best_time_s`, `best_score`).
- Implements the **exact Phase 1/2 behavioral invariants**:
  - **Mouse gesture state machine:** `on_mouse_down(x, y, click_count)` / `on_mouse_move(x, y)` / `on_mouse_up(x, y)` / `on_capture_lost()`:
    - Qualified double-click requires matching `(slot_id, card_index, card_value)` on `click_count == 2` and sets `consume_next_mouseup`; non-qualifying `click_count == 2` falls through to single-press (rapid Klondike/Spider stock clicking deals every click).
    - `4px` drag threshold, hides lifted suffix on source slot during drag (enabling Treize same-pile pairing!), single `bs_engine_move_cards` on drop, same-slot release requirement for single click.
    - `on_capture_lost()` cleanly cancels an active drag/press without corrupting board state (distinct from normal `mouse_up` completion, which preserves first-click identity!).
  - **Keyboard navigation & actions (`bs_ctrl_on_key`):** Arrow keys → `bs_layout_nav_move`, `Return` → click, `Space` → pickup/drop (with Treize `sel_card_index - 1` same-pile rule!), `Shift+Return` → double-click, `Esc` → clear focus/pickup. Blocked during pending `delayed-call` autoplay while Undo/New/Restart/Switch stay available.
  - **Monotonic Timer IDs (`uint64_t` / `uintptr_t`):** Every autoplay arm (including chained `delayed-call` callbacks within the same deal!) allocates a **fresh strictly increasing `timer_id`**. `bs_ctrl_on_timer(timer_id)` disarms before dispatch and strictly ignores any stale `timer_id` (protecting against queued Win32 `WM_TIMER` messages left behind by `KillTimer`).
  - **Stats & Option Deal-Boundary Policy:** Exact `scored_deal_id` semantics matching Phase 2 (`played` on first `BS_OK`, `Restart` keeps `scored_deal_id` + monotonic elapsed clock, first win freezes stats/best-time, abandoning started un-won deal breaks outgoing streak, already-selected radio option is a no-op, option change starts a new deal).
  - **Pure-C UTF-8 INI Parser & Serializer (no filesystem I/O):** `bs_ctrl_serialize_ini(...)` (returns heap UTF-8 string) and `bs_ctrl_parse_ini(ctrl, utf8_text, len)` (validates, clamps/rejects malformed lines cleanly without crashing or leaving partial corruption).
- **Native macOS Unit & ASan/UBSan Test Suite (`tests/test_win32_core.c`):**
  - Compiled in normal AND `-fsanitize=address,undefined` modes with `-DBS_FORCE_EMBEDDED_SHIM=1`:
  - Exercises Klondike, FreeCell (real chained `delayed-call` timer + stale timer ID delivery after Undo and rearm + blocked gestures during autoplay), Spider (stock click independent of `can_deal`, radio no-op, occupied-tableau rejection, 2-suit redeal verifying strictly 2 suits across 104 cards), Treize (same-pile drag AND keyboard `Space` on `sel_card_index - 1` + refusal on wrong card), Fourteen (off-board skip), unexpected `on_capture_lost()` cancellation, elapsed clock starting strictly on first accepted move, deterministic `eliminator` win stats across Restart/Undo/Redo/Switch, and malformed + valid INI serialize/parse round-trips!

### 2.2 Thin Native Win32 + GDI+ Frontend (`src/win32/`)
Pure C11 (`zig cc -target x86_64-windows-gnu -std=c11 -Wall -Wextra -Werror`), linking ONLY standard Windows libraries (`-lgdi32 -luser32 -lcomctl32 -lgdiplus -lshell32 -lole32 -lm -Wl,--subsystem,windows`):
- **First build milestone:** Verify minimal `WinMain` + `<windows.h>` + `<gdiplus.h>` (`GdiplusStartupInput` with `GdiplusVersion = 1`, unqualified `Gp*`/`Gdip*` C flat API) links cleanly with `zig cc -target x86_64-windows-gnu -lgdiplus -Wl,--subsystem,windows` before expanding the shell.
- **`src/win32/bs_win32_main.c`:**
  - `WinMain` (`UNICODE` / `_UNICODE`, `SetProcessDPIAware()`, `InitCommonControlsEx`, `GdiplusStartup`/`GdiplusShutdown`).
  - Resolves `<exe_dir>\games` and `<exe_dir>\decks` via wide `GetModuleFileNameW` (with truncation check) and converts `games_dir` to UTF-8 for `bs_engine_create`.
  - Main window (`WS_OVERLAPPEDWINDOW`, `CS_DBLCLKS`, client minimum `800×560` converted via `AdjustWindowRectEx` in `WM_GETMINMAXINFO`, default `1180×780`, accelerator table for `Ctrl+N/R/Shift+N/G/D/Z/Y/Shift+Z/H/I/Shift+F`).
  - **Shared board rect:** Subtracts Win32 status bar height (`STATUSCLASSNAMEW`) from client height to compute one authoritative board rectangle passed to BOTH `WM_PAINT` and mouse hit-testing!
  - **Capture & Double-Click Discipline:** `WM_LBUTTONDBLCLK` routes as `click_count = 2`; decodes signed coordinates with `GET_X_LPARAM`/`GET_Y_LPARAM` (`<windowsx.h>`); finishes `on_mouse_up` BEFORE calling `ReleaseCapture()`, using an explicit `releasing_capture` flag so the resulting `WM_CAPTURECHANGED` is ignored while unexpected capture loss invokes `bs_ctrl_on_capture_lost()`!
  - **Timer Discipline:** Reconciles one-shot `60ms` `SetTimer(hwnd, (UINT_PTR)timer_id, 60, NULL)` after every action, killing old ID and ignoring any `WM_TIMER` whose `wParam` does not match the active armed `timer_id`, disarming (`KillTimer`) before calling `bs_ctrl_on_timer`.
  - **Safe Atomic INI Persistence on Windows:** Writes serialized UTF-8 INI to a unique sibling temp file in `%APPDATA%\BetterSolitaire\` (or `<exe_dir>\` fallback), checks write/flush/close, then replaces atomically via `MoveFileExW(tmp, target, MOVEFILE_REPLACE_EXISTING)` (preserving the existing file on any error and surfacing save errors cleanly).
  - Double-buffered GDI+ `WM_PAINT` (`WM_ERASEBKGND` returns 1), high-quality card scaling, 3 felt themes, crisp shadows, floating dragged stack, keyboard focus/pickup rings, Win32 menu bar (Game, dynamic Options with check/radio items, View with all 7 decks + 3 felt themes, Help → About).
- **`src/win32/bs_win32_decks.c`:** Loads all 55 PNGs for the active deck from wide `<exe_dir>\decks\<deck>\*.png` via GDI+ C flat API (`GdipCreateBitmapFromFile`/`GdipDrawImageRectI`/`GdipDisposeImage`) with GDI fallback rendering, mapping `rank 14` → Ace art, `joker_black`, `joker_red`, and `back`.
- **`src/win32/bs_win32_dialogs.c`:** Native Win32 modal dialogs (in-memory child-control modal windows — zero external `.rc` tool dependency): **Select Game (`Ctrl+G`)** with All/Flagships/Favorites/Recent filter + search + favorite star toggle + Won/Played/Best Time, **Seeded Deal (`Ctrl+Shift+N`)**, **Statistics (`Ctrl+I`)** with Reset Current/All confirmation, and **Win / Game Over** prompt.
- **`scripts/build_win32_ico.py`:** Builds multi-size Windows `BetterSolitaire.ico` (16/32/48/256px PNG-in-ICO) from `build/decks/anglo_poker/spade_1.png`, loaded via `LoadImageW` for `WM_SETICON`.

### 2.3 Portable Windows Distribution Package (`Makefile` targets `win32`, `test-win32-core`, `test-win32`)
Builds `build/win32-dist/BetterSolitaire/` and `build/BetterSolitaire-win64.zip` containing:
- `BetterSolitaire.exe` (`x86_64` PE32+ GUI subsystem)
- `BetterSolitaire.ico`
- `games/` (exact 91 playable `.scm` games + `api.scm`)
- `decks/` (exact 7 decks × 55 PNGs + 7 `deck.json`)
- `Licenses/` (exact 14 license/attribution files)
- `README-WINDOWS.txt`

---

## 3. Definition of Done & Acceptance Gates (Phase 3)
- **Outcome:** Clean, zero-third-party-DLL native Win32 `BetterSolitaire.exe` + portable zip package cross-compiled on macOS via `zig cc`, backed by a 100% natively tested & ASan-verified pure-C Win32 controller core.
- **Accountable Owner:** Chief of Staff (supervised by **Sol 6.2 High**).
- **Acceptance Authority:** Independent code & evidence review by **Opus 5.5 High** (`claude`), plus Chief clean-build verification.
- **Hard Acceptance Checks:**
  1. **Zero regressions:** `make test-all` (Phase 0), `make test-layout` (Phase 1/2), and `make app && make test-app` (Phase 2 macOS app) all pass 100%.
  2. **Shared Win32 Controller Core Suite (`make test-win32-core`):** Passes 100% on macOS (normal + ASan/UBSan with `-DBS_FORCE_EMBEDDED_SHIM=1`), covering Klondike, FreeCell (chained timer + stale timer ID after Undo/rearm + autoplay block), Spider (2-suit redeal, radio no-op, rejection), Treize (drag + keyboard `sel_card_index - 1`), Fourteen (off-board skip), `on_capture_lost()`, clock anchoring on first accepted move, deterministic win stats + Restart/Undo/Redo/Switch, and valid + malformed INI serialize/parse tests.
  3. **Clean Win32 Cross-Compile (`make win32`):** Zero warnings under `zig cc -target x86_64-windows-gnu -std=c11 -Wall -Wextra -Werror` on all project C sources (with `-DBS_HAVE_EMBEDDED_SHIM=1 -DBS_FORCE_EMBEDDED_SHIM=1`).
  4. **Executable PE32+ & Package Audit (`make test-win32`):**
     - `tests/check_win32_pe.py` updated to support `--gui` mode (while keeping Phase 0 console check untouched): bounds import parsing to file-backed sections, verifies PE32+ `x86_64`, **`Subsystem == 2`**, GUI system DLL allowlist only, **zero unexpected delay-load imports**, and **zero `/Users/` or checkout path strings in ASCII or UTF-16LE**.
     - Exact member-set check verifying `build/win32-dist/BetterSolitaire/` and `build/BetterSolitaire-win64.zip` contain identical exact expected paths (`BetterSolitaire.exe`, `BetterSolitaire.ico`, 92 `.scm` files, 385 PNGs + 7 `deck.json`, 14 `Licenses/`, `README-WINDOWS.txt`).
  5. **Phase 3 Report (`docs/PHASE3-REPORT.md`):** Summarizes architecture, `test-win32-core`, PE32+ audit, ZIP verification, and includes an explicit **Pending Windows Runtime Verification Checklist** (unzipping into a non-ASCII directory, launching from a different CWD, loading `athena` [nested `primitive-load-path`], testing capture/autoplay/DPI sizing, and verifying INI save/replace + reopen on Windows).
