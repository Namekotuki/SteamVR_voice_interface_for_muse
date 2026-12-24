#include "muse_voice/avatar.hpp"
#include <algorithm>
#include <cmath>
#include "muse_voice/json.hpp"

namespace muse_voice {

bool decodeBase64(const std::string& text,
                  std::vector<uint8_t>& out) {
    out.clear();
    auto value = [](char c) -> int {
        if (c >= 'A' && c <= 'Z') return c - 'A';
        if (c >= 'a' && c <= 'z') return c - 'a' + 26;
        if (c >= '0' && c <= '9') return c - '0' + 52;
        if (c == '+') return 62;
        if (c == '/') return 63;
        return -1;
    };
    uint32_t acc = 0;
    int bits = 0;
    bool padded = false;
    for (char c : text) {
        if (c == '=') {
            padded = true;
            continue;
        }
        if (c == '\n' || c == '\r' || c == ' ' || c == '\t')
            continue;
        if (padded) return false;  // data after padding
        int v = value(c);
        if (v < 0) return false;
        acc = (acc << 6) | (uint32_t)v;
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            out.push_back((uint8_t)(acc >> bits));
        }
    }
    // Leftover bits must be fewer than one byte's worth of
    // padding; a remainder of 6+ means a truncated final group.
    return bits < 6;
}

bool parseAvatarFetchResult(const std::string& json,
                            AvatarImage& out,
                            std::string* errorOut) {
    auto fail = [&](const std::string& why) {
        if (errorOut) *errorOut = why;
        return false;
    };
    Json root;
    if (!parseJson(json, root) || !root.isObject())
        return fail("bad-json");
    if (!root["ok"].asBool(false)) {
        std::string err = root["error"].asString();
        return fail(err.empty() ? "fetch-failed" : err);
    }
    int w = (int)root["w"].asNumber(0);
    int h = (int)root["h"].asNumber(0);
    // The fetch script renders at 128x128; accept a small range
    // around that but nothing that could blow up memory.
    if (w < 8 || h < 8 || w > 512 || h > 512)
        return fail("bad-size");
    std::vector<uint8_t> rgba;
    if (!decodeBase64(root["rgba"].asString(), rgba))
        return fail("bad-base64");
    if (rgba.size() != (size_t)w * (size_t)h * 4)
        return fail("size-mismatch");
    out.width = w;
    out.height = h;
    out.rgba = std::move(rgba);
    if (errorOut) errorOut->clear();
    return true;
}

AvatarImagePtr makePreviewAvatarImage() {
    // Abstract gradient + soft circles (preview only, see the
    // header comment): enough to verify circular clipping,
    // scaling and alpha blending without depicting anyone.
    const int n = 128;
    auto img = std::make_shared<AvatarImage>();
    img->width = n;
    img->height = n;
    img->rgba.resize((size_t)n * n * 4);
    for (int y = 0; y < n; ++y) {
        for (int x = 0; x < n; ++x) {
            float fx = x / (float)(n - 1), fy = y / (float)(n - 1);
            float r = 30 + 120 * fx;
            float g = 90 + 110 * (1.0f - fy);
            float b = 150 + 80 * fy;
            // Two soft light blobs so scaling/clipping is visible.
            auto blob = [&](float cx, float cy, float rad,
                            float strength) {
                float dx = fx - cx, dy = fy - cy;
                float d = std::sqrt(dx * dx + dy * dy) / rad;
                float s = strength *
                          std::max(0.0f, 1.0f - d * d);
                r += 90 * s;
                g += 80 * s;
                b += 40 * s;
            };
            blob(0.38f, 0.36f, 0.42f, 1.0f);
            blob(0.68f, 0.72f, 0.36f, 0.7f);
            uint8_t* p = &img->rgba[((size_t)y * n + x) * 4];
            p[0] = (uint8_t)std::clamp(r, 0.0f, 255.0f);
            p[1] = (uint8_t)std::clamp(g, 0.0f, 255.0f);
            p[2] = (uint8_t)std::clamp(b, 0.0f, 255.0f);
            p[3] = 255;
        }
    }
    return img;
}

}  // namespace muse_voice
