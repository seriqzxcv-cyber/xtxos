#!/usr/bin/env python3
"""Generate compact 4bpp bitmap font atlases for XTXOS from system TTFs."""
import os
from PIL import ImageFont

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT_C = os.path.join(ROOT, "gfx", "font_data.c")

SANS = "/usr/share/fonts/adwaita-sans-fonts/AdwaitaSans-Regular.ttf"
MONO = "/usr/share/fonts/adwaita-mono-fonts/AdwaitaMono-Regular.ttf"
PIXEL = os.path.join(ROOT, "tools", "fonts", "PixelifySans.ttf")

CHARSET = list(range(0x20, 0x7F)) + list(range(0x400, 0x460)) + [
    0x00AB, 0x00B1, 0x00B7, 0x00BB, 0x00D7, 0x00F7, 0x2116, 0x2013, 0x2014,
    0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2026,
    0x2039, 0x203A, 0x20BD, 0x2190, 0x2191, 0x2192, 0x2193,
    0x2212, 0x2260, 0x2264, 0x2265, 0x2713,
]
CHARSET = sorted(set(CHARSET))

FONTS = [
    ("font_ui13", SANS, 13, "Regular", False),
    ("font_ui15", SANS, 15, "Regular", False),
    ("font_ui15b", SANS, 15, "SemiBold", False),
    ("font_ui22b", SANS, 22, "Bold", False),
    ("font_mono15", MONO, 15, "Regular", True),
    ("font_retro13", PIXEL, 13, "Regular", False),
    ("font_retro15", PIXEL, 15, "Regular", False),
    ("font_retro15b", PIXEL, 15, "SemiBold", False),
]


def build(name, path, size, weight, monospaced):
    f = ImageFont.truetype(path, size)
    if not monospaced:
        f.set_variation_by_name(weight)
    ascent, descent = f.getmetrics()
    cell_h = ascent + descent

    glyphs = []
    max_w = 0
    for cp in CHARSET:
        ch = chr(cp)
        box = f.getbbox(ch)
        if not box:
            box = (0, 0, 0, 0)
        gx0, gy0, gx1, gy1 = box
        gw, gh = gx1 - gx0, gy1 - gy0
        mask = None
        if gw > 0 and gh > 0:
            m = f.getmask(ch, mode="L")
            if m.size == (gw, gh):
                mask = m
        adv = int(round(f.getlength(ch)))
        if monospaced:
            adv = int(round(f.getlength("M")))
        if path == PIXEL:
            adv += 1
        glyphs.append({
            "cp": cp, "w": max(0, gw), "h": max(0, gh),
            "adv": adv, "bx": gx0, "by": gy0, "mask": mask,
        })
        max_w = max(max_w, max(0, gw))

    cell_w = int(round(f.getlength("M"))) if monospaced else max_w
    cell_w = max(cell_w, 1)
    cell_h = max(cell_h, 1)
    print(f"{name}: cell {cell_w}x{cell_h} ascent {ascent} glyphs {len(glyphs)}")

    data = bytearray()
    for g in glyphs:
        off = len(data)
        g["off"] = off
        buf = bytearray((cell_w * cell_h + 1) // 2)
        if g["mask"] is not None:
            from PIL import Image
            px = Image.frombytes("L", g["mask"].size, bytes(g["mask"])).load()
            for y in range(g["h"]):
                for x in range(g["w"]):
                    v = px[x, y] >> 4
                    idx = y * cell_w + x
                    if idx & 1:
                        buf[idx // 2] |= v
                    else:
                        buf[idx // 2] |= v << 4
        data += buf

    return {
        "name": name, "glyphs": glyphs, "data": data,
        "cell_w": cell_w, "cell_h": cell_h, "ascent": ascent,
    }


def c_array(name, values, per_line=24):
    lines = []
    for i in range(0, len(values), per_line):
        chunk = values[i:i + per_line]
        lines.append("    " + ", ".join(f"0x{v:02x}" for v in chunk) + ",")
    return f"static const uint8_t {name}[] = {{\n" + "\n".join(lines) + "\n};\n"


def main():
    out = ['#include "font.h"', ""]
    for name, path, size, weight, mono in FONTS:
        info = build(name, path, size, weight, mono)
        out.append(c_array(name + "_px", info["data"]))
        out.append("static const glyph_t %s_glyphs[] = {" % name)
        for g in info["glyphs"]:
            out.append("    { %d, %d, %d, %d, %d },"
                       % (g["w"], g["h"], g["adv"], g["bx"], g["by"]))
        out.append("};\n")
        out.append("static const uint16_t %s_cps[] = {" % name)
        cps = info["glyphs"]
        for i in range(0, len(cps), 16):
            out.append("    " + ", ".join("0x%04x" % g["cp"] for g in cps[i:i + 16]) + ",")
        out.append("};\n")
        out.append(f"const font_t {name} = {{ {info['cell_w']}, {info['cell_h']}, "
                   f"{info['ascent']}, {len(cps)}, {name}_glyphs, {name}_cps, {name}_px }};\n")

    with open(OUT_C, "w") as fh:
        fh.write("\n".join(out))
    print("wrote", OUT_C, os.path.getsize(OUT_C), "bytes")


if __name__ == "__main__":
    main()
