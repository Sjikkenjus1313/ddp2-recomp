#!/usr/bin/env python3
"""
Generate both:
  1. Compact sorted 12x12 monochrome CJK glyph table (`include/ddp2/cjk_glyphs.h`)
     for low-res framebuffer fallback (`igs023_gfx.cpp`).
  2. Crisp 22px Bold 4-bit anti-aliased HiDPI CJK/Unicode TrueType atlas
     (`include/ddp2/cjk_hi_font.h` + `src/shell/cjk_hi_font.cpp`) from Noto Sans CJK Bold
     (SIL OFL 1.1), matching LiberationSans-Bold's exact cap-height and contrast curve so
     Japanese, Korean, Traditional Chinese, and Simplified Chinese menus render with the
     exact same razor-sharp 2x HiDPI metallic typography as English.
"""
from pathlib import Path
from PIL import Image, ImageDraw, ImageFont

REPO = Path(__file__).resolve().parent.parent
SCAN_FILES = [
    REPO / "include/ddp2/qol.h",
    REPO / "src/shell/i18n.cpp",
    REPO / "src/shell/about_ui.cpp",
    REPO / "src/shell/soundtrack.cpp",
    REPO / "src/shell/pause_ui.cpp",
    REPO / "src/shell/gadget_ui.cpp",
    REPO / "src/launcher/launcher_app.cpp",
]
OUT_HEADER_12  = REPO / "include/ddp2/cjk_glyphs.h"
OUT_HI_HEADER  = REPO / "include/ddp2/cjk_hi_font.h"
OUT_HI_SOURCE  = REPO / "src/shell/cjk_hi_font.cpp"

NOTO_REG_PATH  = "/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc"
NOTO_BOLD_PATH = "/usr/share/fonts/opentype/noto/NotoSansCJK-Bold.ttc"
UNIFONT_PATH   = "/usr/share/fonts/opentype/unifont/unifont_jp.otf"

HI_PX_SIZE = 21  # Matches LiberationSans-Bold Small2x cap_h=15..16 at 1:1 native 2x HiDPI!
HI_EM_ADV  = 24  # Canonical 2x advance (12px logical 1x, 24px native 2x HiDPI)


def collect_codepoints() -> list[int]:
    cps: set[int] = set()
    for path in SCAN_FILES:
        if not path.exists():
            continue
        text = path.read_text(encoding="utf-8")
        for ch in text:
            cp = ord(ch)
            if cp >= 0x80:
                cps.add(cp)
    return sorted(cps)


def sharpen_alpha_4bit(raw_bytes: bytes) -> list[int]:
    """Same high-contrast sharpening curve as LiberationSans-Bold in gen_ui_assets.py, quantized to 0..15."""
    out = []
    for v in raw_bytes:
        if v < 22:
            out.append(0)
        else:
            norm = min(1.0, max(0.0, (v - 18.0) / 237.0))
            boosted = pow(norm, 0.72)
            lvl = int(min(15, max(1, round(boosted * 15.0))))
            out.append(lvl)
    return out


def render_glyph_12x12(cp: int, font_jp, font_kr, font_sc, font_fb) -> list[int]:
    ch = chr(cp)
    if 0xAC00 <= cp <= 0xD7AF or 0x1100 <= cp <= 0x11FF or 0x3130 <= cp <= 0x318F:
        fonts = [font_kr, font_jp, font_fb]
    elif 0x3040 <= cp <= 0x30FF:
        fonts = [font_jp, font_sc, font_fb]
    else:
        fonts = [font_jp, font_sc, font_kr, font_fb]

    for font in fonts:
        if font is None:
            continue
        img = Image.new("L", (24, 24), 0)
        draw = ImageDraw.Draw(img)
        bbox = draw.textbbox((0, 0), ch, font=font)
        if not bbox or (bbox[2] - bbox[0]) == 0 or (bbox[3] - bbox[1]) == 0:
            continue
        bw = bbox[2] - bbox[0]
        bh = bbox[3] - bbox[1]
        ox = (12 - bw) // 2 - bbox[0]
        oy = (12 - bh) // 2 - bbox[1]
        img12 = Image.new("L", (12, 12), 0)
        draw12 = ImageDraw.Draw(img12)
        draw12.text((ox, oy), ch, fill=255, font=font)

        pixels = [img12.getpixel((x, y)) for y in range(12) for x in range(12)]
        max_px = max(pixels)
        if max_px < 40:
            continue
        thresh = max(72, int(max_px * 0.42))
        rows: list[int] = []
        for y in range(12):
            bits = 0
            for x in range(12):
                if img12.getpixel((x, y)) >= thresh:
                    bits |= (1 << (11 - x))
            rows.append(bits)
        if any(rows):
            return rows

    return [0x000] * 12


def render_glyph_hi(cp: int, cap_top_ref: int, font_jp, font_kr, font_sc, font_tc, font_fb):
    """Render tight-cropped 4-bit anti-aliased glyph with y_off relative to Latin 'H' cap_top."""
    ch = chr(cp)
    if 0xAC00 <= cp <= 0xD7AF or 0x1100 <= cp <= 0x11FF or 0x3130 <= cp <= 0x318F:
        fonts = [font_kr, font_jp, font_fb]
    elif 0x3040 <= cp <= 0x30FF:
        fonts = [font_jp, font_sc, font_fb]
    else:
        fonts = [font_jp, font_tc, font_sc, font_kr, font_fb]

    for font in fonts:
        if font is None:
            continue
        bbox = font.getbbox(ch)
        if not bbox:
            continue
        x0, y0, x1, y1 = bbox
        gw = max(0, x1 - x0)
        gh = max(0, y1 - y0)
        if gw == 0 or gh == 0:
            continue

        canvas = Image.new("L", (gw + 6, gh + 6), 0)
        draw = ImageDraw.Draw(canvas)
        draw.text((3 - x0, 3 - y0), ch, fill=255, font=font)
        nz = canvas.getbbox()
        if nz is None:
            continue

        cx0, cy0, cx1, cy1 = nz
        tight = canvas.crop(nz)
        tw, th = tight.size
        nibbles = sharpen_alpha_4bit(tight.tobytes())
        if not any(nibbles):
            continue

        # Clamp width/height safely within 32px
        if tw > 32 or th > 32:
            tight = tight.resize((min(32, tw), min(32, th)), Image.Resampling.LANCZOS)
            tw, th = tight.size
            nibbles = sharpen_alpha_4bit(tight.tobytes())

        raw_adv = int(round(font.getlength(ch)))
        # Keep CJK ideographs/kana/hangul crisp at ~22..24px (11..12px logical 1x) with clean breathing room
        adv = max(10, min(HI_EM_ADV, raw_adv + 2))
        x_off = x0 + (cx0 - 3) + max(0, (adv - raw_adv) // 2)
        y_off = (y0 + (cy0 - 3)) - cap_top_ref
        return (tw, th, max(-16, min(32, x_off)), max(-16, min(32, y_off)), adv, nibbles)

    return (0, 0, 0, 0, HI_EM_ADV, [])


def write_12x12_header(cps: list[int]) -> None:
    font_jp = ImageFont.truetype(NOTO_REG_PATH, 11, index=0)
    font_kr = ImageFont.truetype(NOTO_REG_PATH, 11, index=1)
    font_sc = ImageFont.truetype(NOTO_REG_PATH, 11, index=2)
    font_fb = ImageFont.truetype(UNIFONT_PATH, 12) if Path(UNIFONT_PATH).exists() else None

    lines = [
        "#pragma once",
        "",
        "// Auto-generated by tools/gen_cjk_glyphs.py using Noto Sans CJK (SIL OFL 1.1).",
        "// Sorted 12x12 monochrome bitmap atlas for JP / KR / TC / SC UI & About localization.",
        "#include <cstddef>",
        "#include <cstdint>",
        "",
        "namespace ddp2 {",
        "",
        "struct CjkGlyph12 {",
        "    uint32_t codepoint;",
        "    uint16_t rows[12]; // MSB (bit 11) = left pixel, LSB (bit 0) = right pixel",
        "};",
        "",
        f"inline constexpr size_t kCjkGlyphCount = {len(cps)};",
        "inline constexpr CjkGlyph12 kCjkGlyphs[kCjkGlyphCount] = {",
    ]
    empty_count = 0
    for cp in cps:
        rows = render_glyph_12x12(cp, font_jp, font_kr, font_sc, font_fb)
        if not any(rows):
            empty_count += 1
        row_str = ",".join(f"0x{r:03X}u" for r in rows)
        lines.append(f"    {{ 0x{cp:04X}u, {{ {row_str} }} }},")
    lines.append("};")
    lines.append("")
    lines.append("inline const CjkGlyph12* find_cjk_glyph(uint32_t cp) {")
    lines.append("    size_t lo = 0, hi = kCjkGlyphCount;")
    lines.append("    while (lo < hi) {")
    lines.append("        const size_t mid = lo + (hi - lo) / 2u;")
    lines.append("        if (kCjkGlyphs[mid].codepoint < cp) lo = mid + 1u;")
    lines.append("        else hi = mid;")
    lines.append("    }")
    lines.append("    return (lo < kCjkGlyphCount && kCjkGlyphs[lo].codepoint == cp) ? &kCjkGlyphs[lo] : nullptr;")
    lines.append("}")
    lines.append("")
    lines.append("} // namespace ddp2")
    lines.append("")

    OUT_HEADER_12.write_text("\n".join(lines), encoding="utf-8")
    print(f"Generated {OUT_HEADER_12} with {len(cps)} CJK/Unicode glyphs (empty={empty_count}).")


def write_hi_cjk_atlas(cps: list[int]) -> None:
    font_path = NOTO_BOLD_PATH if Path(NOTO_BOLD_PATH).exists() else NOTO_REG_PATH
    font_jp = ImageFont.truetype(font_path, HI_PX_SIZE, index=0)
    font_kr = ImageFont.truetype(font_path, HI_PX_SIZE, index=1)
    font_sc = ImageFont.truetype(font_path, HI_PX_SIZE, index=2)
    font_tc = ImageFont.truetype(font_path, HI_PX_SIZE, index=3)
    font_fb = ImageFont.truetype(UNIFONT_PATH, HI_PX_SIZE) if Path(UNIFONT_PATH).exists() else None

    hb = font_jp.getbbox("H")
    cap_top_ref = hb[1] if hb else 8
    cap_h_ref = (hb[3] - hb[1]) if hb else 15

    glyph_entries = []
    packed_bytes: list[int] = []
    empty_count = 0

    for cp in cps:
        tw, th, xo, yo, adv, nibbles = render_glyph_hi(
            cp, cap_top_ref, font_jp, font_kr, font_sc, font_tc, font_fb
        )
        if tw == 0 or th == 0:
            empty_count += 1
        byte_off = len(packed_bytes)
        for i in range(0, len(nibbles), 2):
            hi_n = nibbles[i] & 0x0F
            lo_n = (nibbles[i + 1] & 0x0F) if (i + 1 < len(nibbles)) else 0
            packed_bytes.append((hi_n << 4) | lo_n)
        glyph_entries.append((cp, tw, th, xo, yo, adv, byte_off))

    hdr_lines = [
        "#pragma once",
        "",
        "// Auto-generated by tools/gen_cjk_glyphs.py using Noto Sans CJK Bold (SIL OFL 1.1).",
        "// Crisp 21px 4-bit anti-aliased HiDPI CJK/Unicode glyph atlas matching LiberationSans-Bold.",
        "#include <cstddef>",
        "#include <cstdint>",
        "",
        "namespace ddp2::ui {",
        "",
        f"inline constexpr int kCjkHiCapH = {cap_h_ref};",
        f"inline constexpr int kCjkHiEmAdvance = {HI_EM_ADV};",
        "",
        "struct CjkHiGlyph {",
        "    uint32_t codepoint;",
        "    uint8_t  w;",
        "    uint8_t  h;",
        "    int8_t   x_off;",
        "    int8_t   y_off;",
        "    uint8_t  advance;",
        "    uint32_t alpha_offset; // Byte offset into cjk_hi_alpha_data() (2 pixels/byte, high nibble first)",
        "};",
        "",
        "size_t            cjk_hi_glyph_count();",
        "const CjkHiGlyph* find_cjk_hi_glyph(uint32_t cp);",
        "const uint8_t*    cjk_hi_alpha_data();",
        "",
        "} // namespace ddp2::ui",
        "",
    ]
    OUT_HI_HEADER.write_text("\n".join(hdr_lines), encoding="utf-8")

    src_lines = [
        '#include "ddp2/cjk_hi_font.h"',
        "",
        "// Auto-generated by tools/gen_cjk_glyphs.py using Noto Sans CJK Bold (SIL OFL 1.1).",
        "namespace ddp2::ui {",
        "namespace {",
        "",
        f"constexpr size_t kCjkHiGlyphCount = {len(glyph_entries)};",
        "constexpr CjkHiGlyph kCjkHiGlyphs[kCjkHiGlyphCount] = {",
    ]
    for cp, tw, th, xo, yo, adv, off in glyph_entries:
        src_lines.append(
            f"    {{ 0x{cp:04X}u, {tw:2d}u, {th:2d}u, {xo:3d}, {yo:3d}, {adv:2d}u, {off:6d}u }},"
        )
    src_lines.append("};")
    src_lines.append("")
    src_lines.append(f"constexpr uint8_t kCjkHiAlpha[{len(packed_bytes)}] = {{")
    for i in range(0, len(packed_bytes), 24):
        chunk = packed_bytes[i : i + 24]
        src_lines.append("    " + ",".join(f"0x{b:02X}" for b in chunk) + ",")
    src_lines.append("};")
    src_lines.append("")
    src_lines.append("} // namespace")
    src_lines.append("")
    src_lines.append("size_t cjk_hi_glyph_count() { return kCjkHiGlyphCount; }")
    src_lines.append("")
    src_lines.append("const CjkHiGlyph* find_cjk_hi_glyph(uint32_t cp) {")
    src_lines.append("    size_t lo = 0, hi = kCjkHiGlyphCount;")
    src_lines.append("    while (lo < hi) {")
    src_lines.append("        const size_t mid = lo + (hi - lo) / 2u;")
    src_lines.append("        if (kCjkHiGlyphs[mid].codepoint < cp) lo = mid + 1u;")
    src_lines.append("        else hi = mid;")
    src_lines.append("    }")
    src_lines.append("    return (lo < kCjkHiGlyphCount && kCjkHiGlyphs[lo].codepoint == cp) ? &kCjkHiGlyphs[lo] : nullptr;")
    src_lines.append("}")
    src_lines.append("")
    src_lines.append("const uint8_t* cjk_hi_alpha_data() { return kCjkHiAlpha; }")
    src_lines.append("")
    src_lines.append("} // namespace ddp2::ui")
    src_lines.append("")
    OUT_HI_SOURCE.write_text("\n".join(src_lines), encoding="utf-8")
    print(
        f"Generated {OUT_HI_HEADER} & {OUT_HI_SOURCE} with {len(glyph_entries)} HiDPI Bold CJK glyphs "
        f"({len(packed_bytes)} bytes packed 4-bit alpha, cap_h={cap_h_ref}, empty={empty_count})."
    )


def main() -> None:
    cps = collect_codepoints()
    write_12x12_header(cps)
    write_hi_cjk_atlas(cps)


if __name__ == "__main__":
    main()
