#include "muse_voice/updater.hpp"
#include "muse_voice/log.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <set>

#include "muse_voice/json.hpp"

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <winhttp.h>
#else
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace fs = std::filesystem;

namespace muse_voice {
namespace {

std::string trimStr(const std::string& s) {
    size_t a = s.find_first_not_of(" \t\r\n");
    if (a == std::string::npos) return "";
    size_t b = s.find_last_not_of(" \t\r\n");
    return s.substr(a, b - a + 1);
}
std::string lowerStr(std::string s) {
    for (char& c : s) c = (char)std::tolower((unsigned char)c);
    return s;
}
bool startsWith(const std::string& s, const std::string& p) {
    return s.rfind(p, 0) == 0;
}
bool endsWith(const std::string& s, const std::string& p) {
    return s.size() >= p.size() &&
           s.compare(s.size() - p.size(), p.size(), p) == 0;
}

// "*" wildcard match, case-insensitive (asset names).
bool wildcardMatch(const std::string& pattern, const std::string& text) {
    std::string p = lowerStr(pattern), t = lowerStr(text);
    size_t pi = 0, ti = 0, star = std::string::npos, mark = 0;
    while (ti < t.size()) {
        if (pi < p.size() && p[pi] == t[ti]) {
            ++pi;
            ++ti;
        } else if (pi < p.size() && p[pi] == '*') {
            star = pi++;
            mark = ti;
        } else if (star != std::string::npos) {
            pi = star + 1;
            ti = ++mark;
        } else {
            return false;
        }
    }
    while (pi < p.size() && p[pi] == '*') ++pi;
    return pi == p.size();
}

void logUpdate(const std::string& msg) {
    logPrintf("[muse-voice][update] %s\n", msg.c_str());
    std::fflush(stdout);
}

}  // namespace

// ---- version labels ---------------------------------------------------

bool parseVersionLabel(const std::string& label, std::vector<int>& parts) {
    parts.clear();
    std::string s = trimStr(label);
    if (!s.empty() && (s[0] == 'v' || s[0] == 'V')) s = s.substr(1);
    if (s.empty()) return false;
    // Stage scheme (VERSION file format): alpha a<number>
    // through a49, beta b<number> from b1. The letter may be
    // upper-case in a tag. Stage ranks first, then the number
    // numerically, so a49 < b1 < b2 < b10 (b1: before this,
    // only a<number> parsed and the number alone compared,
    // which would have made b1 unparseable / older than a49).
    if ((s[0] == 'a' || s[0] == 'A' || s[0] == 'b' ||
         s[0] == 'B') &&
        s.size() > 1 && std::isdigit((unsigned char)s[1])) {
        std::string num = s.substr(1);
        if (!std::all_of(num.begin(), num.end(), [](char c) {
                return std::isdigit((unsigned char)c) != 0;
            }))
            return false;
        parts.push_back((s[0] == 'b' || s[0] == 'B') ? 1 : 0);
        parts.push_back(std::stoi(num));
        return true;
    }
    // Dotted numeric: 1, 1.2, 1.2.3 (a "-suffix" is ignored).
    // Ranked after beta, as a future release scheme.
    size_t dash = s.find('-');
    if (dash != std::string::npos) s = s.substr(0, dash);
    parts.push_back(2);
    size_t pos = 0;
    while (pos < s.size()) {
        size_t dot = s.find('.', pos);
        std::string part = s.substr(
            pos, dot == std::string::npos ? std::string::npos : dot - pos);
        if (part.empty() ||
            !std::all_of(part.begin(), part.end(), [](char c) {
                return std::isdigit((unsigned char)c) != 0;
            }))
            return false;
        parts.push_back(std::stoi(part));
        if (dot == std::string::npos) break;
        pos = dot + 1;
    }
    return !parts.empty();
}

int compareVersionLabels(const std::string& a, const std::string& b) {
    std::vector<int> pa, pb;
    if (!parseVersionLabel(a, pa) || !parseVersionLabel(b, pb)) return 2;
    size_t n = std::max(pa.size(), pb.size());
    for (size_t i = 0; i < n; ++i) {
        int va = i < pa.size() ? pa[i] : 0;
        int vb = i < pb.size() ? pb[i] : 0;
        if (va != vb) return va < vb ? -1 : 1;
    }
    return 0;
}

bool isNewerVersion(const std::string& current, const std::string& latest) {
    return compareVersionLabels(latest, current) == 1;
}

int64_t parseIso8601Utc(const std::string& text) {
    // "2026-12-25T02:26:00Z" (GitHub also serves fractional
    // seconds / +00:00 offsets on some fields; both are
    // accepted, the offset applied). Anything else -> 0.
    std::string s = trimStr(text);
    auto digits = [&](size_t pos, size_t n, int& out) {
        if (pos + n > s.size()) return false;
        out = 0;
        for (size_t i = 0; i < n; ++i) {
            char c = s[pos + i];
            if (!std::isdigit((unsigned char)c)) return false;
            out = out * 10 + (c - '0');
        }
        return true;
    };
    int year, month, day, hour, minute, second;
    if (s.size() < 19 || s[4] != '-' || s[7] != '-' ||
        (s[10] != 'T' && s[10] != ' ') || s[13] != ':' ||
        s[16] != ':' || !digits(0, 4, year) ||
        !digits(5, 2, month) || !digits(8, 2, day) ||
        !digits(11, 2, hour) || !digits(14, 2, minute) ||
        !digits(17, 2, second))
        return 0;
    if (month < 1 || month > 12 || day < 1 || day > 31 ||
        hour > 23 || minute > 59 || second > 60)
        return 0;
    int64_t offset = 0;  // seconds east of UTC
    size_t pos = 19;
    if (pos < s.size() && s[pos] == '.') {
        ++pos;
        while (pos < s.size() &&
               std::isdigit((unsigned char)s[pos]))
            ++pos;
    }
    if (pos < s.size() && (s[pos] == '+' || s[pos] == '-')) {
        int oh, om;
        if (!digits(pos + 1, 2, oh)) return 0;
        size_t mp = pos + 3;
        if (mp < s.size() && s[mp] == ':') ++mp;
        if (!digits(mp, 2, om)) return 0;
        offset = (int64_t)(oh * 3600 + om * 60) *
                 (s[pos] == '-' ? -1 : 1);
    } else if (pos < s.size() && s[pos] != 'Z' && s[pos] != 'z') {
        return 0;
    }
    // Days since 1970-01-01 (civil-from-days inverse,
    // Howard Hinnant's algorithm).
    int y = year - (month <= 2 ? 1 : 0);
    int era = (y >= 0 ? y : y - 399) / 400;
    unsigned yoe = (unsigned)(y - era * 400);
    unsigned mp = (unsigned)((month + 9) % 12);
    unsigned doy = (153 * mp + 2) / 5 + (unsigned)day - 1;
    unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    int64_t days = (int64_t)era * 146097 + (int64_t)doe - 719468;
    return days * 86400 + hour * 3600 + minute * 60 + second -
           offset;
}

bool isNewerRelease(const std::string& currentTag,
                    int64_t currentPublishedEpoch,
                    const ReleaseInfo& candidate) {
    if (candidate.tag.empty() || candidate.tag == currentTag)
        return false;
    if (currentPublishedEpoch > 0 && candidate.publishedEpoch > 0) {
        if (candidate.publishedEpoch != currentPublishedEpoch)
            return candidate.publishedEpoch >
                   currentPublishedEpoch;
        // Same publish instant: only a higher label counts
        // (re-published older builds must not loop updates).
        return isNewerVersion(currentTag, candidate.tag);
    }
    // Running build's date unknown: label comparison only.
    // An unparseable candidate label with no usable date
    // reference never counts (compare returns 2).
    return isNewerVersion(currentTag, candidate.tag);
}

bool validRepoSlug(const std::string& slug) {
    size_t slash = slug.find('/');
    if (slash == std::string::npos || slash == 0 ||
        slash + 1 >= slug.size() ||
        slug.find('/', slash + 1) != std::string::npos)
        return false;
    auto okPart = [](const std::string& p, bool dotOk) {
        if (p.empty() || p == "." || p == "..") return false;
        for (char c : p) {
            bool ok = std::isalnum((unsigned char)c) || c == '-' ||
                      c == '_' || (dotOk && c == '.');
            if (!ok) return false;
        }
        return true;
    };
    return okPart(slug.substr(0, slash), false) &&
           okPart(slug.substr(slash + 1), true);
}

std::string githubLatestReleaseUrl(const std::string& repo) {
    return "https://api.github.com/repos/" + repo + "/releases/latest";
}

// ---- SHA-256 ------------------------------------------------------------

namespace {

struct Sha256 {
    uint32_t h[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a,
                     0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
    uint64_t total = 0;
    uint8_t block[64];
    size_t blockLen = 0;

    static uint32_t rotr(uint32_t x, int n) {
        return (x >> n) | (x << (32 - n));
    }
    void compress(const uint8_t* p) {
        static const uint32_t k[64] = {
            0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b,
            0x59f111f1, 0x923f82a4, 0xab1c5ed5, 0xd807aa98, 0x12835b01,
            0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7,
            0xc19bf174, 0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc,
            0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da, 0x983e5152,
            0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147,
            0x06ca6351, 0x14292967, 0x27b70a85, 0x2e1b2138, 0x4d2c6dfc,
            0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
            0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819,
            0xd6990624, 0xf40e3585, 0x106aa070, 0x19a4c116, 0x1e376c08,
            0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f,
            0x682e6ff3, 0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208,
            0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};
        uint32_t w[64];
        for (int i = 0; i < 16; ++i)
            w[i] = ((uint32_t)p[i * 4] << 24) | ((uint32_t)p[i * 4 + 1] << 16) |
                   ((uint32_t)p[i * 4 + 2] << 8) | (uint32_t)p[i * 4 + 3];
        for (int i = 16; i < 64; ++i) {
            uint32_t s0 = rotr(w[i - 15], 7) ^ rotr(w[i - 15], 18) ^
                          (w[i - 15] >> 3);
            uint32_t s1 = rotr(w[i - 2], 17) ^ rotr(w[i - 2], 19) ^
                          (w[i - 2] >> 10);
            w[i] = w[i - 16] + s0 + w[i - 7] + s1;
        }
        uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4],
                 f = h[5], g = h[6], hh = h[7];
        for (int i = 0; i < 64; ++i) {
            uint32_t s1 = rotr(e, 6) ^ rotr(e, 11) ^ rotr(e, 25);
            uint32_t ch = (e & f) ^ (~e & g);
            uint32_t t1 = hh + s1 + ch + k[i] + w[i];
            uint32_t s0 = rotr(a, 2) ^ rotr(a, 13) ^ rotr(a, 22);
            uint32_t mj = (a & b) ^ (a & c) ^ (b & c);
            uint32_t t2 = s0 + mj;
            hh = g; g = f; f = e; e = d + t1;
            d = c; c = b; b = a; a = t1 + t2;
        }
        h[0] += a; h[1] += b; h[2] += c; h[3] += d;
        h[4] += e; h[5] += f; h[6] += g; h[7] += hh;
    }
    void update(const uint8_t* data, size_t size) {
        total += size;
        while (size > 0) {
            size_t take = std::min(size, sizeof(block) - blockLen);
            std::memcpy(block + blockLen, data, take);
            blockLen += take;
            data += take;
            size -= take;
            if (blockLen == sizeof(block)) {
                compress(block);
                blockLen = 0;
            }
        }
    }
    std::array<uint8_t, 32> finish() {
        uint64_t bits = total * 8;
        uint8_t pad = 0x80;
        // update() would change total; pad manually.
        auto feed = [&](const uint8_t* d, size_t n) {
            while (n > 0) {
                size_t take = std::min(n, sizeof(block) - blockLen);
                std::memcpy(block + blockLen, d, take);
                blockLen += take;
                d += take;
                n -= take;
                if (blockLen == sizeof(block)) {
                    compress(block);
                    blockLen = 0;
                }
            }
        };
        feed(&pad, 1);
        uint8_t zero = 0;
        while (blockLen != 56) feed(&zero, 1);
        uint8_t lenBuf[8];
        for (int i = 0; i < 8; ++i)
            lenBuf[i] = (uint8_t)(bits >> (56 - 8 * i));
        feed(lenBuf, 8);
        std::array<uint8_t, 32> out;
        for (int i = 0; i < 8; ++i)
            for (int j = 0; j < 4; ++j)
                out[i * 4 + j] = (uint8_t)(h[i] >> (24 - 8 * j));
        return out;
    }
};

std::string hexOf(const std::array<uint8_t, 32>& digest) {
    static const char* digits = "0123456789abcdef";
    std::string out;
    out.reserve(64);
    for (uint8_t b : digest) {
        out += digits[b >> 4];
        out += digits[b & 15];
    }
    return out;
}

}  // namespace

std::string sha256Hex(const uint8_t* data, size_t size) {
    Sha256 s;
    if (size > 0) s.update(data, size);
    return hexOf(s.finish());
}

bool sha256FileHex(const std::string& path, std::string& hexOut) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return false;
    Sha256 s;
    std::array<char, 65536> buf;
    while (in) {
        in.read(buf.data(), (std::streamsize)buf.size());
        std::streamsize n = in.gcount();
        if (n > 0) s.update((const uint8_t*)buf.data(), (size_t)n);
    }
    hexOut = hexOf(s.finish());
    return true;
}

std::string extractSha256FromText(const std::string& text,
                                  const std::string& assetName) {
    auto isHex = [](char c) {
        return std::isdigit((unsigned char)c) ||
               (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
    };
    // Collect every standalone 64-hex token with its line.
    struct Hit {
        std::string hash;
        std::string line;
        size_t posInLine;
    };
    std::vector<Hit> hits;
    size_t pos = 0;
    while (pos < text.size()) {
        size_t lineEnd = text.find('\n', pos);
        if (lineEnd == std::string::npos) lineEnd = text.size();
        std::string line = text.substr(pos, lineEnd - pos);
        for (size_t i = 0; i + 64 <= line.size();) {
            if (isHex(line[i]) &&
                (i == 0 || !isHex(line[i - 1]))) {
                size_t j = i;
                while (j < line.size() && isHex(line[j])) ++j;
                if (j - i == 64)
                    hits.push_back({lowerStr(line.substr(i, 64)), line, i});
                i = j;
            } else {
                ++i;
            }
        }
        pos = lineEnd + 1;
    }
    if (hits.empty()) return "";
    if (!assetName.empty()) {
        // Prefer the first hash AFTER the asset name on its line
        // (sha256sum format and notes both put it there); fall
        // back to any hash sharing the line.
        for (const Hit& hit : hits) {
            size_t namePos = hit.line.find(assetName);
            if (namePos != std::string::npos &&
                hit.posInLine > namePos)
                return hit.hash;
        }
        for (const Hit& hit : hits)
            if (hit.line.find(assetName) != std::string::npos)
                return hit.hash;
    }
    for (const Hit& hit : hits)
        if (lowerStr(hit.line).find("sha256") != std::string::npos ||
            lowerStr(hit.line).find("sha-256") != std::string::npos)
            return hit.hash;
    if (hits.size() == 1) return hits[0].hash;
    return "";  // ambiguous: several hashes, none labelled
}

// ---- release parsing ----------------------------------------------------

namespace {

bool parseReleaseObject(const Json& root, const std::string& assetPattern,
                        ReleaseInfo& out, std::string& error) {
    if (!root.isObject()) {
        error = "release JSON did not parse";
        return false;
    }
    // API error payloads (rate limit, not found) carry "message".
    if (root["tag_name"].asString().empty()) {
        std::string msg = root["message"].asString();
        error = msg.empty() ? "no tag_name in release JSON"
                            : "GitHub API: " + msg;
        return false;
    }
    out = ReleaseInfo{};
    out.tag = root["tag_name"].asString();
    // b2: release date, the primary newer-than key.
    out.publishedAt = root["published_at"].asString();
    if (out.publishedAt.empty())
        out.publishedAt = root["created_at"].asString();
    out.publishedEpoch = parseIso8601Utc(out.publishedAt);
    out.name = root["name"].asString();
    out.htmlUrl = root["html_url"].asString();
    out.draft = root["draft"].asBool();
    out.prerelease = root["prerelease"].asBool();
    if (out.draft) {
        error = "latest release is a draft";
        return false;
    }
    std::vector<int> parts;
    if (!parseVersionLabel(out.tag, parts) &&
        out.publishedEpoch <= 0) {
        // b2: an unparseable tag is only fatal without a
        // release date to order it by. With a date it is a
        // future label scheme and updates keep working.
        error = "unparseable release tag '" + out.tag + "'";
        return false;
    }
    const Json& assets = root["assets"];
    if (!assets.isArray()) {
        error = "release has no assets";
        return false;
    }
    std::string pattern =
        assetPattern.empty() ? std::string("*.zip") : assetPattern;
    // a20: releases ship only the project-name zip. The
    // canonical pattern (or an empty one) also accepts that
    // name directly; a custom pattern is honoured as-is. When
    // several assets match, the canonical name wins.
    const bool canonicalPattern =
        pattern == defaultAssetPattern() || assetPattern.empty();
    int bestRank = 100;
    std::vector<std::pair<std::string, std::string>> checksumAssets;
    for (size_t i = 0; i < assets.array.size(); ++i) {
        const Json& a = assets[i];
        std::string name = a["name"].asString();
        std::string url = a["browser_download_url"].asString();
        if (name.empty() || url.empty()) continue;
        if (!startsWith(url, "https://")) continue;  // HTTPS only
        const bool matchesConfigured = wildcardMatch(pattern, name);
        const bool matchesNew = wildcardMatch(defaultAssetPattern(), name);
        const bool candidate =
            matchesConfigured || (canonicalPattern && matchesNew);
        if (candidate) {
            const int rank = matchesNew ? 0 : (matchesConfigured ? 1 : 2);
            if (rank < bestRank) {
                bestRank = rank;
                out.assetName = name;
                out.assetUrl = url;
                out.assetSize = (uint64_t)a["size"].asNumber();
                // GitHub serves an asset digest ("sha256:<hex>")
                // for recently uploaded assets.
                std::string digest = a["digest"].asString();
                out.sha256 = startsWith(lowerStr(digest), "sha256:")
                                 ? lowerStr(trimStr(digest.substr(7)))
                                 : "";
            }
        } else if (endsWith(lowerStr(name), ".sha256") ||
                   lowerStr(name).find("sha256") != std::string::npos) {
            checksumAssets.emplace_back(name, url);
        }
    }
    // Take the .sha256 asset belonging to the chosen zip, not
    // just the first listed.
    for (const auto& [name, url] : checksumAssets) {
        if (lowerStr(name) == lowerStr(out.assetName) + ".sha256") {
            out.checksumAssetName = name;
            out.checksumAssetUrl = url;
            break;
        }
    }
    if (out.checksumAssetName.empty() && !checksumAssets.empty()) {
        out.checksumAssetName = checksumAssets.front().first;
        out.checksumAssetUrl = checksumAssets.front().second;
    }
    if (out.assetName.empty()) {
        error = "no asset matching '" + pattern + "' in release " + out.tag;
        return false;
    }
    if (out.sha256.empty())
        out.sha256 =
            extractSha256FromText(root["body"].asString(), out.assetName);
    return true;
}

}  // namespace

bool parseGitHubReleaseJson(const std::string& jsonText,
                            const std::string& assetPattern,
                            ReleaseInfo& out, std::string& error) {
    Json root;
    if (!parseJson(jsonText, root)) {
        error = "release JSON did not parse";
        return false;
    }
    return parseReleaseObject(root, assetPattern, out, error);
}

bool parseGitHubReleaseListJson(const std::string& jsonText,
                                const std::string& assetPattern,
                                ReleaseInfo& out, std::string& error,
                                const std::string& currentTag,
                                int64_t* currentPublishedEpoch) {
    if (currentPublishedEpoch) *currentPublishedEpoch = 0;
    Json root;
    if (!parseJson(jsonText, root) || !root.isArray()) {
        // API error payloads are objects with "message".
        if (root.isObject() && !root["message"].asString().empty())
            error = "GitHub API: " + root["message"].asString();
        else
            error = "release list JSON did not parse";
        return false;
    }
    bool found = false;
    std::string lastError;
    for (size_t i = 0; i < root.array.size(); ++i) {
        ReleaseInfo candidate;
        std::string candidateError;
        if (!parseReleaseObject(root[i], assetPattern, candidate,
                                candidateError)) {
            lastError = candidateError;
            continue;
        }
        // b2: remember when the running build itself was
        // published, so the newer test can be date-based
        // even if the candidate's label is a future scheme.
        if (currentPublishedEpoch && !currentTag.empty() &&
            candidate.tag == currentTag)
            *currentPublishedEpoch = candidate.publishedEpoch;
        // Newest by publish date; label breaks ties and
        // decides when dates are missing on either side.
        bool better;
        if (!found)
            better = true;
        else if (candidate.publishedEpoch > 0 &&
                 out.publishedEpoch > 0 &&
                 candidate.publishedEpoch != out.publishedEpoch)
            better = candidate.publishedEpoch > out.publishedEpoch;
        else
            better = compareVersionLabels(candidate.tag, out.tag) == 1;
        if (better) {
            out = candidate;
            found = true;
        }
    }
    if (!found)
        error = lastError.empty() ? "no usable release in list"
                                  : lastError;
    return found;
}

// ---- zip extraction (stored + deflate, CRC-32 verified) -----------------

namespace {

uint32_t crc32Of(const uint8_t* data, size_t size) {
    static uint32_t table[256];
    static bool ready = false;
    if (!ready) {
        for (uint32_t i = 0; i < 256; ++i) {
            uint32_t c = i;
            for (int k = 0; k < 8; ++k)
                c = (c & 1) ? (0xEDB88320u ^ (c >> 1)) : (c >> 1);
            table[i] = c;
        }
        ready = true;
    }
    uint32_t crc = 0xFFFFFFFFu;
    for (size_t i = 0; i < size; ++i)
        crc = table[(crc ^ data[i]) & 0xFF] ^ (crc >> 8);
    return crc ^ 0xFFFFFFFFu;
}

// Minimal inflate (RFC 1951), enough for zip deflate entries.
struct BitReader {
    const uint8_t* data;
    size_t size;
    size_t pos = 0;
    uint32_t bitBuf = 0;
    int bitLen = 0;
    bool ok = true;
    int bits(int need) {
        while (bitLen < need) {
            if (pos >= size) {
                ok = false;
                return 0;
            }
            bitBuf |= (uint32_t)data[pos++] << bitLen;
            bitLen += 8;
        }
        int v = (int)(bitBuf & ((1u << need) - 1u));
        bitBuf >>= need;
        bitLen -= need;
        return v;
    }
};

struct Huffman {
    // Canonical codes, puff-style decode.
    uint16_t counts[16] = {};
    std::vector<uint16_t> symbols;
    bool build(const uint8_t* lengths, int n) {
        std::memset(counts, 0, sizeof(counts));
        for (int i = 0; i < n; ++i) counts[lengths[i]]++;
        if (counts[0] == n) return false;  // no codes
        int left = 1;
        for (int len = 1; len < 16; ++len) {
            left <<= 1;
            left -= counts[len];
            if (left < 0) return false;  // over-subscribed
        }
        uint16_t offs[16] = {};
        for (int len = 1; len < 15; ++len)
            offs[len + 1] = offs[len] + counts[len];
        symbols.assign(n, 0);
        for (int i = 0; i < n; ++i)
            if (lengths[i] != 0) symbols[offs[lengths[i]]++] = (uint16_t)i;
        return true;
    }
    int decode(BitReader& br) const {
        int code = 0, first = 0, index = 0;
        for (int len = 1; len < 16; ++len) {
            code |= br.bits(1);
            if (!br.ok) return -1;
            int count = counts[len];
            if (code - first < count) return symbols[index + (code - first)];
            index += count;
            first = (first + count) << 1;
            code <<= 1;
        }
        return -1;
    }
};

bool inflateBlock(BitReader& br, const Huffman& lit, const Huffman& dist,
                  std::vector<uint8_t>& out, size_t maxOut) {
    static const int lenBase[] = {3,  4,  5,  6,  7,  8,  9,  10, 11, 13,
                                  15, 17, 19, 23, 27, 31, 35, 43, 51, 59,
                                  67, 83, 99, 115, 131, 163, 195, 227, 258};
    static const int lenExtra[] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1,
                                   1, 1, 2, 2, 2, 2, 3, 3, 3, 3,
                                   4, 4, 4, 4, 5, 5, 5, 5, 0};
    static const int distBase[] = {1,    2,    3,    4,    5,    7,
                                   9,    13,   17,   25,   33,   49,
                                   65,   97,   129,  193,  257,  385,
                                   513,  769,  1025, 1537, 2049, 3073,
                                   4097, 6145, 8193, 12289, 16385, 24577};
    static const int distExtra[] = {0, 0, 0, 0, 1, 1, 2, 2, 3, 3,
                                    4, 4, 5, 5, 6, 6, 7, 7, 8, 8,
                                    9, 9, 10, 10, 11, 11, 12, 12, 13, 13};
    while (true) {
        int sym = lit.decode(br);
        if (sym < 0) return false;
        if (sym == 256) return true;  // end of block
        if (sym < 256) {
            out.push_back((uint8_t)sym);
            if (out.size() > maxOut) return false;
            continue;
        }
        int li = sym - 257;
        if (li >= 29) return false;
        int length = lenBase[li] + br.bits(lenExtra[li]);
        int dsym = dist.decode(br);
        if (dsym < 0 || dsym >= 30 || !br.ok) return false;
        int distance = distBase[dsym] + br.bits(distExtra[dsym]);
        if (!br.ok || distance < 1 || (size_t)distance > out.size())
            return false;
        if (out.size() + (size_t)length > maxOut) return false;
        size_t from = out.size() - (size_t)distance;
        for (int i = 0; i < length; ++i) out.push_back(out[from + i]);
    }
}

bool inflateData(const uint8_t* data, size_t size, size_t expectedSize,
                 std::vector<uint8_t>& out) {
    out.clear();
    out.reserve(expectedSize);
    BitReader br{data, size};
    while (true) {
        int finalBlock = br.bits(1);
        int type = br.bits(2);
        if (!br.ok) return false;
        if (type == 0) {  // stored
            br.bitBuf = 0;
            br.bitLen = 0;
            if (br.pos + 4 > size) return false;
            int len = data[br.pos] | (data[br.pos + 1] << 8);
            int nlen = data[br.pos + 2] | (data[br.pos + 3] << 8);
            br.pos += 4;
            if (len != (nlen ^ 0xFFFF) || br.pos + (size_t)len > size)
                return false;
            out.insert(out.end(), data + br.pos, data + br.pos + len);
            br.pos += (size_t)len;
            if (out.size() > expectedSize) return false;
        } else if (type == 1 || type == 2) {
            uint8_t litLen[288], distLen[32];
            if (type == 1) {  // fixed Huffman
                for (int i = 0; i < 144; ++i) litLen[i] = 8;
                for (int i = 144; i < 256; ++i) litLen[i] = 9;
                for (int i = 256; i < 280; ++i) litLen[i] = 7;
                for (int i = 280; i < 288; ++i) litLen[i] = 8;
                for (int i = 0; i < 32; ++i) distLen[i] = 5;
            } else {  // dynamic Huffman
                int hlit = br.bits(5) + 257;
                int hdist = br.bits(5) + 1;
                int hclen = br.bits(4) + 4;
                if (!br.ok || hlit > 288 || hdist > 32) return false;
                static const int order[] = {16, 17, 18, 0, 8, 7, 9, 6,
                                            10, 5, 11, 4, 12, 3, 13, 2,
                                            14, 1, 15};
                uint8_t codeLen[19] = {};
                for (int i = 0; i < hclen; ++i)
                    codeLen[order[i]] = (uint8_t)br.bits(3);
                Huffman codeHuff;
                if (!br.ok || !codeHuff.build(codeLen, 19)) return false;
                uint8_t lengths[288 + 32] = {};
                int total = hlit + hdist;
                for (int i = 0; i < total;) {
                    int sym = codeHuff.decode(br);
                    if (sym < 0) return false;
                    if (sym < 16) {
                        lengths[i++] = (uint8_t)sym;
                    } else if (sym == 16) {
                        if (i == 0) return false;
                        int repeat = 3 + br.bits(2);
                        uint8_t prev = lengths[i - 1];
                        if (i + repeat > total) return false;
                        while (repeat-- > 0) lengths[i++] = prev;
                    } else if (sym == 17) {
                        int repeat = 3 + br.bits(3);
                        if (i + repeat > total) return false;
                        i += repeat;  // zeros already
                    } else {
                        int repeat = 11 + br.bits(7);
                        if (i + repeat > total) return false;
                        i += repeat;
                    }
                    if (!br.ok) return false;
                }
                std::memcpy(litLen, lengths, hlit);
                std::memset(litLen + hlit, 0, 288 - hlit);
                std::memcpy(distLen, lengths + hlit, hdist);
                std::memset(distLen + hdist, 0, 32 - hdist);
                // A single distance code of length 1 is legal even
                // when incomplete; puff handles it via build().
                if (hdist == 1 && distLen[0] == 0) distLen[0] = 1;
            }
            Huffman lit, dist;
            if (!lit.build(litLen, 288) || !dist.build(distLen, 32))
                return false;
            if (!inflateBlock(br, lit, dist, out, expectedSize))
                return false;
        } else {
            return false;
        }
        if (finalBlock) break;
    }
    return out.size() == expectedSize;
}

uint16_t readU16(const uint8_t* p) {
    return (uint16_t)(p[0] | (p[1] << 8));
}
uint32_t readU32(const uint8_t* p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

}  // namespace

bool isSafeZipEntryPath(const std::string& path) {
    if (path.empty()) return false;
    if (path[0] == '/' || path[0] == '\\') return false;
    // Drive letter ("C:...") or any backslash separator trickery.
    if (path.size() >= 2 && path[1] == ':') return false;
    if (path.find('\\') != std::string::npos) return false;
    size_t pos = 0;
    while (pos < path.size()) {
        size_t slash = path.find('/', pos);
        std::string part = path.substr(
            pos, slash == std::string::npos ? std::string::npos
                                            : slash - pos);
        if (part == "..") return false;
        if (slash == std::string::npos) break;
        pos = slash + 1;
    }
    return true;
}

bool extractZipToStaging(const std::string& zipPath,
                         const std::string& destDir, std::string& rootDir,
                         std::string& error) {
    std::ifstream in(zipPath, std::ios::binary | std::ios::ate);
    if (!in) {
        error = "cannot open zip: " + zipPath;
        return false;
    }
    std::streamsize fileSize = in.tellg();
    if (fileSize < 22 || fileSize > (std::streamsize)512 * 1024 * 1024) {
        error = "zip size out of range";
        return false;
    }
    std::vector<uint8_t> data((size_t)fileSize);
    in.seekg(0);
    if (!in.read((char*)data.data(), fileSize)) {
        error = "cannot read zip";
        return false;
    }
    // End of central directory: scan the tail for the signature.
    size_t eocd = std::string::npos;
    size_t scan = std::min<size_t>(data.size(), 22 + 65536);
    for (size_t i = data.size() - 22 + 1; i-- > data.size() - scan;) {
        if (readU32(&data[i]) == 0x06054b50u) {
            eocd = i;
            break;
        }
        if (i == 0) break;
    }
    if (eocd == std::string::npos) {
        error = "not a zip file (no end-of-central-directory)";
        return false;
    }
    uint32_t entries = readU16(&data[eocd + 10]);
    uint32_t cdSize = readU32(&data[eocd + 12]);
    uint32_t cdOffset = readU32(&data[eocd + 16]);
    if (entries > 10000 || (uint64_t)cdOffset + cdSize > data.size()) {
        error = "zip central directory out of range";
        return false;
    }

    struct Entry {
        std::string name;
        uint16_t method;
        uint32_t crc, compSize, rawSize, localOffset, extAttrs;
    };
    std::vector<Entry> list;
    size_t p = cdOffset;
    uint64_t totalRaw = 0;
    for (uint32_t i = 0; i < entries; ++i) {
        if (p + 46 > data.size() || readU32(&data[p]) != 0x02014b50u) {
            error = "corrupt zip central directory";
            return false;
        }
        Entry e;
        e.method = readU16(&data[p + 10]);
        e.crc = readU32(&data[p + 16]);
        e.compSize = readU32(&data[p + 20]);
        e.rawSize = readU32(&data[p + 24]);
        uint16_t nameLen = readU16(&data[p + 28]);
        uint16_t extraLen = readU16(&data[p + 30]);
        uint16_t commentLen = readU16(&data[p + 32]);
        e.extAttrs = readU32(&data[p + 38]);
        e.localOffset = readU32(&data[p + 42]);
        if (p + 46 + nameLen > data.size()) {
            error = "corrupt zip entry name";
            return false;
        }
        e.name.assign((const char*)&data[p + 46], nameLen);
        p += 46 + nameLen + extraLen + commentLen;
        if (!isSafeZipEntryPath(e.name)) {
            error = "unsafe path in zip: " + e.name;
            return false;
        }
        // Reject symlinks (unix file type in external attrs).
        uint32_t unixMode = e.extAttrs >> 16;
        if ((unixMode & 0xF000u) == 0xA000u) {
            error = "symlink entry in zip: " + e.name;
            return false;
        }
        totalRaw += e.rawSize;
        if (totalRaw > (uint64_t)1024 * 1024 * 1024) {
            error = "zip expands beyond 1 GiB";
            return false;
        }
        list.push_back(e);
    }

    std::error_code ec;
    fs::create_directories(destDir, ec);
    std::set<std::string> topLevels;
    for (const Entry& e : list) {
        size_t slash = e.name.find('/');
        topLevels.insert(slash == std::string::npos
                             ? e.name
                             : e.name.substr(0, slash));
        bool isDir = endsWith(e.name, "/");
        fs::path dest = fs::path(destDir) / e.name;
        if (isDir) {
            fs::create_directories(dest, ec);
            continue;
        }
        size_t lp = e.localOffset;
        if (lp + 30 > data.size() || readU32(&data[lp]) != 0x04034b50u) {
            error = "corrupt zip local header: " + e.name;
            return false;
        }
        size_t dataPos = lp + 30 + readU16(&data[lp + 26]) +
                         readU16(&data[lp + 28]);
        if (dataPos + e.compSize > data.size()) {
            error = "zip entry out of range: " + e.name;
            return false;
        }
        std::vector<uint8_t> raw;
        if (e.method == 0) {
            raw.assign(data.begin() + dataPos,
                       data.begin() + dataPos + e.compSize);
        } else if (e.method == 8) {
            if (!inflateData(&data[dataPos], e.compSize, e.rawSize, raw)) {
                error = "inflate failed: " + e.name;
                return false;
            }
        } else {
            error = "unsupported zip method " + std::to_string(e.method) +
                    ": " + e.name;
            return false;
        }
        if (raw.size() != e.rawSize ||
            crc32Of(raw.data(), raw.size()) != e.crc) {
            error = "CRC/size mismatch: " + e.name;
            return false;
        }
        fs::create_directories(dest.parent_path(), ec);
        std::ofstream out(dest, std::ios::binary | std::ios::trunc);
        if (!out) {
            error = "cannot write: " + dest.string();
            return false;
        }
        out.write((const char*)raw.data(), (std::streamsize)raw.size());
        if (!out.good()) {
            error = "write failed: " + dest.string();
            return false;
        }
        // Preserve the unix executable bit when present.
        uint32_t unixMode = e.extAttrs >> 16;
        if (unixMode & 0111) {
            fs::permissions(dest,
                            fs::perms::owner_exec | fs::perms::group_exec |
                                fs::perms::others_exec,
                            fs::perm_options::add, ec);
        }
    }
    // Release zips wrap everything in a single top folder
    // (steamvr-voice-interface-for-muse-aNN/ since a18).
    rootDir = destDir;
    if (topLevels.size() == 1) {
        fs::path only = fs::path(destDir) / *topLevels.begin();
        if (fs::is_directory(only, ec)) rootDir = only.string();
    }
    return true;
}

bool applyStagedUpdate(const std::string& installDir,
                       const std::string& stagedRoot, std::string& error) {
    std::error_code ec;
    if (!fs::is_directory(stagedRoot, ec)) {
        error = "staged update missing: " + stagedRoot;
        return false;
    }
    struct Done {
        fs::path dest;
        fs::path backup;  // empty when the file is new
    };
    std::vector<Done> done;
    auto rollback = [&]() {
        for (auto it = done.rbegin(); it != done.rend(); ++it) {
            std::error_code rec;
            fs::remove(it->dest, rec);
            if (!it->backup.empty())
                fs::rename(it->backup, it->dest, rec);
        }
    };
    for (auto it = fs::recursive_directory_iterator(stagedRoot, ec);
         it != fs::recursive_directory_iterator(); it.increment(ec)) {
        if (ec) break;
        if (!it->is_regular_file(ec)) continue;
        fs::path rel = fs::relative(it->path(), stagedRoot, ec);
        std::string relStr = rel.generic_string();
        // Never overwrite the user's config or the staging area.
        if (relStr == configFileName() ||
            startsWith(relStr, "updates/"))
            continue;
        fs::path dest = fs::path(installDir) / rel;
        fs::create_directories(dest.parent_path(), ec);
        fs::path tmp = dest;
        tmp += ".update-new";
        fs::remove(tmp, ec);
        if (!fs::copy_file(it->path(), tmp, ec)) {
            error = "copy failed: " + relStr;
            rollback();
            return false;
        }
        fs::permissions(tmp, fs::status(it->path(), ec).permissions(),
                        fs::perm_options::replace, ec);
        Done record{dest, {}};
        fs::rename(tmp, dest, ec);
        if (ec) {
            // Running exe / loaded DLL: rename the old file aside
            // (allowed on Windows even while in use), then move the
            // new one in. The .update-old file is the rollback.
            fs::path backup = dest;
            backup += ".update-old";
            for (int n = 2; fs::exists(backup, ec) && n < 10; ++n) {
                backup = dest;
                backup += ".update-old" + std::to_string(n);
            }
            std::error_code bec;
            fs::remove(backup, bec);
            fs::rename(dest, backup, bec);
            if (bec) {
                error = "cannot replace in-use file: " + relStr;
                fs::remove(tmp, ec);
                rollback();
                return false;
            }
            record.backup = backup;
            fs::rename(tmp, dest, ec);
            if (ec) {
                error = "cannot install new file: " + relStr;
                std::error_code rec;
                fs::rename(backup, dest, rec);
                fs::remove(tmp, rec);
                rollback();
                return false;
            }
        }
        done.push_back(record);
    }
    if (done.empty()) {
        error = "staged update contained no files";
        return false;
    }
    return true;
}


// ---- a49 update-leftover cleanup ---------------------------------
namespace {

// "<name>.update-old" / ".update-old2"..".update-old9" (the
// rollback copies applyStagedUpdate makes) and
// "<name>.update-new" (its staging temp, left only by a
// crash mid-apply).
bool isUpdateTempName(const std::string& name) {
    if (endsWith(name, ".update-new")) return true;
    size_t pos = name.rfind(".update-old");
    if (pos == std::string::npos || pos == 0) return false;
    std::string tail = name.substr(pos + 11);
    return tail.empty() ||
           (tail.size() == 1 && tail[0] >= '2' && tail[0] <= '9');
}

// Version embedded in a downloaded asset name, e.g.
// "steamvr-voice-interface-for-muse-win64-a48.zip" -> "a48",
// "...-win64-b1.zip" -> "b1" (beta since b1). "" when the
// name carries no trailing "-a<number>.zip" / "-b<number>.zip".
std::string versionFromAssetName(const std::string& name) {
    std::string low = lowerStr(name);
    if (!endsWith(low, ".zip")) return "";
    std::string stem = low.substr(0, low.size() - 4);
    size_t pos = std::string::npos;
    char stage = 0;
    for (char c : {'a', 'b'}) {
        size_t at = stem.rfind(std::string("-") + c);
        if (at != std::string::npos &&
            (pos == std::string::npos || at > pos)) {
            pos = at;
            stage = c;
        }
    }
    if (pos == std::string::npos) return "";
    std::string num = stem.substr(pos + 2);
    if (num.empty() ||
        !std::all_of(num.begin(), num.end(), [](char c) {
            return std::isdigit((unsigned char)c) != 0;
        }))
        return "";
    return std::string(1, stage) + num;
}

}  // namespace

int cleanupUpdateArtifacts(const std::string& installDir,
                           const std::string& currentVersion,
                           std::vector<std::string>* removedOut) {
    std::error_code ec;
    fs::path root(installDir);
    if (installDir.empty() || !fs::is_directory(root, ec))
        return 0;
    std::vector<fs::path> targets;
    // 1) Rollback/temp files anywhere under the install dir,
    //    except inside updates/ (handled as whole artifacts
    //    below, so a pending staged tree is never gutted).
    for (auto it = fs::recursive_directory_iterator(
             root, fs::directory_options::skip_permission_denied,
             ec);
         it != fs::recursive_directory_iterator();
         it.increment(ec)) {
        if (ec) break;
        std::error_code sec;
        if (it->is_symlink(sec)) {
            if (it->is_directory(sec))
                it.disable_recursion_pending();
            continue;
        }
        fs::path rel = fs::relative(it->path(), root, sec);
        if (sec) continue;
        if (it->is_directory(sec)) {
            if (rel.generic_string() == "updates")
                it.disable_recursion_pending();
            continue;
        }
        if (it->is_regular_file(sec) &&
            isUpdateTempName(it->path().filename().string()))
            targets.push_back(it->path());
    }
    // 2) updates/: downloaded zips and staged trees at or
    //    below the running version. Newer = pending apply,
    //    kept. Unrecognised names kept.
    fs::path updatesDir = root / "updates";
    if (fs::is_directory(updatesDir, ec) &&
        !fs::is_symlink(updatesDir, ec)) {
        for (auto it = fs::directory_iterator(
                 updatesDir,
                 fs::directory_options::skip_permission_denied,
                 ec);
             it != fs::directory_iterator(); it.increment(ec)) {
            if (ec) break;
            std::error_code sec;
            if (it->is_symlink(sec)) continue;
            std::string name = it->path().filename().string();
            std::string version;
            if (it->is_regular_file(sec))
                version = versionFromAssetName(name);
            else if (it->is_directory(sec)) {
                std::vector<int> parts;
                if (parseVersionLabel(name, parts))
                    version = name;
            }
            if (version.empty()) continue;
            // compareVersionLabels: 2 = unparseable (keep).
            int cmp = compareVersionLabels(version,
                                           currentVersion);
            if (cmp == 2 || cmp > 0) continue;
            targets.push_back(it->path());
        }
    }
    int removed = 0;
    for (const fs::path& target : targets) {
        std::error_code rec;
        // remove_all on a staged tree; plain remove would
        // fail on the non-empty directory. The target list
        // only holds known-pattern artifacts (above).
        uintmax_t n = fs::remove_all(target, rec);
        if (rec || n == 0) continue;
        ++removed;
        if (removedOut) {
            std::error_code relEc;
            fs::path rel = fs::relative(target, root, relEc);
            removedOut->push_back(
                relEc ? target.string()
                      : rel.generic_string());
        }
    }
    // The staging folder itself, once empty.
    if (fs::is_directory(updatesDir, ec) &&
        !fs::is_symlink(updatesDir, ec) &&
        fs::is_empty(updatesDir, ec) && !ec) {
        std::error_code rec;
        if (fs::remove(updatesDir, rec) && !rec) {
            ++removed;
            if (removedOut) removedOut->push_back("updates/");
        }
    }
    return removed;
}

// ---- HTTPS fetch ----------------------------------------------------------
// Windows: WinHTTP (system TLS, follows the github.com ->
// objects.githubusercontent.com redirect). Linux/SteamOS: the
// system curl, with the URL strictly validated before it reaches
// a shell. Only https:// URLs are ever fetched.

namespace {

bool validHttpsUrl(const std::string& url) {
    if (!startsWith(url, "https://")) return false;
    for (char c : url) {
        unsigned char u = (unsigned char)c;
        if (u <= 0x20 || c == '\'' || c == '"' || c == '`' || c == '$' ||
            c == '\\')
            return false;
    }
    return url.size() > 8 && url.find('/', 8) != std::string::npos;
}

using ProgressFn = std::function<void(uint64_t, uint64_t)>;

#ifdef _WIN32

std::wstring widenAscii(const std::string& s) {
    return std::wstring(s.begin(), s.end());
}

bool fetchHttpsWinHttp(const std::string& url, bool githubApi,
                       const std::string& outPath, std::string& bodyOut,
                       const ProgressFn& progress, std::string& error) {
    // Split https://host/path (no userinfo/port in GitHub URLs).
    size_t hostBegin = 8;
    size_t pathBegin = url.find('/', hostBegin);
    std::string host = url.substr(hostBegin, pathBegin - hostBegin);
    std::string path = url.substr(pathBegin);
    HINTERNET session = WinHttpOpen(
        L"SteamVRVoiceInterfaceForMuse-updater", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
        WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!session) {
        error = "WinHttpOpen failed";
        return false;
    }
    WinHttpSetTimeouts(session, 10000, 10000, 15000, 30000);
    HINTERNET connect = WinHttpConnect(session, widenAscii(host).c_str(),
                                       INTERNET_DEFAULT_HTTPS_PORT, 0);
    HINTERNET request = nullptr;
    if (connect)
        request = WinHttpOpenRequest(
            connect, L"GET", widenAscii(path).c_str(), nullptr,
            WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
            WINHTTP_FLAG_SECURE);
    bool ok = false;
    std::ofstream file;
    if (request) {
        std::wstring headers =
            githubApi
                ? L"Accept: application/vnd.github+json\r\n"
                  L"X-GitHub-Api-Version: 2022-11-28\r\n"
                : L"Accept: application/octet-stream\r\n";
        if (WinHttpSendRequest(request, headers.c_str(), (DWORD)-1,
                               WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
            WinHttpReceiveResponse(request, nullptr)) {
            DWORD status = 0, statusLen = sizeof(status);
            WinHttpQueryHeaders(
                request,
                WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                WINHTTP_HEADER_NAME_BY_INDEX, &status, &statusLen,
                WINHTTP_NO_HEADER_INDEX);
            if (status != 200) {
                error = "HTTP " + std::to_string(status) + " for " + url;
            } else {
                uint64_t total = 0;
                DWORD len = 0, lenLen = sizeof(len);
                if (WinHttpQueryHeaders(
                        request, WINHTTP_QUERY_CONTENT_LENGTH |
                                     WINHTTP_QUERY_FLAG_NUMBER,
                        WINHTTP_HEADER_NAME_BY_INDEX, &len, &lenLen,
                        WINHTTP_NO_HEADER_INDEX))
                    total = len;
                if (!outPath.empty())
                    file.open(outPath,
                              std::ios::binary | std::ios::trunc);
                ok = outPath.empty() || file.good();
                uint64_t got = 0;
                std::array<char, 65536> buf;
                while (ok) {
                    DWORD avail = 0;
                    if (!WinHttpQueryDataAvailable(request, &avail)) {
                        error = "download read failed";
                        ok = false;
                        break;
                    }
                    if (avail == 0) break;
                    DWORD want = std::min<DWORD>(avail, (DWORD)buf.size());
                    DWORD read = 0;
                    if (!WinHttpReadData(request, buf.data(), want, &read) ||
                        read == 0) {
                        error = "download read failed";
                        ok = false;
                        break;
                    }
                    got += read;
                    if (got > (uint64_t)512 * 1024 * 1024) {
                        error = "download exceeds 512 MiB";
                        ok = false;
                        break;
                    }
                    if (!outPath.empty())
                        file.write(buf.data(), read);
                    else
                        bodyOut.append(buf.data(), read);
                    if (progress) progress(got, total);
                }
                if (ok && !outPath.empty() && !file.good()) {
                    error = "cannot write download: " + outPath;
                    ok = false;
                }
            }
        } else {
            error = "HTTPS request failed (WinHTTP error " +
                    std::to_string(GetLastError()) + ")";
        }
    } else {
        error = "cannot connect to " + host;
    }
    if (request) WinHttpCloseHandle(request);
    if (connect) WinHttpCloseHandle(connect);
    WinHttpCloseHandle(session);
    if (!ok && !outPath.empty()) {
        std::error_code ec;
        fs::remove(outPath, ec);
    }
    return ok;
}

#else  // Linux / SteamOS: system curl

bool fetchHttpsCurl(const std::string& url, bool githubApi,
                    const std::string& outPath, std::string& bodyOut,
                    const ProgressFn& progress, std::string& error) {
    // url passed validHttpsUrl(): no quotes/shell metacharacters.
    std::string cmd = "curl -fsSL --max-time 120 -A SteamVRVoiceInterfaceForMuse-updater ";
    if (githubApi)
        cmd += "-H 'Accept: application/vnd.github+json' "
               "-H 'X-GitHub-Api-Version: 2022-11-28' ";
    if (!outPath.empty()) cmd += "-o '" + outPath + "' ";
    cmd += "'" + url + "' 2>/dev/null";
    FILE* pipe = popen(cmd.c_str(), "r");
    if (!pipe) {
        error = "cannot run curl";
        return false;
    }
    std::array<char, 65536> buf;
    size_t n;
    bool tooBig = false;
    while ((n = std::fread(buf.data(), 1, buf.size(), pipe)) > 0) {
        if (outPath.empty()) {
            bodyOut.append(buf.data(), n);
            if (bodyOut.size() > 16 * 1024 * 1024) tooBig = true;
        }
    }
    int rc = pclose(pipe);
    if (tooBig) {
        error = "response too large";
        return false;
    }
    if (rc != 0 || !WIFEXITED(rc) || WEXITSTATUS(rc) != 0) {
        error = "curl failed for " + url +
                " (network? HTTP error? curl missing?)";
        if (!outPath.empty()) {
            std::error_code ec;
            fs::remove(outPath, ec);
        }
        return false;
    }
    if (progress && !outPath.empty()) {
        std::error_code ec;
        uint64_t size = fs::file_size(outPath, ec);
        progress(size, size);
    }
    return true;
}

#endif

bool fetchHttps(const std::string& url, bool githubApi,
                const std::string& outPath, std::string& bodyOut,
                const ProgressFn& progress, std::string& error) {
    if (!validHttpsUrl(url)) {
        error = "refusing non-HTTPS or unsafe URL: " + url;
        return false;
    }
#ifdef _WIN32
    return fetchHttpsWinHttp(url, githubApi, outPath, bodyOut, progress,
                             error);
#else
    return fetchHttpsCurl(url, githubApi, outPath, bodyOut, progress,
                          error);
#endif
}

std::string sanitizeTagForPath(const std::string& tag) {
    std::string out;
    for (char c : tag)
        out += (std::isalnum((unsigned char)c) || c == '.' || c == '-' ||
                c == '_')
                   ? c
                   : '_';
    return out.empty() ? std::string("update") : out;
}

}  // namespace

bool relaunchExecutable(const std::string& exePath, std::string& error) {
#ifdef _WIN32
    std::wstring wide(exePath.begin(), exePath.end());
    // Working directory = install dir, so config/assets resolve
    // exactly as they did for this process.
    std::string dir = fs::path(exePath).parent_path().string();
    std::wstring wideDir(dir.begin(), dir.end());
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    // --update-restart-wait: the new process sleeps briefly so
    // this (old) process has exited and released the SteamVR
    // overlay before the new one registers it.
    std::wstring cmdLine = L"\"" + wide + L"\" --update-restart-wait";
    std::vector<wchar_t> cmdBuf(cmdLine.begin(), cmdLine.end());
    cmdBuf.push_back(L'\0');
    if (!CreateProcessW(wide.c_str(), cmdBuf.data(), nullptr, nullptr,
                        FALSE,
                        DETACHED_PROCESS, nullptr,
                        wideDir.empty() ? nullptr : wideDir.c_str(), &si,
                        &pi)) {
        error = "relaunch failed (CreateProcess error " +
                std::to_string(GetLastError()) + ")";
        return false;
    }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return true;
#else
    pid_t pid = fork();
    if (pid < 0) {
        error = "relaunch fork failed";
        return false;
    }
    if (pid == 0) {
        setsid();
        std::string dir = fs::path(exePath).parent_path().string();
        if (!dir.empty() && chdir(dir.c_str()) != 0) _exit(127);
        execl(exePath.c_str(), exePath.c_str(),
              "--update-restart-wait", (char*)nullptr);
        _exit(127);
    }
    return true;
#endif
}

// ---- manager --------------------------------------------------------------

UpdateManager::~UpdateManager() { joinWorker(); }

void UpdateManager::joinWorker() {
    if (worker_.joinable()) worker_.join();
}

void UpdateManager::init(const UpdateConfig& cfg,
                         const std::string& currentVersion,
                         const std::string& installDir) {
    joinWorker();
    cfg_ = cfg;
    currentVersion_ = currentVersion;
    installDir_ = installDir;
    enabled_ = validRepoSlug(cfg_.repo);
    std::lock_guard<std::mutex> lock(mutex_);
    status_ = UpdateStatus{};
    status_.currentVersion = currentVersion_;
    if (cfg_.repo.empty()) {
        status_.state = UpdateState::Disabled;
        status_.message = "UPDATE: OFF (SET update_repo)";
    } else if (!enabled_) {
        status_.state = UpdateState::Error;
        status_.message = "UPDATE: BAD update_repo (WANT owner/repo)";
        logUpdate("invalid update_repo '" + cfg_.repo +
                  "' (want owner/repo); updater disabled");
    } else {
        status_.state = UpdateState::Idle;
        status_.message = "UPDATE: NOT CHECKED";
        logUpdate("updater ready: repo=" + cfg_.repo +
                  " current=" + currentVersion_ +
                  " (public repo, no account/token needed)");
    }
}

UpdateStatus UpdateManager::status() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return status_;
}

void UpdateManager::setStatus(UpdateState state, const std::string& message) {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        status_.state = state;
        status_.message = message;
    }
    logUpdate(message);
}

bool updateNoticeVisible(UpdateState state) {
    return state == UpdateState::UpdateAvailable ||
           state == UpdateState::Downloading ||
           state == UpdateState::ReadyToApply;
}

std::string UpdateManager::statusLine() const {
    UpdateStatus s = status();
    if (s.state == UpdateState::Downloading && s.totalBytes > 0) {
        int pct = (int)(s.downloadedBytes * 100 / s.totalBytes);
        return s.message + " " + std::to_string(pct) + "%";
    }
    return s.message;
}

std::string UpdateManager::buttonLabel() const {
    switch (status().state) {
        case UpdateState::Disabled: return "UPDATE OFF";
        case UpdateState::Checking: return "CHECKING...";
        case UpdateState::Downloading: return "WORKING...";
        case UpdateState::UpdateAvailable: return "DOWNLOAD";
        case UpdateState::ReadyToApply: return "APPLY + RESTART";
        case UpdateState::Applying: return "APPLYING...";
        default: return "CHECK UPDATE";
    }
}

void UpdateManager::checkAsync() {
    if (!enabled_) return;
    UpdateState st = status().state;
    if (st == UpdateState::Checking || st == UpdateState::Downloading ||
        st == UpdateState::Applying)
        return;
    joinWorker();
    setStatus(UpdateState::Checking, "UPDATE: CHECKING GITHUB...");
    worker_ = std::thread([this]() { workerCheck(); });
}

void UpdateManager::downloadAsync() {
    if (!enabled_ || status().state != UpdateState::UpdateAvailable)
        return;
    joinWorker();
    setStatus(UpdateState::Downloading, "UPDATE: DOWNLOADING...");
    worker_ = std::thread([this]() { workerDownload(); });
}

UpdateStatus UpdateManager::checkSync() {
    if (!enabled_) return status();
    setStatus(UpdateState::Checking, "UPDATE: CHECKING GITHUB...");
    workerCheck();
    return status();
}

void UpdateManager::workerCheck() {
    std::string url = githubLatestReleaseUrl(cfg_.repo);
    std::string body, error;
    bool fetched = fetchHttps(url, true, "", body, nullptr, error);
    if (!fetched)
        logUpdate("latest-release fetch: " + error +
                  "; trying release list");
    ReleaseInfo info;
    int64_t currentPublishedEpoch = 0;
    bool haveInfo = fetched &&
        parseGitHubReleaseJson(body, cfg_.assetPattern, info, error);
    if (!haveInfo)
        logUpdate("latest-release check: " + error +
                  "; trying release list");
    {
        // b2: always read the release list too. /releases/latest
        // skips prereleases (beta builds may be prereleases),
        // and the list is where the running build's own
        // publish date comes from for the date-based newer
        // test. per_page=30 keeps older running builds
        // findable across many releases. A list failure only
        // fails the check when /latest gave nothing either.
        std::string listUrl = "https://api.github.com/repos/" +
                              cfg_.repo + "/releases?per_page=30";
        std::string listBody, listError;
        ReleaseInfo listInfo;
        if (fetchHttps(listUrl, true, "", listBody, nullptr,
                       listError) &&
            parseGitHubReleaseListJson(
                listBody, cfg_.assetPattern, listInfo, listError,
                currentVersion_, &currentPublishedEpoch)) {
            // Prefer whichever release is newer by date
            // (label tie-break), so a prerelease newer than
            // /latest still wins.
            if (!haveInfo ||
                (listInfo.publishedEpoch > 0 &&
                 info.publishedEpoch > 0 &&
                 listInfo.publishedEpoch > info.publishedEpoch) ||
                (listInfo.publishedEpoch == info.publishedEpoch &&
                 compareVersionLabels(listInfo.tag, info.tag) == 1))
                info = listInfo;
            haveInfo = true;
        } else if (!haveInfo) {
            setStatus(UpdateState::Error, "UPDATE: CHECK FAILED");
            logUpdate("check failed: " + listError);
            return;
        } else {
            logUpdate("release list check: " + listError +
                      "; using latest-release result");
        }
    }
    logUpdate("check: current " + currentVersion_ +
              " published=" +
              (currentPublishedEpoch > 0
                   ? std::to_string(currentPublishedEpoch)
                   : std::string("unknown")) +
              " candidate " + info.tag + " published=" +
              (info.publishedAt.empty() ? std::string("unknown")
                                       : info.publishedAt));
    {
        std::lock_guard<std::mutex> lock(mutex_);
        release_ = info;
        haveRelease_ = true;
        status_.latestVersion = info.tag;
        status_.totalBytes = info.assetSize;
    }
    if (isNewerRelease(currentVersion_, currentPublishedEpoch,
                       info)) {
        setStatus(UpdateState::UpdateAvailable,
                  "UPDATE: " + info.tag + " AVAILABLE (NOW " +
                      currentVersion_ + ")");
        if (cfg_.autoDownload) {
            setStatus(UpdateState::Downloading,
                      "UPDATE: DOWNLOADING " + info.tag + "...");
            workerDownload();
        }
    } else {
        setStatus(UpdateState::UpToDate,
                  "UPDATE: UP TO DATE (" + currentVersion_ + ")");
    }
}

void UpdateManager::workerDownload() {
    ReleaseInfo info;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!haveRelease_) {
            status_.state = UpdateState::Error;
            status_.message = "UPDATE: NOTHING TO DOWNLOAD";
            return;
        }
        info = release_;
        status_.downloadedBytes = 0;
        status_.totalBytes = info.assetSize;
        status_.shaVerified = false;
    }
    std::error_code ec;
    fs::path updatesDir = fs::path(installDir_) / "updates";
    fs::create_directories(updatesDir, ec);
    fs::path zipPath = updatesDir / info.assetName;
    std::string body, error;
    auto progress = [this](uint64_t got, uint64_t total) {
        std::lock_guard<std::mutex> lock(mutex_);
        status_.downloadedBytes = got;
        if (total > 0) status_.totalBytes = total;
    };
    if (!fetchHttps(info.assetUrl, false, zipPath.string(), body, progress,
                    error)) {
        setStatus(UpdateState::Error, "UPDATE: DOWNLOAD FAILED");
        logUpdate("download failed: " + error);
        return;
    }
    // SHA-256 verification: release digest / notes first, then a
    // published .sha256 asset. No published hash is a loud warning,
    // not a hard stop: HTTPS + the GitHub account remain the root
    // of trust, and the README tells the publisher to include one.
    std::string expected = info.sha256;
    if (expected.empty() && !info.checksumAssetUrl.empty()) {
        std::string text;
        if (fetchHttps(info.checksumAssetUrl, false, "", text, nullptr,
                       error))
            expected = extractSha256FromText(text, info.assetName);
    }
    bool verified = false;
    if (!expected.empty()) {
        std::string actual;
        if (!sha256FileHex(zipPath.string(), actual) ||
            lowerStr(actual) != lowerStr(expected)) {
            fs::remove(zipPath, ec);
            setStatus(UpdateState::Error, "UPDATE: SHA256 MISMATCH");
            logUpdate("SHA-256 mismatch for " + info.assetName +
                      " (expected " + expected + ", got " + actual +
                      "); zip deleted, nothing applied");
            return;
        }
        verified = true;
        logUpdate("SHA-256 verified: " + info.assetName);
    } else {
        logUpdate("WARNING: release " + info.tag +
                  " publishes no SHA-256 for " + info.assetName +
                  "; proceeding on HTTPS trust only");
    }
    fs::path stageDir = updatesDir / sanitizeTagForPath(info.tag);
    fs::remove_all(stageDir, ec);
    std::string rootDir;
    if (!extractZipToStaging(zipPath.string(), stageDir.string(), rootDir,
                             error)) {
        setStatus(UpdateState::Error, "UPDATE: EXTRACT FAILED");
        logUpdate("extract failed: " + error);
        return;
    }
    bool hasExe = fs::exists(fs::path(rootDir) / exeFileName(), ec);
    if (!hasExe) {
        setStatus(UpdateState::Error, "UPDATE: NO EXE IN ZIP");
        logUpdate(std::string("staged zip has no ") + exeFileName() +
                  " executable under " + rootDir);
        return;
    }
    {
        std::lock_guard<std::mutex> lock(mutex_);
        status_.stagedRoot = rootDir;
        status_.shaVerified = verified;
    }
    setStatus(UpdateState::ReadyToApply,
              "UPDATE: " + info.tag + " READY" +
                  (verified ? " (SHA256 OK)" : " (NO SHA256!)"));
}

bool UpdateManager::pressButton(std::string& error) {
    UpdateStatus s = status();
    switch (s.state) {
        case UpdateState::Disabled:
            error = "updater disabled (set update_repo in the config file)";
            logUpdate(error);
            return false;
        case UpdateState::Idle:
        case UpdateState::UpToDate:
        case UpdateState::Error:
            checkAsync();
            return false;
        case UpdateState::UpdateAvailable:
            downloadAsync();
            return false;
        case UpdateState::ReadyToApply: {
            setStatus(UpdateState::Applying,
                      "UPDATE: APPLYING " + s.latestVersion + "...");
            if (!applyStagedUpdate(installDir_, s.stagedRoot, error)) {
                setStatus(UpdateState::Error, "UPDATE: APPLY FAILED");
                logUpdate("apply failed: " + error);
                return false;
            }
            setStatus(UpdateState::UpToDate,
                      "UPDATE: APPLIED " + s.latestVersion +
                          ", RESTARTING");
            return true;  // caller relaunches + exits
        }
        default:
            return false;  // busy
    }
}

}  // namespace muse_voice
