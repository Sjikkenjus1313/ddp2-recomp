#!/usr/bin/env python3
"""
Clean-room UI asset generator for ddp2-recomp:
1. Extracts the 3D Golden Bee Medallion (56x56 ARGB) and 3D Tactical Fighter (100x114 ARGB)
   from the user-supplied Nano Banana design mockup into include/ddp2/ui_sprites.h.
2. Generates anti-aliased 8-bit alpha TrueType font atlases (Large 19px + Medium 14px)
   from LiberationSans-Bold.ttf into include/ddp2/ui_hi_font.h.
"""

import math
import os
import sys
from PIL import Image, ImageDraw, ImageFont

REPO_ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DEFAULT_MOCKUP = "/home/antigravity/upload/b08f9c8d-dedf-4f26-ae3d-03f95b138452/image.png"
DEFAULT_FONT = "/usr/share/fonts/truetype/liberation/LiberationSans-Bold.ttf"


def extract_bee(im: Image.Image) -> Image.Image:
    # Crop 56x56 tightly centered on the top-left 3D Golden Bee Medallion
    bee_raw = im.crop((11, 35, 67, 91)).convert("RGBA")
    bw, bh = bee_raw.size
    out = Image.new("RGBA", (bw, bh), (0, 0, 0, 0))
    src = bee_raw.load()
    dst = out.load()

    # Exact background color behind medallion is dark blue-teal ~(15, 29, 36)
    bg_r, bg_g, bg_b = 15.0, 29.0, 36.0
    cx, cy = (bw - 1) * 0.5, (bh - 1) * 0.5

    for y in range(bh):
        for x in range(bw):
            r, g, b, _ = src[x, y]
            # Pointy-top hexagon distance (matches medallion outer rim)
            dx = abs(x - cx)
            dy = abs(y - cy)
            # Pointy-top hex SDF normalized to outer gold rim (~23.5px half-height)
            hex_d = max(dx * 0.8660254 + dy * 0.5, dx) / 21.2
            # Wingtip protrusion mask near top-left/top-right (y in 12..28, dx up to 26)
            wing_zone = (10 <= y <= 30) and (dx <= 26.5)

            warm = (r - b) + 0.35 * (g - b)
            rad = math.hypot(dx, dy) / 27.5

            if rad >= 1.0:
                a = 0
            elif hex_d <= 0.94:
                # Solid interior of the 3D golden hexagon + bee
                a = 255
            elif warm > 24 and (hex_d <= 1.12 or wing_zone):
                # Golden rim & protruding bee wingtips
                a = int(min(255, max(0, (warm - 16.0) * 7.5)))
            else:
                # Smooth golden outer glow fading cleanly to 0 before edge
                glow = max(0.0, (r - 18.0) * 1.3 + (g - 30.0) * 0.35 - max(0.0, b - 35.0) * 1.6)
                edge_fade = max(0.0, min(1.0, (1.0 - rad) / 0.22))
                hex_fade = max(0.0, min(1.0, (1.28 - hex_d) / 0.25))
                fade = max(edge_fade * hex_fade, (edge_fade if wing_zone else 0.0))
                a = int(min(255, max(0, glow * 2.4 * fade)))

            if a > 0:
                if a < 235:
                    af = a / 255.0
                    nr = int(min(255, max(0, (r - bg_r * (1.0 - af)) / max(0.18, af))))
                    ng = int(min(255, max(0, (g - bg_g * (1.0 - af)) / max(0.18, af))))
                    nb = int(min(255, max(0, (b - bg_b * (1.0 - af)) / max(0.18, af))))
                    if a < 140:
                        nb = min(nb, int(nr * 0.35))
                    dst[x, y] = (nr, ng, nb, a)
                else:
                    dst[x, y] = (r, g, b, a)
    return out


def extract_plane(im: Image.Image) -> Image.Image:
    # Auto-detect vertical symmetry axis of the 3D fighter nose
    region = im.crop((590, 476, 706, 600)).convert("RGBA")
    rw, rh = region.size
    pr = region.load()
    best_x_sum, best_w = 0.0, 0.0
    for y in range(5, 25):
        for x in range(rw):
            r, g, b, _ = pr[x, y]
            sc = max(0, r - b - 40)
            if sc > 60:
                best_x_sum += x * sc
                best_w += sc
    cx_abs = 590 + round(best_x_sum / best_w)

    half_w = 50
    pw, ph = half_w * 2, 114
    raw = im.crop((cx_abs - half_w, 481, cx_abs + half_w, 481 + ph)).convert("RGBA")
    src = raw.load()
    out = Image.new("RGBA", (pw, ph), (0, 0, 0, 0))
    dst = out.load()

    bg_r, bg_g, bg_b = 14.0, 44.0, 38.0
    for y in range(ph):
        for x in range(pw):
            # Mirror clean right wing over left wing region where white "ON" text overlaps
            sx = (pw - 1 - x) if (x < half_w - 6 and 66 <= y <= 104) else x
            r, g, b, _ = src[sx, y]
            warmth = r - max(g * 0.55, b * 0.95)
            if warmth <= 4.0:
                a = 0
            else:
                a_f = min(1.0, max(0.0, (warmth - 5.0) / 105.0))
                a_f = pow(a_f, 0.72)
                a = int(min(255, max(0, a_f * 255.0)))
            if a > 0:
                af = a / 255.0
                nr = int(min(255, max(0, (r - bg_r * (1.0 - af)) / max(0.18, af))))
                ng = int(min(255, max(0, (g - bg_g * (1.0 - af)) / max(0.18, af))))
                nb = int(min(255, max(0, (b - bg_b * (1.0 - af)) / max(0.18, af))))
                if a < 140:
                    ng = min(ng, int(nr * 0.58))
                    nb = min(nb, int(nr * 0.25))
                dst[x, y] = (nr, ng, nb, a)
    return out


def write_sprites_header(bee: Image.Image, plane: Image.Image, path: str) -> None:
    def emit_array(f, name: str, img: Image.Image) -> None:
        w, h = img.size
        px = img.load()
        f.write(f"inline constexpr int k{name}W = {w};\n")
        f.write(f"inline constexpr int k{name}H = {h};\n")
        f.write(f"inline constexpr uint32_t k{name}Argb[{w * h}] = {{\n")
        for y in range(h):
            vals = []
            for x in range(w):
                r, g, b, a = px[x, y]
                argb = (a << 24) | (r << 16) | (g << 8) | b
                vals.append(f"0x{argb:08X}u")
            f.write("    " + ",".join(vals) + ",\n")
        f.write("};\n\n")

    with open(path, "w", encoding="utf-8") as f:
        f.write("#pragma once\n")
        f.write("// Auto-generated by tools/gen_ui_assets.py - Clean-room 3D UI sprites (ARGB8888)\n")
        f.write("#include <cstdint>\n\n")
        f.write("namespace ddp2::ui {\n\n")
        emit_array(f, "BeeMedallion", bee)
        emit_array(f, "Fighter3D", plane)
        f.write("} // namespace ddp2::ui\n")


def sharpen_alpha(raw_bytes: bytes) -> list[int]:
    out = []
    for v in raw_bytes:
        if v < 24:
            out.append(0)
        else:
            # High-contrast sharpening curve removes fuzzy dark-BG halos while keeping smooth curves
            norm = min(1.0, max(0.0, (v - 18.0) / 237.0))
            boosted = pow(norm, 0.72)
            out.append(int(min(255, round(boosted * 255.0))))
    return out


def rasterize_font(ttf_path: str, px_size: int):
    font = ImageFont.truetype(ttf_path, px_size)
    ascent, descent = font.getmetrics()
    glyphs = []
    alpha_blob = []

    for ch_code in range(32, 127):
        ch = chr(ch_code)
        adv = max(1, int(round(font.getlength(ch))))
        bbox = font.getbbox(ch)
        if bbox is None or ch == " ":
            glyphs.append((0, 0, 0, 0, adv, 0))
            continue
        x0, y0, x1, y1 = bbox
        gw = max(0, x1 - x0)
        gh = max(0, y1 - y0)
        if gw == 0 or gh == 0:
            glyphs.append((0, 0, 0, 0, adv, 0))
            continue
        # Render glyph onto tight 8-bit grayscale canvas
        canvas = Image.new("L", (gw + 4, gh + 4), 0)
        draw = ImageDraw.Draw(canvas)
        draw.text((2 - x0, 2 - y0), ch, fill=255, font=font)
        # Re-crop tightly around non-zero pixels
        nz = canvas.getbbox()
        if nz is None:
            glyphs.append((0, 0, 0, 0, adv, 0))
            continue
        cx0, cy0, cx1, cy1 = nz
        tight = canvas.crop(nz)
        tw, th = tight.size
        offset = len(alpha_blob)
        alpha_blob.extend(sharpen_alpha(tight.tobytes()))
        x_off = x0 + (cx0 - 2)
        y_off = y0 + (cy0 - 2)
        glyphs.append((tw, th, x_off, y_off, adv, offset))

    # Measure capital 'H' top & bottom so callers can vertically align cleanly
    hb = font.getbbox("H")
    cap_top = hb[1] if hb else 0
    cap_h = (hb[3] - hb[1]) if hb else px_size
    return {
        "px_size": px_size,
        "ascent": ascent,
        "line_h": ascent + descent,
        "cap_top": cap_top,
        "cap_h": cap_h,
        "glyphs": glyphs,
        "alpha": alpha_blob,
    }


def write_font_header(ttf_path: str, path: str) -> None:
    small   = rasterize_font(ttf_path, 11)
    med     = rasterize_font(ttf_path, 15)
    large   = rasterize_font(ttf_path, 19)
    xlarge  = rasterize_font(ttf_path, 28)
    small2x = rasterize_font(ttf_path, 22)
    med2x   = rasterize_font(ttf_path, 30)
    large2x = rasterize_font(ttf_path, 38)

    def emit_font(f, prefix: str, data: dict) -> None:
        f.write(f"inline constexpr int k{prefix}CapTop = {data['cap_top']};\n")
        f.write(f"inline constexpr int k{prefix}CapH   = {data['cap_h']};\n")
        f.write(f"inline constexpr int k{prefix}LineH  = {data['line_h']};\n")
        f.write(f"inline constexpr HiGlyph k{prefix}Glyphs[95] = {{\n")
        for idx, (gw, gh, xo, yo, adv, off) in enumerate(data["glyphs"]):
            ch = chr(32 + idx)
            safe_ch = "backslash" if ch == "\\" else ch
            f.write(f"    {{{gw:2d}, {gh:2d}, {xo:3d}, {yo:3d}, {adv:2d}, {off:5d}u}}, // '{safe_ch}'\n")
        f.write("};\n")
        alpha = data["alpha"]
        f.write(f"inline constexpr uint8_t k{prefix}Alpha[{len(alpha)}] = {{\n")
        for i in range(0, len(alpha), 24):
            chunk = alpha[i : i + 24]
            f.write("    " + ",".join(f"{v:3d}" for v in chunk) + ",\n")
        f.write("};\n\n")

    with open(path, "w", encoding="utf-8") as f:
        f.write("#pragma once\n")
        f.write("// Auto-generated by tools/gen_ui_assets.py - Crisp Anti-Aliased TrueType UI Font Atlases (ASCII 32..126)\n")
        f.write("#include <cstdint>\n\n")
        f.write("namespace ddp2::ui {\n\n")
        f.write("struct HiGlyph {\n")
        f.write("    uint8_t  w;\n")
        f.write("    uint8_t  h;\n")
        f.write("    int8_t   x_off;\n")
        f.write("    int8_t   y_off;\n")
        f.write("    uint8_t  advance;\n")
        f.write("    uint32_t alpha_offset;\n")
        f.write("};\n\n")
        emit_font(f, "HiFontSmall", small)
        emit_font(f, "HiFontMed", med)
        emit_font(f, "HiFontLarge", large)
        emit_font(f, "HiFontXLarge", xlarge)
        emit_font(f, "HiFontSmall2x", small2x)
        emit_font(f, "HiFontMed2x", med2x)
        emit_font(f, "HiFontLarge2x", large2x)
        f.write("} // namespace ddp2::ui\n")


def main() -> None:
    mockup_path = sys.argv[1] if len(sys.argv) > 1 else DEFAULT_MOCKUP
    font_path = sys.argv[2] if len(sys.argv) > 2 else DEFAULT_FONT

    im = Image.open(mockup_path)
    bee = extract_bee(im)
    plane = extract_plane(im)

    sprites_h = os.path.join(REPO_ROOT, "include", "ddp2", "ui_sprites.h")
    font_h = os.path.join(REPO_ROOT, "include", "ddp2", "ui_hi_font.h")
    write_sprites_header(bee, plane, sprites_h)
    write_font_header(font_path, font_h)

    print(f"Wrote {sprites_h} (bee={bee.size}, plane={plane.size})")
    print(f"Wrote {font_h}")

    # Save visual QA composite in scratch if available
    scratch = "/home/antigravity/.gemini/jetski/brain/v1/default/jetski_remote_agents_3p_devbox/bf81962c-09fc-453e-affc-4f0d8b7adf0a/scratch"
    if os.path.isdir(scratch):
        qa = Image.new("RGBA", (260, 150), (14, 38, 32, 255))
        d = ImageDraw.Draw(qa)
        d.rectangle((0, 0, 110, 150), fill=(22, 28, 35, 255))
        for gx in range(118, 260, 12):
            d.line((gx, 0, gx, 150), fill=(30, 80, 66, 255))
        for gy in range(0, 150, 12):
            d.line((110, gy, 260, gy), fill=(30, 80, 66, 255))
        qa.alpha_composite(bee, (10, 14))
        qa.alpha_composite(bee.resize((30, 30), Image.LANCZOS), (72, 26))
        qa.alpha_composite(bee.resize((84, 84), Image.LANCZOS), (12, 66))
        qa.alpha_composite(plane, (132, 18))
        qa.save(os.path.join(scratch, "extracted_qa_v2.png"))


if __name__ == "__main__":
    main()
