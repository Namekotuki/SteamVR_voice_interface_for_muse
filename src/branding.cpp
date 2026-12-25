#include "muse_voice/branding.hpp"
#include <algorithm>
#include <cctype>

namespace muse_voice {
namespace {

std::string lowerCopy(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(),
                   [](unsigned char c) { return std::tolower(c); });
    return s;
}

bool startsWith(const std::string& s, const std::string& prefix) {
    return s.rfind(prefix, 0) == 0;
}
bool endsWith(const std::string& s, const std::string& suffix) {
    return s.size() >= suffix.size() &&
           s.compare(s.size() - suffix.size(), suffix.size(), suffix) == 0;
}

}  // namespace

std::string sanitizeMuseName(const std::string& raw) {
    std::string out;
    bool pendingSpace = false;
    for (unsigned char c : raw) {
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
            pendingSpace = !out.empty();
            continue;
        }
        if (c < 0x20 || c == 0x7f) continue;  // control characters
        if (pendingSpace) {
            out += ' ';
            pendingSpace = false;
        }
        out += (char)c;
    }
    if (out.empty() || out.size() > 40) return "";
    std::string low = lowerCopy(out);
    // Not a name: URLs, file-ish strings, generic UI chrome.
    if (low.find("://") != std::string::npos ||
        low.find("www.") != std::string::npos ||
        low.find('@') != std::string::npos)
        return "";
    static const char* kReject[] = {
        "sign in", "log in", "login", "settings", "new chat",
        "home", "menu", "search", "voice", "call", "mute",
        "unmute", "start", "end", "back", "close", "cancel",
        "muse.ai", "meta ai chat",
    };
    for (const char* r : kReject)
        if (low == r) return "";
    return out;
}

bool isGenericMuseName(const std::string& name) {
    std::string low = lowerCopy(sanitizeMuseName(name));
    return low.empty() || low == "muse" || low == "meta ai" ||
           low == "meta" || low == "assistant" || low == "ai" ||
           low == "your muse" || low == "my muse";
}

std::string museNameFromPageTitle(const std::string& title) {
    // a49: chat page title "チャット — <名前> (<Name>)" /
    // "Chat — <name> (<Name>)": the part after the dash is
    // the name, with a trailing parenthesised romanisation
    // dropped (display name = the part before the parens).
    // Checked on the raw title, before sanitizeMuseName's
    // 40-byte cap, which a Japanese title can exceed even
    // when the name itself is short. Mirrors museName() in
    // the page probe (browser_adapter.cpp).
    {
        std::string raw = title;
        // Trim + collapse whitespace like sanitizeMuseName,
        // but without its length/reject rules.
        std::string flat;
        bool pending = false;
        for (unsigned char c : raw) {
            if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
                pending = !flat.empty();
                continue;
            }
            if (c < 0x20 || c == 0x7f) continue;
            if (pending) flat += ' ';
            pending = false;
            flat += (char)c;
        }
        std::string lowFlat = lowerCopy(flat);
        size_t namePos = std::string::npos;
        for (const char* p : {"チャット", "chat"}) {
            std::string prefix = p;
            if (!startsWith(lowFlat, prefix)) continue;
            size_t i = prefix.size();
            while (i < flat.size() && flat[i] == ' ') ++i;
            // Separator: em/en dash (UTF-8), '-', '|', ':'.
            size_t sepLen = 0;
            if (flat.compare(i, 3, "\xe2\x80\x94") == 0 ||
                flat.compare(i, 3, "\xe2\x80\x93") == 0)
                sepLen = 3;
            else if (i < flat.size() &&
                     (flat[i] == '-' || flat[i] == '|' ||
                      flat[i] == ':'))
                sepLen = 1;
            if (!sepLen) continue;
            i += sepLen;
            while (i < flat.size() && flat[i] == ' ') ++i;
            if (i < flat.size()) namePos = i;
            break;
        }
        if (namePos != std::string::npos) {
            std::string cand = flat.substr(namePos);
            // Drop a trailing product tail, then a trailing
            // parenthesised part "(<Name>)" / "（<Name>）".
            std::string lowCand = lowerCopy(cand);
            for (const char* tail :
                 {" | muse", " - muse", " | meta ai",
                  " - meta ai"}) {
                if (endsWith(lowCand, tail)) {
                    cand = cand.substr(
                        0, cand.size() - std::string(tail).size());
                    break;
                }
            }
            size_t paren = cand.rfind(" (");
            size_t parenFw = cand.rfind(" （");
            if (parenFw != std::string::npos &&
                (paren == std::string::npos || parenFw > paren))
                paren = parenFw;
            if (paren != std::string::npos &&
                (endsWith(cand, ")") || endsWith(cand, "）")))
                cand = cand.substr(0, paren);
            std::string name = sanitizeMuseName(cand);
            if (!name.empty() && !isGenericMuseName(name) &&
                name.size() <= 64)
                return name;
            return "";
        }
    }
    std::string t = sanitizeMuseName(title);
    if (t.empty()) return "";
    // "<Name> | Muse" / "<Name> - Muse" / "<Name> – Muse"
    // (en dash as UTF-8 bytes). The part before the separator is
    // the name only when the tail is exactly the product name.
    static const char* kSeps[] = {" | ", " - ", " \xe2\x80\x93 ",
                                  " \xe2\x80\x94 ", ": "};
    for (const char* sep : kSeps) {
        size_t pos = t.rfind(sep);
        if (pos == std::string::npos) continue;
        std::string tail = lowerCopy(t.substr(pos + std::string(sep).size()));
        if (tail == "muse" || tail == "meta ai") {
            std::string head = sanitizeMuseName(t.substr(0, pos));
            // "Chat with <name>" / "Talk to <name>" prefixes.
            std::string low = lowerCopy(head);
            for (const char* p : {"chat with ", "talk to ",
                                  "talk with ", "call "}) {
                if (startsWith(low, p)) {
                    head = sanitizeMuseName(head.substr(std::string(p).size()));
                    break;
                }
            }
            if (!head.empty() && !isGenericMuseName(head) &&
                head.find(' ') == std::string::npos)
                return head;
            // Multi-word heads are usually chat titles; only a
            // short two-word name after an explicit prefix counts.
            if (!head.empty() && !isGenericMuseName(head) &&
                head.size() <= 24 &&
                std::count(head.begin(), head.end(), ' ') == 1 &&
                (startsWith(low, "chat with ") ||
                 startsWith(low, "talk to ") ||
                 startsWith(low, "talk with ")))
                return head;
            return "";
        }
    }
    // "Chat with <Name>" with no product tail.
    std::string low = lowerCopy(t);
    for (const char* p : {"chat with ", "talk to ", "talk with "}) {
        if (startsWith(low, p)) {
            std::string name =
                sanitizeMuseName(t.substr(std::string(p).size()));
            if (!name.empty() && !isGenericMuseName(name) &&
                name.size() <= 24)
                return name;
        }
    }
    (void)endsWith;
    return "";
}

std::string resolveMuseName(const std::string& configured,
                            const std::string& detected) {
    std::string cfg = sanitizeMuseName(configured);
    if (!cfg.empty() && lowerCopy(cfg) != "auto") return cfg;
    std::string det = sanitizeMuseName(detected);
    if (!det.empty() && !isGenericMuseName(det)) return det;
    if (!det.empty()) return det;  // page literally says "Muse"
    return "Muse";
}

std::string asciiDisplayName(const std::string& name) {
    std::string out;
    bool pendingSpace = false;
    bool hasLetter = false;
    for (unsigned char c : name) {
        char ch = 0;
        if (c >= 'a' && c <= 'z') ch = (char)(c - 'a' + 'A');
        else if ((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
                 c == '-' || c == '\'' || c == '.')
            ch = (char)c;
        else if (c == ' ' || c == '\t')
            pendingSpace = !out.empty();
        // Any other byte (UTF-8 lead/continuation, punctuation the
        // font lacks) is dropped.
        if (ch) {
            if (pendingSpace) {
                out += ' ';
                pendingSpace = false;
            }
            out += ch;
            if (ch >= 'A' && ch <= 'Z') hasLetter = true;
        }
    }
    if (!hasLetter) return "MUSE";
    if (out.size() > 20) out = out.substr(0, 20);
    while (!out.empty() && out.back() == ' ') out.pop_back();
    return out.empty() ? std::string("MUSE") : out;
}

}  // namespace muse_voice
