#pragma once
// Shared software-rendering primitives (colors, embedded Noto Sans bitmap font, Canvas)
// used by both the wrist panel (panel.cpp) and the SteamVR dashboard
// settings panel (dashboard.cpp). Internal header: not part of the
// public core API in include/muse_voice/.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <map>
#include <string>
#include <utility>
#include <vector>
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

// Text is drawn from the embedded Noto Sans CJK JP Bold
// bitmap face (jp_font.hpp: JIS X 0208 non-kanji + level-1
// kanji, printable ASCII, 4 gray levels; 48x48 glyphs).
// ASCII/Latin uses the same face with natural proportional
// advances in both English and Japanese UI modes, so English
// text is smooth Noto Sans rather than the old 5x7 pixel font.
// Codepoints outside the embedded set draw as a hollow box.
struct Canvas {
    uint8_t* px;
    int w, h;
    // Kept for renderer call-site compatibility; Latin now
    // always uses the embedded Noto Sans face in both modes.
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
    // Filled polygon (even-odd), 3x3 supersampled so curved
    // icon outlines stay smooth at panel sizes. Points are
    // canvas pixel coordinates (floats).
    void fillPolygon(const std::vector<std::pair<float, float>>& pts,
                     Color c) {
        if (pts.size() < 3) return;
        float minx = pts[0].first, maxx = pts[0].first;
        float miny = pts[0].second, maxy = pts[0].second;
        for (auto& p : pts) {
            minx = std::min(minx, p.first);
            maxx = std::max(maxx, p.first);
            miny = std::min(miny, p.second);
            maxy = std::max(maxy, p.second);
        }
        auto inside = [&](float x, float y) {
            bool in = false;
            for (size_t i = 0, j = pts.size() - 1; i < pts.size();
                 j = i++) {
                float xi = pts[i].first, yi = pts[i].second;
                float xj = pts[j].first, yj = pts[j].second;
                if ((yi > y) != (yj > y) &&
                    x < (xj - xi) * (y - yi) / (yj - yi) + xi)
                    in = !in;
            }
            return in;
        };
        for (int j = (int)std::floor(miny); j <= (int)std::ceil(maxy);
             ++j)
            for (int i = (int)std::floor(minx);
                 i <= (int)std::ceil(maxx); ++i) {
                int hits = 0;
                for (int sy = 0; sy < 3; ++sy)
                    for (int sx = 0; sx < 3; ++sx)
                        if (inside(i + (sx + 0.5f) / 3.0f,
                                   j + (sy + 0.5f) / 3.0f))
                            ++hits;
                if (!hits) continue;
                Color gc = c;
                gc.a = (uint8_t)(c.a * hits / 9);
                blend(i, j, gc);
            }
    }
    // Advance width of one codepoint: ASCII uses the embedded
    // Noto Sans face's proportional advance in both languages;
    // Japanese gets a square cell (8*scale).
    bool embeddedLatin(int) const { return true; }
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
        // A proportional Latin advance already ends at the
        // glyph's right bearing, so nothing is trimmed when
        // the string ends in ASCII; Japanese cells carry one
        // scale of trailing spacing.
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
                // Latin from the embedded Noto Sans face. The
                // glyph bitmap carries the same proportional
                // left offset that centers fullwidth glyphs in
                // their cell; cancel it so the ink starts at
                // the proportional advance origin. Ink may
                // paint past the advance into the next cell
                // (transparent elsewhere), which is fine.
                embeddedGlyph(cp, cx - cell / 16, gy, cell, c);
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
    // Cell-sized text for fractional scales the integer
    // scale ladder cannot express: the panel current-chat
    // line is scale 2.5 (20px cell, between the too-small
    // scale 2 and the name-starving scale 3; user-confirmed
    // 2026-12-27). Always the embedded face; ASCII keeps
    // its proportional advance scaled to the cell.
    int charAdvanceCell(uint32_t cp, int cell) const {
        if (cp >= 0x80) return cell;
        int q = jpLatinAdvancePx(cp, 8);  // design advance
        if (q > 0) return std::max(1, (q * cell + 32) / 64);
        return cell * 3 / 4;
    }
    int textWidthCell(const std::string& s, int cell) const {
        int w = 0;
        size_t i = 0;
        while (i < s.size())
            w += charAdvanceCell(decodeUtf8(s, i), cell);
        return w;
    }
    // (x, y) is the cell top-left.
    void textCell(int x, int y, const std::string& s, int cell,
                  Color c) {
        int cx = x;
        size_t i = 0;
        while (i < s.size()) {
            uint32_t cp = decodeUtf8(s, i);
            if (cp == 0x3000) {
                // Ideographic space: blank cell.
            } else if (cp < 0x80 &&
                       jpLatinAdvancePx(cp, 8) > 0) {
                embeddedGlyph(cp, cx - cell / 16, y, cell, c);
            } else if (!embeddedGlyph(cp, cx, y, cell, c)) {
                for (int k = 0; k < cell; ++k) {
                    blend(cx + k, y, c);
                    blend(cx + k, y + cell - 1, c);
                    blend(cx, y + k, c);
                    blend(cx + cell - 1, y + k, c);
                }
            }
            cx += charAdvanceCell(cp, cell);
        }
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

// Material Symbols glyph geometry (24x24 viewBox, Apache-2.0
// icon set) for the call / mic marks, flattened to polygons
// at draw time. The handset shape matches the mark Muse's
// own call UI uses; an arc+blocks approximation read as
// unnatural on the panel (user report, preview v2-v3).
struct GlyphSeg {
    bool cubic;  // false: line to (x,y); true: cubic via
                 // (x1,y1) (x2,y2) to (x,y)
    float x1, y1, x2, y2, x, y;
};
inline void drawGlyph(Canvas& c, float startX, float startY,
                      const std::vector<GlyphSeg>& segs, float cx,
                      float cy, float size, Color col,
                      float rotateDeg = 0) {
    float scale = size / 24.0f;
    float rad = rotateDeg * 3.14159265f / 180.0f;
    float cs = std::cos(rad), sn = std::sin(rad);
    auto map = [&](float gx, float gy) {
        float dx = (gx - 12.0f) * scale, dy = (gy - 12.0f) * scale;
        return std::pair<float, float>{cx + dx * cs - dy * sn,
                                       cy + dx * sn + dy * cs};
    };
    std::vector<std::pair<float, float>> pts;
    pts.push_back(map(startX, startY));
    float px = startX, py = startY;
    for (const GlyphSeg& s : segs) {
        if (!s.cubic) {
            pts.push_back(map(s.x, s.y));
        } else {
            constexpr int kSteps = 16;
            for (int i = 1; i <= kSteps; ++i) {
                float t = i / (float)kSteps, u = 1 - t;
                float gx = u * u * u * px + 3 * u * u * t * s.x1 +
                           3 * u * t * t * s.x2 + t * t * t * s.x;
                float gy = u * u * u * py + 3 * u * u * t * s.y1 +
                           3 * u * t * t * s.y2 + t * t * t * s.y;
                pts.push_back(map(gx, gy));
            }
        }
        px = s.x;
        py = s.y;
    }
    c.fillPolygon(pts, col);
}

// Phone handset (Material "call"). hangUp rotates the same
// glyph 135 degrees so the arc bulges up and both ends point
// down: the standard call-end mark.
inline void drawCallIcon(Canvas& c, float cx, float cy, float size,
                         Color col, bool hangUp) {
    static const std::vector<GlyphSeg> kCall = {
        {true, 8.06f, 13.62f, 10.38f, 15.93f, 13.21f, 17.38f},
        {false, 0, 0, 0, 0, 15.41f, 15.18f},
        {true, 15.68f, 14.91f, 16.08f, 14.82f, 16.43f, 14.94f},
        {true, 17.55f, 15.31f, 18.76f, 15.51f, 20.0f, 15.51f},
        {true, 20.55f, 15.51f, 21.0f, 15.96f, 21.0f, 16.51f},
        {false, 0, 0, 0, 0, 21.0f, 20.0f},
        {true, 21.0f, 20.55f, 20.55f, 21.0f, 20.0f, 21.0f},
        {true, 10.61f, 21.0f, 3.0f, 13.39f, 3.0f, 4.0f},
        {true, 3.0f, 3.45f, 3.45f, 3.0f, 4.0f, 3.0f},
        {false, 0, 0, 0, 0, 7.5f, 3.0f},
        {true, 8.05f, 3.0f, 8.5f, 3.45f, 8.5f, 4.0f},
        {true, 8.5f, 5.25f, 8.7f, 6.45f, 9.07f, 7.57f},
        {true, 9.18f, 7.92f, 9.1f, 8.31f, 8.82f, 8.59f},
        {false, 0, 0, 0, 0, 6.62f, 10.79f},
    };
    drawGlyph(c, 6.62f, 10.79f, kCall, cx, cy, size, col,
              hangUp ? 135.0f : 0.0f);
}

// Microphone (Material "mic": capsule + cradle). muted adds
// the mic-off slash, with a background-colored gap under it
// so the slash reads over the glyph. slashCol defaults to
// the glyph color (wrist button); the HMD state bar passes
// an amber slash over its deep-amber bar.
inline void drawMicIcon(Canvas& c, float cx, float cy, float size,
                        Color col, bool muted, Color bg,
                        Color slashCol) {
    static const std::vector<GlyphSeg> kCapsule = {
        {true, 13.66f, 14.0f, 15.0f, 12.66f, 15.0f, 11.0f},
        {false, 0, 0, 0, 0, 15.0f, 5.0f},
        {true, 15.0f, 3.34f, 13.66f, 2.0f, 12.0f, 2.0f},
        {true, 10.34f, 2.0f, 9.0f, 3.34f, 9.0f, 5.0f},
        {false, 0, 0, 0, 0, 9.0f, 11.0f},
        {true, 9.0f, 12.66f, 10.34f, 14.0f, 12.0f, 14.0f},
    };
    static const std::vector<GlyphSeg> kCradle = {
        {true, 17.42f, 11.0f, 17.01f, 11.36f, 16.93f, 11.85f},
        {true, 16.52f, 14.2f, 14.47f, 16.0f, 12.0f, 16.0f},
        {true, 9.53f, 16.0f, 7.48f, 14.2f, 7.07f, 11.85f},
        {true, 6.99f, 11.36f, 6.58f, 11.0f, 6.09f, 11.0f},
        {true, 5.48f, 11.0f, 5.0f, 11.54f, 5.09f, 12.14f},
        {true, 5.58f, 15.14f, 7.98f, 17.49f, 11.0f, 17.92f},
        {false, 0, 0, 0, 0, 11.0f, 20.0f},
        {true, 11.0f, 20.55f, 11.45f, 21.0f, 12.0f, 21.0f},
        {true, 12.55f, 21.0f, 13.0f, 20.55f, 13.0f, 20.0f},
        {false, 0, 0, 0, 0, 13.0f, 17.92f},
        {true, 16.02f, 17.49f, 18.42f, 15.14f, 18.91f, 12.14f},
        {true, 19.01f, 11.54f, 18.52f, 11.0f, 17.91f, 11.0f},
    };
    drawGlyph(c, 12.0f, 14.0f, kCapsule, cx, cy, size, col);
    drawGlyph(c, 17.91f, 11.0f, kCradle, cx, cy, size, col);
    if (muted) {
        int x0 = (int)std::lround(cx - size * 0.42f);
        int y0 = (int)std::lround(cy + size * 0.42f);
        int x1 = (int)std::lround(cx + size * 0.42f);
        int y1 = (int)std::lround(cy - size * 0.42f);
        c.line(x0, y0, x1, y1, std::max(3, (int)(size * 0.17f)), bg);
        c.line(x0, y0, x1, y1, std::max(2, (int)(size * 0.09f)),
               slashCol);
    }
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

// Call-phase pill color: grey standby, amber connecting,
// green in call.
inline Color callPhaseColor(CallPhase phase) {
    switch (phase) {
        case CallPhase::Standby: return kMutedText;
        case CallPhase::Connecting: return kAccent;
        case CallPhase::InCall: return kTalk;
    }
    return kMutedText;
}

}  // namespace muse_voice
