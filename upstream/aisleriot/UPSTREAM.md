# Upstream AisleRiot Provenance

- **Repository:** `https://gitlab.gnome.org/GNOME/aisleriot.git`
- **Commit:** `51e1d770ceddfa7ee0fd775f7d59bbe4858ab87a`
- **Commit Date:** `2026-10-09 13:35:51 +0000`
- **Commit Subject:** `Update Slovenian translation`
- **Imported On:** `2026-12-10`
- **Imported Subtrees (verbatim, unmodified):**
  - `games/*.scm` (94 files: 91 playable solitaire games per `games/meson.build` + `api.scm` + `card-monkey.scm` + `template.scm`)
  - `cards/*.svg` (31 SVG files) and `cards/README*`
  - `COPYING*` and `AUTHORS`

## Immutability Rule
Files under `upstream/aisleriot/` are preserved **unmodified**. Any Scheme compatibility shim or host adaptation must live in `src/` (C host or Scheme bootstrap shim), never by patching upstream game scripts unless an explicit, documented upstream defect is approved and tracked separately.
