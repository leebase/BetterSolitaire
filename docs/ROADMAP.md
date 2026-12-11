# BetterSolitaire Project Roadmap

**Primary Target:** Native macOS desktop application (`BetterSolitaire.app`, Apple Silicon `arm64`).  
**Additional Targets:** Native Windows desktop application (`BetterSolitaire.exe`, x86_64 PE32+ GUI) and Devuan / Lunduke OS 90's-era Linux desktop application (`BetterSolitaire`, x86_64 ELF64, glibc `<= 2.31`) — both cross-compiled on macOS via `zig cc`, plus native Linux source build (`make linux-native`).  
**Core Principle:** Preserve upstream GNOME AisleRiot's 91 playable `.scm` solitaire games unmodified on top of a clean, portable headless C11 engine verified continuously against a permanent GNU Guile 3.0 regression oracle.

## Phase 0 — Headless Engine, Guile Oracle & s7 Compatibility Gate *(COMPLETED & ACCEPTED — `525636b`)*
- Vendored `s7 11.9` (0BSD) + Guile compatibility shim (`src/scheme/s7_guile_shim.scm`).
- UI-free C11 headless engine (`libbettersolitaire`) with shared deterministic SplitMix64 PRNG.
- Permanent GNU Guile 3.0.12 regression oracle backend (`bs_backend_guile`).
- Differential verification across all 91 playable games (`273/273` seeded sessions, `3,459` actions, `0` diffs), `14/14` independent host invariants, ASan/UBSan, `leaks` (0 bytes), GC stress, and `zig cc` Windows PE check.

## Phase 1 — Native macOS App (AppKit) + Flagship Playability *(COMPLETED & ACCEPTED — `33b4d5b`)*
- Thin native macOS frontend (Objective-C/AppKit + CoreGraphics) linked against `libbettersolitaire_app.a` (`-DBS_FORCE_EMBEDDED_SHIM=1`, zero non-system dylibs).
- Pure-C board layout & hit-testing (`bs_layout.c`) verified across all 91 games (including `fourteen` off-board deck, `klondike` draw-3, `ten-across` custom spacing, `golf` horizontal fan, `treize` same-pile pairing).
- Uniform-viewport build-time Retina deck rasterizer (initial 4 decks) and standalone `BetterSolitaire.app` bundle verified from isolated `/tmp`.

## Phase 2 — Full-Catalog UX Polish & Desktop Quality *(COMPLETED & ACCEPTED — `fc94d2d`)*
- Full keyboard navigation (`bs_layout_nav_move`, `Return`/`Space`/`Shift+Return`/`Esc`, Treize same-pile keyboard pairing, focus revalidation across resizes & mutations).
- Rich per-game statistics (`BSStatsStore` with decoupled `scoredDealId`, streaks, best time, once-per-deal win freeze, Statistics panel `Cmd+I`) and Favorites / segmented 91-game Game Picker (`Cmd+G`).
- Expanded card catalog to **7 uniform decks (385 PNGs)** adding `neoclassical`, `neoclassical_4_color` (4-color deck), and `minimum_dark` (dark mode), plus toggleable synthesized PCM WAV sound effects.

## Phase 3 — Native Win32 Frontend (`BetterSolitaire.exe`) *(COMPLETED & ACCEPTED — `aa1e982`)*
- Pure-C11 OS-independent controller/gesture/stats/INI core (`bs_controller_core.c`) verified natively on macOS (normal + ASan/UBSan, 200k INI fuzz + 18k gesture/key/timer fuzz).
- Thin native Win32 + GDI+ C flat API shell (`src/win32/*`) cross-compiled on macOS via `zig cc -target x86_64-windows-gnu` (`Subsystem=2` Windows GUI, standard Windows system DLLs only, 0 delay-load imports, 0 leaked host paths).
- Portable Windows package `build/win32-dist/BetterSolitaire/` and `build/BetterSolitaire-win64.zip` (501 verified files). *(Note: live interactive GUI execution on a Windows host remains an explicit environmental verification item in `docs/PHASE3-REPORT.md`.)*

## Phase 4 — Devuan / Lunduke OS 90's-Era Linux Frontend (`BetterSolitaire` x86_64 ELF) *(COMPLETED & ACCEPTED — `25fc1fa`)*
- Zero-dependency pure-C11 RGBA8 PNG decoder/encoder (`bs_png.c`, `385/385` deck PNGs bit-exact vs Python/`zlib`, normal + ASan/UBSan + malformed fuzz).
- ABI-pinned SDL 2.0.14 dynamic loader (`dlopen("libSDL2-2.0.so.0", RTLD_NOW | RTLD_LOCAL)`, `SDL_GetVersion >= 2.0.14`, zero `SDL_image`/`SDL_ttf`/`libpng`/`zlib` or `systemd` dependencies, plus `make linux-native` direct-link option).
- Authentic 90's-era beveled `#C0C0C0`/`#000080` chrome, built-in 8×16 IBM VGA bitmap font (`bs_font8x16.h`), `95 Desktop Teal` (`#008080`, `BS_THEME_TEAL_95 = 3`) theme across Linux & Win32, strict overlay input ownership, main-thread `SDL_GetPerformanceCounter` autoplay, XDG atomic INI persistence, and true headless (`SDL_INIT_EVENTS` / `SDL_VIDEODRIVER=x11`) smoke suite.
- Cross-compiled via `zig cc -target x86_64-linux-gnu.2.31` with ELF64 audit (`DT_NEEDED` = `{libc,libm,libdl,libpthread}`, `DT_VERNEED <= GLIBC_2.31` [max `2.29`], 0 `RPATH`/`RUNPATH`, 0 host path leaks) and deterministic root-owned 502-file tarball `build/BetterSolitaire-linux-x86_64.tar.gz`. *(Note: live `x86_64` Devuan / Lunduke OS runtime verification remains an explicit environmental item in `docs/PHASE4-REPORT.md`.)*
