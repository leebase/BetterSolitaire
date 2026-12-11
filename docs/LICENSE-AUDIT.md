# BetterSolitaire Asset & License Audit

**Audited:** 2026-12-10  
**Upstream Source:** `GNOME/aisleriot` commit `51e1d770ceddfa7ee0fd775f7d59bbe4858ab87a`

## 1. Overall Project License
Per `upstream/aisleriot/COPYING.README`:
- Most upstream code is licensed under **GNU GPL v3 or later** (`GPL-3.0-or-later`).
- Some upstream components and card decks are **GNU LGPL v3 or later** (`LGPL-3.0-or-later`) or **LGPL v2.1 or later** (`LGPL-2.1-or-later`).
- The aggregated work is distributed under **GPL-3.0-or-later** (preserved in root `LICENSE`).

## 2. Embedded Scheme Runtime Candidates
| Component | Source | License | GPL-3.0-or-later Compatible? | Notes |
|---|---|---|---|---|
| **s7 Scheme** | Stanford CCRMA (`ccrma.stanford.edu/software/snd/snd/s7.c`, `s7.h`) | **0-clause BSD (0BSD)** | Yes | Single C source + header; zero external dependencies; permissive license compatible with GPLv3+. |
| **GNU Guile 3.0** (Permanent Oracle) | Homebrew `guile` 3.0.12 | **LGPL-3.0-or-later** | Yes | Used as permanent macOS regression oracle (`libguile-3.0`); not shipped in standalone end-user bundles if s7 passes Phase 0. |

## 3. Upstream Scheme Game Scripts (`upstream/aisleriot/games/*.scm`)
- **Total files:** 94 (91 playable solitaire games per `games/meson.build` + `api.scm` + `card-monkey.scm` + `template.scm`, 24,503 total lines).
- **93 files** (`api.scm` + all 91 playable games + `template.scm`): Explicit `GPL-3.0-or-later` file header.
- **1 file** (`card-monkey.scm`): No per-file license header; governed by upstream repo-level `COPYING.README` (`GPL-3.0-or-later`). Retained as upstream reference only (not shipped in app runtime).

## 4. Upstream SVG Card Decks (`upstream/aisleriot/cards/*.svg`)
All 31 imported SVG files were audited against their accompanying `cards/README.*` files:

### Player Card Decks (26 SVGs)
| Deck | Size | License (per `README.*`) | Attribution / Sub-asset Notes |
|---|---:|---|---|
| `anglo.svg` | 239 KB | GPL-3.0-or-later | Aike Reyer, Vincent Bermel, Parker Coates |
| `anglo_poker.svg` | 320 KB | LGPL-3.0-or-later | Derived from CC0 1.0 SVG playing cards (Adrian Kennard) |
| `atlasnye.svg` | 385 KB | LGPL-3.0-or-later | Derived from CC0 1.0 (Dmitry Fomin / 1862 Charlemagne design) |
| `atlasnye_skat.svg` | 385 KB | LGPL-3.0-or-later | CC0 1.0 base |
| `Атласные.svg` | 385 KB | LGPL-3.0-or-later | CC0 1.0 base (Russian index variant) |
| `guyenne-classic.svg` | 492 KB | GPL-3.0-or-later | CC0 base |
| `minimum.svg` | 21 KB | LGPL-3.0-or-later | Barlow font paths (SIL OFL 1.1) per `README.minimum` |
| `minimum_dark.svg` | 21 KB | LGPL-3.0-or-later | Dark variant of `minimum.svg`; covered by `README.minimum` (Vincent Bermel 2024, LGPL-3.0-or-later, Barlow under OFL) |
| `neoclassical.svg` | 190 KB | LGPL-3.0-or-later | Girassol font paths (SIL OFL 1.1), court/joker artwork (Charles Esquiaqui, CC-BY-3.0 / CC-BY-4.0) per `README.neoclassical` |
| `neoclassical_4_color.svg` | 190 KB | LGPL-3.0-or-later | 4-color variant of `neoclassical.svg`; covered by `README.neoclassical` (LGPL-3.0-or-later, Girassol OFL-1.1, court/joker CC-BY-3.0 / CC-BY-4.0) |
| `ornamental.svg` | 93 KB | GPL-3.0-or-later | OFL + public domain base |
| `paris.svg` | 433 KB | LGPL-2.1-or-later | GPL-2.0+FE font paths |
| `pixelangelo.svg` | 77 KB | GPL-3.0-or-later | CC0 1.0 base |
| `pixelangelo_compact.svg` | 61 KB | LGPL-3.0-or-later | CC0 1.0 base |
| `plastic.svg` | 95 KB | LGPL-3.0-or-later | CC-BY 4.0 + OFL 1.1 |
| `simplistic.svg` | 57 KB | LGPL-3.0-or-later | CC0 1.0 base |
| `swiss-XVII.svg` | 380 KB | GPL-3.0-or-later | Public domain + CC0 base |
| `tango_nuevo.svg` | 46 KB | GPL-3.0-or-later | Clean lightweight vector deck (good Phase 1 default candidate) |
| `tigullio.svg` | 242 KB | LGPL-3.0-or-later | — |
| `XSkat.svg` | 166 KB | LGPL-3.0-or-later | GPL+FE / OFL 1.1 font paths |
| `adler.svg` | 1388 KB | LGPL-3.0-or-later | Embedded JPG court scans (CC-BY, gkards.com) + OFL |
| `clubkarte.svg` | 1640 KB | LGPL-3.0-or-later | OFL |
| `l-&-h.svg` | 1512 KB | LGPL-3.0-or-later | CC-BY scans + OFL + public domain |
| `mittelalter.svg` | 1418 KB | LGPL-3.0-or-later | OFL |
| `tarot.svg` | 1307 KB | LGPL-3.0 | OFL 1.1 |
| `tragy.svg` | 702 KB | GPL-3.0-or-later | CC-BY + OFL + CC-BY-SA notes |

### Authoring Templates (5 SVGs — Not Shipped in App Bundle)
`template-double.svg`, `template-paris.svg`, `template-paris-text.svg`, `template-single.svg`, `template-single-text.svg` have no individual READMEs and are deck-authoring templates rather than player card decks.

### Phase 1 & Phase 2 Bundling Policy
- **Phase 1 curated decks (4):** `anglo_poker.svg`, `simplistic.svg`, `tango_nuevo.svg`, `minimum.svg` (with `README.*` and `COPYING*` in `Resources/Licenses/`).
- **Phase 2 expanded curated decks (+3 = 7 total):**
  - `neoclassical.svg` & `neoclassical_4_color.svg` — both covered by bundled `README.neoclassical` (LGPL-3.0-or-later, Girassol font under SIL OFL-1.1, court/joker artwork under CC-BY-3.0 / CC-BY-4.0) and bundled `COPYING.CC-BY-4.0` + `COPYING.OFL1.1` + `COPYING.LGPL3`.
  - `minimum_dark.svg` — dark variant covered by bundled `README.minimum` (LGPL-3.0-or-later, Barlow font under SIL OFL-1.1) and bundled `COPYING.OFL1.1` + `COPYING.LGPL3`.
- Keep heavy bitmap-embedded or CC-BY-SA decks (`adler`, `clubkarte`, `l-&-h`, `mittelalter`, `tragy`) out of the default app bundle unless explicitly opted in.
