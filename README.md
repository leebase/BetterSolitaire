# BetterSolitaire

A native, fast, ad-free desktop solitaire collection built by liberating GNOME AisleRiot's **91 playable Scheme-defined solitaire games** onto a portable, UI-free C11 engine (`s7` Scheme + permanent GNU Guile 3.0 regression oracle) with thin native frontends for **macOS (AppKit)**, **Windows (Win32 + GDI+)**, and **Devuan / Lunduke OS Linux (90's-era beveled chrome + SDL2)** — all built cleanly on macOS.

## Quick Start (macOS)
```bash
make app
open build/BetterSolitaire.app
```

## Quick Start (Windows x86_64, cross-compiled on macOS via `zig cc`)
```bash
make win32
# Copy build/BetterSolitaire-win64.zip to Windows, unzip, and run BetterSolitaire.exe
```

## Quick Start (Devuan / Lunduke OS Linux x86_64)
Cross-compiled on macOS via `zig cc -target x86_64-linux-gnu.2.31`:
```bash
make linux
# Copy build/BetterSolitaire-linux-x86_64.tar.gz to Devuan / Lunduke OS:
#   sudo apt install libsdl2-2.0-0
#   tar -xzf BetterSolitaire-linux-x86_64.tar.gz
#   ./BetterSolitaire/BetterSolitaire
```
Or build natively from source directly on Devuan / Lunduke OS (`sudo apt install build-essential libsdl2-dev`):
```bash
make linux-native
```

## Full Verification Suite
```bash
make test-all          # Phase 0: 168/168 upstream manifest, 14 host invariants, 91-game Guile vs s7 oracle, GC stress, ASan/UBSan, leaks, Win32 PE
make test-layout       # Pure-C layout, hit-testing, 91-game viewport bounds, keyboard focus nav (normal + ASan/UBSan)
make test-app          # macOS BetterSolitaire.app dylib audit, isolated /tmp bundle check, live AppKit smoke suite
make test-win32-core   # Pure-C Win32/Linux controller core, gestures, timers, stats, INI persistence (normal + ASan/UBSan)
make test-win32        # Win32 PE32+ GUI/import/path-leak audit + 501-file dist/ZIP parity check
make test-png          # Zero-dependency pure-C PNG decoder/encoder (normal + ASan/UBSan, 385/385 deck PNG bit-exact parity)
make test-linux-ui     # SDL 2.0.14 ABI parity + headless (SDL_VIDEODRIVER=x11) dlopen 90's UI smoke suite (normal + ASan/UBSan)
make test-linux        # Linux ELF64 glibc <= 2.31 / DT_NEEDED / DT_VERNEED / path-leak + reproducible 502-file tarball audit
```

## Architecture
- **`upstream/aisleriot/`**: Verbatim, unmodified upstream GNOME AisleRiot `.scm` game scripts (91 playable games per `games/meson.build` + `api.scm`, `card-monkey.scm`, `template.scm`), SVG card decks, pinned C reference files, and license files (commit `51e1d770ceddfa7ee0fd775f7d59bbe4858ab87a`, SHA-256 verified via `MANIFEST.sha256`).
- **`src/engine/` & `third_party/s7/`**: Pure C11 headless engine (`libbettersolitaire`) with deterministic SplitMix64 PRNG, embedded `s7 11.9` (0BSD) + Guile compatibility shim, and permanent `libguile-3.0` regression oracle.
- **`src/ui_core/`**: Platform-independent C11 board layout, hit-testing, keyboard focus navigation (`bs_layout.c`), 91-game catalog (`bs_catalog.c`), portable controller/gesture/stats/INI core (`bs_controller_core.c`), and zero-dependency pure-C RGBA8 PNG decoder/encoder (`bs_png.c`).
- **`src/macos/`**: Native Objective-C / AppKit + CoreGraphics frontend (`BetterSolitaire.app`) with 7 uniform Retina card decks (`Anglo Poker`, `Simplistic`, `Tango Nuevo`, `Minimum`, `Minimum Dark`, `Neoclassical`, `Neoclassical 4-Color`), 3 felt themes, searchable 91-game picker with favorites & stats, keyboard navigation, synthesized PCM sound effects, and zero non-system dylibs.
- **`src/win32/`**: Native C11 Win32 + GDI+ frontend (`BetterSolitaire.exe`, x86_64 PE32+ GUI subsystem) cross-compiled via `zig cc -target x86_64-windows-gnu` with standard Windows system DLLs only, supporting all 4 felt themes (including `95 Desktop Teal`).
- **`src/linux/`**: Authentic 90's-era beveled-chrome Linux frontend (`BetterSolitaire`, x86_64 ELF64 targeting Devuan / Lunduke OS, glibc `<= 2.31`) with built-in 8×16 IBM VGA bitmap font, ABI-pinned dynamic `libSDL2-2.0.so.0` loader (`>= 2.0.14`, zero `SDL_image`/`SDL_ttf`/`libpng`/`zlib` or `systemd` dependencies), XDG atomic INI persistence, and `95 Desktop Teal` (`#008080`) felt theme.

## Documentation & Phase Reports
- [docs/ROADMAP.md](docs/ROADMAP.md) — Completed Phase 0–4 roadmap
- [docs/ENGINE-CONTRACT.md](docs/ENGINE-CONTRACT.md) — C11 headless engine ABI & upstream semantic invariants
- [docs/LICENSE-AUDIT.md](docs/LICENSE-AUDIT.md) — Complete license & provenance audit
- [docs/PHASE0-REPORT.md](docs/PHASE0-REPORT.md) — Phase 0: Headless engine, Guile oracle & 91/91 `s7` compatibility gate
- [docs/PHASE1-REPORT.md](docs/PHASE1-REPORT.md) — Phase 1: Native macOS AppKit app & uniform deck pipeline
- [docs/PHASE2-REPORT.md](docs/PHASE2-REPORT.md) — Phase 2: UX polish, keyboard nav, stats/favorites, sound & 7 decks
- [docs/PHASE3-REPORT.md](docs/PHASE3-REPORT.md) — Phase 3: Native Win32 frontend, PE32+ audit & pending Windows runtime checklist
- [docs/PHASE4-REPORT.md](docs/PHASE4-REPORT.md) — Phase 4: Devuan / Lunduke OS 90's-era Linux frontend, ELF64/tarball audit & pending Linux runtime checklist

## License
Distributed under the **GNU General Public License v3.0 or later** (`GPL-3.0-or-later`), preserving upstream AisleRiot licensing, `s7` (0BSD), and per-deck attributions. See `LICENSE` and `docs/LICENSE-AUDIT.md`.
