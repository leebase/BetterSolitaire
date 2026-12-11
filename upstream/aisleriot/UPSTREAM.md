# Upstream AisleRiot Provenance

- **Repository:** `https://gitlab.gnome.org/GNOME/aisleriot.git`
- **Commit:** `51e1d770ceddfa7ee0fd775f7d59bbe4858ab87a`
- **Commit Date:** `2026-10-09 13:35:51 +0000`
- **Commit Subject:** `Update Slovenian translation`
- **Imported On:** `2026-12-10`
- **Integrity Manifest:** `upstream/aisleriot/MANIFEST.sha256` (168 files; verify with `cd upstream/aisleriot && shasum -a 256 -c MANIFEST.sha256`)
- **Imported Subtrees (verbatim, unmodified):**
  - `games/*.scm` + `games/meson.build` (94 `.scm` files: 91 playable solitaire games per `games/meson.build` + `api.scm` + `card-monkey.scm` + `template.scm`)
  - `cards/*.svg` (31 SVG files) and `cards/README*`
  - `reference/` (`game.c`, `game.h`, `ar-card.h`, `board-noclutter.c` — exact pinned-commit C host reference files; not compiled directly)
  - `COPYING*` and `AUTHORS`

## Immutability Rule
Files under `upstream/aisleriot/` are preserved **unmodified** and verified against `MANIFEST.sha256`. Any Scheme compatibility shim or host adaptation must live in `src/` (C host or Scheme bootstrap shim), never by patching upstream game scripts unless an explicit, documented upstream defect is approved and tracked separately.
