#include "muse_voice/panel.hpp"
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <fstream>
#include "muse_voice/naming.hpp"

#include "canvas.hpp"

namespace muse_voice {
bool Panel::Rect::contains(int px, int py) const {
    return px >= x && px < x + w && py >= y && py < y + h;
}
// Call-state button row (y=256, h=96): one large start
// button while standby/connecting; in call it splits into
// the hang-up button and the mute-control (talk) button,
// whose right edge aligns with the RESET button below.
Panel::Rect Panel::startRect() { return {32, 256, 576, 96}; }
Panel::Rect Panel::endRect() { return {32, 256, 124, 96}; }
Panel::Rect Panel::talkRect() { return {172, 256, 436, 96}; }
// Bottom strip, clear of the buttons above (which end at y=352).
Panel::Rect Panel::grabRect() { return {32, 358, 440, 34}; }
Panel::Rect Panel::resetRect() { return {484, 358, 124, 34}; }

// Chat-switch dock geometry (canvas coordinates). The dock
// strip is kDockWidth wide; its panel background is inset
// like the main panel's, leaving a transparent gap between
// the two panels. Buttons are inset 24px from the strip.
Panel::Rect Panel::dockRect(bool dockRight) {
    int dx = dockRight ? kMainWidth : 0;
    return {dx + 4, 2, kDockWidth - 8, kHeight - 4};
}
Panel::Rect Panel::dockPrevRect(bool dockRight) {
    int dx = dockRight ? kMainWidth : 0;
    return {dx + 24, 48, kDockWidth - 48, 48};
}
Panel::Rect Panel::dockNextRect(bool dockRight) {
    int dx = dockRight ? kMainWidth : 0;
    return {dx + 24, 228, kDockWidth - 48, 48};
}
Panel::Rect Panel::dockConfirmRect(bool dockRight) {
    int dx = dockRight ? kMainWidth : 0;
    return {dx + 24, 288, kDockWidth - 48, 56};
}
Panel::Rect Panel::dockCreateRect(bool dockRight) {
    int dx = dockRight ? kMainWidth : 0;
    return {dx + 24, 356, kDockWidth - 48, 36};
}

PanelButton Panel::hitTest(int x, int y, CallPhase phase,
                           bool followHmd, bool dockVisible,
                           bool dockRight,
                           bool dockCandidateIsCurrent) {
    // a48: HMD-following panel has no direct operation and
    // no grab/reset strip at all; the dock is likewise
    // neither shown nor operable there.
    if (followHmd) return PanelButton::None;
    if (dockVisible) {
        if (dockPrevRect(dockRight).contains(x, y))
            return PanelButton::DockPrev;
        if (dockNextRect(dockRight).contains(x, y))
            return PanelButton::DockNext;
        // The confirm area is flat/non-pressable while the
        // candidate is the current chat.
        if (!dockCandidateIsCurrent &&
            dockConfirmRect(dockRight).contains(x, y))
            return PanelButton::DockConfirm;
        if (dockCreateRect(dockRight).contains(x, y))
            return PanelButton::DockCreate;
    }
    // Main-panel rects are main-local; shift the point.
    int mx = x - mainOffsetX(dockVisible, dockRight);
    if (phase == CallPhase::InCall) {
        if (talkRect().contains(mx, y)) return PanelButton::Talk;
        if (endRect().contains(mx, y))
            return PanelButton::ToggleConversation;
    } else if (startRect().contains(mx, y)) {
        return PanelButton::StartCall;
    }
    if (resetRect().contains(mx, y))
        return PanelButton::ResetPlacement;
    if (grabRect().contains(mx, y)) return PanelButton::GrabBar;
    return PanelButton::None;
}

Panel::Rect Panel::rectFor(PanelButton b) {
    // Main-panel buttons only (main-local coordinates);
    // dock buttons use the dock*Rect helpers above.
    switch (b) {
        case PanelButton::Talk: return talkRect();
        case PanelButton::StartCall: return startRect();
        case PanelButton::ToggleConversation: return endRect();
        case PanelButton::GrabBar: return grabRect();
        case PanelButton::ResetPlacement: return resetRect();
        default: break;
    }
    return {0, 0, 0, 0};
}

bool HoverTracker::update(int x, int y, CallPhase phase,
                          bool followHmd, bool dockVisible,
                          bool dockRight,
                          bool dockCandidateIsCurrent) {
    x_ = x;
    y_ = y;
    PanelButton next = Panel::hitTest(x, y, phase, followHmd,
                                      dockVisible, dockRight,
                                      dockCandidateIsCurrent);
    if (next != button_ && button_ != PanelButton::None) {
        // Hysteresis: keep the current button while the laser is
        // still within a few px of its edge, so hand tremor on a
        // boundary does not toggle the highlight every frame.
        // (An exact hit on a different button still wins once the
        // pointer has clearly moved onto it.)
        Panel::Rect r;
        switch (button_) {
            case PanelButton::DockPrev:
                r = Panel::dockPrevRect(dockRight);
                break;
            case PanelButton::DockNext:
                r = Panel::dockNextRect(dockRight);
                break;
            case PanelButton::DockConfirm:
                r = Panel::dockConfirmRect(dockRight);
                break;
            case PanelButton::DockCreate:
                r = Panel::dockCreateRect(dockRight);
                break;
            default:
                r = Panel::rectFor(button_);
                r.x += Panel::mainOffsetX(dockVisible, dockRight);
                break;
        }
        Panel::Rect grown{r.x - kHysteresisPx, r.y - kHysteresisPx,
                          r.w + 2 * kHysteresisPx,
                          r.h + 2 * kHysteresisPx};
        if (grown.contains(x, y) && next == PanelButton::None)
            next = button_;
    }
    if (next == button_) return false;
    button_ = next;
    return true;
}

bool HoverTracker::clear() {
    x_ = y_ = -1;
    if (button_ == PanelButton::None) return false;
    button_ = PanelButton::None;
    return true;
}

namespace {
// Mute-state colors: amber while muted (wrist button),
// deeper variants for the flat HMD state bar.
const Color kMutedAmber{217, 119, 6, 255};
const Color kMutedAmberHover{234, 140, 20, 255};
const Color kDeepAmber{154, 68, 10, 255};
const Color kDeepGreen{22, 101, 52, 255};
const Color kDangerHover{220, 38, 38, 255};

Color lighten(Color c, float f) {
    auto mix = [&](uint8_t v) {
        return (uint8_t)(v + (255 - v) * f);
    };
    return {mix(c.r), mix(c.g), mix(c.b), c.a};
}

// Operable wrist button: drop shadow + bright border so it
// reads as pressable, unlike the flat HMD state bar.
void pressableButton(Canvas& c, Panel::Rect r, Color base,
                     Color hoverBase, bool hover,
                     Color border, int borderPx = 2,
                     int radius = 24) {
    c.roundedRect(r.x, r.y + 4, r.w, r.h, radius,
                  Color{0, 0, 0, 110});
    c.roundedRect(r.x, r.y, r.w, r.h, radius, border);
    c.roundedRect(r.x + borderPx, r.y + borderPx,
                  r.w - 2 * borderPx, r.h - 2 * borderPx,
                  std::max(1, radius - 2),
                  hover ? hoverBase : base);
}

// Greedy wrap by codepoint (CJK breaks anywhere; a space
// break is preferred when one falls inside the line).
std::vector<std::string> wrapText(const Canvas& c,
                                  const std::string& s,
                                  int scale, int maxW) {
    std::vector<std::string> lines;
    std::string cur;
    size_t i = 0;
    size_t lastSpaceEnd = std::string::npos;  // in cur
    while (i < s.size()) {
        size_t start = i;
        uint32_t cp = Canvas::decodeUtf8(s, i);
        std::string ch = s.substr(start, i - start);
        if (cp == '\n') {
            lines.push_back(cur);
            cur.clear();
            lastSpaceEnd = std::string::npos;
            continue;
        }
        if (!cur.empty() &&
            c.textWidth(cur + ch, scale) > maxW) {
            if (cp == ' ') {  // break at the space itself
                lines.push_back(cur);
                cur.clear();
                lastSpaceEnd = std::string::npos;
                continue;
            }
            if (lastSpaceEnd != std::string::npos &&
                lastSpaceEnd > 0) {
                lines.push_back(cur.substr(0, lastSpaceEnd));
                cur = cur.substr(lastSpaceEnd + 1);
            } else {
                lines.push_back(cur);
                cur.clear();
            }
            lastSpaceEnd = std::string::npos;
            // Recompute a space break inside the remainder.
            size_t sp = cur.rfind(' ');
            if (sp != std::string::npos) lastSpaceEnd = sp;
        }
        if (cp == ' ' && !cur.empty())
            lastSpaceEnd = cur.size();
        if (cp != ' ' || !cur.empty()) cur += ch;
    }
    if (!cur.empty() || lines.empty()) lines.push_back(cur);
    return lines;
}

// Truncate with a trailing "…" until the text fits.
std::string ellipsize(const Canvas& c, std::string s,
                      int scale, int maxW) {
    while (!s.empty() && c.textWidth(s + "…", scale) > maxW) {
        size_t cut = s.size() - 1;
        while (cut > 0 &&
               ((unsigned char)s[cut] & 0xC0) == 0x80)
            --cut;
        s.erase(cut);
    }
    return s + "…";
}

// Same truncation for cell-sized text (current-chat line).
std::string ellipsizeCell(const Canvas& c, std::string s,
                          int cell, int maxW) {
    while (!s.empty() &&
           c.textWidthCell(s + "…", cell) > maxW) {
        size_t cut = s.size() - 1;
        while (cut > 0 &&
               ((unsigned char)s[cut] & 0xC0) == 0x80)
            --cut;
        s.erase(cut);
    }
    return s + "…";
}

// Chat-switch dock: header + position, prev/next arrows,
// candidate name box, confirm, create. Amber marks a
// pending candidate; teal marks the current chat, whose
// confirm area is flat and non-pressable.
void drawDock(Canvas& c, const PanelView& v,
              const UiStrings& ui) {
    const bool right = v.dockRight;
    Panel::Rect bg = Panel::dockRect(right);
    c.roundedRect(bg.x, bg.y, bg.w, bg.h, 28, kBorder);
    c.roundedRect(bg.x + 4, bg.y + 4, bg.w - 8, bg.h - 8, 24,
                  kBg);
    const int cx = bg.x + bg.w / 2;
    // Header label + position (e.g. "2 / 6") top-right.
    // The label centers in the space left of the position
    // text so long English labels never collide with it.
    int headerRight = bg.x + bg.w - 20;
    if (!v.dockPositionText.empty()) {
        int posX = headerRight -
                   c.textWidth(v.dockPositionText, 2);
        c.text(posX, 16, v.dockPositionText, 2, kMutedText);
        headerRight = posX - 10;
    }
    c.textCentered((bg.x + 20 + headerRight) / 2, 16,
                   ui.chatDockHeader, 2, kMutedText);

    auto arrowButton = [&](Panel::Rect r, PanelButton id,
                           bool up) {
        bool hover = (v.hover == id);
        pressableButton(c, r, kButton, kButtonHover, hover,
                        lighten(kButton, 0.45f), 2, 18);
        int ax = r.x + r.w / 2, ay = r.y + r.h / 2;
        float dir = up ? -1.0f : 1.0f;
        c.fillPolygon(
            {{ax - 22.0f, ay - dir * 11.0f},
             {ax + 22.0f, ay - dir * 11.0f},
             {(float)ax, ay + dir * 14.0f}},
            kText);
    };
    // Display-only (HMD): no arrows / confirm / create,
    // just the header and the flat name box below.
    if (!v.dockDisplayOnly) {
        arrowButton(Panel::dockPrevRect(right),
                    PanelButton::DockPrev, true);
        arrowButton(Panel::dockNextRect(right),
                    PanelButton::DockNext, false);
    }

    // Candidate name box. Display-only (HMD) gets a
    // taller, flat box in the deep state-bar colors (no
    // bright border, nothing pressable-looking); the
    // operable dock keeps the amber/teal framed box.
    Panel::Rect prev = Panel::dockPrevRect(right);
    Panel::Rect box = v.dockDisplayOnly
                          ? Panel::Rect{prev.x, 116, prev.w, 168}
                          : Panel::Rect{prev.x, 108, prev.w, 108};
    const bool current = v.dockCandidateIsCurrent;
    Color frame = current ? kBorder : kAccent;
    if (v.dockDisplayOnly) {
        Color fill = current ? Color{13, 54, 50, 255}
                             : kDeepAmber;
        c.roundedRect(box.x, box.y, box.w, box.h, 18, fill);
        frame = current ? kBorder
                        : Color{254, 243, 199, 255};
    } else {
        Color fill = current ? Color{13, 36, 48, 255}
                             : Color{46, 32, 10, 255};
        c.roundedRect(box.x, box.y, box.w, box.h, 18, frame);
        c.roundedRect(box.x + 3, box.y + 3, box.w - 6,
                      box.h - 6, 15, fill);
    }
    c.textCentered(cx, box.y + 14,
                   current ? ui.chatCurrentLabel
                           : ui.chatCandidateLabel,
                   2, frame);
    std::string name = v.dockCandidateName;
    if (name.empty())
        name = v.dockCandidateMain ? ui.chatMainLabel
                                   : ui.chatUnnamed;
    const int maxW = box.w - 32;
    // Name area below the label, vertically centered.
    const int nameTop = box.y + 38;
    const int nameH = box.h - 46;
    if (c.textWidth(name, 3) <= maxW) {
        c.textCentered(cx, nameTop + (nameH - 21) / 2, name, 3,
                       kText);
    } else {
        // Wrap at scale 2, up to 3 lines; ellipsis beyond.
        auto lines = wrapText(c, name, 2, maxW);
        if (lines.size() > 3) {
            lines.resize(3);
            lines[2] = ellipsize(c, lines[2], 2, maxW);
        }
        int blockH = ((int)lines.size() - 1) * 22 + 14;
        int y = nameTop + (nameH - blockH) / 2;
        for (const std::string& ln : lines) {
            c.textCentered(cx, y, ln, 2, kText);
            y += 22;
        }
    }

    if (v.dockDisplayOnly) return;
    // Confirm: green pressable for a pending candidate,
    // flat "current chat" note otherwise.
    Panel::Rect confirm = Panel::dockConfirmRect(right);
    if (current) {
        c.roundedRect(confirm.x, confirm.y, confirm.w,
                      confirm.h, 18, Color{23, 32, 48, 255});
        c.textCentered(cx, confirm.y + confirm.h / 2 - 7,
                       ui.chatCurrentIsThis, 2, kMutedText);
    } else {
        pressableButton(c, confirm, kTalk, kTalkActive,
                        v.hover == PanelButton::DockConfirm,
                        lighten(kTalk, 0.55f), 2, 18);
        c.textCentered(cx, confirm.y + confirm.h / 2 - 10,
                       ui.chatSwitchConfirm, 3, kText);
    }

    // Create a new side chat (and switch to it).
    Panel::Rect create = Panel::dockCreateRect(right);
    pressableButton(c, create, kButton, kButtonHover,
                    v.hover == PanelButton::DockCreate,
                    lighten(kButton, 0.45f), 2, 16);
    int scale = 2;
    while (scale > 1 &&
           c.textWidth(ui.chatCreateSide, scale) > create.w - 16)
        --scale;
    c.textCentered(cx, create.y + create.h / 2 - (7 * scale) / 2,
                   ui.chatCreateSide, scale, kText);
}
}  // namespace

bool Panel::render(const PanelView& v) {
    std::fill(scratch_.begin(), scratch_.end(), 0);
    Canvas c{scratch_.data(), kWidth, kHeight};
    c.japaneseLatin = v.language == Language::Japanese;  // a28

    // Chat-switch dock: main panel shifts right when the
    // dock is on the left; hidden dock = old layout at
    // x=0 with the dock area left transparent. The dock
    // is display-only while HMD-following
    // (dockDisplayOnly); without that flag it stays
    // hidden there.
    const bool dockShown =
        v.dockVisible && (!v.followHmd || v.dockDisplayOnly);
    const int mx = mainOffsetX(dockShown, v.dockRight);
    auto shifted = [mx](Rect r) {
        r.x += mx;
        return r;
    };

    // Background + border
    c.roundedRect(mx + 2, 2, kMainWidth - 4, kHeight - 4, 28, kBorder);
    c.roundedRect(mx + 6, 6, kMainWidth - 12, kHeight - 12, 24, kBg);

    // Top-left icon: the connected Muse's avatar once the
    // connection fetched it (a24), else the generic Muse
    // mark (a22). See canvas.hpp.
    drawMuseIcon(c, mx + 88, 88, 56, v.avatar);

    // Title + status pill (a17): the connected Muse's name when
    // known, else the product name. Subtitle carries
    // the project name either way.
    std::string title = v.museName.empty() ? "MUSE" : v.museName;
    // a48: count codepoints, not UTF-8 bytes, so a Japanese
    // Muse name renders at a readable size (and truncates
    // on a character boundary).
    size_t titleChars = 0;
    for (unsigned char ch : title)
        if ((ch & 0xC0) != 0x80) ++titleChars;
    int titleScale = titleChars <= 8 ? 7
                     : titleChars <= 12 ? 5
                     : titleChars <= 18 ? 4 : 3;
    if (titleChars > 24) {
        size_t cut = 0, seen = 0;
        while (cut < title.size() && seen < 24) {
            if (((unsigned char)title[cut] & 0xC0) != 0x80)
                ++seen;
            ++cut;
            while (cut < title.size() &&
                   ((unsigned char)title[cut] & 0xC0) == 0x80)
                ++cut;
        }
        title = title.substr(0, cut);
    }
    const UiStrings& ui = uiStrings(v.language);
    // Top-right pill: call phase only (standby / connecting
    // / in call). Listening/speaking detail stays on the
    // centre state line below. The pill is measured first:
    // the English CONNECTING pill is wide enough that even
    // a short name at scale 7 ran underneath it, so the
    // title shrinks (then ellipsizes) to clear the pill
    // with a 12px gap instead of being overdrawn by it.
    std::string st = callPhaseText(v.language, v.phase);
    int pillW = c.textWidth(st, 3) + 60;
    int pillX = mx + kMainWidth - 32 - pillW;
    const int titleMaxW = pillX - 12 - (mx + 168);
    while (titleScale > 3 &&
           c.textWidth(title, titleScale) > titleMaxW)
        --titleScale;
    if (c.textWidth(title, titleScale) > titleMaxW)
        title = ellipsize(c, title, titleScale, titleMaxW);
    c.text(mx + 168, 44 + (7 - titleScale) * 4, title, titleScale, kText);
    c.text(mx + 170, 104,
           v.museName.empty() || v.museName == "MUSE"
               ? ui.productSub
               : ui.productSubNamed,
           2, kMutedText);
    c.roundedRect(pillX, 48, pillW, 44, 22, callPhaseColor(v.phase));
    c.circle(pillX + 24, 70, 8, kBg);
    c.text(pillX + 40, 59, st, 3, kBg);
    // Release label in the top-right corner (a4), clear of the pill.
    if (!v.version.empty())
        c.text(mx + kMainWidth - 20 - c.textWidth(v.version, 2), 16,
               v.version, 2,
               kMutedText);

    // Current chat name, in the space above the centre
    // state line (always shown, switching on or off).
    // User-confirmed layout (2026-12-27 preview): starts
    // at the title's x=168 (clear of the avatar icon,
    // whose right edge is x=144), left-aligned, white
    // 「現在のチャット：」 prefix + amber name, cell 20px
    // (scale 2.5: ~13 full-width name chars fit), the
    // name ellipsizing at the panel's right margin.
    if (!v.currentChatName.empty()) {
        const int cell = 20;
        const int x = mx + 168;
        const int maxW = mx + kMainWidth - 32 - x;
        std::string prefix = ui.chatCurrentPrefix;
        int prefixW = c.textWidthCell(prefix, cell);
        std::string name = v.currentChatName;
        if (prefixW + c.textWidthCell(name, cell) > maxW)
            name = ellipsizeCell(c, name, cell,
                                 maxW - prefixW);
        c.textCell(x, 132, prefix, cell, kText);
        c.textCell(x + prefixW, 132, name, cell, kAccent);
    }

    // Subtitle / status line box
    c.roundedRect(mx + 32, 164, kMainWidth - 64, 64, 16,
                  Color{23, 32, 48, 255});
    c.textCentered(mx + kMainWidth / 2, 186, v.subtitle, 3, kText);

    // Button row by call phase. Wrist buttons are pressable
    // (shadow + bright border); the HMD bar is flat and
    // deeper-colored so display-only reads at a glance.
    const bool micOpen = v.talkHeld;
    if (v.followHmd) {
        Rect r = shifted(startRect());
        Color bar = kButton;
        Color fg = kMutedText;
        const char* label = ui.standbyState;
        if (v.phase == CallPhase::Connecting) {
            bar = kDeepAmber;
            fg = kText;
            label = ui.connecting;
        } else if (v.phase == CallPhase::InCall) {
            bar = micOpen ? kDeepGreen : kDeepAmber;
            fg = kText;
            label = micOpen ? ui.micInput : ui.micMutedState;
        }
        c.roundedRect(r.x, r.y, r.w, r.h, 24, bar);
        if (v.phase == CallPhase::InCall)
            drawMicIcon(c, r.x + 84, r.y + r.h / 2, 56, fg,
                        !micOpen, bar, kAccent);
        else
            drawCallIcon(c, r.x + 84, r.y + r.h / 2, 56, fg,
                         false);
        c.textCentered(r.x + r.w / 2 + 40, r.y + r.h / 2 - 14,
                       label, 4, fg);
    } else if (v.phase != CallPhase::InCall) {
        // Large start button; while connecting it stays
        // pressable (amber border) and re-runs call start,
        // so a failed start never locks the user out.
        Rect r = shifted(startRect());
        bool connecting = v.phase == CallPhase::Connecting;
        bool hover = (v.hover == PanelButton::StartCall);
        pressableButton(c, r, kTalk, kTalkActive, hover,
                        connecting ? kAccent
                                   : lighten(kTalk, 0.55f),
                        connecting ? 3 : 2);
        drawCallIcon(c, r.x + 84, r.y + r.h / 2, 64, kText,
                     false);
        if (connecting) {
            c.textCentered(r.x + r.w / 2 + 40, r.y + 22,
                           ui.connectingButton, 4, kText);
            c.textCentered(r.x + r.w / 2 + 40, r.y + 62,
                           ui.connectingRetry, 2,
                           Color{254, 243, 199, 255});
        } else {
            c.textCentered(r.x + r.w / 2 + 40,
                           r.y + r.h / 2 - 18, ui.start, 5,
                           kText);
        }
    } else {
        // In call: red hang-up icon button + mute-control
        // button labeled by its state.
        Rect e = shifted(endRect());
        pressableButton(c, e, kDanger, kDangerHover,
                        v.hover == PanelButton::ToggleConversation,
                        lighten(kDanger, 0.5f));
        drawCallIcon(c, e.x + e.w / 2, e.y + e.h / 2, 64,
                     kText, true);
        Rect t = shifted(talkRect());
        Color base = micOpen ? kTalkActive : kMutedAmber;
        Color hoverBase =
            micOpen ? Color{74, 222, 128, 255} : kMutedAmberHover;
        pressableButton(c, t, base, hoverBase,
                        v.hover == PanelButton::Talk,
                        lighten(base, 0.55f));
        drawMicIcon(c, t.x + 52, t.y + t.h / 2, 56, kText,
                    !micOpen, base, kText);
        c.textCentered(t.x + t.w / 2 + 30, t.y + t.h / 2 - 14,
                       micOpen ? ui.micInput : ui.micMutedState,
                       4, kText);
        // Hold vs toggle badge, top-right of the mute button.
        const char* mode = v.talkMode == TalkMode::Toggle
                               ? ui.talkToggle
                               : ui.talkHold;
        int mw = c.textWidth(mode, 2) + 28;
        int mx2 = t.x + t.w - mw - 14;
        c.roundedRect(mx2, t.y + 12, mw, 30, 15,
                      Color{16, 22, 35, 220});
        c.textCentered(mx2 + mw / 2, t.y + 19, mode, 2, kAccent);
    }

    // Grip bar: drag handle for moving the panel. Highlights on hover
    // and while grabbing so it reads as grabbable.
    // a48: hidden entirely while HMD-following.
    if (!v.followHmd) {
        Rect g = shifted(grabRect());
        bool hover = (v.hover == PanelButton::GrabBar);
        Color bar = v.grabbing ? kAccent
                    : hover    ? Color{71, 85, 105, 255}
                               : Color{23, 32, 48, 255};
        c.roundedRect(g.x, g.y, g.w, g.h, 16, bar);
        // Grip dots (two rows of three) on the left of the bar.
        Color dot = v.grabbing ? kBg : kMutedText;
        for (int row = 0; row < 2; ++row)
            for (int col = 0; col < 3; ++col)
                c.circle(g.x + 24 + col * 14, g.y + 12 + row * 11, 3, dot);
        c.textCentered(g.x + g.w / 2 + 24, g.y + g.h / 2 - 7,
                       v.grabbing ? ui.grabMoving : ui.grabHint,
                       2, v.grabbing ? kBg : kMutedText);
        // RESET button: wrist offset back to the default spot.
        Rect r = shifted(resetRect());
        bool rHover = (v.hover == PanelButton::ResetPlacement);
        c.roundedRect(r.x, r.y, r.w, r.h, 16,
                      rHover ? kButtonHover : kButton);
        c.textCentered(r.x + r.w / 2, r.y + r.h / 2 - 7, ui.reset, 2,
                       v.offsetCustomized ? kAccent : kMutedText);
    }

    if (dockShown) drawDock(c, v, ui);

    // Frame gate: only report a change when the pixels actually
    // differ from the last frame. Identical re-uploads via
    // SetOverlayRaw are what made the panel flicker (v0.2 bug).
    if (hasFrame_ &&
        std::memcmp(scratch_.data(), pixels_.data(), pixels_.size()) == 0)
        return false;
    pixels_.swap(scratch_);
    hasFrame_ = true;
    return true;
}

// ---- Minimal PNG writer (zlib stored blocks) ----
namespace {
uint32_t crc32(const uint8_t* data, size_t len) {
    uint32_t crc = 0xFFFFFFFFu;
    for (size_t i = 0; i < len; ++i) {
        crc ^= data[i];
        for (int k = 0; k < 8; ++k)
            crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
    }
    return crc ^ 0xFFFFFFFFu;
}
void put32(std::vector<uint8_t>& out, uint32_t v) {
    out.push_back(uint8_t(v >> 24)); out.push_back(uint8_t(v >> 16));
    out.push_back(uint8_t(v >> 8)); out.push_back(uint8_t(v));
}
void chunk(std::vector<uint8_t>& out, const char* type,
           const std::vector<uint8_t>& data) {
    put32(out, (uint32_t)data.size());
    size_t start = out.size();
    out.insert(out.end(), type, type + 4);
    out.insert(out.end(), data.begin(), data.end());
    put32(out, crc32(out.data() + start, 4 + data.size()));
}
}  // namespace

bool writePng(const std::string& path, const uint8_t* rgba, int w, int h) {
    std::vector<uint8_t> raw;
    raw.reserve((w * 4 + 1) * h);
    for (int y = 0; y < h; ++y) {
        raw.push_back(0);  // filter: none
        raw.insert(raw.end(), rgba + y * w * 4, rgba + (y + 1) * w * 4);
    }
    std::vector<uint8_t> z = {0x78, 0x01};  // zlib header, stored blocks
    size_t pos = 0;
    uint32_t adlerA = 1, adlerB = 0;
    for (uint8_t byte : raw) {
        adlerA = (adlerA + byte) % 65521;
        adlerB = (adlerB + adlerA) % 65521;
    }
    while (pos < raw.size()) {
        size_t n = std::min<size_t>(65535, raw.size() - pos);
        bool last = (pos + n == raw.size());
        z.push_back(last ? 1 : 0);
        z.push_back(uint8_t(n)); z.push_back(uint8_t(n >> 8));
        uint16_t nlen = uint16_t(~uint16_t(n));
        z.push_back(uint8_t(nlen)); z.push_back(uint8_t(nlen >> 8));
        z.insert(z.end(), raw.begin() + pos, raw.begin() + pos + n);
        pos += n;
    }
    put32(z, (adlerB << 16) | adlerA);

    std::vector<uint8_t> png = {137, 80, 78, 71, 13, 10, 26, 10};
    std::vector<uint8_t> ihdr;
    put32(ihdr, w); put32(ihdr, h);
    ihdr.insert(ihdr.end(), {8, 6, 0, 0, 0});  // 8-bit RGBA
    chunk(png, "IHDR", ihdr);
    chunk(png, "IDAT", z);
    chunk(png, "IEND", {});

    std::ofstream f(fsPathUtf8(path),
                    std::ios::binary | std::ios::trunc);
    if (!f) return false;
    f.write(reinterpret_cast<const char*>(png.data()),
            (std::streamsize)png.size());
    return f.good();
}

}  // namespace muse_voice
