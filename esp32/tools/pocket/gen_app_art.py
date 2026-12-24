#!/usr/bin/env python3
"""Generate cute 1-bit per-app graphics for Muse Pocket (X4 Classic).

Original line art drawn with PIL shapes: bold black strokes on white,
a round motif with a small face per app, readable on 1-bit e-ink.
Output: esp32/main/pocket/pocket_app_art.h with 480x480 1bpp packed bitmaps
(MSB first, 1 = white) plus a name table. Re-run after editing art:

    python3 esp32/tools/pocket/gen_app_art.py [--preview /tmp/art.png]
"""
import math
import sys
from pathlib import Path

from PIL import Image, ImageDraw

S = 480
LW = 13  # main stroke width: bold enough for 1-bit e-ink


def canvas():
    img = Image.new("L", (S, S), 255)
    return img, ImageDraw.Draw(img)


def face(d, cx, cy, r=52, smile=True):
    """Two dot eyes + smile, the family resemblance across apps."""
    ex, ey, er = r * 0.42, r * 0.12, max(7, r * 0.13)
    for sx in (-1, 1):
        d.ellipse([cx + sx * ex - er, cy - ey - er, cx + sx * ex + er, cy - ey + er], fill=0)
    if smile:
        d.arc([cx - r * 0.34, cy - r * 0.05, cx + r * 0.34, cy + r * 0.55],
              15, 165, fill=0, width=max(7, int(r * 0.14)))


def sparkle(d, cx, cy, r=20):
    d.line([cx - r, cy, cx + r, cy], fill=0, width=9)
    d.line([cx, cy - r, cx, cy + r], fill=0, width=9)
    d.ellipse([cx - 6, cy - 6, cx + 6, cy + 6], fill=0)


def heart(d, cx, cy, r=42):
    d.ellipse([cx - r, cy - r * 0.75, cx, cy + r * 0.25], fill=0)
    d.ellipse([cx, cy - r * 0.75, cx + r, cy + r * 0.25], fill=0)
    d.polygon([(cx - r * 0.92, cy - r * 0.05), (cx + r * 0.92, cy - r * 0.05),
               (cx, cy + r * 1.05)], fill=0)


def status():
    img, d = canvas()
    d.rounded_rectangle([70, 95, 410, 330], 70, outline=0, width=LW)
    d.polygon([(150, 325), (235, 325), (140, 425)], outline=0)
    d.line([(150, 325), (140, 425), (235, 325)], fill=0, width=LW, joint="curve")
    d.line([148, 318, 232, 318], fill=255, width=LW + 6)  # open the tail into the bubble
    for i, cx in enumerate((160, 240, 320)):
        r = 17 if i == 1 else 13
        d.ellipse([cx - r, 212 - r, cx + r, 212 + r], fill=0)
    sparkle(d, 408, 70, 22)
    sparkle(d, 62, 380, 16)
    return img


def quotes():
    img, d = canvas()
    heart(d, 240, 108, 40)
    # open book: two page shapes meeting at the spine
    d.polygon([(240, 215), (105, 175), (105, 385), (240, 425)], outline=0)
    d.polygon([(240, 215), (375, 175), (375, 385), (240, 425)], outline=0)
    for pts in ([(240, 215), (105, 175), (105, 385), (240, 425)],
                [(240, 215), (375, 175), (375, 385), (240, 425)]):
        d.line(pts + [pts[0]], fill=0, width=LW, joint="curve")
    d.line([240, 215, 240, 425], fill=0, width=LW)
    for i, y in enumerate((255, 300, 345)):
        d.line([135, y - 8, 212, y + 6], fill=0, width=9)
        d.line([268, y + 6, 345, y - 8], fill=0, width=9)
    sparkle(d, 70, 120, 16)
    sparkle(d, 415, 130, 18)
    return img


def weather():
    img, d = canvas()
    # sun top-left with rays
    cx, cy, r = 150, 150, 62
    for a in range(0, 360, 45):
        x1, y1 = cx + (r + 16) * math.cos(math.radians(a)), cy + (r + 16) * math.sin(math.radians(a))
        x2, y2 = cx + (r + 46) * math.cos(math.radians(a)), cy + (r + 46) * math.sin(math.radians(a))
        d.line([x1, y1, x2, y2], fill=0, width=11)
    d.ellipse([cx - r, cy - r, cx + r, cy + r], fill=255, outline=0, width=LW)
    face(d, cx, cy, 44)
    # cloud overlapping lower right
    for (x, y, rr) in [(215, 290, 62), (295, 255, 78), (370, 295, 58)]:
        d.ellipse([x - rr, y - rr, x + rr, y + rr], fill=255)
    for (x, y, rr) in [(215, 290, 62), (295, 255, 78), (370, 295, 58)]:
        d.arc([x - rr, y - rr, x + rr, y + rr], 90, 360, fill=0, width=LW)
    d.line([160, 345, 425, 345], fill=0, width=LW)
    d.rectangle([160, 300, 425, 345], fill=255)
    d.line([160, 345, 425, 345], fill=0, width=LW)
    d.line([160, 300, 160, 345], fill=0, width=LW)
    d.line([425, 300, 425, 345], fill=0, width=LW)
    face(d, 292, 312, 36)
    for x in (205, 275, 345):
        d.line([x, 385, x - 14, 430], fill=0, width=11)
    return img


def brief():
    img, d = canvas()
    # sunrise left
    cx, cy, r = 145, 330, 95
    for a in range(180, 361, 30):
        x1, y1 = cx + (r + 14) * math.cos(math.radians(a)), cy + (r + 14) * math.sin(math.radians(a))
        x2, y2 = cx + (r + 42) * math.cos(math.radians(a)), cy + (r + 42) * math.sin(math.radians(a))
        d.line([x1, y1, x2, y2], fill=0, width=11)
    d.pieslice([cx - r, cy - r, cx + r, cy + r], 180, 360, fill=255, outline=0, width=LW)
    d.line([35, cy, 262, cy], fill=0, width=LW)
    face(d, cx, cy - 28, 42)
    # checklist card right
    d.rounded_rectangle([275, 95, 435, 385], 26, fill=255, outline=0, width=LW)
    for i, y in enumerate((160, 230, 300)):
        d.rounded_rectangle([300, y - 18, 336, y + 18], 8, outline=0, width=9)
        if i < 2:
            d.line([306, y, 316, y + 11], fill=0, width=9)
            d.line([316, y + 11, 332, y - 12], fill=0, width=9)
        d.line([352, y, 412, y], fill=0, width=9)
    sparkle(d, 90, 110, 18)
    return img


def history():
    img, d = canvas()
    cx, cy, r = 240, 245, 128
    d.ellipse([cx - r, cy - r, cx + r, cy + r], outline=0, width=LW)
    for a in range(0, 360, 30):
        x1, y1 = cx + (r - 26) * math.cos(math.radians(a)), cy + (r - 26) * math.sin(math.radians(a))
        x2, y2 = cx + (r - 8) * math.cos(math.radians(a)), cy + (r - 8) * math.sin(math.radians(a))
        d.line([x1, y1, x2, y2], fill=0, width=8)
    # hands pointing back in time
    d.line([cx, cy, cx - 62, cy - 30], fill=0, width=13)
    d.line([cx, cy, cx + 18, cy - 78], fill=0, width=13)
    d.ellipse([cx - 13, cy - 13, cx + 13, cy + 13], fill=0)
    # rewind arc + arrowhead around the clock
    d.arc([cx - r - 48, cy - r - 48, cx + r + 48, cy + r + 48], 130, 330, fill=0, width=12)
    ax, ay = cx + (r + 48) * math.cos(math.radians(130)), cy + (r + 48) * math.sin(math.radians(130))
    d.polygon([(ax - 34, ay - 6), (ax + 16, ay - 30), (ax + 8, ay + 26)], fill=0)
    face(d, cx, cy + 62, 36)
    return img


def pomodoro():
    img, d = canvas()
    cx, cy, r = 240, 272, 138
    d.ellipse([cx - r, cy - r, cx + r, cy + r], outline=0, width=LW)
    # leafy top
    for a in (-55, -28, 0, 28, 55):
        x = cx + 78 * math.sin(math.radians(a))
        y = cy - r - 34 + 26 * abs(math.sin(math.radians(a)))
        d.line([cx, cy - r + 6, x, y], fill=0, width=13)
    d.line([cx, cy - r + 4, cx + 8, cy - r - 58], fill=0, width=14)
    # timer ticks inside
    for a in range(0, 360, 30):
        x1, y1 = cx + (r - 30) * math.cos(math.radians(a)), cy + (r - 30) * math.sin(math.radians(a))
        x2, y2 = cx + (r - 12) * math.cos(math.radians(a)), cy + (r - 12) * math.sin(math.radians(a))
        d.line([x1, y1, x2, y2], fill=0, width=8)
    face(d, cx, cy + 6, 62)
    for sx in (-1, 1):  # cheeks
        d.ellipse([cx + sx * 88 - 16, cy + 34, cx + sx * 88 + 16, cy + 52], outline=0, width=7)
    return img


def info():
    img, d = canvas()
    # battery with a heart inside
    d.rounded_rectangle([75, 165, 375, 330], 34, outline=0, width=LW)
    d.rounded_rectangle([375, 205, 415, 290], 14, outline=0, width=LW)
    heart(d, 225, 232, 52)
    # charge ticks under
    for i, x in enumerate((120, 185, 250, 315)):
        d.rounded_rectangle([x, 370, x + 42, 398], 10, outline=0, width=9)
        if i < 3:
            d.rounded_rectangle([x + 8, 378, x + 34, 390], 5, fill=0)
    sparkle(d, 95, 105, 18)
    sparkle(d, 400, 110, 20)
    return img


def gear(d, cx, cy, r, teeth=8):
    for i in range(teeth):
        a = math.radians(i * 360 / teeth)
        x, y = cx + (r + 16) * math.cos(a), cy + (r + 16) * math.sin(a)
        d.ellipse([x - 24, y - 24, x + 24, y + 24], fill=0)
    d.ellipse([cx - r, cy - r, cx + r, cy + r], fill=255, outline=0, width=LW)
    d.ellipse([cx - r * 0.45, cy - r * 0.45, cx + r * 0.45, cy + r * 0.45],
              outline=0, width=10)


def settings():
    img, d = canvas()
    gear(d, 185, 205, 105)
    face(d, 185, 205, 40)
    gear(d, 345, 345, 72)
    face(d, 345, 345, 30)
    sparkle(d, 400, 105, 18)
    return img


def launcher():
    img, d = canvas()
    cells = [(85, 85), (265, 85), (85, 265), (265, 265)]
    for i, (x, y) in enumerate(cells):
        d.rounded_rectangle([x, y, x + 130, y + 130], 34, outline=0, width=LW)
    # star in top-left cell
    cx, cy = 150, 150
    pts = []
    for i in range(10):
        a = math.radians(-90 + i * 36)
        rr = 44 if i % 2 == 0 else 19
        pts.append((cx + rr * math.cos(a), cy + rr * math.sin(a)))
    d.polygon(pts, fill=0)
    face(d, 330, 150, 42)                     # top-right: face
    heart(d, 150, 322, 34)                    # bottom-left: heart
    for i, cx in enumerate((292, 330, 368)):  # bottom-right: dots
        d.ellipse([cx - 12, 318, cx + 12, 342], fill=0)
    sparkle(d, 240, 52, 16)
    return img


ART = [
    ("status", status), ("quotes", quotes), ("weather", weather),
    ("brief", brief), ("history", history), ("pomodoro", pomodoro),
    ("info", info), ("settings", settings), ("launcher", launcher),
]


def pack(img):
    px = img.load()
    out = bytearray()
    for y in range(S):
        for x0 in range(0, S, 8):
            byte = 0
            for bit in range(8):
                if px[x0 + bit, y] > 127:  # 1 = white
                    byte |= 0x80 >> bit
            out.append(byte)
    return bytes(out)


def main():
    images = [(name, fn()) for name, fn in ART]
    if "--preview" in sys.argv:
        path = sys.argv[sys.argv.index("--preview") + 1]
        sheet = Image.new("L", (S * 3, S * 3), 255)
        for i, (_, img) in enumerate(images):
            sheet.paste(img, ((i % 3) * S, (i // 3) * S))
        sheet.save(path)
        print(f"preview: {path}")
    header = Path(__file__).resolve().parents[2] / "main" / "pocket" / "pocket_app_art.h"
    lines = [
        "// Muse Pocket: cute per-app graphics for the character canvas.",
        "// GENERATED by esp32/tools/pocket/gen_app_art.py — edit the art",
        "// there and re-run; do not hand-edit the bitmaps. Original line",
        "// art (drawn shapes, no copied assets). 480x480, 1bpp packed,",
        "// MSB first, 1 = white, 28800 bytes each.",
        "#pragma once",
        "#include <stdint.h>",
        "",
        "#define POCKET_APP_ART_SIZE 480",
        "#define POCKET_APP_ART_BYTES 28800",
        "",
        "typedef enum {",
    ]
    for name, _ in images:
        lines.append(f"    POCKET_ART_{name.upper()},")
    lines += ["    POCKET_ART_COUNT", "} pocket_art_id_t;", ""]
    for name, img in images:
        data = pack(img)
        assert len(data) == 28800, (name, len(data))
        black = sum(8 - bin(b).count("1") for b in data)
        print(f"{name}: {len(data)} B, {black} black px ({black * 100 // (S * S)}%)")
        lines.append(f"static const uint8_t pocket_art_{name}[POCKET_APP_ART_BYTES] = {{")
        for i in range(0, len(data), 24):
            lines.append("    " + ",".join(f"0x{b:02x}" for b in data[i:i + 24]) + ",")
        lines.append("};")
        lines.append("")
    lines.append("static const uint8_t *const pocket_app_art[POCKET_ART_COUNT] = {")
    for name, _ in images:
        lines.append(f"    pocket_art_{name},")
    lines.append("};")
    lines.append("")
    header.write_text("\n".join(lines))
    print(f"wrote {header} ({header.stat().st_size} B)")


if __name__ == "__main__":
    main()
