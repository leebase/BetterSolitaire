# Third-Party Notices & Component Licensing

This document records the license, provenance, and attribution for every original, vendored, and upstream component in **BetterSolitaire**.

For the overall dual-scope licensing relationship (Apache 2.0 for original BetterSolitaire code; GPL-3.0-or-later for inherited GNOME AisleRiot files and for the combined distributed application), see [LICENSE](LICENSE), [LICENSE-APACHE](LICENSE-APACHE), and [COPYING](COPYING).

---

## 1. Original BetterSolitaire Components (`Apache-2.0`)

| Component | Path(s) | License | Notes |
|---|---|---|---|
| C11 Headless Game Engine & PRNG | `include/bs_engine.h`, `src/engine/` | `Apache-2.0` | Original C11 host engine, SplitMix64 PRNG, s7 backend, and GNU Guile regression oracle backend. |
| Guile-to-s7 Compatibility Shim | `src/scheme/s7_guile_shim.scm` | `Apache-2.0` | Original 174-line Scheme compatibility layer enabling unmodified AisleRiot scripts on s7. |
| Shared Pure-C UI Core & PNG Codec | `include/bs_*.h`, `src/ui_core/` | `Apache-2.0` | Original board layout, hit-testing, keyboard focus nav, catalog, controller/INI core, and zero-dependency RGBA8 PNG/DEFLATE codec (`bs_png.c`). |
| macOS Native Frontend | `src/macos/` | `Apache-2.0` | Original Objective-C / AppKit + CoreGraphics frontend and synthesized PCM audio. |
| Windows Native Frontend | `src/win32/` | `Apache-2.0` | Original Win32 + GDI+ C flat API frontend. |
| Devuan / Lunduke OS Linux Frontend | `src/linux/` | `Apache-2.0` | Original 90's beveled-chrome UI, ABI-pinned SDL 2.0.14 `dlopen` loader, XDG atomic INI persistence, and synthesized PCM audio. |
| Built-in 8×16 Bitmap Font | `src/linux/bs_font8x16.h` | `Apache-2.0` | Original hand-encoded 8×16 bitmap glyph table (`0x20..0x7E` printable ASCII + 10 UI/suit glyphs). Contains no copied proprietary ROMs or external font files. |
| Tests, Audits, Build & Docs | `tests/`, `scripts/`, `Makefile`, `docs/`, `*.md` | `Apache-2.0` | Original test suites, differential oracle runner, PE32+/ELF64 auditors, deck rasterizer, and documentation. |

---

## 2. Vendored Libraries & External Runtime Dependencies

### 2.1 s7 Scheme (`third_party/s7/`)
- **Author / Source:** Bill Schottstaedt, Stanford CCRMA (`https://ccrma.stanford.edu/software/s7/s7.tar.gz`)
- **Version:** `11.9` (`10-Dec-2026`)
- **Files & SHA-256 Checksums:**
  - `third_party/s7/s7.c`: `b2f43656ad7dcd94d2c472fe6c1c14b99927639b16115e766b17f4fbe418e00a`
  - `third_party/s7/s7.h`: `bc74a5b2f2bfe88f8f3f59112434632d53a11364c61423e347443ce4a2d08dac`
- **License:** **BSD Zero Clause License (`0BSD`)** — full text in [third_party/s7/LICENSE](third_party/s7/LICENSE) and bundled as `Licenses/s7-LICENSE`. Compatible with both Apache 2.0 and GPL-3.0-or-later.

### 2.2 SDL2 Runtime (Linux Only — Dynamically Loaded, Not Bundled)
- **Library:** `libSDL2-2.0.so.0` (`>= 2.0.14`, installed via system package manager, e.g., `sudo apt install libsdl2-2.0-0`)
- **License:** **zlib License** (`https://libsdl.org/license.php`)
- **Usage:** Dynamically loaded at runtime via `dlopen("libSDL2-2.0.so.0", RTLD_NOW | RTLD_LOCAL)` in the portable Linux binary (or linked directly via `make linux-native`). Not vendored in this repository.

### 2.3 GNU Guile 3.0 (Development / Regression Oracle Only — Not Bundled)
- **Library:** GNU Guile 3.0 (`libguile-3.0`)
- **License:** **GNU LGPL v3.0 or later (`LGPL-3.0-or-later`)**
- **Usage:** Used exclusively during development and CI regression testing (`make test-oracle`) as the ground-truth behavioral oracle against s7. Never linked into or shipped with end-user macOS, Windows, or Linux application bundles (`-DBS_ENABLE_GUILE=0`).

---

## 3. Upstream GNOME AisleRiot (`upstream/aisleriot/`)

- **Upstream Repository:** `https://gitlab.gnome.org/GNOME/aisleriot`
- **Pinned Commit:** `51e1d770ceddfa7ee0fd775f7d59bbe4858ab87a`
- **Integrity Manifest:** Verified verbatim against [upstream/aisleriot/MANIFEST.sha256](upstream/aisleriot/MANIFEST.sha256) (`168 / 168` files unmodified).
- **Upstream Authors:** See [upstream/aisleriot/AUTHORS](upstream/aisleriot/AUTHORS).
- **Upstream Aggregate License:** Per [upstream/aisleriot/COPYING.README](upstream/aisleriot/COPYING.README), most upstream code is `GPL-3.0-or-later`, some components are `LGPL-3.0-or-later`, and the aggregated AisleRiot work is distributed under **`GPL-3.0-or-later`**.

### 3.1 Unmodified Scheme Game Scripts (`upstream/aisleriot/games/*.scm`)
- **94 files (`24,503` lines):** 91 playable solitaire games listed in `upstream/aisleriot/games/meson.build`, plus `api.scm`, `card-monkey.scm`, and `template.scm`.
- **License:** **`GPL-3.0-or-later`** (93 files carry explicit `GPL-3.0-or-later` headers; `card-monkey.scm` is governed by upstream `COPYING.README` and is retained as reference only, not shipped in app bundles).

### 3.2 Upstream C Reference Files (`upstream/aisleriot/reference/`)
- **4 files (`ar-card.h`, `board-noclutter.c`, `game.c`, `game.h`):** Retained strictly as read-only specification references for layout and C-to-Scheme contract verification. **Not compiled into BetterSolitaire.**
- **License:** **`GPL-3.0-or-later`**.

### 3.3 Shipped Card Decks (7 Decks Rasterized into End-User Bundles)

Every end-user bundle ships the accompanying upstream `README.*` and `COPYING.*` files inside its `Licenses/` directory.

| Deck ID | Upstream SVG | Deck License | Authors / Copyright | Embedded Font / Sub-Asset Attributions |
|---|---|---|---|---|
| `anglo_poker` | `anglo_poker.svg` | `LGPL-3.0-or-later` | Vincent Bermel (2024) | Derived from `SVG-playing-cards` by Adrian Kennard (`CC0-1.0`); historical 1860s Goodall pattern (`README.anglo_poker`). |
| `simplistic` | `simplistic.svg` | `LGPL-3.0-or-later` | Vincent Bermel (2023) | Derived from `SVG-playing-cards` by Adrian Kennard (`CC0-1.0`, `README.simplistic`). |
| `tango_nuevo` | `tango_nuevo.svg` | `GPL-3.0-or-later` | Frederik Elwert (2009), thom-10 (2020), Vincent Bermel (2024) | Based on GNOME AisleRiot Tango & `gnome-cards-modern`; DejaVu Sans font paths (`DejaVu` BSD-style license, see `upstream/aisleriot/COPYING.DEJAVU`). |
| `minimum` | `minimum.svg` | `LGPL-3.0-or-later` | Vincent Bermel (2024) | Barlow font paths (`SIL OFL 1.1`, see `upstream/aisleriot/COPYING.OFL1.1`). |
| `minimum_dark` | `minimum_dark.svg` | `LGPL-3.0-or-later` | Vincent Bermel (2024) | Dark variant of `minimum.svg`; Barlow font paths (`SIL OFL 1.1`). |
| `neoclassical` | `neoclassical.svg` | `LGPL-3.0-or-later` | Charles Esquiaqui (2012), Vincent Bermel (2024) | Girassol font paths (`SIL OFL 1.1`); court cards & jokers derived from "Free Vector Playing Cards Deck" by Charles Esquiaqui (`CC-BY-3.0` / `CC-BY-4.0`, see `upstream/aisleriot/COPYING.CC-BY-4.0`). |
| `neoclassical_4_color` | `neoclassical_4_color.svg` | `LGPL-3.0-or-later` | Charles Esquiaqui (2012), Vincent Bermel (2024) | 4-color variant of `neoclassical.svg`; Girassol (`SIL OFL 1.1`) + Charles Esquiaqui court/joker art (`CC-BY-3.0` / `CC-BY-4.0`). |

### 3.4 Additional Upstream Card Decks Retained in `upstream/aisleriot/cards/` (Not Bundled by Default)

The remaining 19 player deck SVGs and 5 authoring templates from `GNOME/aisleriot` are preserved unmodified in `upstream/aisleriot/cards/` (see [docs/LICENSE-AUDIT.md](docs/LICENSE-AUDIT.md) and each deck's `upstream/aisleriot/cards/README.*` for full per-deck details):
- **`GPL-3.0-or-later`:** `anglo.svg`, `guyenne-classic.svg`, `ornamental.svg`, `pixelangelo.svg`, `swiss-XVII.svg`, `tragy.svg` (includes CC-BY / OFL / CC-BY-SA notes).
- **`LGPL-3.0-or-later` / `LGPL-3.0`:** `atlasnye.svg`, `atlasnye_skat.svg`, `Атласные.svg`, `pixelangelo_compact.svg`, `plastic.svg`, `tigullio.svg`, `XSkat.svg`, `adler.svg`, `clubkarte.svg`, `l-&-h.svg`, `mittelalter.svg`, `tarot.svg` (several include SIL OFL 1.1 font paths and/or CC-BY / CC0 artwork per their individual `README.*`).
- **`LGPL-2.1-or-later`:** `paris.svg` (`GPL-2.0+FE` font paths).

Full upstream license texts are preserved in `upstream/aisleriot/COPYING.*`:
- `COPYING.GPL3`, `COPYING.GPL2`, `COPYING.GPL+FE`, `COPYING.LGPL3`, `COPYING.CC-BY-4.0`, `COPYING.CC0`, `COPYING.OFL1.1`, `COPYING.DEJAVU`, `COPYING.GFDL`, `COPYING.GFDL1.3`, `COPYING.README`.
