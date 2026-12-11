#!/usr/bin/env python3
"""Generate multi-size Windows BetterSolitaire.ico (16/32/48/256px PNG-in-ICO) from anglo_poker spade_1."""

import argparse
import base64
import struct
import subprocess
import sys
import tempfile
from pathlib import Path


def build_svg(spade_ace_png: bytes) -> str:
    b64 = base64.b64encode(spade_ace_png).decode("ascii")
    return f"""<svg xmlns="http://www.w3.org/2000/svg" xmlns:xlink="http://www.w3.org/1999/xlink" width="1024" height="1024" viewBox="0 0 1024 1024">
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


def pack_png_ico(images: list[tuple[int, bytes]]) -> bytes:
    header = struct.pack("<HHH", 0, 1, len(images))
    offset = 6 + 16 * len(images)
    entries = bytearray()
    payloads = bytearray()
    for sz, png_data in images:
        if png_data[:8] != b"\x89PNG\r\n\x1a\n":
            raise ValueError(f"Expected PNG bytes for {sz}x{sz} icon entry")
        dim = 0 if sz >= 256 else sz
        entries.extend(struct.pack("<BBBBHHII", dim, dim, 0, 0, 1, 32, len(png_data), offset))
        payloads.extend(png_data)
        offset += len(png_data)
    return bytes(header) + bytes(entries) + bytes(payloads)


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--spade-ace", type=Path, default=Path("build/decks/anglo_poker/spade_1.png"))
    ap.add_argument("--out-ico", type=Path, default=None)
    ap.add_argument("--out-png-256", type=Path, default=None)
    args = ap.parse_args()
    if args.out_ico is None and args.out_png_256 is None:
        args.out_ico = Path("build/BetterSolitaire.ico")

    if not args.spade_ace.exists():
        raise FileNotFoundError(f"Missing {args.spade_ace}; run scripts/build_decks.py first")

    svg_text = build_svg(args.spade_ace.read_bytes())
    sizes = [16, 32, 48, 256] if args.out_ico is not None else [256]
    images: list[tuple[int, bytes]] = []

    with tempfile.TemporaryDirectory() as td:
        tmp = Path(td)
        svg_path = tmp / "icon.svg"
        svg_path.write_text(svg_text, encoding="utf-8")
        for sz in sizes:
            out_png = tmp / f"icon_{sz}.png"
            subprocess.check_call(
                ["rsvg-convert", "-w", str(sz), "-h", str(sz), str(svg_path), "-o", str(out_png)]
            )
            data = out_png.read_bytes()
            images.append((sz, data))
            if sz == 256 and args.out_png_256 is not None:
                args.out_png_256.parent.mkdir(parents=True, exist_ok=True)
                args.out_png_256.write_bytes(data)
                print(f"LINUX ICON OK: {args.out_png_256} ({len(data)} bytes)")

    if args.out_ico is not None:
        args.out_ico.parent.mkdir(parents=True, exist_ok=True)
        ico_bytes = pack_png_ico(images)
        args.out_ico.write_bytes(ico_bytes)
        print(f"WIN32 ICO OK: {args.out_ico} ({len(ico_bytes)} bytes, sizes={sizes})")
    return 0


if __name__ == "__main__":
    sys.exit(main())
