#include "kleia/dashboard.hpp"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>

#include "canvas.hpp"

namespace kleia {
namespace {

using Rect = Panel::Rect;

// Left column controls (x=32, w=460); right column info (x=524).
// a10: rows compressed (44px) to fit the browser-kind selector row
// under the adapter row.
Rect convRect() { return {32, 136, 224, 44}; }
Rect muteRect() { return {268, 136, 224, 44}; }
// a14: four adapters share the row (scale-2 labels).
Rect adapterLoggingRect() { return {32, 210, 104, 44}; }
Rect adapterHotkeyRect() { return {144, 210, 104, 44}; }
Rect adapterBrowserRect() { return {256, 210, 112, 44}; }
Rect adapterEmbeddedRect() { return {376, 210, 116, 44}; }
Rect browserAutoRect() { return {32, 282, 108, 38}; }
Rect browserChromiumRect() { return {148, 282, 112, 38}; }
Rect browserChromeRect() { return {268, 282, 108, 38}; }
Rect browserEdgeRect() { return {384, 282, 108, 38}; }
Rect handLeftRect() { return {32, 348, 224, 44}; }
Rect handRightRect() { return {268, 348, 224, 44}; }
Rect sizeDownRect() { return {32, 420, 64, 44}; }
Rect sizeUpRect() { return {428, 420, 64, 44}; }
Rect resetRect() { return {32, 492, 224, 44}; }
Rect wristRect() { return {268, 492, 224, 44}; }
Rect inputLegacyRect() { return {32, 564, 224, 44}; }
Rect inputActionSetRect() { return {268, 564, 224, 44}; }
Rect autoLaunchRect() { return {32, 624, 224, 52}; }
Rect desktopWindowRect() { return {268, 624, 224, 52}; }
Rect globalInputRect() { return {524, 624, 468, 52}; }
// a11: inside the BROWSER / HOTKEYS info box (right column).
Rect relaunchBrowserRect() { return {548, 216, 420, 28}; }
// a15: inside the UPDATE info box (right column, below browser).
Rect updateActionRect() { return {796, 270, 172, 36}; }

void pantherMedallion(Canvas& c, int cx, int cy, int r) {
    c.circle(cx, cy, r, Color{19, 78, 74, 255});
    c.circle(cx, cy, r - 4, Color{13, 60, 58, 255});
    float s = r / 56.0f;
    auto P = [&](float dx, float dy) {
        return std::pair<int, int>{cx + (int)std::lround(dx * s),
                                   cy + (int)std::lround(dy * s)};
    };
    auto tri = [&](float x0, float y0, float x1, float y1, float x2,
                   float y2, Color col) {
        auto a = P(x0, y0), b = P(x1, y1), d = P(x2, y2);
        c.triangle(a.first, a.second, b.first, b.second, d.first, d.second,
                   col);
    };
    tri(-36, -26, -44, -62, -12, -44, kBlack);   // ears
    tri(36, -26, 44, -62, 12, -44, kBlack);
    tri(-32, -32, -36, -50, -20, -42, Color{90, 50, 60, 255});
    tri(32, -32, 36, -50, 20, -42, Color{90, 50, 60, 255});
    c.ellipse(cx, cy + (int)(4 * s), (int)(38 * s), (int)(42 * s), kBlack);
    c.ellipse(cx, cy + (int)(24 * s), (int)(20 * s), (int)(15 * s),
              Color{38, 38, 46, 255});
    c.ellipse(cx - (int)(16 * s), cy - (int)(4 * s), std::max(2, (int)(7 * s)),
              std::max(2, (int)(9 * s)), kAccent);  // amber eyes
    c.ellipse(cx + (int)(16 * s), cy - (int)(4 * s), std::max(2, (int)(7 * s)),
              std::max(2, (int)(9 * s)), kAccent);
    c.ellipse(cx - (int)(16 * s), cy - (int)(4 * s), std::max(1, (int)(3 * s)),
              std::max(1, (int)(6 * s)), kBlack);
    c.ellipse(cx + (int)(16 * s), cy - (int)(4 * s), std::max(1, (int)(3 * s)),
              std::max(1, (int)(6 * s)), kBlack);
    tri(-6, 16, 6, 16, 0, 24, Color{70, 40, 48, 255});  // nose
}

}  // namespace

float clampPanelWidth(float meters) {
    return std::clamp(meters, kPanelWidthMin, kPanelWidthMax);
}

Panel::Rect DashboardPanel::rectFor(DashboardButton b) {
    switch (b) {
        case DashboardButton::ToggleConversation: return convRect();
        case DashboardButton::ToggleMute: return muteRect();
        case DashboardButton::AdapterLogging: return adapterLoggingRect();
        case DashboardButton::AdapterHotkey: return adapterHotkeyRect();
        case DashboardButton::AdapterBrowser: return adapterBrowserRect();
        case DashboardButton::AdapterEmbedded:
            return adapterEmbeddedRect();
        case DashboardButton::BrowserAuto: return browserAutoRect();
        case DashboardButton::BrowserChromium:
            return browserChromiumRect();
        case DashboardButton::BrowserChrome: return browserChromeRect();
        case DashboardButton::BrowserEdge: return browserEdgeRect();
        case DashboardButton::RelaunchBrowser:
            return relaunchBrowserRect();
        case DashboardButton::HandLeft: return handLeftRect();
        case DashboardButton::HandRight: return handRightRect();
        case DashboardButton::PanelSizeDown: return sizeDownRect();
        case DashboardButton::PanelSizeUp: return sizeUpRect();
        case DashboardButton::ResetPlacement: return resetRect();
        case DashboardButton::ToggleWristPanel: return wristRect();
        case DashboardButton::ToggleAutoLaunch: return autoLaunchRect();
        case DashboardButton::ToggleGlobalInput: return globalInputRect();
        case DashboardButton::InputLegacy: return inputLegacyRect();
        case DashboardButton::InputActionSet: return inputActionSetRect();
        case DashboardButton::ToggleDesktopWindow:
            return desktopWindowRect();
        case DashboardButton::UpdateAction: return updateActionRect();
        case DashboardButton::None: break;
    }
    return {0, 0, 0, 0};
}

DashboardButton DashboardPanel::hitTest(int x, int y) {
    static const DashboardButton all[] = {
        DashboardButton::ToggleConversation, DashboardButton::ToggleMute,
        DashboardButton::AdapterLogging,     DashboardButton::AdapterHotkey,
        DashboardButton::AdapterBrowser,
        DashboardButton::AdapterEmbedded,
        DashboardButton::BrowserAuto,        DashboardButton::BrowserChromium,
        DashboardButton::BrowserChrome,      DashboardButton::BrowserEdge,
        DashboardButton::RelaunchBrowser,
        DashboardButton::HandLeft,           DashboardButton::HandRight,
        DashboardButton::PanelSizeDown,      DashboardButton::PanelSizeUp,
        DashboardButton::ResetPlacement,     DashboardButton::ToggleWristPanel,
        DashboardButton::ToggleAutoLaunch,   DashboardButton::ToggleGlobalInput,
        DashboardButton::InputLegacy,        DashboardButton::InputActionSet,
        DashboardButton::ToggleDesktopWindow,
        DashboardButton::UpdateAction,
    };
    for (DashboardButton b : all)
        if (rectFor(b).contains(x, y)) return b;
    return DashboardButton::None;
}

bool DashboardHoverTracker::update(int x, int y) {
    DashboardButton next = DashboardPanel::hitTest(x, y);
    if (next != button_ && button_ != DashboardButton::None &&
        next == DashboardButton::None) {
        // Same edge hysteresis as the wrist panel: hand tremor on a
        // button boundary must not toggle the highlight per frame.
        Rect r = DashboardPanel::rectFor(button_);
        Rect grown{r.x - HoverTracker::kHysteresisPx,
                   r.y - HoverTracker::kHysteresisPx,
                   r.w + 2 * HoverTracker::kHysteresisPx,
                   r.h + 2 * HoverTracker::kHysteresisPx};
        if (grown.contains(x, y)) next = button_;
    }
    if (next == button_) return false;
    button_ = next;
    return true;
}

bool DashboardHoverTracker::clear() {
    if (button_ == DashboardButton::None) return false;
    button_ = DashboardButton::None;
    return true;
}

void DashboardPanel::renderThumbnail(uint8_t* rgba) {
    std::memset(rgba, 0, kThumbSize * kThumbSize * 4);
    Canvas c{rgba, kThumbSize, kThumbSize};
    c.roundedRect(4, 4, kThumbSize - 8, kThumbSize - 8, 40, kBorder);
    c.roundedRect(10, 10, kThumbSize - 20, kThumbSize - 20, 36, kBg);
    pantherMedallion(c, kThumbSize / 2, kThumbSize / 2 - 8, 84);
}

bool DashboardPanel::render(const DashboardView& v) {
    std::fill(scratch_.begin(), scratch_.end(), 0);
    Canvas c{scratch_.data(), kWidth, kHeight};

    c.roundedRect(2, 2, kWidth - 4, kHeight - 4, 28, kBorder);
    c.roundedRect(6, 6, kWidth - 12, kHeight - 12, 24, kBg);

    // Header: medallion, title, version, status pill.
    pantherMedallion(c, 64, 56, 34);
    // a17: project name as the heading; the connected Muse's
    // name rides in the subtitle ("CONNECTED: KLEIA").
    c.text(116, 30, "STEAMVR VOICE INTERFACE", 4, kText);
    std::string sub = "FOR MUSE";
    if (!v.museName.empty() && v.museName != "MUSE")
        sub += "  CONNECTED: " + v.museName;
    sub += "  VERSION " + v.version;
    c.text(118, 72, sub.substr(0, 52), 2, kMutedText);
    std::string st = toString(v.status);
    int pillW = c.textWidth(st, 3) + 60;
    int pillX = kWidth - 32 - pillW;
    c.roundedRect(pillX, 32, pillW, 44, 22, statusColor(v.status));
    c.circle(pillX + 24, 54, 8, kBg);
    c.text(pillX + 40, 43, st, 3, kBg);

    auto sectionLabel = [&](int x, int y, const std::string& s) {
        c.text(x, y, s, 2, kMutedText);
    };
    auto button = [&](DashboardButton id, const std::string& label,
                      bool selected, Color base = kButton,
                      int textScale = 3) {
        Rect r = rectFor(id);
        bool hover = (v.hover == id);
        c.roundedRect(r.x, r.y, r.w, r.h, 16,
                      hover ? kButtonHover : base);
        if (selected)  // amber bar marks the current choice
            c.roundedRect(r.x + 18, r.y + r.h - 9, r.w - 36, 5, 2, kAccent);
        c.textCentered(r.x + r.w / 2,
                       r.y + r.h / 2 - (7 * textScale) / 2, label,
                       textScale, selected ? kAccent : kText);
    };

    // ---- Left column: controls ----
    sectionLabel(32, 116, "CONVERSATION");
    button(DashboardButton::ToggleConversation,
           v.conversationActive ? "END" : "START", v.conversationActive,
           v.conversationActive ? kDanger : kTalk);
    button(DashboardButton::ToggleMute, v.muted ? "UNMUTE" : "MUTE",
           v.muted, v.muted ? kDanger : kButton);

    sectionLabel(32, 190, "ADAPTER (HOW EVENTS REACH MUSE)");
    button(DashboardButton::AdapterLogging, "LOGGING",
           v.adapter == "logging", kButton, 2);
    button(DashboardButton::AdapterHotkey, "HOTKEY",
           v.adapter == "hotkey", kButton, 2);
    button(DashboardButton::AdapterBrowser, "BROWSER",
           v.adapter == "browser", kButton, 2);
    button(DashboardButton::AdapterEmbedded, "EMBEDDED",
           v.adapter == "embedded", kButton, 2);

    sectionLabel(32, 262, "BROWSER KIND (SWITCH: SIGN IN AGAIN)");
    button(DashboardButton::BrowserAuto, "AUTO",
           v.browserKind == "auto", kButton, 2);
    button(DashboardButton::BrowserChromium, "CHROMIUM",
           v.browserKind == "chromium", kButton, 2);
    button(DashboardButton::BrowserChrome, "CHROME",
           v.browserKind == "chrome", kButton, 2);
    button(DashboardButton::BrowserEdge, "EDGE",
           v.browserKind == "edge", kButton, 2);

    sectionLabel(32, 328, "WRIST PANEL HAND");
    button(DashboardButton::HandLeft, "LEFT", v.hand == "left");
    button(DashboardButton::HandRight, "RIGHT", v.hand == "right");

    sectionLabel(32, 400, "WRIST PANEL SIZE");
    button(DashboardButton::PanelSizeDown, "-", false);
    button(DashboardButton::PanelSizeUp, "+", false);
    {
        char buf[32];
        std::snprintf(buf, sizeof(buf), "%.2f M",
                      (double)clampPanelWidth(v.panelWidthMeters));
        c.roundedRect(108, 420, 308, 44, 16, Color{23, 32, 48, 255});
        c.textCentered(262, 432, buf, 3, kText);
    }

    sectionLabel(32, 472, "PLACEMENT / VISIBILITY");
    button(DashboardButton::ResetPlacement, "RESET POS",
           v.offsetCustomized);
    button(DashboardButton::ToggleWristPanel,
           v.wristPanelVisible ? "PANEL: ON" : "PANEL: OFF",
           v.wristPanelVisible);

    sectionLabel(32, 544, "BUTTON INPUT (RESTART TO APPLY)");
    button(DashboardButton::InputLegacy, "LEGACY",
           v.inputMode == "legacy");
    button(DashboardButton::InputActionSet, "ACTION SET*",
           v.inputMode == "actionset");

    sectionLabel(32, 604, "STARTUP / DESKTOP WINDOW");
    button(DashboardButton::ToggleAutoLaunch,
           v.autoLaunch ? "AUTO: ON" : "AUTO: OFF", v.autoLaunch);
    button(DashboardButton::ToggleDesktopWindow,
           v.desktopWindowVisible ? "DESKTOP: ON" : "DESKTOP: OFF",
           v.desktopWindowVisible);

    // ---- Right column: info ----
    auto infoBox = [&](int y, int h, const std::string& title) {
        c.roundedRect(524, y, 468, h, 16, Color{23, 32, 48, 255});
        c.text(548, y + 16, title, 2, kAccent);
        return y + 44;
    };
    auto line = [&](int x, int y, const std::string& s, Color col = kText) {
        c.text(x, y, s, 2, col);
    };

    int y = infoBox(120, 132, "BROWSER / HOTKEYS");
    {
        bool webAdapter =
            v.adapter == "browser" || v.adapter == "embedded";
        line(548, y,
             std::string(v.adapter == "embedded" ? "EMBEDDED: "
                                                 : "BROWSER: ") +
                 (webAdapter && !v.browserStatus.empty()
                      ? v.browserStatus
                      : std::string("NOT SELECTED")),
             webAdapter ? kAccent : kMutedText);
    }
    // a10: configured kind vs the browser actually running, and the
    // re-login consequence of switching (per-kind profile).
    {
        std::string kind = v.browserKind;
        for (char& ch : kind)
            ch = (char)std::toupper((unsigned char)ch);
        line(548, y + 22,
             v.adapter == "embedded"
                 ? std::string("ENGINE: WEBVIEW2 (IN-APP)")
                 : "KIND: " + kind +
                       (v.browserRunning.empty()
                            ? std::string("")
                            : "  RUNNING: " + v.browserRunning),
             kText);
    }
    if ((v.adapter == "browser" || v.adapter == "embedded") &&
        v.browserLoginWait) {
        // a9: while the sign-in form is up the adapter does not
        // touch the page; say so, and when control resumes.
        line(548, y + 44,
             v.adapter == "embedded"
                 ? "SIGN IN IN THE EMBEDDED WINDOW"
                 : "SIGN IN IN THE BROWSER WINDOW",
             kAccent);
    } else if ((v.adapter == "browser" ||
                v.adapter == "embedded") &&
               !v.browserDetail.empty()) {
        // a11: why it is not connected and what happens next
        // (retry countdown, profile held, recovery sign-in...).
        line(548, y + 44,
             v.browserDetail.substr(0, 35), kAccent);
    } else if (v.adapter != "browser" &&
               v.adapter != "embedded") {
        line(548, y + 44,
             "TALK " + v.talkHotkey + "  START " + v.toggleHotkey);
    }
    // a11: manual recovery, always available. When another
    // adapter is selected it also switches to the browser one.
    button(DashboardButton::RelaunchBrowser,
           v.adapter == "embedded" ? "SHOW EMBEDDED WINDOW"
                                   : "RELAUNCH BROWSER",
           false,
           (v.adapter == "browser" ||
            v.adapter == "embedded") &&
                   v.browserStatus.rfind("ERROR", 0) == 0
               ? kDanger
               : kButton,
           2);

    // a15: GitHub Releases self-update row. The status text is
    // truncated to fit beside the button; the full text is in the
    // console log ([kleia][update] lines).
    {
        c.roundedRect(524, 260, 468, 52, 16, Color{23, 32, 48, 255});
        line(548, 276, v.updateStatus.substr(0, 20),
             v.updateAttention ? kAccent : kText);
        line(548, 294,
             v.updateStatus.size() > 20 ? v.updateStatus.substr(20, 20)
                                        : std::string(""),
             v.updateAttention ? kAccent : kMutedText);
        button(DashboardButton::UpdateAction, v.updateButtonLabel,
               v.updateAttention,
               v.updateAttention ? kDanger : kButton, 2);
    }

    y = infoBox(320, 128, "BUTTON BINDINGS (DEFAULT)");
    line(548, y,
         "L BUMPER HOLD   TALK TO " +
             (v.museName.empty() ? std::string("MUSE")
                                 : v.museName.substr(0, 12)));
    line(548, y + 17, "L DPAD UP       START / END");
    line(548, y + 34, "L DPAD DOWN     MUTE");
    line(548, y + 51, "R TRIGGER       GRAB GRIP BAR");
    line(548, y + 68, "CHANGE IN STEAMVR BINDING UI", kMutedText);

    y = infoBox(456, 160, "INPUT DIAGNOSTICS");
    auto diagLine = [&](int yy, const std::string& name, bool active,
                        bool pressed) {
        c.circle(556, yy + 7, 6,
                 pressed ? kTalkActive : active ? kAccent : kDanger);
        line(572, yy,
             name + (active ? "  ACTIVE" : "  INACTIVE") +
                 (pressed ? "  PRESSED" : ""));
    };
    diagLine(y, "PUSH TO TALK", v.input.talkActive, v.input.talkPressed);
    diagLine(y + 16, "START / END ", v.input.toggleActive,
             v.input.togglePressed);
    diagLine(y + 32, "MUTE        ", v.input.muteActive,
             v.input.mutePressed);
    // The overlay-global priority band is ignored unless SteamVR's
    // developer setting allows it (a2/a3 finding); the button below
    // flips that setting explicitly, only when the user taps it.
    // a15: two diagnostics pairs share a line to make room for
    // the UPDATE row above.
    line(548, y + 48,
         std::string("GLOBAL INPUT: ") +
             (!v.input.globalInputKnown
                  ? "UNKNOWN"
                  : v.input.globalInputOn
                        ? (v.input.globalInputJustChanged
                               ? "ON (RESTART)"
                               : "ON")
                        : "OFF") +
             "  DASH: " + (v.input.dashboardVisible ? "OPEN" : "CLOSED") +
             (v.input.lastEventAgeSec >= 0
                  ? " AGE " + std::to_string(v.input.lastEventAgeSec) + "S"
                  : ""),
         v.input.globalInputOn ? kText : kAccent);
    line(548, y + 64,
         ("LAST: " + v.input.lastEvent).substr(0, 18) +
             " MODE:" + (v.input.legacyMode ? "LEGACY" : "ACTSET") +
             (v.inputRestartNeeded ? " RESTART" : ""),
         v.inputRestartNeeded ? kAccent : kMutedText);
    // a6: laser-mouse mode must be OFF unless aiming at the panel;
    // if INTERACTIVE stays ON with the laser elsewhere, SteamVR is
    // gating button input on laser intersection (the a1-a5 bug).
    line(548, y + 80,
         std::string("LASER: ") +
             (v.input.aimingAtPanel ? "AIMING " : "OFF PANEL ") +
             (v.input.laserInteractive ? "INTERACT ON"
                                        : "INTERACT OFF") +
             (v.input.inputAvailable ? " OK" : " BLOCKED"),
         v.input.laserInteractive && !v.input.aimingAtPanel ? kDanger
                                                             : kText);
    line(548, y + 96,
         "DEV L" + std::to_string(v.input.leftDevice) + " R" +
             std::to_string(v.input.rightDevice) + " SCENE " +
             std::to_string(v.input.scenePid) + " RAW " +
             v.input.rawPressed,
         kMutedText);

    // Explicit opt-in: writes SteamVR's globalActionSetPriority
    // developer setting via IVRSettings. Nothing is changed unless
    // the user taps this; tapping again turns it back off.
    button(DashboardButton::ToggleGlobalInput,
           v.input.globalInputOn ? "GLOBAL INPUT: ON"
                                 : "ENABLE GLOBAL INPUT",
           v.input.globalInputOn,
           v.input.globalInputOn ? kButton : kDanger);

    c.text(32, 692, "SETTINGS SAVE AUTOMATICALLY (KLEIA.CFG)", 2,
           kMutedText);
    // Release label in the bottom-right corner (also in the header).
    std::string ver = "VERSION " + v.version;
    c.text(kWidth - 32 - c.textWidth(ver, 2), 692, ver, 2, kMutedText);

    // Frame gate, same as Panel: identical pixels => no re-upload.
    if (hasFrame_ &&
        std::memcmp(scratch_.data(), pixels_.data(), pixels_.size()) == 0)
        return false;
    pixels_.swap(scratch_);
    hasFrame_ = true;
    return true;
}

}  // namespace kleia
