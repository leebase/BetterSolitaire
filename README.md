# BetterSolitaire

A native, fast, ad-free desktop solitaire collection built by liberating GNOME AisleRiot's 91 playable Scheme-defined solitaire games onto a portable, UI-free C11 engine with thin native frontends (macOS AppKit first; Win32 optional).

## Architecture
- **`upstream/aisleriot/`**: Verbatim, unmodified upstream GNOME AisleRiot `.scm` game scripts (91 playable games + `api.scm`, `card-monkey.scm`, `template.scm`), SVG card decks, and license files (commit `51e1d770ceddfa7ee0fd775f7d59bbe4858ab87a`).
- **`libbettersolitaire` (Phase 0)**: Pure C11 headless game engine with deterministic seeded deals, running unmodified upstream `.scm` games on a portable embedded Scheme (`s7`).
- **Permanent Guile Oracle (Phase 0+)**: Parallel `libguile-3.0` backend sharing the identical C PRNG and state serializer to continuously verify behavioral equivalence across all 91 playable games.
- **Native Frontends (Phase 1+)**: Thin macOS AppKit frontend first; optional Win32 frontend later.

## Documentation
- [docs/PHASE0-PLAN.md](docs/PHASE0-PLAN.md) — Phase 0 plan, s7 compatibility shim spec, and Definition of Done
- [docs/ENGINE-CONTRACT.md](docs/ENGINE-CONTRACT.md) — C11 headless engine ABI and upstream semantic invariants
- [docs/LICENSE-AUDIT.md](docs/LICENSE-AUDIT.md) — Complete license & provenance audit of upstream scripts, card decks, and `s7`
- [docs/ROADMAP.md](docs/ROADMAP.md) — Phased delivery roadmap

## License
Distributed under the **GNU General Public License v3.0 or later** (`GPL-3.0-or-later`), preserving upstream AisleRiot licensing and per-deck attributions. See `LICENSE` and `docs/LICENSE-AUDIT.md`.
