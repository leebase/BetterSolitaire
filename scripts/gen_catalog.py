#!/usr/bin/env python3
"""Generate canonical 91-game catalog header or list from upstream/aisleriot/games/meson.build."""

import argparse
import json
import re
import sys
from pathlib import Path


def parse_meson_games(meson_path: Path) -> list[str]:
    text = meson_path.read_text(encoding="utf-8")
    m = re.search(r"games_sources\s*=\s*\[(.*?)\]", text, re.DOTALL)
    if not m:
        raise RuntimeError(f"Could not find games_sources array in {meson_path}")
    items = re.findall(r"'([^']+\.scm)'", m.group(1))
    if len(items) != 91:
        raise RuntimeError(f"Expected 91 games in {meson_path}, found {len(items)}")
    return [item[:-4] for item in items]


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--meson", type=Path, default=Path("upstream/aisleriot/games/meson.build"))
    ap.add_argument("--header", type=Path, help="Write C header file")
    ap.add_argument("--list", action="store_true", help="Print game IDs one per line")
    args = ap.parse_args()

    games = parse_meson_games(args.meson)

    if args.list:
        for g in games:
            print(g)

    if args.header:
        args.header.parent.mkdir(parents=True, exist_ok=True)
        lines = [
            "#ifndef BS_GAMES_CATALOG_H",
            "#define BS_GAMES_CATALOG_H",
            "",
            "#include <stddef.h>",
            "",
            f"#define BS_CANONICAL_GAME_COUNT {len(games)}u",
            "",
            "static const char *const BS_CANONICAL_GAMES[BS_CANONICAL_GAME_COUNT] = {",
        ]
        for g in games:
            lines.append(f"    {json.dumps(g)},")
        lines.extend([
            "};",
            "",
            "#endif /* BS_GAMES_CATALOG_H */",
            "",
        ])
        args.header.write_text("\n".join(lines), encoding="utf-8")

    return 0


if __name__ == "__main__":
    sys.exit(main())
