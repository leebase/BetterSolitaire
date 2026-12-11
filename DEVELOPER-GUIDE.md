# BetterSolitaire Developer Guide

This guide explains BetterSolitaire's layered architecture, build system, cross-compilation workflow, verification suite, and how to extend the engine, decks, themes, or platform frontends.

For the deep dive into how **s7 Scheme 11.9** executes unmodified GNOME AisleRiot `.scm` game scripts (and how the **GNU Guile 3.0** differential regression oracle works), see [SCHEME-ENGINE.md](SCHEME-ENGINE.md).

---

## 1. Architecture Overview

BetterSolitaire enforces a strict separation between **game rules**, **headless C11 engine**, **platform-independent UI/controller core**, and **thin OS-native frontends**:

```
┌─────────────────────────────────────────────────────────────────────────┐
│                    Unchanged Upstream Rules & Art                       │
│   upstream/aisleriot/games/*.scm (91 games + api.scm, GPL-3.0-or-later) │
│   upstream/aisleriot/cards/*.svg (rasterized at build time to 385 PNGs) │
└───────────────────────────────┬─────────────────────────────────────────┘
                                │ loaded verbatim (MANIFEST.sha256 locked)
┌───────────────────────────────▼─────────────────────────────────────────┐
│             Headless C11 Engine (include/bs_engine.h, src/engine/)      │
│  • SplitMix64 PRNG (bs_rng.c) — identical seeded shuffles on all OSes  │
│  • s7 Scheme 11.9 backend (bs_backend_s7.c + s7_guile_shim.scm)         │
│  • Permanent GNU Guile 3.0 oracle backend (bs_backend_guile.c, dev/CI) │
└───────────────────────────────┬─────────────────────────────────────────┘
                                │ pure C11 value structs
┌───────────────────────────────▼─────────────────────────────────────────┐
│              Shared Pure-C11 UI Core (src/ui_core/, include/)           │
│  • bs_layout.c          — slot geometry, hit-testing, keyboard focus    │
│  • bs_catalog.c         — canonical 91-game catalog & display names     │
│  • bs_controller_core.c — gestures, autoplay timers, stats, INI store   │
│  • bs_png.c             — zero-dependency RGBA8 PNG/DEFLATE codec       │
└───────┬───────────────────────┬────────────────────────────────┬────────┘
        │                       │                                │
┌───────▼────────┐     ┌────────▼────────┐          ┌────────────▼────────────┐
│  macOS AppKit  │     │ Windows Win32   │          │ Lunduke OS / Devuan     │
│  src/macos/    │     │ src/win32/      │          │ Linux (src/linux/)      │
│  Obj-C/AppKit  │     │ C11 Win32+GDI+  │          │ 90's Beveled Chrome +   │
│  CoreGraphics  │     │ PE32+ x86_64    │          │ 8x16 VGA Font + dlopen  │
│  arm64 Mach-O  │     │ zig cc cross    │          │ SDL2 (x86_64 ELF64)     │
└────────────────┘     └─────────────────┘          └─────────────────────────┘
```

### Repository Layout

| Path | Role | License |
|---|---|---|
| `include/` | Public C11 headers (`bs_engine.h`, `bs_layout.h`, `bs_catalog.h`, `bs_controller_core.h`, `bs_png.h`) | Apache-2.0 |
| `src/engine/` | Headless engine (`bs_engine.c`, `bs_rng.c`, `bs_backend_s7.c`, `bs_backend_guile.c`) | Apache-2.0 |
| `src/scheme/` | Guile-to-s7 compatibility shim (`s7_guile_shim.scm`, embedded as a C byte array at build time) | Apache-2.0 |
| `src/ui_core/` | Shared layout, catalog, controller/gesture/stats/INI core, and zero-dependency PNG decoder/encoder | Apache-2.0 |
| `src/macos/` | Native Objective-C / AppKit + CoreGraphics frontend & PCM WAV audio engine | Apache-2.0 |
| `src/win32/` | Native C11 Win32 + GDI+ C flat API frontend & custom dialogs | Apache-2.0 |
| `src/linux/` | Authentic 90's beveled-chrome Linux frontend (`bs_retro_ui.c`, `bs_linux_main.c`), built-in 8×16 bitmap font (`bs_font8x16.h`), ABI-pinned SDL 2.0.14 loader (`bs_sdl2_loader.c`), `.desktop`, and `README-DEVUAN.txt` | Apache-2.0 |
| `scripts/` | Build-time tooling (`gen_catalog.py`, `gen_embedded_shim.py`, `build_decks.py`, `build_win32_ico.py`) | Apache-2.0 |
| `tests/` | Oracle runner, host invariants, layout/controller/PNG/SDL2-ABI test binaries, PE32+ & ELF64 auditors | Apache-2.0 |
| `third_party/s7/` | Vendored s7 Scheme 11.9 (`s7.c`, `s7.h`, `LICENSE`, `UPSTREAM.md`) | 0BSD |
| `upstream/aisleriot/` | Verbatim GNOME AisleRiot `.scm` scripts, SVG decks, C reference files, and `MANIFEST.sha256` (**never edit**) | GPL-3.0-or-later et al. |

---

## 2. Build Prerequisites

### On macOS (builds all three platforms + runs full oracle & sanitizers)
- Xcode Command Line Tools (`clang`, `make`, `python3`)
- [Homebrew](https://brew.sh/) packages:
  ```bash
  brew install guile librsvg sdl2 zig
  ```
  - `guile` (`3.0.x`): permanent differential regression oracle (`make test-oracle`)
  - `librsvg`: SVG-to-PNG deck rasterizer (`rsvg-convert`)
  - `sdl2`: headers & dylib for macOS `test-linux-ui` ABI parity + `dlopen` smoke tests
  - `zig`: zero-sysroot C11 cross-compiler for Windows (`x86_64-windows-gnu`) and Linux (`x86_64-linux-gnu.2.31`)

### Directly on The Lunduke Computer Operating System / Devuan Linux (native build)
```bash
sudo apt install build-essential libsdl2-dev
# Required if rasterizing decks from upstream SVGs on a clean checkout:
sudo apt install python3 librsvg2-bin
```
*(Tested for Python 3.9+ syntax compatibility so Devuan Chimaera works out of the box.)*

---

## 3. Building Each Target

All original C code builds with `-std=c11 -Wall -Wextra -Werror` and **zero compiler warnings**. Vendored `third_party/s7/s7.c` compiles in its own translation unit (`-DWITH_C_LOADER=0 -DWITH_SYSTEM_EXTRAS=0`) with isolated object directories per target (`build/objs/`, `build/app/`, `build/win32/`, `build/linux_x64/`, `build/linux_mac/`, `build/linux_native/`).

| Command | Output | Notes |
|---|---|---|
| `make app` | `build/BetterSolitaire.app` | Native macOS `arm64` AppKit bundle, `-DBS_FORCE_EMBEDDED_SHIM=1`, zero non-system dylibs |
| `make win32` | `build/win32-dist/BetterSolitaire/BetterSolitaire.exe` + `build/BetterSolitaire-win64.zip` | Cross-compiled via `zig cc -target x86_64-windows-gnu` (PE32+ Subsystem=2 GUI, 501 files) |
| `make linux` | `build/linux-dist/BetterSolitaire/BetterSolitaire` + `build/BetterSolitaire-linux-x86_64.tar.gz` | Cross-compiled via `zig cc -target x86_64-linux-gnu.2.31` (ELF64, `BS_SDL2_DYNAMIC=1`, reproducible root-owned 502-file tarball) |
| `make linux-native` | `build/linux_native/BetterSolitaire` | Native host C compiler (`cc`) directly linking `pkg-config sdl2` (`BS_SDL2_DYNAMIC=0`) for Devuan / Lunduke OS |
| `make decks` | `build/decks/<deck>/*.png` + `deck.json` | Uniform-viewport rasterization of all 7 decks × 55 cards = 385 PNGs |

---

## 4. Verification & Audit Suite

Run individual gates or the entire cross-platform verification pipeline:

```bash
make test-manifest     # Verifies all 168 files in upstream/aisleriot/ against MANIFEST.sha256
make test-all          # Phase 0: manifest, 14 host invariants, 91-game Guile vs s7 oracle (273 sessions),
                       #          GC stress, ASan/UBSan, macOS leaks (0 bytes), Win32 console PE check
make test-layout       # Pure-C layout, hit-testing, 91-game viewport bounds, keyboard focus nav (normal + ASan/UBSan)
make test-app          # macOS otool -L audit, isolated /tmp bundle check (athena), live AppKit smoke tests
make test-win32-core   # Shared controller/gesture/timer/stats/INI core + 200k INI & 18k gesture fuzz (normal + ASan/UBSan)
make test-win32        # PE32+ GUI/import/delay-load/path-leak audit + 501-file dist/ZIP parity
make test-png          # Pure-C RGBA8 PNG decoder/encoder (normal + ASan/UBSan): 385/385 deck bit-exact match
                       #          vs Python/zlib, DEFLATE block types 0/1/2, filters 0..4, malformed/security tests
make test-linux-ui     # SDL 2.0.14 sizeof/offsetof ABI parity against <SDL2/SDL.h> + dlopen synthetic event test +
                       #          headless SDL_VIDEODRIVER=x11 normal & ASan/UBSan 90's UI smoke tests (writes=0, audio=0)
make test-linux        # ELF64 PT_INTERP / DT_NEEDED allowlist / DT_VERNEED <= GLIBC_2.31 / zero RPATH / zero path leaks +
                       #          reproducible root-owned 502-file tarball audit + Python 3.9 build_decks.py check
```

---

## 5. Deep Technical Highlights

### 5.1 Zero-Dependency Pure-C PNG Codec (`src/ui_core/bs_png.c`)
To keep the Lunduke OS / Devuan binary completely free of `libpng`, `zlib`, and `SDL2_image`, `bs_png.c` implements a self-contained RFC 1950/1951/2083 non-interlaced RGBA8 PNG decoder and stored-DEFLATE PNG writer in ~940 lines of C11:
- Handles ancillary chunks (such as `bKGD`, present in all 385 deck PNGs) and concatenates multiple consecutive `IDAT` chunks (341 of 385 deck PNGs split zlib across multiple `IDAT`s).
- Validates CRC-32 on every chunk and Adler-32 on the inflated stream; enforces overflow-checked dimension caps (`<= 4096`), compressed input caps (`<= 64 MiB`), and exact inflated byte counts `(w * 4 + 1) * h`.
- Rejects oversubscribed/incomplete Huffman trees, invalid code-length repeats, out-of-range back-reference distances, non-consecutive `IDAT`s, unknown critical chunks, and truncated streams.

### 5.2 ABI-Pinned SDL 2.0.14 Dynamic Loader (`src/linux/bs_sdl2_loader.{h,c}`)
Rather than linking against a build-host `libSDL2` soname or requiring post-2.0.14 symbols:
- In cross-compiled distribution mode (`BS_SDL2_DYNAMIC=1`), `bs_sdl2_loader.c` opens `libSDL2-2.0.so.0` via `dlopen(..., RTLD_NOW | RTLD_LOCAL)`, verifies `SDL_GetVersion >= 2.0.14` (Devuan Chimaera baseline), and resolves only SDL 2.0.14-compatible symbols (using `SDL_GetPerformanceCounter` instead of `SDL_GetTicks64`, integer wheel deltas, and `SDL_PIXELFORMAT_RGBA32`).
- Compile-time `_Static_assert` checks and `tests/test_sdl2_abi.c` verify `sizeof`, `offsetof`, and constant parity against real `<SDL2/SDL.h>`.
- Headless `--smoke-test` initializes only `SDL_INIT_EVENTS | SDL_INIT_TIMER` (never `SDL_INIT_VIDEO`), verified by running under `SDL_VIDEODRIVER=x11` on macOS where video initialization fails deterministically.

### 5.3 Linux 90's Chrome, Overlay Ownership & XDG Atomic Persistence (`src/linux/`)
- **Built-in 8×16 VGA Bitmap Font (`bs_font8x16.h`):** Hand-encoded printable ASCII (`0x20..0x7E`) plus suit/star/UI glyphs — zero external fonts or FreeType.
- **Strict Overlay Input Ownership (`bs_retro_ui.c`):** Open modals and dropdown menus capture input before the board, call `bs_ctrl_on_capture_lost()` on overlay entry or window focus loss, consume dismissing mouse/keyboard events cleanly, and defer win/game-over prompts until overlays close.
- **Atomic XDG Persistence (`bs_linux_main.c`):** Honors absolute `$XDG_CONFIG_HOME` (falling back to `$HOME/.config/bettersolitaire/BetterSolitaire.ini`), creates config dir `0700`, writes to an exclusive sibling temp file (`O_CREAT | O_EXCL | O_WRONLY`, `0600`) with `EINTR`/short-write loops, checks `fsync(fd)` and `close(fd)`, atomically `rename()`s, and `fsync()`s the parent directory.

### 5.4 Uniform-Viewport Card Deck Pipeline (`scripts/build_decks.py`)
AisleRiot's SVG decks contain 55 card elements inside heterogeneous SVG coordinate spaces. `scripts/build_decks.py` extracts each deck's exact card bounding grid (`viewBox` + uniform cell aspect ratio) and rasterizes every card via `rsvg-convert` into uniform RGBA8 PNGs plus a `deck.json` manifest — guaranteeing crisp, unstretched cards with zero runtime SVG parser overhead.

---

## 6. Extending BetterSolitaire

- **Adding a new card deck:** Add its SVG metadata entry to `DECK_SPECS` in `scripts/build_decks.py` (verifying its `upstream/aisleriot/cards/README.*` license and bundling the corresponding license text), run `make decks`, and register the deck ID in the frontend View menus (`bs_macos`, `bs_win32`, `bs_retro_ui`).
- **Adding a new felt theme:** Append a new enum value to `bs_felt_theme_t` in `include/bs_controller_core.h` (preserving existing integer IDs for INI backwards compatibility), update `bs_controller_core.c` bounds/serialization, add an INI round-trip assertion in `tests/test_win32_core.c`, and wire the color into the frontends.
- **Adding a new platform frontend:** Link `libbettersolitaire` + `src/ui_core/{bs_layout,bs_catalog,bs_controller_core}.c` (and optionally `bs_png.c`), drive the controller callbacks (`bs_ctrl_on_mouse_*`, `bs_ctrl_on_key`, `bs_ctrl_on_timer`), and implement a headless `--smoke-test` mode so CI can verify your frontend without manual clicking.
- **Never edit `upstream/aisleriot/`:** Any compatibility gap for a game belongs in `src/scheme/s7_guile_shim.scm` or `src/engine/`, never as a patch to an upstream `.scm` file.
