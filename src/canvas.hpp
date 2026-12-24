#pragma once
// Shared software-rendering primitives (colors, 5x7 bitmap font, Canvas)
// used by both the wrist panel (panel.cpp) and the SteamVR dashboard
// settings panel (dashboard.cpp). Internal header: not part of the
// public core API in include/muse_voice/.
#include <algorithm>
#include <array>
#include <cstdint>
#include <map>
#include <string>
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
const Color kBlack{10, 10, 14, 255};

// Minimal 5x7 bitmap font (uppercase ASCII). Panel text is ASCII-only
// in this prototype; Japanese UI text needs a real font (see README).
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
    int textWidth(const std::string& s, int scale) const {
        return s.empty() ? 0 : (int)s.size() * 6 * scale - scale;
    }
    void text(int x, int y, const std::string& s, int scale, Color c) {
        int cx = x;
        for (char raw : s) {
            char ch = (raw >= 'a' && raw <= 'z') ? char(raw - 'a' + 'A') : raw;
            auto it = font().find(ch);
            if (it != font().end()) {
                for (int row = 0; row < 7; ++row)
                    for (int col = 0; col < 5; ++col)
                        if (it->second[row][col] == '#')
                            fillRect(cx + col * scale, y + row * scale, scale,
                                     scale, c);
            }
            cx += 6 * scale;
        }
    }
    void textCentered(int cx, int y, const std::string& s, int scale, Color c) {
        text(cx - textWidth(s, scale) / 2, y, s, scale, c);
    }
};

inline Color statusColor(Status s) {
    switch (s) {
        case Status::Listening: return kTalkActive;
        case Status::Speaking: return kAccent;
        case Status::Muted: return kDanger;
        case Status::InCall: return kTalk;
        case Status::Idle: return kMutedText;
    }
    return kMutedText;
}

}  // namespace muse_voice
