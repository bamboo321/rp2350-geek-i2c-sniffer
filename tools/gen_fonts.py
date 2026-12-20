#!/usr/bin/env python3
"""TrueType フォントから、液晶用のアンチエイリアス付きビットマップフォントを作る。

    python3 tools/gen_fonts.py        # src/fonts.c を書き出す(Pillow が必要)

各グリフは字形の外接矩形だけを 4 ビット(16 階調)で持つ。
フォントは Adwaita Sans / Adwaita Mono(SIL Open Font License 1.1、fonts/OFL.txt)。
"""
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont

ROOT = Path(__file__).resolve().parent.parent
SANS = "/usr/share/fonts/adwaita-sans-fonts/AdwaitaSans-Regular.ttf"
MONO_BOLD = "/usr/share/fonts/adwaita-mono-fonts/AdwaitaMono-Bold.ttf"

# (C の名前, ファイル, ピクセルサイズ, 太さ(可変フォントのみ), 説明)
FONTS = [
    ("font_sm",   SANS,      12, 500, "小さなラベル"),
    ("font_md",   SANS,      15, 650, "見出し・本文"),
    ("font_big",  SANS,      24, 700, "大きな数値"),
    ("font_mono", MONO_BOLD, 15, None, "16 進のデータ"),
]
FIRST, LAST = 0x20, 0x7E


def load(path, size, weight):
    f = ImageFont.truetype(path, size)
    if weight is not None:
        axes = f.get_variation_axes()
        vals = []
        for a in axes:
            name = a["name"].decode() if isinstance(a["name"], bytes) else a["name"]
            if name.lower().startswith("weight"):
                vals.append(weight)
            elif name.lower().startswith("optical"):
                vals.append(max(a["minimum"], min(a["maximum"], size)))
            else:
                vals.append(a["default"])
        f.set_variation_by_axes(vals)
    return f


def render(font):
    ascent, descent = font.getmetrics()
    height = ascent + descent
    glyphs, bits = [], bytearray()
    for code in range(FIRST, LAST + 1):
        ch = chr(code)
        adv = int(round(font.getlength(ch)))
        canvas = Image.new("L", (adv + 8, height + 8), 0)
        ImageDraw.Draw(canvas).text((2, 2), ch, font=font, fill=255)
        box = canvas.getbbox()
        if box is None:
            glyphs.append((len(bits), 0, 0, 0, 0, adv))
            continue
        x0, y0, x1, y1 = box
        crop = canvas.crop(box)
        w, h = crop.size
        px = [(v * 15 + 127) // 255 for v in crop.tobytes()]
        if len(px) % 2:
            px.append(0)
        off = len(bits)
        for i in range(0, len(px), 2):
            bits.append(px[i] << 4 | px[i + 1])
        glyphs.append((off, w, h, x0 - 2, y0 - 2, adv))
    return height, ascent, glyphs, bits


def main():
    out = [
        "// tools/gen_fonts.py が生成。手で編集しない。",
        "// 元のフォント: Adwaita Sans / Adwaita Mono (SIL Open Font License 1.1, fonts/OFL.txt)",
        '#include "fonts.h"',
        "",
    ]
    total = 0
    for name, path, size, weight, desc in FONTS:
        height, ascent, glyphs, bits = render(load(path, size, weight))
        total += len(bits) + len(glyphs) * 8
        out.append(f"// {desc}: {Path(path).stem} {size}px" + (f" weight {weight}" if weight else ""))
        out.append(f"static const uint8_t {name}_bits[{len(bits)}] = {{")
        for i in range(0, len(bits), 24):
            out.append("    " + ",".join(f"0x{b:02X}" for b in bits[i:i + 24]) + ",")
        out.append("};")
        out.append(f"static const glyph_t {name}_glyphs[{len(glyphs)}] = {{")
        for code, (off, w, h, xo, yo, adv) in zip(range(FIRST, LAST + 1), glyphs):
            c = chr(code)
            label = {"\\": "backslash", "'": "quote"}.get(c, c)
            out.append(f"    {{{off}, {w}, {h}, {xo}, {yo}, {adv}}}, // {label}")
        out.append("};")
        out.append(f"const font_t {name} = {{{name}_bits, {name}_glyphs, 0x{FIRST:02X}, 0x{LAST:02X}, "
                   f"{height}, {ascent}}};")
        out.append("")
    (ROOT / "src" / "fonts.c").write_text("\n".join(out))
    print(f"src/fonts.c を書き出しました(約 {total // 1024} KB)")


if __name__ == "__main__":
    main()
