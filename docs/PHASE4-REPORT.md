# Phase 4 Implementation Report — Devuan / Lunduke OS 90's-Era Linux Frontend (`BetterSolitaire` x86_64 ELF)

**Branch:** `phase4/devuan-linux`  
**Implementation:** Gemini 4 Hydrogen High  
**Plan Reference:** `docs/PHASE4-PLAN.md` (incorporating all 6 Sol 6.2 High `APPROVED_WITH_AMENDMENTS` requirements)

---

## 1. Architecture & Implementation Summary

### 1.1 Pure-C Non-Interlaced RGBA8 PNG Decoder & Encoder (`include/bs_png.h`, `src/ui_core/bs_png.c`, `tests/test_png.c`)
- Pure C11 with zero external dependencies (`libpng` and `zlib` are NOT linked).
- Scoped to non-interlaced 8-bit RGBA (`bit_depth == 8`, `color_type == 6`, `compression == 0`, `filter == 0`, `interlace == 0`), plus a pure-C stored-DEFLATE PNG writer (`bs_png_encode_rgba` / `bs_png_write_rgba`) used for `--smoke-test` screenshots.
- Handles ancillary chunks (including `bKGD`, present in all 385 generated deck PNGs) and concatenates multiple consecutive `IDAT` chunks into a single zlib/DEFLATE stream while rejecting unknown critical chunks and non-consecutive `IDAT`s.
- Caps dimensions (`1..4096`), compressed input (`64 MiB`), and exact expected inflated byte count (`(w * 4 + 1) * h`) using overflow-checked arithmetic; verifies PNG chunk CRC-32 and zlib Adler-32 checksums; safely rejects malformed headers, truncated streams, invalid/oversubscribed/incomplete Huffman trees, invalid distances, invalid code-length repeats, non-consecutive `IDAT` chunks, unknown critical chunks, and unknown scanline filters.
- `tests/test_png.c` (normal + ASan/UBSan) verifies all 3 DEFLATE block types (`0` stored, `1` fixed Huffman, `2` dynamic Huffman), all 5 PNG scanline filters (`0..4`), overlapping LZ77 back-references (`distance < length`), valid degenerate single-symbol Huffman trees, explicit negative tests (oversubscribed code-length & literal/length Huffman trees, incomplete Huffman tree, non-consecutive `IDAT` chunks, unknown critical chunk `CRIT`), encoder round-trips, and bit-exact RGBA pixel equality across all **385 deck PNGs** (`7 decks × 55 cards`) against `scripts/build_decks.py`'s Python/`zlib` reference decoder.

### 1.2 ABI-Pinned SDL 2.0.14 Dynamic Loader (`src/linux/bs_sdl2_loader.h`, `src/linux/bs_sdl2_loader.c`, `tests/test_sdl2_abi.c`)
- Structs, constants (`BS_SDL_INIT_TIMER`, `BS_SDL_INIT_AUDIO`, `BS_SDL_INIT_VIDEO`, `BS_SDL_INIT_EVENTS = 0x00004000u`), and function signatures (`uint32_t (*GetModState)(void)` matching `SDL_Keymod` ABI) derived strictly from SDL 2.0.14 (zero post-2.0.14 APIs such as `SDL_GetTicks64` or `SDL_RenderSetVSync`; uses `SDL_GetPerformanceCounter` / `SDL_GetPerformanceFrequency` and integer mouse-wheel fields).
- Keeps SDL handles opaque (`bs_sdl_window_t *`, `bs_sdl_renderer_t *`, `bs_sdl_texture_t *`, `bs_sdl_surface_t *`) and uses `BS_SDL_PIXELFORMAT_RGBA32` (`0x16762004u`).
- Compile-time `_Static_assert` checks enforce `sizeof(bs_sdl_event_t) == 56`, `_Alignof(bs_sdl_event_t) == 8`, and `sizeof(bs_sdl_audio_spec_t) == 32` (`callback` at offset `16`, `userdata` at offset `24`).
- `tests/test_sdl2_abi.c` compiles against real Homebrew `<SDL2/SDL.h>` AND `bs_sdl2_loader.h`, asserting exact `sizeof`, `offsetof`, `SDL_Keymod` ABI size, and constant parity (including `BS_SDL_INIT_EVENTS == SDL_INIT_EVENTS`) for every field read by the frontend, verifying all 3 distinct loader error classes (`BS_SDL2_ERR_MISSING_LIB`, `BS_SDL2_ERR_OLD_VERSION`, `BS_SDL2_ERR_MISSING_SYMBOL`), and pushing/polling a synthetic event through `dlopen`ed `libSDL2-2.0.0.dylib` using headless `BS_SDL_INIT_EVENTS | BS_SDL_INIT_TIMER`.
- Dynamic mode (`BS_SDL2_DYNAMIC=1`) loads `libSDL2-2.0.so.0` on Linux (`RTLD_NOW | RTLD_LOCAL`), checks `SDL_GetVersion >= 2.0.14`, and provides actionable diagnostics for missing SDL2 (`sudo apt install libsdl2-2.0-0`), version `< 2.0.14`, or missing symbols. Direct-link mode (`BS_SDL2_DYNAMIC=0`) is also supported for `make linux-native`.

### 1.3 Theme Extension & Python 3.9 Compatibility (`include/bs_controller_core.h`, `src/ui_core/bs_controller_core.c`, `src/win32/bs_win32_main.c`, `tests/test_win32_core.c`, `scripts/build_decks.py`)
- Appended `BS_THEME_TEAL_95 = 3` (`#008080` classic 1995 desktop teal) while preserving `0..2`, updated `bs_ctrl_set_felt_theme` and `bs_ctrl_parse_ini`, added consistent `#008080` felt painting + `95 Desktop Teal` menu radio item support in `src/win32/bs_win32_main.c`, and added a `BS_THEME_TEAL_95` INI round-trip assertion in `tests/test_win32_core.c`.
- Added `from __future__ import annotations` at line 3 of `scripts/build_decks.py` for Python 3.9 compatibility on Devuan Chimaera (explicitly verified in `make test-linux`).

### 1.4 Authentic 90's-Era Lunduke OS Chrome, Bitmap Font & Host Shell (`src/linux/bs_font8x16.h`, `src/linux/bs_retro_ui.h/.c`, `src/linux/bs_linux_main.c`)
- **Built-in 8×16 IBM VGA bitmap font (`bs_font8x16.h`):** Printable ASCII `0x20..0x7E` plus club/diamond/heart/spade/star/checkmark/em-dash/refresh glyphs; zero external font files or libraries.
- **90's Beveled 3D Chrome (`bs_retro_ui.c`):** Classic `#C0C0C0` 3D chrome with `#FFFFFF`/`#DFDFDF` highlights, `#808080`/`#404040` shadows, `#000080`→`#1084D0` active navy title/selection bars, embossed disabled states, `24px` Menu Bar (`Game`, dynamic `Options`, `View` with 7 decks + 4 themes + Sound Effects, `Help`), `34px` Toolbar (`New`, `Restart`, `Deal`, `Undo`, `Redo`, `Hint`, `Games...`, `Stats`, `Fav`), shared Board Area rect, `24px` recessed 4-pane Status Bar, overflow-safe `now_ms()`, and 90's in-window Modal Dialogs (`Select Game`, `New Seeded Deal`, `Statistics`, `Outcome`, `Confirm`, `About`, `Notice`).
- **Strict Overlay Input Ownership & Autoplay:** Topmost overlay owns keyboard/mouse events; dismissing inputs never leak to the board; overlay entry or `SDL_WINDOWEVENT_FOCUS_LOST` calls `bs_ctrl_on_capture_lost()`; captured drags translate window coordinates into board-local coordinates even outside board bounds; modals support `Tab`/`Shift+Tab`, `SDL_TEXTINPUT` + Backspace, `Enter`, and `Esc`; autoplay runs strictly on the main thread via `SDL_GetPerformanceCounter` + `bs_ctrl_on_timer`; Win/Over prompts defer while another modal or menu is open and immediately evaluate whenever any overlay closes (including `SDL_WINDOWEVENT_FOCUS_LOST` or menu actions such as theme/deck/sound/hint/favorite).
- **Host Shell (`bs_linux_main.c`):** Portable `/proc/self/exe` (Linux) / `_NSGetExecutablePath` (macOS) asset discovery, `--games-dir`/`--decks-dir`/`--config-dir`/`--smoke-test <out_dir>`, true headless `--smoke-test` initializing `BS_SDL_INIT_EVENTS | BS_SDL_INIT_TIMER` only (zero display server / `BS_SDL_INIT_VIDEO` dependency), safe teardown (`bs_retro_ui_set_renderer(ui, NULL)` before `DestroyRenderer` before `DestroyWindow`/`FreeSurface`), startup load failure `Notice` modal (even when initial `klondike` load fails), XDG Base Directory atomic INI persistence (honoring only absolute `$XDG_CONFIG_HOME`, fallback `$HOME/.config/bettersolitaire/BetterSolitaire.ini`, `0700` dir, `O_CREAT|O_EXCL|O_WRONLY` `0600` temp file, `EINTR`/short-write loop, `fsync(fd)` + `close(fd)`, `rename()`, checked `fsync(dir_fd)` + `close(dir_fd)` surfacing real I/O errors), software renderer fallback, and synthesized 16-bit PCM SDL audio cues (graceful silent fallback if audio unavailable; disabled in `--smoke-test`).

### 1.5 ELF64 Audit, Deterministic 502-File Portable Tarball & Native Build (`tests/check_linux_elf.py`, `Makefile`, `src/linux/README-DEVUAN.txt`, `src/linux/BetterSolitaire.desktop`)
- `Makefile` runs all Python commands with `-B` (zero `__pycache__` worktree noise), isolates `build/linux_x64/` (`zig cc -target x86_64-linux-gnu.2.31` with `-DBS_HAVE_EMBEDDED_SHIM=1 -DBS_FORCE_EMBEDDED_SHIM=1` and `-Wl,--strip-all`), `build/linux_mac/`, and `build/linux_native/` (`make linux-native`), and builds a deterministic root-owned (`uid=0`, `gid=0`, `uname=""`, `gname=""`, fixed `mtime=1700000000`, sorted order, `gzip` `mtime=0`) portable tarball.
- `tests/check_linux_elf.py` validates ELF64 `EM_X86_64`, `PT_INTERP`, `DT_NEEDED` allowlist, absence of `DT_RPATH`/`DT_RUNPATH`, required non-empty `DT_VERNEED` when `libc.so.6` is in `DT_NEEDED` (`<= GLIBC_2.31`, zero `PRIVATE`), zero leaked host/checkout path strings, and deterministic root-owned tarball metadata (`--tarball`).
- Produces `build/linux-dist/BetterSolitaire/` and `build/BetterSolitaire-linux-x86_64.tar.gz` with **exact 502-file** parity and `0755` executable mode on `BetterSolitaire`.

---

## 2. Verification & Gate Results

All remediation gates executed after the final code edit, exiting `0` with `0` compiler warnings under `-std=c11 -Wall -Wextra -Werror` on both macOS `clang` and `zig cc -target x86_64-linux-gnu.2.31` (plus `make test-all && make test-layout` from the Phase 4 baseline):

1. **`make test-manifest`: PASS**
   - `168 / 168` `OK` (`upstream/aisleriot/` unmodified)
2. **`make app && make test-app` (Phase 2 macOS Bundle): PASS**
   - `otool -L`: Apple system frameworks and `/usr/lib/` only
   - Isolated `/tmp` `--verify-bundle-game athena` (`slots=13, writes=0, audio=0`) and live AppKit `--smoke-test`: `ALL SMOKE TESTS PASSED`
3. **`make test-win32-core && make win32 && make test-win32` (Phase 3 Core + Win32 PE32+): PASS**
   - Normal + ASan/UBSan `test_win32_core` including `BS_THEME_TEAL_95` (`felt_theme=3`) INI round-trip: `ALL WIN32 CORE TESTS PASSED`
   - `tests/check_win32_pe.py --gui` + `501`-file dist & ZIP audit: `PASSED`
4. **`make test-png` (Pure-C PNG Decoder & Encoder, Normal + ASan/UBSan): PASS**
   - All `5` PNG scanline filters (`0..4`), all `3` DEFLATE block types (`0/1/2`), `bKGD` + multi-`IDAT`, overlapping LZ77 back-references (`distance < length`), valid degenerate single-symbol Huffman tree, malformed/truncated/bad CRC/bad Adler-32/bad distance/bad code-length repeat/oversubscribed Huffman/incomplete Huffman/non-consecutive `IDAT`/unknown critical chunk rejections, multi-block encoder round-trip, and **385 / 385** deck PNGs matching Python/`zlib` RGBA bit-for-bit: `ALL PURE-C PNG TESTS PASSED`
5. **`make test-linux-ui` (SDL 2.0.14 ABI Parity + True Headless `dlopen` 90's UI Smoke Tests, Normal + ASan/UBSan): PASS**
   - `test_sdl2_abi`: exact `sizeof`, `offsetof`, `SDL_Keymod` parity, `BS_SDL_INIT_EVENTS` parity, 3 loader error diagnostics, and synthetic event round-trip via `dlopen`ed `libSDL2-2.0.0.dylib` under `BS_SDL_INIT_EVENTS | BS_SDL_INIT_TIMER`
   - Normal, `SDL_VIDEODRIVER=x11` headless normal, and `SDL_VIDEODRIVER=x11` headless ASan/UBSan `--smoke-test` (`dlopen` SDL `2.32.10`, `writes=0`, `audio=0`, zero display-server / `BS_SDL_INIT_VIDEO` dependency): exercised menu/toolbar clicks, dropdown click isolation, out-of-board captured drag + `SDL_WINDOWEVENT_FOCUS_LOST`, `Select Game` modal (`Ctrl+G`, `Tab`/`Shift+Tab`, `SDL_TEXTINPUT`, `Backspace`, `Esc` isolation, `Enter` -> FreeCell), FreeCell autoplay via real 60ms `SDL_GetPerformanceCounter` deadline (verifying non-firing prior to 60ms and completion after >=60ms), Spider (`104` cards) & Fourteen (`52` cards, off-board slot `12` skipped) load/layout/render checks, deterministic Treize same-pile keyboard pairing (wrong-card refusal + `sel_card_index - 1` pairing via SDL key events), `BS_THEME_TEAL_95` (`3`) + `neoclassical_4_color`, XDG relative-path rejection + atomic INI round-trip + read-only dir failed-save preservation, safe renderer teardown before `DestroyRenderer`, and verified all 4 screenshots (`klondike_90s.png`, `freecell_90s.png`, `picker_90s.png`, `klondike_teal_4color_90s.png`).
6. **`make linux && make test-linux` (Cross-Compiled x86_64 ELF + Deterministic 502-File Tarball Audit): PASS**
   - `tests/check_linux_elf.py`: ELF64 `x86-64`, `PT_INTERP=/lib64/ld-linux-x86-64.so.2`, `DT_NEEDED` = `{libm.so.6, libpthread.so.0, libc.so.6, libdl.so.2}`, `0` `RPATH`/`RUNPATH`, non-empty `DT_VERNEED` max glibc version `<= 2.31` (`GLIBC_2.2.5 .. GLIBC_2.29`), `0` leaked host paths.
   - `build/BetterSolitaire-linux-x86_64.tar.gz` (`7084133` bytes, deterministic SHA-256 `7dfba83b29ddf757cbf9255110b5fc11da6d19d3fc782d47142a65f86b5e2e61` across rebuilds): `TARBALL AUDIT PASSED` (`502` members, `uid=0/gid=0/uname=''/gname=''`, fixed `mtime=1700000000`, `gzip` `mtime=0`, sorted order) and exact `502`-file parity with `build/linux-dist/BetterSolitaire/` (`BetterSolitaire` mode `0755`, `BetterSolitaire.desktop`, `BetterSolitaire.png`, `README-DEVUAN.txt`, `92` `.scm` files, `385` PNGs + `7` `deck.json`, `14` `Licenses/` files).
   - Verified `from __future__ import annotations` and syntax in `scripts/build_decks.py` with `python3 -B` (zero `__pycache__` artifacts in worktree).
   - Also verified `make linux-native` (`BS_SDL2_DYNAMIC=0`) compiles cleanly with `0` warnings and passes headless `SDL_VIDEODRIVER=x11` `--smoke-test`.

---

## 3. Pending x86-64 Linux & Devuan / Lunduke OS Runtime Verification Checklist

Live `x86_64` desktop verification has now been completed and independently accepted on **LCOS 1.0.2** (Devuan Excalibur) using a native GCC `x86_64` Linux build, while the `glibc 2.31` Devuan Chimaera floor, Wayland, audio daemon playback, missing-SDL2 diagnostics, and native `make linux-native` builds directly on Devuan remain open below.

### 3.1 Live LCOS 1.0.2 Desktop Verification (2026-12-11 — Independently Accepted)

- **Environment:** A KVM/QEMU virtual machine running **The Lunduke Computer Operating System 1.0.2** (`LCOS 1.0.2`, Devuan Excalibur, `sysvinit-core`), kernel `7.2.15-lunduke` (`x86_64`), XLibre + XFCE 4.20 desktop, `libSDL2-2.0.so.0` `2.32.4`, `glibc` `2.41`.
- **Tested Build:** Native GCC `x86_64` Linux build (importing symbol versions up to `GLIBC_2.38`, compatible with LCOS 1.0.2's `glibc 2.41`).
- **Verified Checks:**
  - **Headless `--smoke-test` & `/proc/self/exe` asset resolution:** Ran `--smoke-test` from an independent working directory (`/tmp`) rendering all 4 PNG screenshots (`klondike_90s.png`, `freecell_90s.png`, `picker_90s.png`, `klondike_teal_4color_90s.png`), and re-ran `--smoke-test` from `/tmp` against a non-ASCII Unicode install path confirming `/proc/self/exe` resolves `games/` and `decks/`.
  - **Desktop menu launch:** Installed `.desktop` entry and 256×256 icon and launched via `Software -> Games -> BetterSolitaire`.
  - **Interactive mouse drag & keyboard gameplay:** Exercised live mouse clicks/drags and keyboard navigation/actions in Klondike (`5♠` waste draw, `Hint`, `Undo`/`Redo`) and FreeCell (`10♠` dragged into FreeCell slot #1, keyboard move into FreeCell slot #2).
  - **Game, card deck, felt theme & Favorites switching:** Opened `Select Solitaire Game` (`All (91)`), searched and switched to `FreeCell`, switched deck via `View -> Card Deck -> Neoclassical (4-Color)`, switched felt via `View -> Table Felt -> 95 Desktop Teal`, and toggled `★ Fav` (`Ctrl+Shift+F`).
  - **Atomic XDG INI persistence across restart & full OS reboot:** Verified `~/.config/bettersolitaire/BetterSolitaire.ini` (`version=1`, `last_game=freecell`, `active_deck=neoclassical_4_color`, `felt_theme=3`, `[Favorites]` `count=1` / `0=freecell`, `[Recent]` `count=2` / `0=freecell`, `1=klondike`, and `[Stats.freecell]` `played=1`, `won=0`) persisted across both application quit/relaunch and a full OS reboot (restoring `BetterSolitaire - FreeCell` with `Neoclassical (4-Color)`, `95 Desktop Teal`, and `★ Fav`).
- **Scope Caveats:** This pass used a native GCC `x86_64` build (`GLIBC_2.38` max symbol version) on LCOS 1.0.2 (`glibc 2.41`), not the `glibc 2.31` Devuan Chimaera floor; Wayland, live PCM audio daemon playback, and native `make linux-native` compilation directly on Devuan were not exercised.

### 3.2 Runtime Verification Checklist Status

- [x] **Headless `x86_64` `--smoke-test` on LCOS 1.0.2 (`glibc 2.41`, `libSDL2-2.0.so.0` `2.32.4`):** Verified native GCC `x86_64` build running `./BetterSolitaire --smoke-test` from `/tmp` (`dlopen("libSDL2-2.0.so.0")` succeeded, all 4 PNG screenshots rendered, exit code `0`).
- [x] **Independent CWD & non-ASCII install path `/proc/self/exe` launch on LCOS 1.0.2:** Copied the unpacked installation into a non-ASCII Unicode `/tmp` directory and launched `--smoke-test` from `/tmp` via full path, confirming `/proc/self/exe` resolves `games/` and `decks/`. *(Install paths containing spaces were not separately exercised.)*
- [x] **Live LCOS 1.0.2 X11 desktop menu, gameplay, switching & theme/deck interaction:** Verified on XLibre + XFCE 4.20 (`>= 800×560` window): `.desktop` launcher (`Software -> Games -> BetterSolitaire`), interactive mouse drag and keyboard gameplay, `Select Game` search and switch to `FreeCell`, `Neoclassical (4-Color)` deck + `95 Desktop Teal` theme switching, and `★ Fav` toggle.
- [x] **XDG INI persistence across app restart and full OS reboot on LCOS 1.0.2:** Verified `${XDG_CONFIG_HOME:-$HOME/.config}/bettersolitaire/BetterSolitaire.ini` persisted `last_game=freecell`, `active_deck=neoclassical_4_color`, `felt_theme=3`, `[Favorites]`, `[Recent]`, and `[Stats.freecell]` cleanly across both app restart and full OS reboot.
- [ ] **Devuan Chimaera (`glibc 2.31` floor) & `zig cc`-targeted `GLIBC_2.31` check:** Verify the `zig cc -target x86_64-linux-gnu.2.31` cross-compiled binary (`DT_VERNEED <= GLIBC_2.31`) live on a Devuan Chimaera (`glibc 2.31` / SDL `2.0.14`) host, including headless XDG failed-save preservation on Linux.
- [ ] **Loader diagnostic check on Linux:** Temporarily run with missing `libSDL2-2.0.so.0` (e.g. clean minimal container) to verify the `sudo apt install libsdl2-2.0-0` diagnostic prints cleanly to `stderr` with exit `1`.
- [ ] **Unexercised desktop, Wayland & audio sub-items:** Verify Wayland desktop session, live PCM audio cues (and silent fallback when audio daemon is absent), interactive window resize, `New Seeded Deal`, `Statistics` + resets, captured card drags across window borders + `Alt+Tab` focus-loss cancellation, and FreeCell chained autoplay on a live Linux guest.
- [ ] **Native source build on Devuan (`make linux-native`):** On Devuan Chimaera/Daedalus/Excalibur with `build-essential libsdl2-dev`, run `make linux-native` and confirm clean build and launch, plus `python3 scripts/build_decks.py` check on Python 3.9 (Chimaera) if `librsvg2-bin` is installed.
