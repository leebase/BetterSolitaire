#!/usr/bin/env python3
"""Generate BetterSolitaire macOS AppIcon.icns from anglo_poker spade_1."""

import argparse
import base64
import shutil
import subprocess
import sys
from pathlib import Path


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--spade-ace", type=Path, default=Path("build/decks/anglo_poker/spade_1.png"))
    ap.add_argument("--out-icns", type=Path, default=Path("build/AppIcon.icns"))
    args = ap.parse_args()

    if not args.spade_ace.exists():
        raise FileNotFoundError(f"Missing {args.spade_ace}; run scripts/build_decks.py first")

    b64 = base64.b64encode(args.spade_ace.read_bytes()).decode("ascii")
    icon_svg = f"""<svg xmlns="http://www.w3.org/2000/svg" xmlns:xlink="http://www.w3.org/1999/xlink" width="1024" height="1024" viewBox="0 0 1024 1024">
  <defs>
    <linearGradient id="felt" x1="0" y1="0" x2="0" y2="1">
      <stop offset="0%" stop-color="#176b3e"/>
      <stop offset="100%" stop-color="#0b3b22"/>
    </linearGradient>
    <filter id="shadow" x="-20%" y="-20%" width="140%" height="140%">
      <feDropShadow dx="0" dy="18" stdDeviation="20" flood-color="#000000" flood-opacity="0.45"/>
    </filter>
  </defs>
  <rect x="64" y="64" width="896" height="896" rx="196" ry="196" fill="url(#felt)"/>
  <rect x="88" y="88" width="848" height="848" rx="174" ry="174" fill="none" stroke="#d8b664" stroke-opacity="0.45" stroke-width="6"/>
  <g transform="translate(512 518) rotate(-10) translate(-215 -301)" filter="url(#shadow)">
    <rect x="0" y="0" width="430" height="602" rx="28" ry="28" fill="#1b5e3a" stroke="#e8dec0" stroke-width="10"/>
  </g>
  <g transform="translate(534 508) rotate(5) translate(-215 -301)" filter="url(#shadow)">
    <image x="0" y="0" width="430" height="602" href="data:image/png;base64,{b64}"/>
  </g>
</svg>
"""

    work = args.out_icns.parent
    work.mkdir(parents=True, exist_ok=True)
    iconset = work / "AppIcon.iconset"
    if iconset.exists():
        shutil.rmtree(iconset)
    iconset.mkdir(parents=True)

    master_svg = work / "AppIcon.svg"
    master_png = work / "AppIcon_1024.png"
    master_svg.write_text(icon_svg, encoding="utf-8")
    subprocess.check_call(["rsvg-convert", "-w", "1024", "-h", "1024", str(master_svg), "-o", str(master_png)])

    sizes = [
        (16, "icon_16x16.png"),
        (32, "icon_16x16@2x.png"),
        (32, "icon_32x32.png"),
        (64, "icon_32x32@2x.png"),
        (128, "icon_128x128.png"),
        (256, "icon_128x128@2x.png"),
        (256, "icon_256x256.png"),
        (512, "icon_256x256@2x.png"),
        (512, "icon_512x512.png"),
        (1024, "icon_512x512@2x.png"),
    ]
    for px, fname in sizes:
        subprocess.check_call(
            ["sips", "-z", str(px), str(px), str(master_png), "--out", str(iconset / fname)],
            stdout=subprocess.DEVNULL,
        )

    subprocess.check_call(["iconutil", "-c", "icns", str(iconset), "-o", str(args.out_icns)])
    print(f"ICON OK: {args.out_icns} ({args.out_icns.stat().st_size} bytes)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
