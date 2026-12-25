#pragma once
// Shared software-rendering primitives (colors, 5x7 bitmap font, Canvas)
// used by both the wrist panel (panel.cpp) and the SteamVR dashboard
// settings panel (dashboard.cpp). Internal header: not part of the
// public core API in include/muse_voice/.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <map>
#include <string>
#include "jp_font.hpp"
#include "muse_voice/avatar.hpp"
#include "muse_voice/state.hpp"

namespace muse_voice {

struct Color { uint8_t r, g, b, a; };
const Color kBg{16, 22, 35, 244};
const Color kBorder{45, 212, 191, 255};
const Color kText{238, 242, 247, 255};
const Color kMutedText{148, 163, 184, 255};
const Color kAccent{245, 181, 68, 255};    // amber accent
const Color kTalk{22, 163, 74, 255};
const Color kTalkActive{34, 197, 94, 255};
const Color kDanger{185, 28, 28, 255};
const Color kButton{30, 41, 59, 255};
const Color kButtonHover{51, 65, 85, 255};

// Minimal 5x7 bitmap font (ASCII, lowercase since a25 so chat
// text keeps its case; UI strings are authored uppercase).
// a21 adds Japanese: UTF-8 text is decoded in Canvas::text and
// non-ASCII codepoints are drawn from the embedded glyph table
// (jp_font.hpp: JIS X 0208 non-kanji + level-1 kanji since
// a25, 4 gray levels; 48x48 since a45, 16x16 before, so
// enlarged text stays smooth). Codepoints outside the set
// draw as a hollow box, so missing glyphs are visible, not
// silent.
// a28: in Japanese UI mode (Canvas::japaneseLatin) ASCII is
// drawn from the same embedded face as the Japanese glyphs,
// with natural proportional advances, so Latin words inside
// Japanese text (chat log, version labels, product names)
// match the Japanese type instead of the pixel font.
// a45: large ASCII text (scale >= 4: the wrist-panel title,
// the dashboard heading, large chat text) uses the embedded
// face in English mode too, because the 5x7 font scaled up
// that far is visibly blocky; small English text keeps the
// 5x7 font exactly as before.
using Glyph = std::array<const char*, 7>;
inline const std::map<char, Glyph>& font() {
    static const std::map<char, Glyph> f = {
        {'A', {".###.", "#...#", "#...#", "#####", "#...#", "#...#", "#...#"}},
        {'B', {"####.", "#...#", "#...#", "####.", "#...#", "#...#", "####."}},
        {'C', {".####", "#....", "#....", "#....", "#....", "#....", ".####"}},
        {'D', {"####.", "#...#", "#...#", "#...#", "#...#", "#...#", "####."}},
        {'E', {"#####", "#....", "#....", "####.", "#....", "#....", "#####"}},
        {'F', {"#####", "#....", "#....", "####.", "#....", "#....", "#...."}},
        {'G', {".####", "#....", "#....", "#.###", "#...#", "#...#", ".###."}},
        {'H', {"#...#", "#...#", "#...#", "#####", "#...#", "#...#", "#...#"}},
        {'I', {".###.", "..#..", "..#..", "..#..", "..#..", "..#..", ".###."}},
        {'J', {"..###", "...#.", "...#.", "...#.", "...#.", "#..#.", ".##.."}},
        {'K', {"#...#", "#..#.", "#.#..", "##...", "#.#..", "#..#.", "#...#"}},
        {'L', {"#....", "#....", "#....", "#....", "#....", "#....", "#####"}},
        {'M', {"#...#", "##.##", "#.#.#", "#.#.#", "#...#", "#...#", "#...#"}},
        {'N', {"#...#", "##..#", "#.#.#", "#..##", "#...#", "#...#", "#...#"}},
        {'O', {".###.", "#...#", "#...#", "#...#", "#...#", "#...#", ".###."}},
        {'P', {"####.", "#...#", "#...#", "####.", "#....", "#....", "#...."}},
        {'Q', {".###.", "#...#", "#...#", "#...#", "#.#.#", "#..#.", ".##.#"}},
        {'R', {"####.", "#...#", "#...#", "####.", "#.#..", "#..#.", "#...#"}},
        {'S', {".####", "#....", "#....", ".###.", "....#", "....#", "####."}},
        {'T', {"#####", "..#..", "..#..", "..#..", "..#..", "..#..", "..#.."}},
        {'U', {"#...#", "#...#", "#...#", "#...#", "#...#", "#...#", ".###."}},
        {'V', {"#...#", "#...#", "#...#", "#...#", "#...#", ".#.#.", "..#.."}},
        {'W', {"#...#", "#...#", "#...#", "#.#.#", "#.#.#", "##.##", "#...#"}},
        {'X', {"#...#", ".#.#.", "..#..", "..#..", "..#..", ".#.#.", "#...#"}},
        {'Y', {"#...#", "#...#", ".#.#.", "..#..", "..#..", "..#..", "..#.."}},
        {'Z', {"#####", "....#", "...#.", "..#..", ".#...", "#....", "#####"}},
        {'0', {".###.", "#..##", "#.#.#", "##..#", "#...#", "#...#", ".###."}},
        {'1', {"..#..", ".##..", "..#..", "..#..", "..#..", "..#..", ".###."}},
        {'2', {".###.", "#...#", "....#", "...#.", "..#..", ".#...", "#####"}},
        {'3', {"#####", "...#.", "..#..", "...#.", "....#", "#...#", ".###."}},
        {'4', {"...#.", "..##.", ".#.#.", "#..#.", "#####", "...#.", "...#."}},
        {'5', {"#####", "#....", "####.", "....#", "....#", "#...#", ".###."}},
        {'6', {"..#..", ".#...", "#....", "####.", "#...#", "#...#", ".###."}},
        {'7', {"#####", "....#", "...#.", "..#..", ".#...", ".#...", ".#..."}},
        {'8', {".###.", "#...#", "#...#", ".###.", "#...#", "#...#", ".###."}},
        {'9', {".###.", "#...#", "#...#", ".####", "....#", "...#.", "..#.."}},
        {'a', {".....", ".....", ".####", "....#", ".####", "#...#", ".####"}},
        {'b', {"#....", "#....", "####.", "#...#", "#...#", "#...#", "####."}},
        {'c', {".....", ".....", ".####", "#....", "#....", "#....", ".####"}},
        {'d', {"....#", "....#", ".####", "#...#", "#...#", "#...#", ".####"}},
        {'e', {".....", ".....", ".###.", "#...#", "#####", "#....", ".###."}},
        {'f', {"..##.", ".#..#", ".#...", "####.", ".#...", ".#...", ".#..."}},
        {'g', {".....", ".####", "#...#", "#...#", ".####", "....#", ".###."}},
        {'h', {"#....", "#....", "####.", "#...#", "#...#", "#...#", "#...#"}},
        {'i', {"..#..", ".....", ".##..", "..#..", "..#..", "..#..", ".###."}},
        {'j', {"...#.", ".....", "..##.", "...#.", "...#.", "...#.", ".##.."}},
        {'k', {"#....", "#....", "#..#.", "#.#..", "##...", "#.#..", "#..#."}},
        {'l', {".##..", "..#..", "..#..", "..#..", "..#..", "..#..", ".###."}},
        {'m', {".....", ".....", "##.#.", "#.#.#", "#.#.#", "#.#.#", "#.#.#"}},
        {'n', {".....", ".....", "####.", "#...#", "#...#", "#...#", "#...#"}},
        {'o', {".....", ".....", ".###.", "#...#", "#...#", "#...#", ".###."}},
        {'p', {".....", ".....", "####.", "#...#", "####.", "#....", "#...."}},
        {'q', {".....", ".....", ".####", "#...#", ".####", "....#", "....#"}},
        {'r', {".....", ".....", "#.##.", "##..#", "#....", "#....", "#...."}},
        {'s', {".....", ".....", ".####", "#....", ".###.", "....#", "####."}},
        {'t', {".#...", ".#...", "####.", ".#...", ".#...", ".#..#", "..##."}},
        {'u', {".....", ".....", "#...#", "#...#", "#...#", "#..##", ".##.#"}},
        {'v', {".....", ".....", "#...#", "#...#", "#...#", ".#.#.", "..#.."}},
        {'w', {".....", ".....", "#.#.#", "#.#.#", "#.#.#", "#.#.#", ".#.#."}},
        {'x', {".....", ".....", "#...#", ".#.#.", "..#..", ".#.#.", "#...#"}},
        {'y', {".....", ".....", "#...#", "#...#", ".####", "....#", ".###."}},
        {'z', {".....", ".....", "#####", "...#.", "..#..", ".#...", "#####"}},
        {'"', {".#.#.", ".#.#.", ".#.#.", ".....", ".....", ".....", "....."}},
        {',', {".....", ".....", ".....", ".....", ".##..", ".##..", ".#..."}},
        {';', {".....", ".##..", ".##..", ".....", ".##..", ".##..", ".#..."}},
        {'=', {".....", ".....", "#####", ".....", "#####", ".....", "....."}},
        {'*', {".....", "#.#.#", ".###.", "#####", ".###.", "#.#.#", "....."}},
        {'%', {"##..#", "##.#.", "....#", "...#.", "..#..", ".#...", "#..##"}},
        {'&', {".##..", "#..#.", "#.#..", ".#...", "#.#.#", "#..#.", ".##.#"}},
        {'@', {".###.", "#...#", "#.###", "#.#.#", "#.##.", "#....", ".###."}},
        {'[', {"..###", "..#..", "..#..", "..#..", "..#..", "..#..", "..###"}},
        {']', {"###..", "..#..", "..#..", "..#..", "..#..", "..#..", "###.."}},
        {'{', {"...##", "..#..", "..#..", ".##..", "..#..", "..#..", "...##"}},
        {'}', {"##...", "..#..", "..#..", "..##.", "..#..", "..#..", "##..."}},
        {'|', {"..#..", "..#..", "..#..", "..#..", "..#..", "..#..", "..#.."}},
        {'~', {".....", ".....", ".##.#", "#..##", ".....", ".....", "....."}},
        {'$', {"..#..", ".####", "#.#..", ".###.", "..#.#", "####.", "..#.."}},
        {'#', {".#.#.", ".#.#.", "#####", ".#.#.", "#####", ".#.#.", ".#.#."}},
        {' ', {".....", ".....", ".....", ".....", ".....", ".....", "....."}},
        {'-', {".....", ".....", ".....", "#####", ".....", ".....", "....."}},
        {'.', {".....", ".....", ".....", ".....", ".....", ".##..", ".##.."}},
        {':', {".....", ".##..", ".##..", ".....", ".##..", ".##..", "....."}},
        {'!', {"..#..", "..#..", "..#..", "..#..", "..#..", ".....", "..#.."}},
        {'/', {"....#", "....#", "...#.", "..#..", ".#...", "#....", "#...."}},
        {'\'', {"..#..", "..#..", ".#...", ".....", ".....", ".....", "....."}},
        {'(', {"...#.", "..#..", ".#...", ".#...", ".#...", "..#..", "...#."}},
        {')', {".#...", "..#..", "...#.", "...#.", "...#.", "..#..", ".#..."}},
        {'+', {".....", "..#..", "..#..", "#####", "..#..", "..#..", "....."}},
        {'?', {".###.", "#...#", "....#", "..##.", "..#..", ".....", "..#.."}},
        {'>', {"#....", ".#...", "..#..", "...#.", "..#..", ".#...", "#...."}},
        {'<', {"....#", "...#.", "..#..", ".#...", "..#..", "...#.", "....#"}},
        {'_', {".....", ".....", ".....", ".....", ".....", ".....", "#####"}},
    };
    return f;
}

struct Canvas {
    uint8_t* px;
    int w, h;
    // a28: Japanese UI mode draws ASCII from the embedded
    // Japanese face (proportional); English mode uses the
    // 5x7 pixel font. Renderers set this from the view's
    // language; default keeps the English look.
    bool japaneseLatin = false;
    void blend(int x, int y, Color c) {
        if (x < 0 || y < 0 || x >= w || y >= h) return;
        uint8_t* p = px + (y * w + x) * 4;
        float a = c.a / 255.0f;
        p[0] = (uint8_t)(c.r * a + p[0] * (1 - a));
        p[1] = (uint8_t)(c.g * a + p[1] * (1 - a));
        p[2] = (uint8_t)(c.b * a + p[2] * (1 - a));
        p[3] = (uint8_t)std::max<int>(p[3], c.a);
    }
    void fillRect(int x, int y, int rw, int rh, Color c) {
        for (int j = y; j < y + rh; ++j)
            for (int i = x; i < x + rw; ++i) blend(i, j, c);
    }
    void roundedRect(int x, int y, int rw, int rh, int r, Color c) {
        for (int j = y; j < y + rh; ++j)
            for (int i = x; i < x + rw; ++i) {
                int cx = std::clamp(i, x + r, x + rw - 1 - r);
                int cy = std::clamp(j, y + r, y + rh - 1 - r);
                int dx = i - cx, dy = j - cy;
                if (dx * dx + dy * dy <= r * r) blend(i, j, c);
            }
    }
    void circle(int cx, int cy, int r, Color c) {
        for (int j = cy - r; j <= cy + r; ++j)
            for (int i = cx - r; i <= cx + r; ++i) {
                int dx = i - cx, dy = j - cy;
                if (dx * dx + dy * dy <= r * r) blend(i, j, c);
            }
    }
    void ellipse(int cx, int cy, int rx, int ry, Color c) {
        for (int j = cy - ry; j <= cy + ry; ++j)
            for (int i = cx - rx; i <= cx + rx; ++i) {
                float dx = (i - cx) / (float)rx, dy = (j - cy) / (float)ry;
                if (dx * dx + dy * dy <= 1.0f) blend(i, j, c);
            }
    }
    void triangle(int x0, int y0, int x1, int y1, int x2, int y2, Color c) {
        int minx = std::min({x0, x1, x2}), maxx = std::max({x0, x1, x2});
        int miny = std::min({y0, y1, y2}), maxy = std::max({y0, y1, y2});
        auto edge = [](int ax, int ay, int bx, int by, int px, int py) {
            return (px - ax) * (by - ay) - (py - ay) * (bx - ax);
        };
        for (int j = miny; j <= maxy; ++j)
            for (int i = minx; i <= maxx; ++i) {
                int e0 = edge(x0, y0, x1, y1, i, j);
                int e1 = edge(x1, y1, x2, y2, i, j);
                int e2 = edge(x2, y2, x0, y0, i, j);
                if ((e0 >= 0 && e1 >= 0 && e2 >= 0) ||
                    (e0 <= 0 && e1 <= 0 && e2 <= 0))
                    blend(i, j, c);
            }
    }
    // Thick line segment with round caps (for the logo mark).
    void line(int x0, int y0, int x1, int y1, int thickness, Color c) {
        int r = std::max(1, thickness / 2);
        int minx = std::min(x0, x1) - r, maxx = std::max(x0, x1) + r;
        int miny = std::min(y0, y1) - r, maxy = std::max(y0, y1) + r;
        float dx = (float)(x1 - x0), dy = (float)(y1 - y0);
        float len2 = dx * dx + dy * dy;
        for (int j = miny; j <= maxy; ++j)
            for (int i = minx; i <= maxx; ++i) {
                float t = len2 == 0 ? 0
                          : ((i - x0) * dx + (j - y0) * dy) / len2;
                t = std::clamp(t, 0.0f, 1.0f);
                float px = x0 + t * dx - i, py = y0 + t * dy - j;
                if (px * px + py * py <= (float)(r * r)) blend(i, j, c);
            }
    }
    // Advance width of one codepoint: ASCII keeps the 5x7 cell
    // (6*scale) in English mode, Japanese gets a square cell
    // (8*scale, so scale 2/3/4 -> 16/24/32px, close to the
    // ASCII line heights). a28: Japanese mode gives ASCII the
    // embedded face's proportional advance instead (mostly
    // narrower than 6*scale; m/@/% a little wider), so layout
    // code must go through textWidth/charAdvance, not assume
    // a fixed ASCII cell.
    // a45: ASCII at scale >= 4 comes from the embedded face
    // (proportional) in both languages; below that, English
    // mode keeps the 5x7 pixel font's fixed cell.
    bool embeddedLatin(int scale) const {
        return japaneseLatin || scale >= 4;
    }
    int charAdvance(uint32_t cp, int scale) const {
        if (cp >= 0x80) return 8 * scale;
        if (embeddedLatin(scale)) {
            int adv = jpLatinAdvancePx(cp, scale);
            if (adv > 0) return adv;
        }
        return 6 * scale;
    }
    // Decode one UTF-8 codepoint at byte offset i (advanced past
    // it). Invalid bytes decode as '?' consuming one byte.
    static uint32_t decodeUtf8(const std::string& s, size_t& i) {
        auto byte = [&](size_t k) -> uint32_t {
            return k < s.size() ? (uint8_t)s[k] : 0;
        };
        uint32_t b0 = byte(i);
        if (b0 < 0x80) { ++i; return b0; }
        int len = (b0 & 0xE0) == 0xC0 ? 2
                  : (b0 & 0xF0) == 0xE0 ? 3
                  : (b0 & 0xF8) == 0xF0 ? 4 : 0;
        if (len == 0) { ++i; return '?'; }
        uint32_t cp = b0 & (0x7F >> len);
        for (int k = 1; k < len; ++k) {
            uint32_t bk = byte(i + k);
            if ((bk & 0xC0) != 0x80) { ++i; return '?'; }
            cp = (cp << 6) | (bk & 0x3F);
        }
        i += (size_t)len;
        return cp;
    }
    int textWidth(const std::string& s, int scale) const {
        int w = 0;
        uint32_t last = 0;
        size_t i = 0;
        while (i < s.size()) {
            last = decodeUtf8(s, i);
            w += charAdvance(last, scale);
        }
        if (w == 0) return 0;
        // The fixed cells carry one scale of trailing spacing
        // that is not part of the visible width. a28: a
        // proportional Latin advance already ends at the
        // glyph's right bearing, so nothing is trimmed when
        // the string ends in Japanese-mode ASCII.
        if (embeddedLatin(scale) && last < 0x80 &&
            jpLatinAdvancePx(last, scale) > 0)
            return w;
        return w - scale;
    }
    // One embedded-face glyph (Japanese, or Latin from the
    // same face): the 48x48 grayscale source (a45; 16x16
    // before) scaled into the 8*scale square cell (alpha from
    // coverage), top-left at (gx, gy). False when the
    // codepoint is not in the embedded set. Downscaling
    // area-averages the source box each destination pixel
    // covers, so small text keeps its stroke weight instead
    // of aliasing; upscaling past 48 (the scale-7 panel
    // title, cell 56) is bilinear, which from a 48px source
    // is smooth rather than stepped.
    bool embeddedGlyph(uint32_t cp, int gx, int gy, int cell,
                       Color c) {
        constexpr int kSrc = 48;
        if (jpGlyphPixel(cp, 0, 0) < 0) return false;
        auto srcPx = [&](int x, int y) -> float {
            x = std::clamp(x, 0, kSrc - 1);
            y = std::clamp(y, 0, kSrc - 1);
            return (float)jpGlyphPixel(cp, x, y);
        };
        for (int row = 0; row < cell; ++row) {
            float sy0 = row * (float)kSrc / cell;
            float sy1 = (row + 1) * (float)kSrc / cell;
            for (int col = 0; col < cell; ++col) {
                float sx0 = col * (float)kSrc / cell;
                float sx1 = (col + 1) * (float)kSrc / cell;
                float cov;
                if (cell <= kSrc) {
                    // Area average over [sx0,sx1) x [sy0,sy1)
                    // with fractional edge weights.
                    float sum = 0;
                    for (int y = (int)sy0; y < (int)std::ceil(sy1);
                         ++y) {
                        float wy = std::min(sy1, y + 1.0f) -
                                   std::max(sy0, (float)y);
                        if (wy <= 0) continue;
                        for (int x = (int)sx0;
                             x < (int)std::ceil(sx1); ++x) {
                            float wx = std::min(sx1, x + 1.0f) -
                                       std::max(sx0, (float)x);
                            if (wx <= 0) continue;
                            sum += srcPx(x, y) * wx * wy;
                        }
                    }
                    cov = sum / ((sx1 - sx0) * (sy1 - sy0));
                } else {
                    float fx = (col + 0.5f) * kSrc / cell - 0.5f;
                    float fy = (row + 0.5f) * kSrc / cell - 0.5f;
                    int x0 = (int)std::floor(fx);
                    int y0 = (int)std::floor(fy);
                    float tx = fx - x0, ty = fy - y0;
                    cov = srcPx(x0, y0) * (1 - tx) * (1 - ty) +
                          srcPx(x0 + 1, y0) * tx * (1 - ty) +
                          srcPx(x0, y0 + 1) * (1 - tx) * ty +
                          srcPx(x0 + 1, y0 + 1) * tx * ty;
                }
                if (cov <= 0) continue;
                Color gc = c;
                gc.a = (uint8_t)(c.a * std::min(cov, 255.0f) / 255.0f);
                blend(gx + col, gy + row, gc);
            }
        }
        return true;
    }
    void text(int x, int y, const std::string& s, int scale, Color c) {
        int cx = x;
        size_t i = 0;
        while (i < s.size()) {
            uint32_t cp = decodeUtf8(s, i);
            // Embedded-face cell, vertically centered on the
            // 7*scale ASCII line (same for Japanese glyphs
            // and a28 Latin, so mixed text shares a baseline).
            int cell = 8 * scale;
            int gy = y + (7 * scale - cell) / 2;
            if (cp < 0x80 && embeddedLatin(scale) &&
                jpLatinAdvancePx(cp, scale) > 0) {
                // a28/a45: Latin from the embedded face. The
                // glyph bitmap carries the same proportional
                // left offset that centers fullwidth glyphs in
                // their cell; cancel it so the ink starts at
                // the proportional advance origin. Ink may
                // paint past the advance into the next cell
                // (transparent elsewhere), which is fine.
                embeddedGlyph(cp, cx - cell / 16, gy, cell, c);
            } else if (cp < 0x80) {
                auto it = font().find(char(cp));
                if (it != font().end()) {
                    for (int row = 0; row < 7; ++row)
                        for (int col = 0; col < 5; ++col)
                            if (it->second[row][col] == '#')
                                fillRect(cx + col * scale,
                                         y + row * scale, scale, scale, c);
                }
            } else if (cp == 0x3000) {
                // Ideographic space: blank cell, no tofu.
            } else if (!embeddedGlyph(cp, cx, gy, cell, c)) {
                // Missing glyph: hollow box (tofu).
                for (int k = 0; k < cell; ++k) {
                    blend(cx + k, gy, c);
                    blend(cx + k, gy + cell - 1, c);
                    blend(cx, gy + k, c);
                    blend(cx + cell - 1, gy + k, c);
                }
            }
            cx += charAdvance(cp, scale);
        }
    }
    void textCentered(int cx, int y, const std::string& s, int scale, Color c) {
        text(cx - textWidth(s, scale) / 2, y, s, scale, c);
    }
};

// Generic Muse mark (a22): a simple, original emblem for the
// app -- a teal-ringed medallion holding an abstract "M" whose
// middle peak dips like a voice waveform, with an amber dot
// above it. Deliberately not any specific character/avatar and
// not a copy of an official logo. Shared by the wrist panel,
// the dashboard header, and the dashboard tab thumbnail so all
// three stay identical. Geometry is authored at r=56 and
// scaled, matching the sizes those callers already used.
inline void drawMuseMark(Canvas& c, int cx, int cy, int r) {
    float s = r / 56.0f;
    auto X = [&](float dx) { return cx + (int)std::lround(dx * s); };
    auto Y = [&](float dy) { return cy + (int)std::lround(dy * s); };
    c.circle(cx, cy, r, Color{19, 78, 74, 255});          // teal ring
    c.circle(cx, cy, std::max(1, r - std::max(2, (int)std::lround(4 * s))),
             Color{13, 36, 48, 255});                     // inner disc
    int thick = std::max(3, (int)std::lround(10 * s));
    Color stroke{45, 212, 191, 255};                      // teal "M"
    // M: up, down to the center dip, up, down. Round caps/joins
    // come from Canvas::line, so the corners read soft.
    c.line(X(-27), Y(26), X(-27), Y(-16), thick, stroke);
    c.line(X(-27), Y(-16), X(0), Y(8), thick, stroke);
    c.line(X(0), Y(8), X(27), Y(-16), thick, stroke);
    c.line(X(27), Y(-16), X(27), Y(26), thick, stroke);
    // Amber dot above the dip: a voice/spark accent.
    c.circle(cx, Y(-27), std::max(2, (int)std::lround(7 * s)), kAccent);
}

// a24: the connected Muse's avatar in the same medallion the
// generic mark uses: teal ring, image center-cropped to a
// square and clipped to the inner circle (bilinear sampling,
// alpha-blended over the inner disc so transparent avatars
// still read). The image is whatever that Muse's avatar
// actually is, fetched at runtime; no design is assumed.
inline void drawAvatarImage(Canvas& c, int cx, int cy, int r,
                            const AvatarImage& img) {
    float s = r / 56.0f;
    c.circle(cx, cy, r, Color{19, 78, 74, 255});  // teal ring
    int inner = std::max(1, r - std::max(2, (int)std::lround(4 * s)));
    c.circle(cx, cy, inner, Color{13, 36, 48, 255});
    if (!img.valid()) return;
    // Center-crop source square.
    int side = std::min(img.width, img.height);
    int sx0 = (img.width - side) / 2, sy0 = (img.height - side) / 2;
    auto sample = [&](float u, float v, int ch) -> float {
        // u,v in [0,1) across the cropped square.
        float fx = sx0 + u * side - 0.5f;
        float fy = sy0 + v * side - 0.5f;
        int x0 = (int)std::floor(fx), y0 = (int)std::floor(fy);
        float tx = fx - x0, ty = fy - y0;
        auto px = [&](int x, int y) -> float {
            x = std::clamp(x, sx0, sx0 + side - 1);
            y = std::clamp(y, sy0, sy0 + side - 1);
            return img.rgba[((size_t)y * img.width + x) * 4 + ch];
        };
        return px(x0, y0) * (1 - tx) * (1 - ty) +
               px(x0 + 1, y0) * tx * (1 - ty) +
               px(x0, y0 + 1) * (1 - tx) * ty +
               px(x0 + 1, y0 + 1) * tx * ty;
    };
    for (int j = cy - inner; j <= cy + inner; ++j) {
        for (int i = cx - inner; i <= cx + inner; ++i) {
            int dx = i - cx, dy = j - cy;
            float d2 = (float)(dx * dx + dy * dy);
            if (d2 > (float)(inner * inner)) continue;
            float u = (dx + inner + 0.5f) / (2.0f * inner);
            float v = (dy + inner + 0.5f) / (2.0f * inner);
            Color col{(uint8_t)std::lround(sample(u, v, 0)),
                      (uint8_t)std::lround(sample(u, v, 1)),
                      (uint8_t)std::lround(sample(u, v, 2)),
                      (uint8_t)std::lround(sample(u, v, 3))};
            // Soft edge: fade the outermost pixel ring.
            float d = std::sqrt(d2);
            if (d > inner - 1.0f)
                col.a = (uint8_t)(col.a *
                                  std::clamp(inner - d, 0.0f, 1.0f));
            c.blend(i, j, col);
        }
    }
}

// b3: the avatar as a tall rectangle (chat-log column
// during a call, where the call screen's large animated
// figure is shown nearly full-body). Same teal frame as
// the medallion, but the image fills the rectangle
// (cover-cropped to its aspect) instead of a circle.
// Falls back to the generic mark when no image is held.
inline void drawAvatarRect(Canvas& c, int x, int y, int w, int h,
                           const AvatarImagePtr& avatar) {
    c.roundedRect(x, y, w, h, 18, Color{19, 78, 74, 255});
    int ix = x + 4, iy = y + 4, iw = w - 8, ih = h - 8;
    c.roundedRect(ix, iy, iw, ih, 14, Color{13, 36, 48, 255});
    if (!avatar || !avatar->valid()) {
        drawMuseMark(c, x + w / 2, y + h / 2,
                     std::min(w, h) / 3);
        return;
    }
    const AvatarImage& img = *avatar;
    // Cover-crop the source to the rectangle's aspect.
    float want = (float)iw / (float)ih;
    float have = (float)img.width / (float)img.height;
    float sw = (float)img.width, sh = (float)img.height;
    if (have > want) sw = sh * want;
    else sh = sw / want;
    float sx0 = (img.width - sw) / 2.0f;
    float sy0 = (img.height - sh) / 2.0f;
    auto sample = [&](float u, float v, int ch) -> float {
        float fx = sx0 + u * sw - 0.5f;
        float fy = sy0 + v * sh - 0.5f;
        int x0 = (int)std::floor(fx), y0 = (int)std::floor(fy);
        float tx = fx - x0, ty = fy - y0;
        auto px = [&](int px_, int py_) -> float {
            px_ = std::clamp(px_, 0, img.width - 1);
            py_ = std::clamp(py_, 0, img.height - 1);
            return img.rgba[((size_t)py_ * img.width + px_) * 4 + ch];
        };
        return px(x0, y0) * (1 - tx) * (1 - ty) +
               px(x0 + 1, y0) * tx * (1 - ty) +
               px(x0, y0 + 1) * (1 - tx) * ty +
               px(x0 + 1, y0 + 1) * tx * ty;
    };
    for (int j = iy; j < iy + ih; ++j) {
        for (int i = ix; i < ix + iw; ++i) {
            int cx = std::clamp(i, ix + 14, ix + iw - 1 - 14);
            int cy = std::clamp(j, iy + 14, iy + ih - 1 - 14);
            int dx = i - cx, dy = j - cy;
            if (dx * dx + dy * dy > 14 * 14) continue;
            float u = (i - ix + 0.5f) / (float)iw;
            float v = (j - iy + 0.5f) / (float)ih;
            Color col{(uint8_t)std::lround(sample(u, v, 0)),
                      (uint8_t)std::lround(sample(u, v, 1)),
                      (uint8_t)std::lround(sample(u, v, 2)),
                      (uint8_t)std::lround(sample(u, v, 3))};
            c.blend(i, j, col);
        }
    }
}

// Top-left icon: the connected Muse's avatar once fetched,
// otherwise the generic Muse mark. One helper so the wrist
// panel, settings header and dashboard tab thumbnail can never
// disagree about which is shown.
inline void drawMuseIcon(Canvas& c, int cx, int cy, int r,
                         const AvatarImagePtr& avatar) {
    if (avatar && avatar->valid())
        drawAvatarImage(c, cx, cy, r, *avatar);
    else
        drawMuseMark(c, cx, cy, r);
}

inline Color statusColor(Status s) {
    switch (s) {
        case Status::Listening: return kTalkActive;
        case Status::Speaking: return kAccent;
        case Status::InCall: return kTalk;
        case Status::Idle: return kMutedText;
    }
    return kMutedText;
}

}  // namespace muse_voice
