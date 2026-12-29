#include "muse_voice/avatar.hpp"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include "muse_voice/json.hpp"

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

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


// ---- a49 persistent avatar cache ------------------------------
// File layout: "MVA1" magic, width/height as little-endian
// u32, then width*height*4 raw RGBA bytes. Deliberately not
// PNG/JPEG: the fetch already delivers raw pixels and the
// renderer consumes raw pixels, so no codec is needed and a
// broken cache is trivially detectable by size.
namespace {
namespace fs = std::filesystem;
// Paths are UTF-8; on Windows go through wide strings so a
// non-ASCII user name in %LOCALAPPDATA% survives (a32).
fs::path fsPathUtf8(const std::string& utf8) {
#ifdef _WIN32
    if (utf8.empty()) return fs::path();
    int n = MultiByteToWideChar(CP_UTF8, 0, utf8.data(),
                                (int)utf8.size(), nullptr, 0);
    if (n <= 0) return fs::path();
    std::wstring w((size_t)n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, utf8.data(),
                        (int)utf8.size(), w.data(), n);
    return fs::path(w);
#else
    return fs::path(utf8);
#endif
}
void putU32(std::vector<uint8_t>& out, uint32_t v) {
    out.push_back((uint8_t)(v & 0xff));
    out.push_back((uint8_t)((v >> 8) & 0xff));
    out.push_back((uint8_t)((v >> 16) & 0xff));
    out.push_back((uint8_t)((v >> 24) & 0xff));
}
uint32_t getU32(const uint8_t* p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}
bool cacheSizeOk(int w, int h) {
    return w >= 8 && h >= 8 && w <= 512 && h <= 512;
}
}  // namespace

std::string avatarCachePath(const std::string& appDataDir) {
    if (appDataDir.empty()) return "";
    // Forward slash works on Windows too and keeps the
    // UTF-8 path handling in fsPathUtf8 simple.
    return appDataDir + "/avatar-cache.rgba";
}

bool saveAvatarCache(const std::string& path,
                     const AvatarImage& img) {
    if (path.empty() || !img.valid() ||
        !cacheSizeOk(img.width, img.height))
        return false;
    std::vector<uint8_t> bytes;
    bytes.reserve(12 + img.rgba.size());
    bytes.insert(bytes.end(), {'M', 'V', 'A', '1'});
    putU32(bytes, (uint32_t)img.width);
    putU32(bytes, (uint32_t)img.height);
    bytes.insert(bytes.end(), img.rgba.begin(), img.rgba.end());
    fs::path dest = fsPathUtf8(path);
    if (dest.empty()) return false;
    std::error_code ec;
    if (dest.has_parent_path())
        fs::create_directories(dest.parent_path(), ec);
    // Write-then-rename so a crash mid-save cannot leave a
    // half-written cache behind (load would reject it, but
    // the previous good cache would be lost).
    fs::path tmp = dest;
    tmp += ".tmp";
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        if (!out) return false;
        out.write((const char*)bytes.data(),
                  (std::streamsize)bytes.size());
        out.flush();
        if (!out.good()) {
            out.close();
            fs::remove(tmp, ec);
            return false;
        }
    }
    fs::rename(tmp, dest, ec);
    if (ec) {
        // Windows rename does not replace; remove + retry.
        std::error_code rec;
        fs::remove(dest, rec);
        ec.clear();
        fs::rename(tmp, dest, ec);
        if (ec) {
            fs::remove(tmp, rec);
            return false;
        }
    }
    return true;
}

AvatarImagePtr loadAvatarCache(const std::string& path) {
    if (path.empty()) return nullptr;
    fs::path src = fsPathUtf8(path);
    if (src.empty()) return nullptr;
    std::error_code ec;
    uintmax_t size = fs::file_size(src, ec);
    if (ec || size < 12 || size > 12 + (uintmax_t)512 * 512 * 4)
        return nullptr;
    std::ifstream in(src, std::ios::binary);
    if (!in) return nullptr;
    std::vector<uint8_t> bytes((size_t)size);
    in.read((char*)bytes.data(), (std::streamsize)bytes.size());
    if (!in.good() && !in.eof()) return nullptr;
    if (std::memcmp(bytes.data(), "MVA1", 4) != 0)
        return nullptr;
    int w = (int)getU32(&bytes[4]);
    int h = (int)getU32(&bytes[8]);
    if (!cacheSizeOk(w, h)) return nullptr;
    if (bytes.size() != 12 + (size_t)w * (size_t)h * 4)
        return nullptr;  // truncated / trailing junk
    auto img = std::make_shared<AvatarImage>();
    img->width = w;
    img->height = h;
    img->rgba.assign(bytes.begin() + 12, bytes.end());
    return img;
}

uint64_t avatarFingerprint(const AvatarImage& img) {
    // FNV-1a over dimensions + pixels: equality only, to
    // tell "same picture as before" from "page swapped it".
    uint64_t h = 1469598103934665603ull;
    auto mix = [&](uint8_t b) {
        h ^= b;
        h *= 1099511628211ull;
    };
    mix((uint8_t)(img.width & 0xff));
    mix((uint8_t)((img.width >> 8) & 0xff));
    mix((uint8_t)(img.height & 0xff));
    mix((uint8_t)((img.height >> 8) & 0xff));
    for (uint8_t b : img.rgba) mix(b);
    return h;
}

bool avatarLooksGeneric(const AvatarImage& img,
                        int* distinctColorsOut) {
    if (distinctColorsOut) *distinctColorsOut = 0;
    if (!img.valid()) return true;
    // Quantized colour histogram over opaque pixels.
    // A placeholder silhouette / initial-letter tile is a
    // handful of flat colours with one dominant fill; a
    // rendered character (any design) has shading and
    // therefore many more.
    static thread_local uint32_t counts[4096];
    std::memset(counts, 0, sizeof(counts));
    size_t opaque = 0;
    uint32_t dominant = 0;
    for (size_t i = 0; i + 3 < img.rgba.size(); i += 4) {
        if (img.rgba[i + 3] < 32) continue;
        ++opaque;
        int key = ((img.rgba[i] >> 4) << 8) |
                  ((img.rgba[i + 1] >> 4) << 4) |
                  (img.rgba[i + 2] >> 4);
        dominant = std::max(dominant, ++counts[key]);
    }
    if (!opaque) return true;
    int distinct = 0;
    for (uint32_t c : counts)
        if (c) ++distinct;
    if (distinctColorsOut) *distinctColorsOut = distinct;
    double dominantShare = (double)dominant / (double)opaque;
    return distinct <= 28 && dominantShare >= 0.50;
}

bool avatarSourceSuspectDefault(const std::string& source,
                                const std::string& diag) {
    return source.find("default-hint") != std::string::npos ||
           diag.find("defaultHint=1") != std::string::npos;
}

std::string avatarFetchSource(const std::string& json) {
    Json root;
    if (!parseJson(json, root) || !root.isObject()) return "";
    return root["source"].asString();
}

bool avatarSameAsEarly(bool nameKnown, uint64_t fingerprint,
                       uint64_t earlyFingerprint) {
    return nameKnown && earlyFingerprint != 0 &&
           fingerprint == earlyFingerprint;
}

bool avatarSourceTrusted(const std::string& source) {
    return source.rfind("tagged", 0) == 0 ||
           source.rfind("talk-button", 0) == 0 ||
           source.rfind("selector", 0) == 0;
}

void AvatarAcceptanceTracker::setAccepted(
    uint64_t fingerprint, const std::string& name,
    const std::string& source) {
    acceptedFingerprint_ = fingerprint;
    acceptedName_ = name;
    acceptedSource_ = source;
    streak_ = 0;
    streakFingerprint_ = 0;
}

AvatarSuspectVerdict AvatarAcceptanceTracker::evaluate(
    bool nameKnown, const std::string& name,
    const std::string& source, bool hinted, bool flatGeneric,
    int colors, bool sameEarly, uint64_t fingerprint) {
    AvatarSuspectVerdict v;
    if (!nameKnown) return v;  // provisional handles early
    // A persisted acceptance applies only to the identical
    // picture, name and source it settled on.
    if (acceptedFingerprint_ != 0 &&
        fingerprint == acceptedFingerprint_ &&
        name == acceptedName_ && source == acceptedSource_) {
        v.acceptedSuspect = true;
        return v;
    }
    if (hinted)
        v.reason = "default-hint";
    else if (sameEarly)
        v.reason = "same-as-early";
    else if (!avatarSourceTrusted(source) && flatGeneric)
        v.reason = "flat-generic";
    else if (!avatarSourceTrusted(source) && colors > 0 &&
             colors <= kLowColorMax)
        v.reason = "generic-low-color";
    else {
        streak_ = 0;
        streakFingerprint_ = 0;
        return v;  // trusted / rich enough: accepted
    }
    v.suspect = true;
    if (fingerprint == streakFingerprint_ &&
        name == streakName_ && source == streakSource_)
        ++streak_;
    else {
        streakFingerprint_ = fingerprint;
        streakName_ = name;
        streakSource_ = source;
        streak_ = 1;
    }
    if (streak_ >= kSuspectAcceptAfter) {
        // The identical suspect picture kept coming back:
        // this Muse most likely really uses it (default or
        // low-colour avatar). Accept and stop re-checking;
        // the shell persists this so a restart settles too.
        acceptedFingerprint_ = fingerprint;
        acceptedName_ = name;
        acceptedSource_ = source;
        streak_ = 0;
        streakFingerprint_ = 0;
        v.suspect = false;
        v.acceptedSuspect = true;
        v.newlyAccepted = true;
    }
    return v;
}

AvatarImagePtr avatarIconFromLiveFrame(const AvatarImage& frame) {
    if (!frame.valid()) return nullptr;
    const int side = std::min(frame.width, frame.height);
    const int sx0 = (frame.width - side) / 2;
    const int sy0 = 0;  // head at the top of the figure
    const int out = 128;
    auto img = std::make_shared<AvatarImage>();
    img->width = img->height = out;
    img->rgba.resize((size_t)out * out * 4);
    for (int y = 0; y < out; ++y) {
        float fy = sy0 + (y + 0.5f) * side / out - 0.5f;
        int y0 = (int)std::floor(fy);
        float ty = fy - y0;
        for (int x = 0; x < out; ++x) {
            float fx = sx0 + (x + 0.5f) * side / out - 0.5f;
            int x0 = (int)std::floor(fx);
            float tx = fx - x0;
            auto px = [&](int px_, int py_, int ch) -> float {
                px_ = std::clamp(px_, 0, frame.width - 1);
                py_ = std::clamp(py_, 0, frame.height - 1);
                return frame.rgba[((size_t)py_ * frame.width +
                                   px_) * 4 + ch];
            };
            for (int ch = 0; ch < 4; ++ch) {
                float v = px(x0, y0, ch) * (1 - tx) * (1 - ty) +
                          px(x0 + 1, y0, ch) * tx * (1 - ty) +
                          px(x0, y0 + 1, ch) * (1 - tx) * ty +
                          px(x0 + 1, y0 + 1, ch) * tx * ty;
                img->rgba[((size_t)y * out + x) * 4 + ch] =
                    (uint8_t)std::lround(
                        std::clamp(v, 0.0f, 255.0f));
            }
        }
    }
    return img;
}

bool avatarLiveIconUsable(const AvatarImage& icon,
                          uint64_t suspectFingerprint) {
    return icon.valid() && !avatarLooksGeneric(icon) &&
           (suspectFingerprint == 0 ||
            avatarFingerprint(icon) != suspectFingerprint);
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
