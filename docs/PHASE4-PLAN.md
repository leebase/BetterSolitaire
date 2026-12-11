# Phase 4 Plan — Devuan / Lunduke OS 90's-Era Linux Frontend (`BetterSolitaire` x86_64 ELF)

**Author (Planning):** Gemini 4 Neon High  
**Supervisor:** Sol 6.2 High (`APPROVED_WITH_AMENDMENTS` — all 6 amendments incorporated below)  
**Implementation:** Gemini 4 Hydrogen High (`agy --model gemini-4-hydrogen-high`)  
**Independent Review:** Opus 5.5 High (`claude`)  
**Repository:** `/Users/lee/projects/bettersolitaire` (base: `main` post-Phase 3 `4bf83ac`)

---

## 1. Objective & Scope
Deliver a crisp, lightweight, **90's-era desktop Linux edition of BetterSolitaire** tailored for **The Lunduke Operating System** and **Devuan Linux** (zero systemd, zero GTK, zero GNOME, zero D-Bus, zero Guile, zero external font libraries).

The Linux frontend reuses 100% of our verified C11 engine (`libbettersolitaire`, `s7` backend with `-DBS_HAVE_EMBEDDED_SHIM=1 -DBS_FORCE_EMBEDDED_SHIM=1`), pure-C layout & keyboard-nav core (`bs_layout.c`, `bs_catalog.c`), pure-C controller/gesture/stats/INI core (`bs_controller_core.c`), all **91 unmodified upstream AisleRiot games**, and all **7 validated uniform card decks (385 PNGs)**.

**Target baseline & deliverables:**
1. **Devuan Chimaera / Daedalus / Excalibur & Lunduke OS baseline:** Target **`glibc 2.31`** (`zig cc -target x86_64-linux-gnu.2.31`) and **`SDL 2.0.14`** (Devuan Chimaera / Bullseye baseline — do **NOT** call post-2.0.14 APIs such as `SDL_GetTicks64` or `SDL_RenderSetVSync`; use `SDL_GetPerformanceCounter`/`SDL_GetPerformanceFrequency` and integer mouse-wheel fields).
2. **Cross-compiled `x86_64-linux-gnu` portable tarball (`build/BetterSolitaire-linux-x86_64.tar.gz` + `build/linux-dist/BetterSolitaire/`):** Linking ONLY against standard glibc (`libc.so.6`, `libm.so.6`, `libdl.so.2`, `libpthread.so.0`) and loading `libSDL2-2.0.so.0` dynamically at runtime via `dlopen(..., RTLD_NOW | RTLD_LOCAL)`.
3. **Native Linux source build target (`make linux-native`):** Compiles cleanly on any Devuan / Lunduke OS host with `sudo apt install build-essential libsdl2-dev` (plus `python3 librsvg2-bin` if regenerating card decks from SVGs from a clean checkout; `scripts/build_decks.py` must be Python 3.9 compatible for Chimaera via `from __future__ import annotations`).
4. **Host-runnable macOS SDL2 verification build (`make test-linux-ui`):** Compiles the **exact same `src/linux/*.c` 90's frontend** natively on macOS against Homebrew `sdl2`, executes **both** ABI offset static assertions AND dynamic-loader `dlopen` event-queue verification (`libSDL2-2.0.0.dylib`), runs deterministic offscreen software-renderer tests (`SDL_CreateRGBSurface` + `SDL_CreateSoftwareRenderer`, zero display server needed), exercises all 90's chrome/menus/dialogs/gestures/keyboard/stats/deck-switching, and renders real PNG screenshots for visual inspection.

**Hard architectural invariants:**
1. **Zero regressions:** Phase 0 (`make test-all`), Phase 1/2 (`make test-layout`, `make app`, `make test-app`), Phase 3 (`make test-win32-core`, `make win32`, `make test-win32`), and upstream immutability (`168/168` `MANIFEST.sha256`) stay 100% green.
2. **Zero external image/font/audio libraries:** Self-contained pure-C non-interlaced RGBA8 PNG decoder (`bs_png.c`, zero `libpng`/`zlib`/`SDL2_image`), built-in crisp 8×16 90's bitmap font (`bs_font8x16.h`, zero `SDL2_ttf`/`FreeType`), and synthesized 16-bit PCM audio cues played via SDL2 audio (`SDL_OpenAudioDevice`/`SDL_QueueAudio`, graceful silent fallback if audio init fails, silent in test mode).
3. **Strict ELF & tarball hygiene:** Automated ELF checker (`tests/check_linux_elf.py`) verifies `ELF 64-bit LSB x86-64`, valid `PT_INTERP` (`/lib64/ld-linux-x86-64.so.2`), `DT_NEEDED` allowlist (`libc.so.6`, `libm.so.6`, `libdl.so.2`, `libpthread.so.0` ONLY), absence of `DT_RPATH`/`DT_RUNPATH`, `DT_VERNEED` confirming zero private glibc symbols and max `GLIBC_*` version `<= 2.31`, and zero `/Users/` or `/opt/homebrew/` path strings embedded in the ELF binary.
4. **Honest runtime status boundary:** On ARM64 macOS we verify the exact `src/linux/` frontend visually and functionally via macOS SDL2 (including the `dlopen` wrapper!) and audit the cross-compiled `x86_64` ELF binary and 502-file tarball. Before claiming the ELF binary is verified "ready to run", one headless run on `x86_64` Linux (glibc 2.31+ / SDL 2.0.14+) plus full Devuan / Lunduke OS desktop checks remain explicitly tracked in `docs/PHASE4-REPORT.md`.

---

## 2. Architecture & Deliverables

### 2.1 Self-Contained Pure-C Non-Interlaced RGBA8 PNG Decoder (`include/bs_png.h`, `src/ui_core/bs_png.c`, `tests/test_png.c`)
- Scoped cleanly to **non-interlaced 8-bit RGBA (`bit_depth == 8`, `color_type == 6`, `interlace == 0`)** plus a simple valid PNG writer for `--smoke-test` screenshots.
- **Handles real-world generated card PNGs:** Accepts ancillary chunks (including `bKGD`, present in all 385 card PNGs) and concatenates **multiple consecutive `IDAT` chunks** (341 of 385 cards split the zlib stream across multiple `IDAT`s!) into a single zlib/DEFLATE stream.
- **Checked security bounds:** Caps compressed input size and exact expected inflated byte count (`(w * 4 + 1) * h`) with overflow-checked arithmetic, rejects `w == 0 || h == 0 || w > 4096 || h > 4096`, verifies PNG chunk CRCs and zlib Adler-32 checksums, and rejects truncated streams / invalid Huffman codes / invalid distances / invalid code-length repeats cleanly without OOB reads or writes.
- **`tests/test_png.c` (normal + ASan/UBSan):**
  - Decodes all **385 bundled deck PNGs** (`7 decks × 55 cards`) and compares decoded RGBA pixels **bit-for-bit** against a reference check generated from `scripts/build_decks.py`'s Python/zlib decoder (or validates CRC/SHA-256 of decoded RGBA buffers against reference!).
  - Dedicated unit fixtures covering: all 3 DEFLATE block types (stored/uncompressed `0`, fixed Huffman `1`, dynamic Huffman `2`), all 5 PNG scanline filters (`0..4`), overlapping LZ77 back-references (`distance < length`), valid degenerate Huffman trees (single-symbol code), invalid distances, invalid code-length repeats, truncated inputs, bad chunk CRC, and bad Adler-32!

### 2.2 ABI-Pinned SDL 2.0.14 Dynamic Loader (`src/linux/bs_sdl2_loader.h/.c`, `tests/test_sdl2_abi.c`)
- **Derived strictly from tagged SDL 2.0.14 headers** (no post-2.0.14 symbols like `SDL_GetTicks64` or `SDL_RenderSetVSync`; uses `SDL_GetPerformanceCounter` / `SDL_GetPerformanceFrequency` and integer mouse-wheel fields).
- Keeps SDL handles opaque (`bs_sdl_window_t *`, `bs_sdl_renderer_t *`, `bs_sdl_texture_t *`, `bs_sdl_surface_t *`) and uses `SDL_PIXELFORMAT_RGBA32` (endian-correct byte-ordered RGBA) for card textures!
- **Explicit compile-time ABI verification (`tests/test_sdl2_abi.c`):**
  - `_Static_assert(sizeof(bs_sdl_event_t) == 56, ...)` and `_Static_assert(_Alignof(bs_sdl_event_t) == 8, ...)` (on both `x86_64-linux-gnu` and `arm64-macos`).
  - `_Static_assert(sizeof(bs_sdl_audio_spec_t) == 32, ...)` with callback at offset `16` and userdata at offset `24`.
  - In `tests/test_sdl2_abi.c` (compiled against real Homebrew `<SDL2/SDL.h>` AND `bs_sdl2_loader.h`), asserts exact `sizeof` and `offsetof` parity for EVERY field read by the frontend (`type`, `window.event/data1/data2`, `key.keysym.sym/mod`, `key.repeat`, `button.button/clicks/x/y`, `motion.x/y`, `wheel.x/y`, `text.text`, `audio_spec.freq/format/channels/samples/callback/userdata`)!
- **Dynamic `dlopen` behavior (`BS_SDL2_DYNAMIC=1`):**
  - Loads `libSDL2-2.0.so.0` on Linux (or `libSDL2-2.0.0.dylib` on macOS when testing the dynamic loader!) with `RTLD_NOW | RTLD_LOCAL`.
  - Resolves `SDL_GetVersion` first and enforces `>= 2.0.14`, then resolves every required function pointer with typed signatures and `dlerror()` checks.
  - Emits **three distinct, actionable diagnostics**: (1) missing SDL2 shared library (`sudo apt install libsdl2-2.0-0`), (2) incompatible SDL2 version (`< 2.0.14`), and (3) missing required symbol!
  - Graceful fallback: if hardware-accelerated renderer fails, falls back cleanly to software renderer (`SDL_RENDERER_SOFTWARE`); if audio init fails, continues silently without failing launch!
  - `make test-linux-ui` MUST push at least one synthetic event through SDL's event queue via the **dynamic `dlopen` loader** on macOS so `bs_sdl2_loader.c`'s `dlopen` path is actively executed and verified!

### 2.3 Authentic 90's-Era Lunduke OS Chrome, Bitmap Font & Input Ownership (`src/linux/bs_font8x16.h`, `src/linux/bs_retro_ui.h/.c`, `src/linux/bs_linux_main.c`)
- **Theme enum extension (`include/bs_controller_core.h`, `src/ui_core/bs_controller_core.c`):**
  - Append **`BS_THEME_TEAL_95 = 3`** (`#008080` classic 90's desktop teal), preserving existing `0` (Classic Green), `1` (Deep Navy), `2` (Warm Slate); update setter and INI parser/serializer + add round-trip unit test in `tests/test_win32_core.c`!
- **90's Beveled 3D Look & Feel (Motif / Win95 / CDE classic desktop):**
  - Classic `#C0C0C0` beveled gray chrome (`#FFFFFF` / `#DFDFDF` top-left highlight, `#808080` / `#404040` bottom-right shadow, `#000080` classic navy active title & menu selection bars, crisp embossed disabled states).
  - Built-in crisp **8×16 IBM VGA bitmap font** (`0x20..0x7E` ASCII + suit/star glyphs) — zero FreeType / `SDL2_ttf` / external font files.
  - Top **Menu Bar (`24px`)** (`Game`, dynamic `Options` with `[x]`/`(*)` indicators, `View` with all 7 decks + 4 themes including `95 Desktop Teal` + `Sound Effects`, `Help` → `About`), **Beveled 3D Toolbar (`34px`)** (`New`, `Restart`, `Deal`, `Undo`, `Redo`, `Hint`, `Games...`, `Stats`), **Board Area** (shared exact rect between paint & hit-test), and **Recessed 3D Status Bar (`24px`)** (Status/Hint, Score [hidden when `SCORE_HIDDEN`], Elapsed Time, Seed `#`).
- **Strict Overlay Input Ownership & Main-Thread Autoplay Discipline:**
  - Topmost overlay (dropdown menu or modal dialog) **always** owns keyboard and mouse events first; a click or key that dismisses a menu/dialog is **consumed** and NEVER leaks through to the board beneath.
  - Entering any overlay or losing window focus (`SDL_WINDOWEVENT_FOCUS_LOST`) immediately calls `bs_ctrl_on_capture_lost()` to cancel active board drags/presses cleanly.
  - Captured drags translate window coordinates into board-local coordinates cleanly even when the pointer moves outside the board rect!
  - Modals support `Tab` / `Shift+Tab` focus cycling, live text entry (`SDL_TEXTINPUT` + Backspace), `Enter` confirm, `Esc` dismiss, restoring board focus on dismissal.
  - Autoplay stays strictly on the main thread using `bs_controller_core`'s monotonic `timer_id` + `SDL_GetPerformanceCounter` polling (`60ms` interval, disarming before dispatch); outcome Win/Game-Over prompts are **deferred while another modal is open** and shown upon closing the outermost modal; option changes reuse `bs_controller_core`'s confirmation/redeal semantics cleanly.
- **XDG Atomic INI Persistence (`bs_linux_main.c`):**
  - Honors **absolute** `$XDG_CONFIG_HOME` (ignoring empty or relative paths per XDG Base Directory spec) with fallback `$HOME/.config/bettersolitaire/BetterSolitaire.ini`.
  - Creates parent directory (`0700`), writes to a private unique sibling temp file (`O_CREAT | O_EXCL | O_WRONLY`, mode `0600`), loops on short writes & `EINTR`, calls `fsync(fd)` and checks `close(fd)`, atomically replaces via `rename(tmp, target)`, then `fsync`s the containing directory (preserving old INI on any pre-rename failure, surfacing diagnostic on save/durability error).
  - Test both a Teal-theme round-trip AND a simulated failed save (e.g., unwritable/read-only directory) preserving an existing INI in a temporary config directory!

### 2.4 Portable Devuan / Lunduke OS Package (`Makefile` targets `test-png`, `test-linux-ui`, `linux`, `test-linux`, `linux-native`)
- Isolate cross-compiled Linux objects (`build/linux_x64/`) from native Linux/macOS objects (`build/linux_native/` / `build/linux_mac/`) and preserve `-DBS_HAVE_EMBEDDED_SHIM=1 -DBS_FORCE_EMBEDDED_SHIM=1`.
- Builds `build/linux-dist/BetterSolitaire/` and `build/BetterSolitaire-linux-x86_64.tar.gz` containing **exact 502 files**:
  - `BetterSolitaire` (`x86_64` ELF executable, mode `0755`)
  - `BetterSolitaire.desktop` (valid freedesktop entry with installable `Exec` & `Icon` guidance)
  - `BetterSolitaire.png` (`256×256` icon from `anglo_poker/spade_1.png`)
  - `README-DEVUAN.txt` (Devuan / Lunduke OS run instructions, desktop icon install snippet, and `make linux-native` build deps: `build-essential libsdl2-dev`, plus `python3 librsvg2-bin` if regenerating decks from SVG)
  - `games/` (`92` `.scm` files: 91 playable + `api.scm`)
  - `decks/` (`385` PNGs + `7` `deck.json`)
  - `Licenses/` (`14` files)

---

## 3. Definition of Done & Acceptance Gates (Phase 4)
- **Outcome:** Authentic 90's-era Devuan / Lunduke OS Linux edition of BetterSolitaire packaged as a portable `x86_64` tarball (`BetterSolitaire-linux-x86_64.tar.gz`) + native `make linux-native` support, functionally & visually verified via macOS SDL2 (including the `dlopen` wrapper!) and strictly audited at the ELF/tarball level, with zero regressions in Phases 0–3.
- **Accountable Owner:** Chief of Staff (supervised by **Sol 6.2 High**).
- **Acceptance Authority:** Independent code & evidence review by **Opus 5.5 High** (`claude`), plus Chief visual inspection of all 90's-chrome rendered screenshots (`klondike_90s.png`, `freecell_90s.png`, `picker_90s.png`, `klondike_teal_4color_90s.png`).
- **Hard Acceptance Checks:**
  1. **Zero regressions:** `make test-all`, `make test-layout`, `make app && make test-app`, `make test-win32-core`, and `make win32 && make test-win32` all pass 100%.
  2. **Pure-C PNG Decoder Suite (`make test-png`):** Normal + ASan/UBSan builds decode all **385 deck PNGs** matching Python/zlib reference RGBA bit-for-bit, pass all DEFLATE block (0/1/2), filter (0..4), overlapping back-ref, degenerate Huffman, and malformed/truncation/CRC/Adler-32 checks.
  3. **SDL 2.0.14 ABI & 90's UI Verification (`make test-linux-ui`):**
     - `tests/test_sdl2_abi.c` passes exact `sizeof` and `offsetof` assertions against real `<SDL2/SDL.h>`.
     - Runs the **exact `src/linux/*.c` frontend** natively on macOS (normal + ASan/UBSan, `-std=c11 -Wall -Wextra -Werror`) using the **dynamic `dlopen` SDL2 loader** (`libSDL2-2.0.0.dylib`) pushing real SDL events through SDL's queue!
     - Exercises and asserts: 90's menu dropdowns & toolbar clicks, overlay input capture (dismissing click/key never leaks to board, `Tab`/`Shift+Tab`, text input, `Enter`/`Esc`, focus loss cancelling capture), captured drag outside board bounds, Klondike/FreeCell/Spider/Treize/Fourteen gameplay, Teal theme (`3`) + XDG temp-dir INI round-trip + failed-save preservation of existing INI, zero real user config writes, zero audio device opens in smoke mode, and writes crisp visually inspected screenshots (`klondike_90s.png`, `freecell_90s.png`, `picker_90s.png`, `klondike_teal_4color_90s.png`).
  4. **Cross-Compiled `x86_64-linux-gnu.2.31` ELF & 502-File Tarball Audit (`make linux && make test-linux`):**
     - Zero warnings under `zig cc -target x86_64-linux-gnu.2.31 -std=c11 -Wall -Wextra -Werror`.
     - `tests/check_linux_elf.py` verifies `ELF64 x86-64`, `PT_INTERP`, `DT_NEEDED` allowlist (`libc.so.6`, `libm.so.6`, `libdl.so.2`, `libpthread.so.0` ONLY), zero `RPATH`/`RUNPATH`, `DT_VERNEED` rejecting private or `> GLIBC_2.31` symbols, and zero `/Users/` or `/opt/homebrew/` path strings.
     - Verifies exact **502-file** content parity between `build/linux-dist/BetterSolitaire/` and `build/BetterSolitaire-linux-x86_64.tar.gz` plus executable mode `0755` on `BetterSolitaire`.
     - Also verifies `scripts/build_decks.py` uses `from __future__ import annotations` for Python 3.9 compatibility on Chimaera.
  5. **Phase 4 Report (`docs/PHASE4-REPORT.md`):** Documents all verified results AND explicitly tracks the pending **x86-64 Linux (glibc 2.31 / SDL 2.0.14) headless run + Devuan / Lunduke OS desktop runtime checklist**.
