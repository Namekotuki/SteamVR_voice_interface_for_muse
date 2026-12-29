#include "muse_voice/adapter.hpp"
#include "muse_voice/log.hpp"
#include <algorithm>
#include <cctype>
#include <cstdio>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

namespace muse_voice {

void LoggingAdapter::onEvent(AdapterEvent ev) {
    history_.push_back(ev);
    logPrintf("[muse-voice][adapter:logging] %s\n", toString(ev));
    std::fflush(stdout);
}

static std::string trimLower(std::string s) {
    s.erase(std::remove_if(s.begin(), s.end(),
                           [](unsigned char c) { return std::isspace(c); }),
            s.end());
    std::transform(s.begin(), s.end(), s.begin(),
                   [](unsigned char c) { return std::tolower(c); });
    return s;
}

bool parseHotkey(const std::string& text, Hotkey& out) {
    out = Hotkey{};
    std::string s = trimLower(text);
    if (s.empty()) return true;  // empty = disabled, still valid
    size_t pos = 0;
    while (true) {
        size_t plus = s.find('+', pos);
        std::string tok = s.substr(pos, plus == std::string::npos
                                            ? std::string::npos
                                            : plus - pos);
        if (tok == "ctrl" || tok == "control") out.ctrl = true;
        else if (tok == "alt") out.alt = true;
        else if (tok == "shift") out.shift = true;
        else if (tok == "win" || tok == "meta" || tok == "super") out.win = true;
        else if (!tok.empty() && out.key.empty()) out.key = tok;
        else return false;
        if (plus == std::string::npos) break;
        pos = plus + 1;
    }
    if (out.key.empty()) return false;
    if (out.key.size() == 1)
        return std::isalnum(static_cast<unsigned char>(out.key[0])) != 0;
    if (out.key == "space" || out.key == "enter" || out.key == "esc")
        return true;
    if (out.key[0] == 'f' && out.key.size() >= 2 && out.key.size() <= 3) {
        // Digits only after 'f': atoi alone would accept "f1a" as F1.
        for (size_t i = 1; i < out.key.size(); ++i)
            if (!std::isdigit(static_cast<unsigned char>(out.key[i])))
                return false;
        int n = std::atoi(out.key.c_str() + 1);
        return n >= 1 && n <= 12;
    }
    return false;
}

std::string toString(const Hotkey& hk) {
    if (!hk.valid()) return "(none)";
    std::string s;
    if (hk.ctrl) s += "ctrl+";
    if (hk.alt) s += "alt+";
    if (hk.shift) s += "shift+";
    if (hk.win) s += "win+";
    return s + hk.key;
}

#ifdef _WIN32
static WORD vkForKey(const std::string& key) {
    if (key.size() == 1) {
        char c = static_cast<char>(std::toupper((unsigned char)key[0]));
        if ((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')) return (WORD)c;
        return 0;
    }
    if (key == "space") return VK_SPACE;
    if (key == "enter") return VK_RETURN;
    if (key == "esc") return VK_ESCAPE;
    if (key[0] == 'f') return (WORD)(VK_F1 + std::atoi(key.c_str() + 1) - 1);
    return 0;
}

static void sendKey(WORD vk, bool down) {
    INPUT in{};
    in.type = INPUT_KEYBOARD;
    in.ki.wVk = vk;
    in.ki.dwFlags = down ? 0 : KEYEVENTF_KEYUP;
    SendInput(1, &in, sizeof(INPUT));
}

static void sendHotkey(const Hotkey& hk, bool down) {
    WORD vk = vkForKey(hk.key);
    if (!vk) return;
    if (down) {
        if (hk.ctrl) sendKey(VK_CONTROL, true);
        if (hk.alt) sendKey(VK_MENU, true);
        if (hk.shift) sendKey(VK_SHIFT, true);
        if (hk.win) sendKey(VK_LWIN, true);
        sendKey(vk, true);
    } else {
        sendKey(vk, false);
        if (hk.win) sendKey(VK_LWIN, false);
        if (hk.shift) sendKey(VK_SHIFT, false);
        if (hk.alt) sendKey(VK_MENU, false);
        if (hk.ctrl) sendKey(VK_CONTROL, false);
    }
}
#endif  // _WIN32

void HotkeyAdapter::tap(const Hotkey& hk, const char* what) {
    if (!hk.valid()) return;
    logPrintf("[muse-voice][adapter:hotkey] %s -> tap %s\n", what,
                toString(hk).c_str());
#ifdef _WIN32
    sendHotkey(hk, true);
    sendHotkey(hk, false);
#else
    logPrintf("[muse-voice][adapter:hotkey] (non-Windows: hotkey "
                "not sent)\n");
#endif
    std::fflush(stdout);
}

void HotkeyAdapter::setHeld(const Hotkey& hk, bool down, const char* what) {
    if (!hk.valid()) return;
    logPrintf("[muse-voice][adapter:hotkey] %s -> %s %s\n", what,
                down ? "hold" : "release", toString(hk).c_str());
#ifdef _WIN32
    sendHotkey(hk, down);
#else
    logPrintf("[muse-voice][adapter:hotkey] (non-Windows: hotkey "
                "not sent)\n");
#endif
    std::fflush(stdout);
}

void HotkeyAdapter::onEvent(AdapterEvent ev) {
    switch (ev) {
        case AdapterEvent::TalkStarted: setHeld(cfg_.talk, true, "TalkStarted"); break;
        case AdapterEvent::TalkStopped: setHeld(cfg_.talk, false, "TalkStopped"); break;
        case AdapterEvent::ConversationStarted:
        case AdapterEvent::ConversationStopped:
            tap(cfg_.toggleConversation, toString(ev));
            break;
    }
}

}  // namespace muse_voice
