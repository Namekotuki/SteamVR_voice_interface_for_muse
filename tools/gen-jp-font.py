#!/usr/bin/env python3
"""Generate src/jp_font.hpp/.cpp: embedded Japanese bitmap font.

The panels render text in software (no OS font API). Up to a24
this was a subset covering only the Japanese UI strings, which
made arbitrary Japanese (e.g. chat-log popups, a25) render as
tofu boxes. It now covers JIS X 0208 non-kanji + level-1 kanji
(about 3,500 glyphs: kana, punctuation, fullwidth forms and the
common kanji) plus every character used by src/i18n.cpp.
Since a28 it also carries printable ASCII from the same face:
in Japanese UI mode Latin text (chat log, version labels,
product names) is drawn with these glyphs and their natural
proportional advances so it matches the Japanese type, while
English UI mode keeps the old 5x7 bitmap font.

Glyphs are 48x48 since a45 (16x16 before), quantized to 4 gray
levels and packed 2 bits per pixel (576 bytes/glyph), stored
base64 in the header and decoded once at runtime. Canvas
area-averages them down to small text sizes and bilinearly
scales them up to the largest title size, so text stays smooth
at every size without bundling a vector font + rasterizer
(the source face is CFF-flavoured, which simple embedded
rasterizers cannot read, and a subset font file alone would
add ~0.9 MB before any rasterizer code). Characters outside
the set (level-2 kanji, emoji, other scripts) still draw as
tofu.

Regenerate after changing Japanese strings:
    python3 tools/gen-jp-font.py
Requires Pillow and a Noto Sans CJK font (override with
MUSE_VOICE_JP_FONT=/path/to/font.ttc). The generated bitmaps are
derived from Noto Sans CJK, licensed under the SIL Open Font
License 1.1 (see LICENSE-noto.txt shipped in releases).
"""
import base64
import os
import sys

from PIL import Image, ImageDraw, ImageFont

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SIZE = 48  # a45: glyph cell is SIZE x SIZE pixels, 2bpp packed

# Extra characters not (only) in i18n.cpp: language button label
# and common punctuation, so small string tweaks rarely need a
# regeneration.
EXTRA = "日本語・、。！？：（）ー…"


def collect_chars():
    chars = set(EXTRA)
    # a28: printable ASCII, for Latin text in Japanese mode.
    chars.update(chr(cp) for cp in range(0x20, 0x7F))
    with open(os.path.join(ROOT, "src/i18n.cpp"), encoding="utf-8") as f:
        for ch in f.read():
            if ord(ch) > 0x7F:
                chars.add(ch)
    # JIS X 0208 via EUC-JP encoding: ku 1-15 = symbols/kana/
    # fullwidth, ku 16-47 = level-1 kanji. (Level 2, ku 48-84,
    # is left out to keep the embedded font small; rare kanji
    # there render as tofu in chat popups.)
    for cp in range(0x2000, 0x10000):
        ch = chr(cp)
        try:
            b = ch.encode("euc_jp")
        except UnicodeEncodeError:
            continue
        if len(b) == 2 and 1 <= b[0] - 0xA0 <= 47:
            chars.add(ch)
    return sorted(chars)


def find_font():
    env = os.environ.get("MUSE_VOICE_JP_FONT")
    candidates = [env] if env else []
    candidates += [
        "/usr/share/fonts/opentype/noto/NotoSansCJK-Bold.ttc",
        "/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc",
    ]
    for path in candidates:
        if path and os.path.exists(path):
            return path
    sys.exit("Noto Sans CJK font not found; set MUSE_VOICE_JP_FONT")


def jp_face_index(path):
    # TTC collections list several locales; find the (non-mono)
    # JP face by family name.
    for i in range(16):
        try:
            name = ImageFont.truetype(path, SIZE, index=i).getname()[0]
        except Exception:
            break
        if "JP" in name and "Mono" not in name:
            return i
    return 0


def render_glyph(font, ch):
    img = Image.new("L", (SIZE, SIZE), 0)
    draw = ImageDraw.Draw(img)
    # Draw at the glyph's natural position inside its em box;
    # do NOT center the ink in the cell (a27). Centering made
    # punctuation float in the middle of the cell: 、。 belong
    # at the bottom-left, small kana (っゃ) sit low, （「 hug
    # the right edge and ）」 the left, ・… sit mid-height.
    # The font is rendered at SIZE*14/16 px with a fixed offset
    # so the em box lands in the cell with a proportional
    # margin and (almost) nothing is clipped: at the old 16px
    # design size (14px font) the ink of a full kanji spans
    # roughly y=4..19 / x=0..14 in Pillow's ascender-based
    # coordinates, hence (+1, -4); both scale with SIZE (a45).
    k = SIZE / 16
    draw.text((1 * k, -4 * k), ch, font=font, fill=255)
    return list(img.getdata())


def pack_glyph(px):
    # 4 gray levels, 2 bits per pixel, row-major.
    out = bytearray()
    for i in range(0, len(px), 4):
        byte = 0
        for k in range(4):
            level = min(3, (px[i + k] + 42) // 85)
            byte |= level << (6 - 2 * k)
        out.append(byte)
    return bytes(out)


def main():
    chars = collect_chars()
    path = find_font()
    index = jp_face_index(path) if path.endswith(".ttc") else 0
    font = ImageFont.truetype(path, round(SIZE * 14 / 16), index=index)
    packed = bytearray()
    kept = []
    for ch in chars:
        px = render_glyph(font, ch)
        if not any(px) and ch != " ":
            # A few JIS codepoints have no glyph in the font;
            # skip them (tofu at runtime) instead of failing.
            print(f"skip U+{ord(ch):04X} ({ch}): empty glyph")
            continue
        kept.append(ch)
        packed += pack_glyph(px)
    b64 = base64.b64encode(bytes(packed)).decode()
    # a45: declarations in the header, the (large) glyph data
    # in one .cpp. As an inline header the base64 table was
    # duplicated into every TU that includes canvas.hpp,
    # which tripled its size in the exe at 48x48.
    hdr = []
    hdr.append("// Generated by tools/gen-jp-font.py - do not edit.")
    hdr.append("// Embedded Japanese bitmap font: JIS X 0208")
    hdr.append("// non-kanji + level-1 kanji (a25, for chat-log")
    hdr.append("// popups), the UI-string characters, and (a28)")
    hdr.append("// printable ASCII for Latin text in Japanese")
    hdr.append("// mode. 48x48 glyphs since a45 (16x16 before),")
    hdr.append("// 4 gray levels packed 2bpp (576 bytes each);")
    hdr.append("// the packed data lives in jp_font.cpp (a45),")
    hdr.append("// base64, decoded once at runtime.")
    hdr.append("// Derived from Noto Sans CJK JP Bold, SIL Open")
    hdr.append("// Font License 1.1 (LICENSE-noto.txt).")
    hdr.append("#pragma once")
    hdr.append("#include <cstdint>")
    hdr.append("")
    hdr.append("namespace muse_voice {")
    hdr.append("")
    hdr.append(f"inline constexpr int kJpGlyphCount = {len(kept)};")
    hdr.append("extern const uint32_t kJpCodepoints[kJpGlyphCount];")
    hdr.append("")
    hdr.append("// Coverage (0-255) of one pixel of a glyph, or -1")
    hdr.append("// when the codepoint is not in the embedded set")
    hdr.append("// (caller draws tofu) or x/y are outside the")
    hdr.append("// 48x48 cell.")
    hdr.append("int jpGlyphPixel(uint32_t codepoint, int x, int y);")
    hdr.append("")
    hdr.append("// Advance in px for one ASCII codepoint at a")
    hdr.append("// Canvas text scale (scale 2 = design size),")
    hdr.append("// or -1 outside printable ASCII. a28: Latin")
    hdr.append("// advances are proportional (i narrower than M,")
    hdr.append("// digits tabular), from the same face.")
    hdr.append("int jpLatinAdvancePx(uint32_t codepoint, int scale);")
    hdr.append("")
    hdr.append("}  // namespace muse_voice")

    out = []
    out.append("// Generated by tools/gen-jp-font.py - do not edit.")
    out.append("// Packed 48x48 glyphs (2bpp) in kJpCodepoints")
    out.append("// order, base64; see jp_font.hpp.")
    out.append('#include "jp_font.hpp"')
    out.append("#include <cstddef>")
    out.append("#include <string>")
    out.append("#include <vector>")
    out.append("")
    out.append("namespace muse_voice {")
    out.append("")
    out.append("const uint32_t kJpCodepoints[kJpGlyphCount] = {")
    row = "    "
    for ch in kept:
        tok = f"0x{ord(ch):04X},"
        if len(row) + len(tok) > 76:
            out.append(row)
            row = "    "
        row += tok
    if row.strip():
        out.append(row)
    out.append("};")
    out.append("")
    out.append("namespace {")
    out.append("const char* jpGlyphDataBase64() {")
    out.append("    return")
    for i in range(0, len(b64), 72):
        out.append(f'        "{b64[i:i+72]}"')
    out[-1] += ";"
    out.append("}")
    # a28: proportional advances for printable ASCII, in
    # quarter pixels at the 14px design size (the scale-2
    # cell). Canvas scales them to the requested text scale.
    out.append("")
    out.append("// a28: Latin advances (quarter px at design size)")
    out.append("// for U+0020..U+007E.")
    out.append("constexpr int kJpLatinAdvanceQ[] = {")
    row = "    "
    for cp in range(0x20, 0x7F):
        adv = round(font.getlength(chr(cp)) * 4 * 16 / SIZE)
        tok = f"{adv},"
        if len(row) + len(tok) > 76:
            out.append(row)
            row = "    "
        row += tok
    if row.strip():
        out.append(row)
    out.append("};")
    out.append("}  // namespace")
    out.append("")
    out.append("// Binary search + lazy base64 decode; renders are")
    out.append("// frame-gated, so this is never a hot path.")
    out.append("int jpGlyphPixel(uint32_t codepoint, int x, int y) {")
    out.append("    int lo = 0, hi = kJpGlyphCount - 1, idx = -1;")
    out.append("    while (lo <= hi) {")
    out.append("        int mid = (lo + hi) / 2;")
    out.append("        if (kJpCodepoints[mid] == codepoint) { idx = mid; break; }")
    out.append("        if (kJpCodepoints[mid] < codepoint) lo = mid + 1;")
    out.append("        else hi = mid - 1;")
    out.append("    }")
    out.append("    if (idx < 0 || x < 0 || y < 0 || x >= 48 || y >= 48)")
    out.append("        return -1;")
    out.append("    static const std::vector<uint8_t> data = [] {")
    out.append("        std::vector<uint8_t> out;")
    out.append("        const std::string b64 = jpGlyphDataBase64();")
    out.append("        auto val = [](char c) -> int {")
    out.append("            if (c >= 'A' && c <= 'Z') return c - 'A';")
    out.append("            if (c >= 'a' && c <= 'z') return c - 'a' + 26;")
    out.append("            if (c >= '0' && c <= '9') return c - '0' + 52;")
    out.append("            if (c == '+') return 62;")
    out.append("            if (c == '/') return 63;")
    out.append("            return -1;")
    out.append("        };")
    out.append("        int acc = 0, bits = 0;")
    out.append("        for (char c : b64) {")
    out.append("            int v = val(c);")
    out.append("            if (v < 0) continue;")
    out.append("            acc = (acc << 6) | v;")
    out.append("            bits += 6;")
    out.append("            if (bits >= 8) {")
    out.append("                bits -= 8;")
    out.append("                out.push_back((uint8_t)(acc >> bits));")
    out.append("            }")
    out.append("        }")
    out.append("        return out;")
    out.append("    }();")
    out.append("    size_t byteIdx = (size_t)idx * 576 + (y * 48 + x) / 4;")
    out.append("    if (byteIdx >= data.size()) return -1;")
    out.append("    int shift = 6 - 2 * ((y * 48 + x) % 4);")
    out.append("    int level = (data[byteIdx] >> shift) & 3;")
    out.append("    return level * 85;")
    out.append("}")
    out.append("")
    out.append("int jpLatinAdvancePx(uint32_t codepoint, int scale) {")
    out.append("    if (codepoint < 0x20 || codepoint > 0x7E)")
    out.append("        return -1;")
    out.append("    int q = kJpLatinAdvanceQ[codepoint - 0x20];")
    out.append("    int px = (q * scale + 4) / 8;")
    out.append("    return px < 1 ? 1 : px;")
    out.append("}")
    out.append("")
    out.append("}  // namespace muse_voice")
    dest = os.path.join(ROOT, "src/jp_font.hpp")
    with open(dest, "w", encoding="utf-8") as f:
        f.write("\n".join(hdr) + "\n")
    dest_cpp = os.path.join(ROOT, "src/jp_font.cpp")
    with open(dest_cpp, "w", encoding="utf-8") as f:
        f.write("\n".join(out) + "\n")
    print(f"wrote {dest} + {dest_cpp}: {len(kept)} glyphs "
          f"from {path} (face {index})")


if __name__ == "__main__":
    main()
