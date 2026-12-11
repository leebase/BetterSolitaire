# BetterSolitaire

**All 91 GNOME AisleRiot solitaire games — liberated from GTK and GNU Guile onto a fast, ad-free, portable C11 engine with native frontends for The Lunduke Computer Operating System (Devuan Linux), macOS, and Windows.**

BetterSolitaire runs GNOME AisleRiot's **91 playable `.scm` game scripts completely unmodified** (`24,503` lines of Scheme, SHA-256 verified) using an embedded **s7 Scheme** interpreter verified against **GNU Guile 3.0** as a permanent differential regression oracle — with **zero lines of GTK or GNOME UI code**.

---

## Screenshots

### Linux — Built for *The Lunduke Computer Operating System* (Devuan / 90's-Era Chrome)
*Unofficial community build targeting The Lunduke Computer Operating System (Devuan-based, `systemd`-free, classic 1990s desktop look and feel; not affiliated with or officially endorsed by The Lunduke Journal).*

| Classic Emerald Felt & Beveled 90's Chrome | 95 Desktop Teal (`#008080`) & 4-Color Deck |
|---|---|
| ![Klondike on BetterSolitaire Linux 90's Edition](docs/images/lunduke-linux-klondike-90s.png) | ![Klondike with 95 Desktop Teal and 4-Color Deck](docs/images/lunduke-linux-teal-4color.png) |

| Classic 90's 91-Game Picker Modal | macOS Native AppKit Edition |
|---|---|
| ![90's Game Picker Dialog](docs/images/lunduke-linux-game-picker.png) | ![Klondike on BetterSolitaire macOS AppKit](docs/images/macos-klondike.png) |

---

## Why BetterSolitaire Exists

GNOME AisleRiot has arguably the best catalog of solitaire games ever written — Klondike, FreeCell, Spider, Yukon, Canfield, Forty Thieves, Golf, Pyramid/Treize, Baker's Game, Seahaven, and 81 more — but its implementation has historically been tied to GTK and GNU Guile.

BetterSolitaire separates the two cleanly:
- **Unchanged Game Rules (`upstream/aisleriot/games/*.scm`):** All 91 AisleRiot games run verbatim with zero edits to the Scheme files.
- **Portable C11 Engine (`src/engine/` + `third_party/s7/`):** Runs every game on embedded **s7 Scheme 11.9** (0BSD) through a compact 174-line Guile compatibility shim, continuously regression-tested against **GNU Guile 3.0** across all 91 games (`273/273` seeded sessions, `3,459` actions, `0` behavioral diffs).
- **Three Thin Native Frontends:**
  - **Linux (`src/linux/`) — Designed for The Lunduke Computer Operating System & Devuan:** Authentic 1990s `#C0C0C0`/`#000080` beveled 3D chrome, built-in 8×16 IBM VGA bitmap font, zero-dependency pure-C PNG decoder, **`95 Desktop Teal` (`#008080`)** theme, XDG atomic INI storage, and dynamic `dlopen("libSDL2-2.0.so.0")` (`>= 2.0.14`, Devuan Chimaera baseline). **Zero `systemd`, zero GTK, zero GNOME, zero D-Bus, zero Guile, zero `SDL_image`, zero `SDL_ttf`, zero `libpng`/`zlib`.**
  - **macOS (`src/macos/`):** Native Objective-C / AppKit + CoreGraphics (`BetterSolitaire.app`) with Retina card rendering and zero non-system dylibs.
  - **Windows (`src/win32/`):** Native C11 Win32 + GDI+ (`BetterSolitaire.exe`, x86_64 PE32+ GUI) using standard Windows system DLLs only.

---

## Supported Platforms & Status

| Platform | Frontend | Runtime Dependencies | Build Output | Verification Status |
|---|---|---|---|---|
| **The Lunduke Computer Operating System / Devuan Linux (`x86_64`)** | Custom 90's beveled chrome + built-in 8×16 VGA font + pure-C PNG + SDL2 (`dlopen`) | `libc` (`<= GLIBC 2.31` cross-compile target; tested native GCC build `<= GLIBC 2.38` on `glibc 2.41`), `libm`, `libdl`, `libpthread`, `libSDL2-2.0.so.0` (`>= 2.0.14`) | `build/BetterSolitaire-linux-x86_64.tar.gz` (502 files) or native `make linux-native` | **Live `x86_64` desktop verified & independently accepted on LCOS 1.0.2** (Devuan Excalibur, XLibre + XFCE 4.20, `libSDL2-2.0.so.0` `2.32.4`, `glibc` `2.41`) using a native GCC `x86_64` Linux build, plus macOS `SDL_INIT_EVENTS` + `dlopen` UI smoke, ASan/UBSan, ELF64 & tarball audits; **Devuan Chimaera (`glibc 2.31` floor), Wayland & native `make linux-native` on Devuan remain open** (see [PHASE4-REPORT.md](docs/PHASE4-REPORT.md)) |
| **macOS (`arm64`)** | Native AppKit + CoreGraphics | Apple system frameworks only | `build/BetterSolitaire.app` | Live AppKit smoke, isolated `/tmp` bundle, `otool -L`, ASan/UBSan & `leaks` (0 bytes) verified |
| **Windows (`x86_64`)** | Native Win32 + GDI+ | Standard Windows system DLLs only | `build/BetterSolitaire-win64.zip` (501 files) | Shared C11 controller/fuzz core (normal + ASan/UBSan) & PE32+ GUI/import audit passing; **live Windows host testing open** (see [PHASE3-REPORT.md](docs/PHASE3-REPORT.md)) |

### Live Lunduke OS 1.0.2 Desktop Verification Summary (2026-12-11 — Independently Accepted)

Verified live in a KVM/QEMU virtual machine running **The Lunduke Computer Operating System 1.0.2** (Devuan Excalibur, kernel `7.2.15-lunduke`, XLibre + XFCE 4.20, `libSDL2-2.0.so.0` `2.32.4`, `glibc` `2.41`) with a native GCC `x86_64` Linux build (importing symbol versions up to `GLIBC_2.38`, compatible with LCOS 1.0.2's `glibc 2.41`):

- **Desktop menu launch:** Installed `.desktop` entry and launched from `Software -> Games -> BetterSolitaire`.
- **Interactive gameplay:** Verified live mouse drag and keyboard gameplay in Klondike and FreeCell.
- **Game, deck, theme & Favorites switching:** Switched to `FreeCell` via `Select Game`, changed card deck to `Neoclassical (4-Color)`, changed felt theme to `95 Desktop Teal`, and toggled `★ Fav`.
- **Atomic XDG INI persistence:** Verified `~/.config/bettersolitaire/BetterSolitaire.ini` (`last_game`, `active_deck`, `felt_theme=3`, `[Favorites]`, `[Recent]`, `[Stats.freecell]`) persisted across both application restart and a full OS reboot.
- **Headless `--smoke-test`:** Verified `--smoke-test` from an independent working directory and from a non-ASCII install path confirming `/proc/self/exe` asset resolution.
- **Open / unverified in this pass:** Devuan Chimaera (`glibc 2.31` floor), Wayland sessions, and native `make linux-native` source builds directly on Devuan.

---

## Quick Start

### The Lunduke Computer Operating System / Devuan Linux (`x86_64`)
**From the portable tarball (cross-compiled via `make linux`):**
```bash
sudo apt install libsdl2-2.0-0
tar -xzf BetterSolitaire-linux-x86_64.tar.gz
./BetterSolitaire/BetterSolitaire
```
**Or build natively from source directly on Lunduke OS / Devuan:**
```bash
sudo apt install build-essential libsdl2-dev
make linux-native
./build/linux_native/BetterSolitaire
```
*(If regenerating card PNGs from upstream SVGs on a clean checkout, also install `python3` and `librsvg2-bin`.)*

### macOS (Apple Silicon)
```bash
make app
open build/BetterSolitaire.app
```

### Windows (`x86_64`, cross-compiled on macOS via `zig cc`)
```bash
make win32
# Copy build/BetterSolitaire-win64.zip to Windows, extract, and run BetterSolitaire.exe
```

---

## Documentation

| Document | Contents |
|---|---|
| [USER-GUIDE.md](USER-GUIDE.md) | Installation across Lunduke OS/Devuan, macOS, and Windows; gameplay, keyboard navigation, 91-game picker, seeded deals, 7 card decks, 4 felt themes, statistics, and settings |
| [DEVELOPER-GUIDE.md](DEVELOPER-GUIDE.md) | Architecture, C11 engine & UI core layers, platform frontends, cross-compilation & native builds, full test/audit suite, and extending the app |
| [SCHEME-ENGINE.md](SCHEME-ENGINE.md) | How s7 Scheme 11.9 runs GNOME AisleRiot's 94 unmodified `.scm` scripts via the Guile compatibility shim and permanent GNU Guile 3.0 differential oracle |
| [AI-DEVELOPMENT.md](AI-DEVELOPMENT.md) | Transparent engineering account of the **AI Employee Factory** methodology used to design, build, independently review, and verify BetterSolitaire — including real defects caught and fixed |
| [THIRD-PARTY-NOTICES.md](THIRD-PARTY-NOTICES.md) | Complete component-by-component provenance, card deck/font attributions, and third-party license inventory |
| [CONTRIBUTING.md](CONTRIBUTING.md) | Contribution standards, licensing policy, mandatory verification gates, and testing on real Lunduke OS / Devuan & Windows systems |
| [docs/ROADMAP.md](docs/ROADMAP.md) | Phase 0–4 completion history and links to every phase plan and implementation report |

---

## Licensing

BetterSolitaire uses **dual-scope licensing** so original code stays maximally reusable while fully honoring upstream copyleft obligations:

- **Original BetterSolitaire Code** (`src/`, `include/`, `scripts/`, `tests/`, `docs/`, `Makefile`, built-in 8×16 bitmap font): **[Apache License, Version 2.0](LICENSE-APACHE)**.
- **Vendored `s7` Scheme Interpreter** (`third_party/s7/`): **[0BSD](third_party/s7/LICENSE)**.
- **Unmodified GNOME AisleRiot Game Scripts & Card Decks** (`upstream/aisleriot/`): **GNU GPL v3.0 or later** (`GPL-3.0-or-later`), **GNU LGPL v3.0 or later**, and per-deck artwork/font licenses (see [THIRD-PARTY-NOTICES.md](THIRD-PARTY-NOTICES.md)).
- **Combined Repository & Distributed Applications:** Because Apache 2.0 is one-way compatible into GPLv3 and this repository distributes original code together with GPL-3.0-or-later AisleRiot scripts and decks, the combined work as distributed is governed by **[GNU GPL v3.0 or later](COPYING)**.

See [LICENSE](LICENSE) and [THIRD-PARTY-NOTICES.md](THIRD-PARTY-NOTICES.md) for full details.
