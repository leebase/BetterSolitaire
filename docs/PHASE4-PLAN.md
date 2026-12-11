# Phase 4 Plan — Devuan / Lunduke OS 90's-Era Linux Frontend (`BetterSolitaire` x86_64 ELF)

**Author (Planning):** Gemini 4 Neon High  
**Supervisor:** Sol 6.2 High  
**Implementation:** Gemini 4 Hydrogen High (`agy --model gemini-4-hydrogen-high`)  
**Independent Review:** Opus 5.5 High (`claude`)  
**Repository:** `/Users/lee/projects/bettersolitaire` (base: `main` post-Phase 3 `4bf83ac`)

---

## 1. Objective & Scope
Deliver a crisp, lightweight, **90's-era desktop Linux edition of BetterSolitaire** tailored for **The Lunduke Operating System** and **Devuan Linux** (zero systemd, zero GTK, zero GNOME, zero D-Bus, zero Guile, zero external font libraries).

The Linux frontend reuses 100% of our verified C11 engine (`libbettersolitaire`, `s7` backend with `-DBS_HAVE_EMBEDDED_SHIM=1 -DBS_FORCE_EMBEDDED_SHIM=1`), pure-C layout & keyboard-nav core (`bs_layout.c`, `bs_catalog.c`), pure-C controller/gesture/stats/INI core (`bs_controller_core.c`), all **91 unmodified upstream AisleRiot games**, and all **7 validated uniform card decks (385 PNGs)**.

**Deliverable artifacts:**
1. **Ready-to-run `x86_64-linux-gnu` portable tarball (`build/BetterSolitaire-linux-x86_64.tar.gz` + `build/linux-dist/BetterSolitaire/`):** Cross-compiled on macOS via `zig cc -target x86_64-linux-gnu.2.31` (compatible with Devuan Chimaera, Daedalus, Excalibur, and Lunduke OS — glibc ≥ 2.31), linking ONLY against standard glibc (`libc.so.6`, `libm.so.6`, `libdl.so.2`, `libpthread.so.0`) and loading `libSDL2-2.0.so.0` dynamically at runtime via `dlopen` (zero build-time Linux sysroot required, clear diagnostic if `libsdl2-2.0-0` is absent).
2. **Native Linux source build target (`make linux-native`):** Compiles cleanly on any Devuan / Lunduke OS host with `sudo apt install build-essential libsdl2-dev` (zero other packages required).
3. **Host-runnable macOS SDL2 verification build (`make test-linux-ui`):** Compiles the **exact same `src/linux/*.c` 90's frontend** natively on macOS against Homebrew `sdl2`, executes deterministic offscreen software-renderer tests (`SDL_CreateRGBSurface` + `SDL_CreateSoftwareRenderer`, zero display server needed), exercises all 90's chrome/menus/dialogs/gestures/keyboard/stats/deck-switching, and renders real PNG screenshots for visual inspection!

**Hard architectural invariants:**
1. **Zero regressions:** Phase 0 (`make test-all`), Phase 1/2 (`make test-layout`, `make app`, `make test-app`), Phase 3 (`make test-win32-core`, `make win32`, `make test-win32`), and upstream immutability (`168/168` `MANIFEST.sha256`) stay 100% green.
2. **Zero external image/font/audio libraries:** Self-contained pure-C PNG decoder (`bs_png.c`, zero `libpng`/`zlib`/`SDL2_image`), built-in crisp 8×16 90's bitmap font (`bs_font8x16.h`, zero `SDL2_ttf`/`FreeType`), and synthesized 16-bit PCM WAV/sample cues played via SDL2 audio (`SDL_OpenAudioDevice`/`SDL_QueueAudio`, toggleable, silent in test mode).
3. **Strict ELF & portability hygiene:** Automated ELF checker (`tests/check_linux_elf.py`) verifies `ELF 64-bit LSB x86-64`, `DT_NEEDED` contains ONLY standard glibc/POSIX libraries (`libc.so.6`, `libm.so.6`, `libdl.so.2`, `libpthread.so.0`), max glibc symbol version `<= 2.31`, and zero `/Users/` or `/opt/homebrew/` checkout path strings embedded in the binary.
4. **Honest environmental boundary:** On macOS, we verify the exact `src/linux/` frontend visually & functionally via the native macOS SDL2 build AND verify the cross-compiled `x86_64` ELF binary structure, `DT_NEEDED`, glibc symbol versions, and 501-file tarball parity; live execution of the `x86_64` ELF binary on an actual Devuan / Lunduke OS desktop is recorded explicitly as a pending target-host check in `docs/PHASE4-REPORT.md`.

---

## 2. Architecture & Deliverables

### 2.1 Self-Contained Pure-C RGBA PNG Decoder (`include/bs_png.h`, `src/ui_core/bs_png.c`, `tests/test_png.c`)
- Pure C11 (`-std=c11 -Wall -Wextra -Werror`), zero external dependencies (implements RFC 1950 zlib header/Adler-32 + RFC 1951 uncompressed/fixed/dynamic Huffman inflate + PNG `IHDR`/`IDAT`/`IEND` + scanline unfiltering 0..4 for 8-bit RGBA PNGs, plus a simple uncompressed/valid PNG writer for `--smoke-test` screenshots!).
- Bounded against malformed/corrupt/oversized PNGs (rejects invalid signatures, bad CRCs, bad Adler-32, oversized dimensions `> 4096×4096`, truncated streams, invalid Huffman codes cleanly without OOB reads/writes).
- **`tests/test_png.c` (normal + ASan/UBSan):** Decodes all **385 bundled deck PNGs** (`7 decks × 55 cards`) verifying exact expected dimensions & non-zero alpha/color, round-trips encode → decode, and fuzz/malformed-input tests truncated/corrupt buffers cleanly!

### 2.2 Authentic 90's-Era UI Chrome & Bitmap Font (`src/linux/bs_font8x16.h`, `src/linux/bs_retro_ui.h/.c`)
Designed specifically for **The Lunduke Operating System**'s classic 90's desktop look and feel (Motif / Win95 / CDE beveled 3D aesthetic):
- **Palette & 3D Bevels:**
  - Classic chrome gray `#C0C0C0`, crisp outer highlight `#FFFFFF`, inner highlight `#DFDFDF`, inner shadow `#808080`, dark outer shadow `#404040`, classic navy active bars `#000080` with crisp `#FFFFFF` text, disabled embossed gray `#808080` over `#FFFFFF`.
  - Classic felt table themes: **Classic Baize Green** (`#1B5E38`, default), **95 Desktop Teal** (`#008080`), **Deep Navy** (`#1A3359`), and **Warm Slate** (`#383E46`).
- **Crisp Built-in 8×16 VGA Bitmap Font (`bs_font8x16.h`):** Full printable ASCII (`0x20..0x7E`) plus crisp suit symbols (`club`, `diamond`, `heart`, `spade`) and star (`★`/`☆`) rendered cleanly onto SDL2 surfaces/textures with zero external font files.
- **Classic 90's Desktop Chrome Layout (single authoritative board rect shared by paint & hit-testing):**
  - **Top Menu Bar (`24px`):** Beveled bar with interactive dropdowns:
    - **Game:** New (`Ctrl+N`), Restart (`Ctrl+R`), Seeded Deal… (`Ctrl+Shift+N`), Select Game… (`Ctrl+G`), Toggle Favorite (`Ctrl+Shift+F`), Statistics… (`Ctrl+I`), Deal (`Ctrl+D`), Undo (`Ctrl+Z`), Redo (`Ctrl+Y`/`Ctrl+Shift+Z`), Hint (`Ctrl+H`), Quit (`Ctrl+Q`).
    - **Options:** Dynamically generated from `bs_engine_get_options()` with classic `[x]`/`[ ]` check boxes and `(*)`/`( )` radio indicators.
    - **View:** All **7 Card Decks** (`Anglo Poker`, `Simplistic`, `Tango Nuevo`, `Minimum`, `Minimum Dark`, `Neoclassical`, `Neoclassical 4-Color`), **4 Felt Themes** (including **95 Desktop Teal**), **Sound Effects** toggle.
    - **Help:** About BetterSolitaire (90's dialog with GPLv3+/AisleRiot/Lunduke OS & Devuan edition info).
  - **Beveled 3D Toolbar (`34px`):** Raised 3D push-buttons (`New`, `Restart`, `Deal`, `Undo`, `Redo`, `Hint`, `Games...`, `Stats`) with pressed-sunken states and embossed disabled states.
  - **Main Felt Board Area:** Exact rect `y = menu_h + toolbar_h`, `h = win_h - menu_h - toolbar_h - status_h` shared by both rendering and `bs_controller_core` hit-testing! Draws subtle 3D sunken slot frames, drop shadows, crisp card bitmaps (`bs_png` → `SDL_Texture`), floating dragged card stack, and classic dashed/highlighted keyboard focus & pickup frames.
  - **Recessed 3D Status Bar (`24px`):** Four sunken 3D panels — Engine Status / Hint (flex width), Score (hidden when `SCORE_HIDDEN`), Elapsed Time (`MM:SS`), and Seed `#`.
- **Classic 90's In-Window Modal Dialogs (navy `#000080` title bar, beveled frame, Esc/Enter support, blocks board input cleanly):**
  - **Select Game (`Ctrl+G`):** 90's tabbed filter (`All (91)`, `Flagships`, `Favorites`, `Recent`), sunken white live search box, scrollable list with `★`/`☆` toggle + Won/Played + Best Time, `Play` / `Cancel` buttons.
  - **Seeded Deal (`Ctrl+Shift+N`):** Shows current seed, strict base-10 `uint64_t` input box, `Deal` / `Cancel`.
  - **Statistics (`Ctrl+I`):** Current-game sunken summary box + scrollable played-games table + `Reset Current` / `Reset All` (with confirmation prompt) / `Close`.
  - **Win / Game Over Dialog:** Shows elapsed time, score, `"New Best Time!"` when earned, and `New Deal` / `Restart` / `Undo` buttons.
  - **About Dialog:** Retro beveled card emblem + GPLv3+ / AisleRiot / `s7` credits.

### 2.3 Thin SDL2 Runtime Wrapper & Linux Host Shell (`src/linux/bs_sdl2_loader.h/.c`, `src/linux/bs_linux_main.c`)
- **`bs_sdl2_loader.h/.c`:**
  - Declares only the minimal ABI-stable SDL2 C types/constants/functions needed (~35 SDL2 functions: init, window, renderer, surface, texture, blend/scale mode, events, text input, ticks, audio queue, quit) — zero compile-time dependency on Linux `/usr/include/SDL2` when cross-compiling from macOS via `zig cc`!
  - On `zig cc` cross-compiled Linux ELF (`BS_SDL2_DYNAMIC=1`): loads `libSDL2-2.0.so.0` via `dlopen` + `dlsym` at startup, printing an actionable error (`Install SDL2 on Devuan/Lunduke OS: sudo apt install libsdl2-2.0-0`) if missing.
  - On native builds (`make linux-native` or macOS `make test-linux-ui`): can use either direct `-lSDL2` or `dlopen` cleanly (default direct `-lSDL2` when `BS_SDL2_DYNAMIC=0`, and `dlopen` when `BS_SDL2_DYNAMIC=1` so BOTH paths are exercised!).
- **Path Resolution & Atomic POSIX INI Persistence (`bs_linux_main.c`):**
  - Resolves `<exe_dir>/games` and `<exe_dir>/decks` via `readlink("/proc/self/exe", ...)` on Linux (or `_NSGetExecutablePath` on macOS in `test-linux-ui`), with `--games-dir` / `--decks-dir` CLI overrides for tests.
  - Saves INI to `$XDG_CONFIG_HOME/bettersolitaire/BetterSolitaire.ini` (fallback `$HOME/.config/bettersolitaire/BetterSolitaire.ini`) via `mkdir -p`, unique sibling temp file, write loop + `fsync` + `close` check + atomic `rename()`, preserving existing config on failure.
  - Never touches real user config or opens audio devices in `--smoke-test` mode!
- **Deterministic Offscreen Verification Mode (`--smoke-test <out_dir>`):**
  - Runs using `SDL_CreateRGBSurface` + `SDL_CreateSoftwareRenderer` (zero X11/Wayland/macOS window server needed!):
  - Exercises `bs_controller_core` + the actual 90's UI chrome event handlers: toolbar button clicks, menu bar open & item selection (Options draw-3 redeal, View deck switch to `neoclassical_4_color` & felt switch to `95 Desktop Teal`), mouse drag/click/rapid-stock-click/qualified-double-click, Treize same-pile drop, keyboard nav, FreeCell chained autoplay timer, Select Game dialog filter/search/pick, Statistics dialog, and deterministic win dialog!
  - Writes verified PNG screenshots into `<out_dir>`: `klondike_90s.png`, `freecell_90s.png`, `picker_90s.png`, `klondike_teal_4color_90s.png`!

### 2.4 Portable Devuan / Lunduke OS Package & ELF Audit (`Makefile` targets `test-png`, `test-linux-ui`, `linux`, `test-linux`, `linux-native`)
Builds `build/linux-dist/BetterSolitaire/` and `build/BetterSolitaire-linux-x86_64.tar.gz`:
- `BetterSolitaire` (`x86_64` ELF executable, `glibc <= 2.31`, stripped cleanly or clean symbols)
- `BetterSolitaire.desktop` + `BetterSolitaire.png` (256×256 desktop menu icon from `anglo_poker/spade_1.png`)
- `games/` (exact 91 playable `.scm` games + `api.scm`)
- `decks/` (exact 7 decks × 55 PNGs + 7 `deck.json`)
- `Licenses/` (exact 14 license/attribution files)
- `README-DEVUAN.txt` (install & launch instructions for Devuan / Lunduke OS, including both ready-to-run tarball and `make linux-native` instructions!)

---

## 3. Definition of Done & Acceptance Gates (Phase 4)
- **Outcome:** Authentic 90's-era Devuan / Lunduke OS Linux edition of BetterSolitaire packaged as a portable `x86_64` tarball (`BetterSolitaire-linux-x86_64.tar.gz`) plus native `make linux-native` support, visually and functionally verified on macOS via the exact same SDL2 90's UI codebase, with zero regressions in Phases 0–3.
- **Accountable Owner:** Chief of Staff (supervised by **Sol 6.2 High**).
- **Acceptance Authority:** Independent code & evidence review by **Opus 5.5 High** (`claude`), plus Chief visual inspection of all 90's-chrome rendered screenshots (`klondike_90s.png`, `freecell_90s.png`, `picker_90s.png`, `klondike_teal_4color_90s.png`).
- **Hard Acceptance Checks:**
  1. **Zero regressions:** `make test-all`, `make test-layout`, `make app && make test-app`, `make test-win32-core`, and `make win32 && make test-win32` all pass 100%.
  2. **Pure-C PNG Decoder Suite (`make test-png`):** Normal + ASan/UBSan builds decode all **385 deck PNGs** accurately, verify encode/decode round-trip, and safely reject truncated/corrupt/oversized inputs.
  3. **90's SDL2 UI Functional & Visual Verification (`make test-linux-ui`):** Compiles the exact `src/linux/*.c` codebase on macOS with `-std=c11 -Wall -Wextra -Werror` (normal + ASan/UBSan), runs `--smoke-test build/smoke-linux` asserting concrete UI/controller/menu/dialog/keyboard/stats deltas (with zero real config writes and zero audio opens), and outputs crisp, visually inspected 90's-chrome screenshots (`klondike_90s.png`, `freecell_90s.png`, `picker_90s.png`, `klondike_teal_4color_90s.png`).
  4. **Clean `x86_64-linux-gnu.2.31` Cross-Compile & ELF/Tarball Audit (`make linux && make test-linux`):**
     - Compiles with `zig cc -target x86_64-linux-gnu.2.31 -std=c11 -Wall -Wextra -Werror` (`0` warnings on project sources, `-DBS_HAVE_EMBEDDED_SHIM=1 -DBS_FORCE_EMBEDDED_SHIM=1 -DBS_SDL2_DYNAMIC=1`).
     - `tests/check_linux_elf.py` parses ELF64 headers/dynamic/versym tables and verifies: `EM_X86_64`, `DT_NEEDED` allowlist (`libc.so.6`, `libm.so.6`, `libdl.so.2`, `libpthread.so.0` ONLY — zero GTK/GNOME/systemd/Guile/libz/libpng/Homebrew deps!), max `GLIBC_*` symbol version `<= 2.31`, and zero `/Users/` or `/opt/homebrew/` strings in the ELF binary.
     - Verifies exact matching file set between `build/linux-dist/BetterSolitaire/` and `build/BetterSolitaire-linux-x86_64.tar.gz` (`BetterSolitaire`, `BetterSolitaire.desktop`, `BetterSolitaire.png`, `README-DEVUAN.txt`, `92` `.scm` files, `385` PNGs + `7` `deck.json`, `14` `Licenses/`).
  5. **Phase 4 Report (`docs/PHASE4-REPORT.md`):** Documents architecture, PNG tests, 90's UI smoke results, ELF audit, tarball verification, and an explicit **Pending Devuan / Lunduke OS Runtime Verification Checklist**.
