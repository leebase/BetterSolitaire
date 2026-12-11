#!/usr/bin/env python3
"""Build-time uniform card deck rasterizer and validator for BetterSolitaire."""
from __future__ import annotations

import argparse
import concurrent.futures
import json
import re
import struct
import subprocess
import sys
import zlib
from pathlib import Path

RANKS = [
    "1", "2", "3", "4", "5", "6", "7", "8", "9", "10",
    "jack", "queen", "king",
]
SUITS = ["club", "diamond", "heart", "spade"]
SPECIALS = [
    (4, 0, "joker_black"),
    (4, 1, "joker_red"),
    (4, 2, "back"),
]

# Exact per-deck SVG grid geometry so every card renders inside a uniform viewport
# without relying on rsvg-convert --export-id element bounding boxes.
DECK_SPECS = {
    "anglo_poker": {
        "x0": -120.0,
        "y0": -168.2,
        "dx": 241.0,
        "dy": 337.0,
        "vw": 241.0,
        "vh": 337.0,
        "out_w": 240,
        "out_h": 336,
    },
    "simplistic": {
        "x0": -106.0,
        "y0": -164.7,
        "dx": 213.0,
        "dy": 330.0,
        "vw": 213.0,
        "vh": 330.0,
        "out_w": 240,
        "out_h": 372,
    },
    "tango_nuevo": {
        "x0": 0.0,
        "y0": 0.0,
        "dx": 145.0,
        "dy": 195.0,
        "vw": 142.0,
        "vh": 192.0,
        "out_w": 240,
        "out_h": 325,
    },
    "minimum": {
        "x0": 0.0,
        "y0": 0.0,
        "dx": 100.0,
        "dy": 140.0,
        "vw": 100.0,
        "vh": 140.0,
        "out_w": 240,
        "out_h": 336,
    },
    "minimum_dark": {
        "x0": 0.0,
        "y0": 0.0,
        "dx": 100.0,
        "dy": 140.0,
        "vw": 100.0,
        "vh": 140.0,
        "out_w": 240,
        "out_h": 336,
    },
    "neoclassical": {
        "x0": 0.0,
        "y0": 0.0,
        "dx": 145.0,
        "dy": 216.0,
        "vw": 145.0,
        "vh": 216.0,
        "out_w": 240,
        "out_h": 358,
    },
    "neoclassical_4_color": {
        "x0": 0.0,
        "y0": 0.0,
        "dx": 145.0,
        "dy": 216.0,
        "vw": 145.0,
        "vh": 216.0,
        "out_w": 240,
        "out_h": 358,
    },
}


def decode_png_rgba(data: bytes) -> tuple[int, int, bytearray]:
    if data[:8] != b"\x89PNG\r\n\x1a\n":
        raise ValueError("Invalid PNG signature")
    pos = 8
    idat = bytearray()
    w = h = bd = ct = 0
    saw_ihdr = False
    while pos < len(data):
        length = struct.unpack(">I", data[pos : pos + 4])[0]
        ctype = data[pos + 4 : pos + 8]
        chunk = data[pos + 8 : pos + 8 + length]
        pos += 12 + length
        if ctype == b"IHDR":
            w, h, bd, ct, comp, flt, inter = struct.unpack(">IIBBBBB", chunk)
            if bd != 8 or ct != 6 or comp != 0 or flt != 0 or inter != 0:
                raise ValueError(f"Unsupported PNG format: bd={bd} ct={ct} inter={inter}")
            saw_ihdr = True
        elif ctype == b"IDAT":
            idat.extend(chunk)
        elif ctype == b"IEND":
            break
    if not saw_ihdr:
        raise ValueError("Missing IHDR")

    raw = zlib.decompress(bytes(idat))
    stride = w * 4 + 1
    if len(raw) != stride * h:
        raise ValueError(f"Unexpected decompressed PNG size: {len(raw)} != {stride * h}")

    out = bytearray(w * h * 4)
    prev = bytearray(w * 4)
    for y in range(h):
        ftype = raw[y * stride]
        row = bytearray(raw[y * stride + 1 : (y + 1) * stride])
        if ftype == 0:
            pass
        elif ftype == 1:
            for i in range(4, w * 4):
                row[i] = (row[i] + row[i - 4]) & 0xFF
        elif ftype == 2:
            for i in range(w * 4):
                row[i] = (row[i] + prev[i]) & 0xFF
        elif ftype == 3:
            for i in range(w * 4):
                a = row[i - 4] if i >= 4 else 0
                b = prev[i]
                row[i] = (row[i] + ((a + b) >> 1)) & 0xFF
        elif ftype == 4:
            for i in range(w * 4):
                a = row[i - 4] if i >= 4 else 0
                b = prev[i]
                c = prev[i - 4] if i >= 4 else 0
                p = a + b - c
                pa, pb, pc = abs(p - a), abs(p - b), abs(p - c)
                pr = a if (pa <= pb and pa <= pc) else (b if pb <= pc else c)
                row[i] = (row[i] + pr) & 0xFF
        else:
            raise ValueError(f"Unknown PNG scanline filter {ftype}")
        out[y * w * 4 : (y + 1) * w * 4] = row
        prev = row
    return w, h, out


def encode_png_rgba(w: int, h: int, rgba: bytes | bytearray) -> bytes:
    def make_chunk(ctype: bytes, payload: bytes) -> bytes:
        crc = zlib.crc32(ctype + payload) & 0xFFFFFFFF
        return struct.pack(">I", len(payload)) + ctype + payload + struct.pack(">I", crc)

    raw = bytearray((w * 4 + 1) * h)
    stride = w * 4
    for y in range(h):
        raw[y * (stride + 1)] = 0
        raw[y * (stride + 1) + 1 : (y + 1) * (stride + 1)] = rgba[y * stride : (y + 1) * stride]

    ihdr = struct.pack(">IIBBBBB", w, h, 8, 6, 0, 0, 0)
    idat = zlib.compress(bytes(raw), level=6)
    return b"\x89PNG\r\n\x1a\n" + make_chunk(b"IHDR", ihdr) + make_chunk(b"IDAT", idat) + make_chunk(b"IEND", b"")


def rewrite_svg_viewport(svg_text: str, vx: float, vy: float, vw: float, vh: float, out_w: int, out_h: int) -> bytes:
    m = re.search(r"<svg\b[^>]*>", svg_text)
    if not m:
        raise ValueError("Missing root <svg> element")
    tag = m.group(0)
    if "viewBox=" in tag:
        new_tag = re.sub(r'\bviewBox="[^"]*"', f'viewBox="{vx:.4f} {vy:.4f} {vw:.4f} {vh:.4f}"', tag)
    else:
        new_tag = tag[:-1] + f' viewBox="{vx:.4f} {vy:.4f} {vw:.4f} {vh:.4f}">'
    if "width=" in new_tag:
        new_tag = re.sub(r'\bwidth="[^"]*"', f'width="{out_w}"', new_tag)
    else:
        new_tag = new_tag[:-1] + f' width="{out_w}">'
    if "height=" in new_tag:
        new_tag = re.sub(r'\bheight="[^"]*"', f'height="{out_h}"', new_tag)
    else:
        new_tag = new_tag[:-1] + f' height="{out_h}">'
    mod = svg_text[: m.start()] + new_tag + svg_text[m.end() :]
    return mod.encode("utf-8")


def validate_card_rgba(name: str, w: int, h: int, rgba: bytearray, expected_w: int, expected_h: int) -> None:
    if w != expected_w or h != expected_h:
        raise AssertionError(f"{name}: expected {expected_w}x{expected_h}, got {w}x{h}")
    if w != 240:
        raise AssertionError(f"{name}: width {w} != 240")
    aspect = w / float(h)
    if not (0.55 <= aspect <= 0.80):
        raise AssertionError(f"{name}: aspect {aspect:.3f} outside [0.55, 0.80]")

    opaque = 0
    min_luma = 255
    max_luma = 0
    distinct_samples = set()
    # Sample every 4th pixel for fast variance check, plus full opaque count
    total = w * h
    for idx in range(0, total, 3):
        off = idx * 4
        a = rgba[off + 3]
        if a > 128:
            opaque += 1
            r, g, b = rgba[off], rgba[off + 1], rgba[off + 2]
            luma = (r * 77 + g * 150 + b * 29) >> 8
            if luma < min_luma:
                min_luma = luma
            if luma > max_luma:
                max_luma = luma
            if len(distinct_samples) < 32:
                distinct_samples.add((r >> 3, g >> 3, b >> 3))

    sampled_total = (total + 2) // 3
    if opaque < sampled_total * 0.50:
        raise AssertionError(f"{name}: too few opaque pixels ({opaque}/{sampled_total})")
    if (max_luma - min_luma) < 30 or len(distinct_samples) < 4:
        raise AssertionError(
            f"{name}: blank or flat card content (luma range {min_luma}..{max_luma}, colors={len(distinct_samples)})"
        )


def build_deck(deck_name: str, svg_dir: Path, out_root: Path) -> None:
    spec = DECK_SPECS[deck_name]
    svg_path = svg_dir / f"{deck_name}.svg"
    svg_text = svg_path.read_text(encoding="utf-8")

    deck_out = out_root / deck_name
    deck_out.mkdir(parents=True, exist_ok=True)

    out_w = spec["out_w"]
    out_h = spec["out_h"]

    cards: list[tuple[int, int, str]] = []
    for row_idx, suit in enumerate(SUITS):
        for col_idx, rank in enumerate(RANKS):
            cards.append((row_idx, col_idx, f"{suit}_{rank}"))
    cards.extend(SPECIALS)
    assert len(cards) == 55

    def render_one(item: tuple[int, int, str]) -> tuple[int, int, str, bytearray]:
        row_idx, col_idx, card_name = item
        vx = spec["x0"] + col_idx * spec["dx"]
        vy = spec["y0"] + row_idx * spec["dy"]
        svg_bytes = rewrite_svg_viewport(svg_text, vx, vy, spec["vw"], spec["vh"], out_w, out_h)
        png_bytes = subprocess.check_output(
            ["rsvg-convert", "-w", str(out_w), "-h", str(out_h)],
            input=svg_bytes,
        )
        w, h, rgba = decode_png_rgba(png_bytes)
        validate_card_rgba(f"{deck_name}/{card_name}", w, h, rgba, out_w, out_h)
        (deck_out / f"{card_name}.png").write_bytes(png_bytes)
        return row_idx, col_idx, card_name, rgba

    rendered: list[tuple[int, int, str, bytearray]] = []
    with concurrent.futures.ThreadPoolExecutor(max_workers=8) as pool:
        for res in pool.map(render_one, cards):
            rendered.append(res)

    # Write deck.json
    meta = {
        "name": deck_name,
        "card_width": out_w,
        "card_height": out_h,
        "aspect_ratio": round(out_w / float(out_h), 6),
        "card_count": len(rendered),
    }
    (deck_out / "deck.json").write_text(json.dumps(meta, indent=2) + "\n", encoding="utf-8")

    # Build 13x5 contact sheet on dark felt background for visual audit
    pad = 8
    sheet_w = 13 * out_w + 14 * pad
    sheet_h = 5 * out_h + 6 * pad
    sheet = bytearray(sheet_w * sheet_h * 4)
    # Fill felt green (#0e4d2d, alpha 255)
    for idx in range(sheet_w * sheet_h):
        off = idx * 4
        sheet[off] = 14
        sheet[off + 1] = 77
        sheet[off + 2] = 45
        sheet[off + 3] = 255

    for row_idx, col_idx, _name, card_rgba in rendered:
        dst_x0 = pad + col_idx * (out_w + pad)
        dst_y0 = pad + row_idx * (out_h + pad)
        for yy in range(out_h):
            s_off = yy * out_w * 4
            d_off = ((dst_y0 + yy) * sheet_w + dst_x0) * 4
            for xx in range(out_w):
                si = s_off + xx * 4
                di = d_off + xx * 4
                a = card_rgba[si + 3]
                if a == 255:
                    sheet[di : di + 4] = card_rgba[si : si + 4]
                elif a > 0:
                    inv = 255 - a
                    sheet[di] = (card_rgba[si] * a + sheet[di] * inv) // 255
                    sheet[di + 1] = (card_rgba[si + 1] * a + sheet[di + 1] * inv) // 255
                    sheet[di + 2] = (card_rgba[si + 2] * a + sheet[di + 2] * inv) // 255
                    sheet[di + 3] = 255

    (deck_out / "contact_sheet.png").write_bytes(encode_png_rgba(sheet_w, sheet_h, sheet))
    print(f"DECK OK: {deck_name} ({len(rendered)} cards @ {out_w}x{out_h}, aspect={meta['aspect_ratio']})")


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--svg-dir", type=Path, default=Path("upstream/aisleriot/cards"))
    ap.add_argument("--out-dir", type=Path, default=Path("build/decks"))
    ap.add_argument("--decks", nargs="*", default=list(DECK_SPECS.keys()))
    args = ap.parse_args()

    for deck in args.decks:
        if deck not in DECK_SPECS:
            raise ValueError(f"Unknown deck: {deck}")
        build_deck(deck, args.svg_dir, args.out_dir)

    print(f"ALL DECKS VALIDATED: {len(args.decks)} decks x 55 cards = {len(args.decks) * 55} PNGs")
    return 0


if __name__ == "__main__":
    sys.exit(main())
