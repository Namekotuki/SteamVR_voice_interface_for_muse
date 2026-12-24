#include "muse_voice/dashboard.hpp"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>

#include "canvas.hpp"
#include "muse_voice/placement.hpp"  // laser angle defaults (a41)

namespace muse_voice {
namespace {

using Rect = Panel::Rect;

// a42 tabbed layout (1024x884, unchanged canvas size):
// header 0..96, tab bar 104..148, tab content 164..836,
// footer 844..876. Left column x=32 w=460, right x=524 w=468
// on the two-column tabs, matching the approved mock images
// (preview_mock_tabs_*.png).
Rect tabRect(int i) { return {32 + i * 194, 104, 184, 44}; }

// Call tab.
Rect convRect() { return {32, 184, 224, 52}; }
Rect muteRect() { return {268, 184, 224, 52}; }
Rect talkHoldRect() { return {32, 272, 224, 52}; }
Rect talkToggleRect() { return {268, 272, 224, 52}; }
Rect adapterBrowserRect() { return {32, 360, 224, 52}; }
Rect adapterEmbeddedRect() { return {268, 360, 224, 52}; }
Rect browserAutoRect() { return {32, 448, 108, 44}; }
Rect browserChromiumRect() { return {148, 448, 112, 44}; }
Rect browserChromeRect() { return {268, 448, 108, 44}; }
Rect browserEdgeRect() { return {384, 448, 108, 44}; }
Rect openBrowserTabRect() { return {548, 272, 420, 44}; }

// Display tab.
Rect handLeftRect() { return {32, 184, 224, 52}; }
Rect handRightRect() { return {268, 184, 224, 52}; }
Rect sizeDownRect() { return {32, 272, 64, 52}; }
Rect sizeUpRect() { return {428, 272, 64, 52}; }
Rect resetRect() { return {32, 360, 224, 52}; }
Rect wristRect() { return {268, 360, 224, 52}; }
Rect languageEnRect() { return {32, 448, 224, 52}; }
Rect languageJaRect() { return {268, 448, 224, 52}; }
Rect chatLogToggleRect() { return {524, 184, 224, 52}; }
Rect chatLogDownRect() { return {756, 184, 56, 52}; }
Rect chatLogUpRect() { return {936, 184, 56, 52}; }
Rect chatKeepExpandedRect() { return {524, 252, 468, 52}; }
// a43: chat-log text size selector (label left, three sizes).
Rect chatFontSmallRect() { return {700, 312, 92, 44}; }
Rect chatFontMediumRect() { return {800, 312, 92, 44}; }
Rect chatFontLargeRect() { return {900, 312, 92, 44}; }
// a44: chat-log popup size selector (same shape, next row).
Rect chatPopupSmallRect() { return {700, 364, 92, 44}; }
Rect chatPopupMediumRect() { return {800, 364, 92, 44}; }
Rect chatPopupLargeRect() { return {900, 364, 92, 44}; }

// Input tab.
Rect ownLaserRect() { return {32, 184, 460, 52}; }
Rect laserPitchDownRect() { return {32, 272, 52, 52}; }
Rect laserPitchUpRect() { return {192, 272, 52, 52}; }
Rect laserYawDownRect() { return {260, 272, 52, 52}; }
Rect laserYawUpRect() { return {420, 272, 52, 52}; }
Rect laserAngleResetRect() { return {32, 340, 460, 52}; }
Rect inputLegacyRect() { return {32, 428, 224, 52}; }
Rect inputActionSetRect() { return {268, 428, 224, 52}; }
Rect globalInputRect() { return {32, 496, 224, 52}; }
Rect openBindingUiRect() { return {268, 496, 224, 52}; }

// Browser tab.
Rect relaunchBrowserRect() { return {484, 156, 190, 44}; }
Rect browserReloadRect() { return {682, 156, 140, 44}; }
Rect browserSeparateRect() { return {830, 156, 162, 44}; }
Rect openDesktopSettingsRect() { return {312, 560, 400, 52}; }

// Other tab.
Rect autoLaunchRect() { return {32, 184, 224, 52}; }
Rect desktopWindowRect() { return {268, 184, 224, 52}; }
Rect updateActionRect() { return {32, 340, 460, 52}; }
Rect openConfigFolderRect() { return {32, 428, 460, 52}; }

// Truncate to at most n codepoints (never splits UTF-8).
std::string truncChars(const std::string& s, size_t n) {
    size_t count = 0;
    for (size_t i = 0; i < s.size(); ++i) {
        if (((unsigned char)s[i] & 0xC0) != 0x80) {
            if (count == n) return s.substr(0, i);
            ++count;
        }
    }
    return s;
}

// a43: chat-log preview for the Display tab. Renders sample
// bubbles with the real ChatPopupPanel (same layout, wrap
// and font metrics as the wrist popup) and blits the bubble
// bounding box into the preview area, preserving aspect, so
// switching Small/Medium/Large shows the true relative size.
// (This replaced the wrist-panel mini preview, which did not
// match the real panel.)
void drawChatLogPreview(Canvas& c, const DashboardView& v, int x,
                        int y, int w, int h) {
    ChatPopupView pv;
    pv.now = 100.0;
    pv.seconds = 60;
    pv.language = v.language;
    pv.museName = v.museName;
    pv.keepExpanded = v.chatLogKeepExpanded;
    pv.fontSize = v.chatLogFontSize;
    pv.popupSize = v.chatLogPopupSize;  // a44
    if (v.language == Language::Japanese) {
        pv.entries = {
            {"user", "チャットログの文字サイズはどうかな？",
             90.0, 90.0},
            {"muse",
             "小・中・大の三段階で切り替えられるよ。長い返答は"
             "3行まで表示されて、4行目からは折りたたまれる。"
             "下の矢印を押すと全文が表示されるよ。プレビューで"
             "大きさを確認してね。設定は自動で保存されるから、"
             "次回起動時も同じ大きさで表示されるよ。",
             95.0, 95.0},
        };
    } else {
        pv.entries = {
            {"user", "How does this chat log text size look?",
             90.0, 90.0},
            {"muse",
             "You can switch between small, medium and large. "
             "Long replies collapse to three lines, and the "
             "arrow below expands the full text. Check the "
             "size in this preview; the choice is saved "
             "automatically and restored on the next launch.",
             95.0, 95.0},
        };
    }
    // Reused across renders; its frame gate makes repeat
    // renders of the same preview free.
    static thread_local ChatPopupPanel panel;
    panel.render(pv);
    const uint8_t* src = panel.data();
    // a45: texture size follows the popup size; glyph pixels
    // are the same at every popup size, only the bubble area
    // grows/shrinks.
    const int texW = panel.width(), texH = panel.height();
    int minX = texW, minY = texH;
    int maxX = -1, maxY = -1;
    for (int j = 0; j < texH; ++j)
        for (int i = 0; i < texW; ++i)
            if (src[(j * texW + i) * 4 + 3] > 0) {
                minX = std::min(minX, i);
                maxX = std::max(maxX, i);
                minY = std::min(minY, j);
                maxY = std::max(maxY, j);
            }
    if (maxX < 0) return;
    int srcW = maxX - minX + 1, srcH = maxY - minY + 1;
    // a44/a45: Medium previews at 80% of the fit scale, so
    // Small (0.80x) and Large (1.25x) read as genuinely
    // smaller / larger bubbles instead of all being
    // normalized to fill the box. Since a45 the source
    // texture itself scales with the popup size, so this
    // keeps preview glyphs the same size at every popup
    // size -- only the bubble area changes, as in VR.
    float scale = std::min((float)w / srcW, (float)h / srcH) *
                  0.80f * chatLogPopupScale(v.chatLogPopupSize);
    int dw = std::max(1, (int)(srcW * scale));
    int dh = std::max(1, (int)(srcH * scale));
    int dx = x + (w - dw) / 2, dy = y + (h - dh) / 2;
    for (int j = 0; j < dh; ++j) {
        float fy = minY + (j + 0.5f) / scale - 0.5f;
        int y0 = std::clamp((int)std::floor(fy), minY, maxY);
        int y1 = std::min(y0 + 1, maxY);
        float ty = std::clamp(fy - y0, 0.0f, 1.0f);
        for (int i = 0; i < dw; ++i) {
            float fx = minX + (i + 0.5f) / scale - 0.5f;
            int x0 = std::clamp((int)std::floor(fx), minX, maxX);
            int x1 = std::min(x0 + 1, maxX);
            float tx = std::clamp(fx - x0, 0.0f, 1.0f);
            Color col{0, 0, 0, 0};
            uint8_t* ch[4] = {&col.r, &col.g, &col.b, &col.a};
            for (int k = 0; k < 4; ++k) {
                auto px = [&](int xx, int yy) {
                    return (float)src[(yy * texW + xx) * 4 + k];
                };
                float val = px(x0, y0) * (1 - tx) * (1 - ty) +
                            px(x1, y0) * tx * (1 - ty) +
                            px(x0, y1) * (1 - tx) * ty +
                            px(x1, y1) * tx * ty;
                *ch[k] = (uint8_t)std::lround(val);
            }
            if (col.a > 0) c.blend(dx + i, dy + j, col);
        }
    }
}

}  // namespace

float clampPanelWidth(float meters) {
    return std::clamp(meters, kPanelWidthMin, kPanelWidthMax);
}

Panel::Rect DashboardPanel::browserRect() {
    return {32, 216, 960, 608};
}

SettingsTab DashboardPanel::tabFor(DashboardButton b) {
    switch (b) {
        case DashboardButton::TabCall:
        case DashboardButton::ToggleConversation:
        case DashboardButton::ToggleMute:
        case DashboardButton::AdapterLogging:
        case DashboardButton::AdapterHotkey:
        case DashboardButton::AdapterBrowser:
        case DashboardButton::AdapterEmbedded:
        case DashboardButton::BrowserAuto:
        case DashboardButton::BrowserChromium:
        case DashboardButton::BrowserChrome:
        case DashboardButton::BrowserEdge:
        case DashboardButton::TalkHold:
        case DashboardButton::TalkToggle:
        case DashboardButton::OpenBrowserTab:
            return SettingsTab::Call;
        case DashboardButton::TabDisplay:
        case DashboardButton::HandLeft:
        case DashboardButton::HandRight:
        case DashboardButton::PanelSizeDown:
        case DashboardButton::PanelSizeUp:
        case DashboardButton::ResetPlacement:
        case DashboardButton::ToggleWristPanel:
        case DashboardButton::LanguageEnglish:
        case DashboardButton::LanguageJapanese:
        case DashboardButton::ToggleChatLog:
        case DashboardButton::ChatLogSecondsDown:
        case DashboardButton::ChatLogSecondsUp:
        case DashboardButton::ToggleChatKeepExpanded:
        case DashboardButton::ChatFontSmall:
        case DashboardButton::ChatFontMedium:
        case DashboardButton::ChatFontLarge:
        case DashboardButton::ChatPopupSmall:
        case DashboardButton::ChatPopupMedium:
        case DashboardButton::ChatPopupLarge:
            return SettingsTab::Display;
        case DashboardButton::TabInput:
        case DashboardButton::InputLegacy:
        case DashboardButton::InputActionSet:
        case DashboardButton::ToggleGlobalInput:
        case DashboardButton::OpenBindingUi:
        case DashboardButton::ToggleOwnLaser:
        case DashboardButton::LaserPitchDown:
        case DashboardButton::LaserPitchUp:
        case DashboardButton::LaserYawDown:
        case DashboardButton::LaserYawUp:
        case DashboardButton::LaserAngleReset:
            return SettingsTab::Input;
        case DashboardButton::TabBrowser:
        case DashboardButton::RelaunchBrowser:
        case DashboardButton::BrowserReload:
        case DashboardButton::BrowserSeparateWindow:
        case DashboardButton::OpenDesktopSettings:
            return SettingsTab::Browser;
        case DashboardButton::TabOther:
        case DashboardButton::ToggleAutoLaunch:
        case DashboardButton::ToggleDesktopWindow:
        case DashboardButton::UpdateAction:
        case DashboardButton::OpenConfigFolder:
            return SettingsTab::Other;
        case DashboardButton::None:
            return SettingsTab::Call;
    }
    return SettingsTab::Call;
}

Panel::Rect DashboardPanel::rectFor(DashboardButton b) {
    switch (b) {
        case DashboardButton::TabCall: return tabRect(0);
        case DashboardButton::TabDisplay: return tabRect(1);
        case DashboardButton::TabInput: return tabRect(2);
        case DashboardButton::TabBrowser: return tabRect(3);
        case DashboardButton::TabOther: return tabRect(4);
        case DashboardButton::ToggleConversation: return convRect();
        case DashboardButton::ToggleMute: return muteRect();
        case DashboardButton::AdapterLogging:
        case DashboardButton::AdapterHotkey:
            return {0, 0, 0, 0};  // a19: not shown in the UI
        case DashboardButton::AdapterBrowser: return adapterBrowserRect();
        case DashboardButton::AdapterEmbedded:
            return adapterEmbeddedRect();
        case DashboardButton::BrowserAuto: return browserAutoRect();
        case DashboardButton::BrowserChromium:
            return browserChromiumRect();
        case DashboardButton::BrowserChrome: return browserChromeRect();
        case DashboardButton::BrowserEdge: return browserEdgeRect();
        case DashboardButton::TalkHold: return talkHoldRect();
        case DashboardButton::TalkToggle: return talkToggleRect();
        case DashboardButton::OpenBrowserTab:
            return openBrowserTabRect();
        case DashboardButton::HandLeft: return handLeftRect();
        case DashboardButton::HandRight: return handRightRect();
        case DashboardButton::PanelSizeDown: return sizeDownRect();
        case DashboardButton::PanelSizeUp: return sizeUpRect();
        case DashboardButton::ResetPlacement: return resetRect();
        case DashboardButton::ToggleWristPanel: return wristRect();
        case DashboardButton::LanguageEnglish: return languageEnRect();
        case DashboardButton::LanguageJapanese: return languageJaRect();
        case DashboardButton::ToggleChatLog:
            return chatLogToggleRect();
        case DashboardButton::ChatLogSecondsDown:
            return chatLogDownRect();
        case DashboardButton::ChatLogSecondsUp:
            return chatLogUpRect();
        case DashboardButton::ToggleChatKeepExpanded:
            return chatKeepExpandedRect();
        case DashboardButton::ChatFontSmall:
            return chatFontSmallRect();
        case DashboardButton::ChatFontMedium:
            return chatFontMediumRect();
        case DashboardButton::ChatFontLarge:
            return chatFontLargeRect();
        case DashboardButton::ChatPopupSmall:
            return chatPopupSmallRect();
        case DashboardButton::ChatPopupMedium:
            return chatPopupMediumRect();
        case DashboardButton::ChatPopupLarge:
            return chatPopupLargeRect();
        case DashboardButton::ToggleOwnLaser: return ownLaserRect();
        case DashboardButton::LaserPitchDown:
            return laserPitchDownRect();
        case DashboardButton::LaserPitchUp:
            return laserPitchUpRect();
        case DashboardButton::LaserYawDown: return laserYawDownRect();
        case DashboardButton::LaserYawUp: return laserYawUpRect();
        case DashboardButton::LaserAngleReset:
            return laserAngleResetRect();
        case DashboardButton::InputLegacy: return inputLegacyRect();
        case DashboardButton::InputActionSet:
            return inputActionSetRect();
        case DashboardButton::ToggleGlobalInput:
            return globalInputRect();
        case DashboardButton::OpenBindingUi:
            return openBindingUiRect();
        case DashboardButton::RelaunchBrowser:
            return relaunchBrowserRect();
        case DashboardButton::BrowserReload:
            return browserReloadRect();
        case DashboardButton::BrowserSeparateWindow:
            return browserSeparateRect();
        case DashboardButton::OpenDesktopSettings:
            return openDesktopSettingsRect();
        case DashboardButton::ToggleAutoLaunch:
            return autoLaunchRect();
        case DashboardButton::ToggleDesktopWindow:
            return desktopWindowRect();
        case DashboardButton::UpdateAction: return updateActionRect();
        case DashboardButton::OpenConfigFolder:
            return openConfigFolderRect();
        case DashboardButton::None: break;
    }
    return {0, 0, 0, 0};
}

DashboardButton DashboardPanel::hitTest(int x, int y, SettingsTab tab) {
    static const DashboardButton all[] = {
        DashboardButton::TabCall,    DashboardButton::TabDisplay,
        DashboardButton::TabInput,   DashboardButton::TabBrowser,
        DashboardButton::TabOther,
        DashboardButton::ToggleConversation, DashboardButton::ToggleMute,
        DashboardButton::AdapterBrowser,
        DashboardButton::AdapterEmbedded,
        DashboardButton::BrowserAuto,        DashboardButton::BrowserChromium,
        DashboardButton::BrowserChrome,      DashboardButton::BrowserEdge,
        DashboardButton::TalkHold,           DashboardButton::TalkToggle,
        DashboardButton::OpenBrowserTab,
        DashboardButton::HandLeft,           DashboardButton::HandRight,
        DashboardButton::PanelSizeDown,      DashboardButton::PanelSizeUp,
        DashboardButton::ResetPlacement,     DashboardButton::ToggleWristPanel,
        DashboardButton::LanguageEnglish,
        DashboardButton::LanguageJapanese,
        DashboardButton::ToggleChatLog,
        DashboardButton::ChatLogSecondsDown,
        DashboardButton::ChatLogSecondsUp,
        DashboardButton::ToggleChatKeepExpanded,
        DashboardButton::ChatFontSmall,
        DashboardButton::ChatFontMedium,
        DashboardButton::ChatFontLarge,
        DashboardButton::ChatPopupSmall,
        DashboardButton::ChatPopupMedium,
        DashboardButton::ChatPopupLarge,
        DashboardButton::ToggleOwnLaser,
        DashboardButton::LaserPitchDown,
        DashboardButton::LaserPitchUp,
        DashboardButton::LaserYawDown,
        DashboardButton::LaserYawUp,
        DashboardButton::LaserAngleReset,
        DashboardButton::InputLegacy,        DashboardButton::InputActionSet,
        DashboardButton::ToggleGlobalInput,
        DashboardButton::OpenBindingUi,
        DashboardButton::RelaunchBrowser,
        DashboardButton::BrowserReload,
        DashboardButton::BrowserSeparateWindow,
        DashboardButton::OpenDesktopSettings,
        DashboardButton::ToggleAutoLaunch,
        DashboardButton::ToggleDesktopWindow,
        DashboardButton::UpdateAction,
        DashboardButton::OpenConfigFolder,
    };
    for (DashboardButton b : all) {
        bool isTabButton = b >= DashboardButton::TabCall &&
                           b <= DashboardButton::TabOther;
        if (!isTabButton && tabFor(b) != tab) continue;
        if (rectFor(b).contains(x, y)) return b;
    }
    return DashboardButton::None;
}

bool DashboardHoverTracker::update(int x, int y, SettingsTab tab) {
    DashboardButton next = DashboardPanel::hitTest(x, y, tab);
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

void DashboardPanel::renderThumbnail(uint8_t* rgba,
                                     const AvatarImagePtr& avatar) {
    std::memset(rgba, 0, kThumbSize * kThumbSize * 4);
    Canvas c{rgba, kThumbSize, kThumbSize};
    c.roundedRect(4, 4, kThumbSize - 8, kThumbSize - 8, 40, kBorder);
    c.roundedRect(10, 10, kThumbSize - 20, kThumbSize - 20, 36, kBg);
    drawMuseIcon(c, kThumbSize / 2, kThumbSize / 2 - 8, 84, avatar);
}

bool DashboardPanel::render(const DashboardView& v) {
    std::fill(scratch_.begin(), scratch_.end(), 0);
    Canvas c{scratch_.data(), kWidth, kHeight};
    c.japaneseLatin = v.language == Language::Japanese;  // a28
    const UiStrings& ui = uiStrings(v.language);
    const bool ja = v.language == Language::Japanese;
    // Scale-2 line capacity of the right info boxes: Japanese
    // glyphs are 16px cells, English 12px.
    const size_t boxChars = ja ? 26 : 35;

    c.roundedRect(2, 2, kWidth - 4, kHeight - 4, 28, kBorder);
    c.roundedRect(6, 6, kWidth - 12, kHeight - 12, 24, kBg);

    // Header: connected Muse's avatar or generic mark (a24),
    // title, version, status pill.
    drawMuseIcon(c, 64, 56, 34, v.avatar);
    c.text(116, 30, "STEAMVR VOICE INTERFACE", 4, kText);
    std::string sub = ja ? "Muse用" : "FOR MUSE";
    if (!v.museName.empty() && v.museName != "MUSE")
        sub += "  " + std::string(ui.connected) + v.museName;
    sub += "  " + std::string(ui.version) + v.version;
    c.text(118, 72, sub, 2, kMutedText);
    std::string st = statusText(v.language, v.status);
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
        int scale = textScale;
        while (scale > 1 && c.textWidth(label, scale) > r.w - 16)
            --scale;
        c.textCentered(r.x + r.w / 2,
                       r.y + r.h / 2 - (7 * scale) / 2, label, scale,
                       selected ? kAccent : kText);
    };
    auto infoBox = [&](int x, int y, int w, int h,
                       const std::string& title) {
        c.roundedRect(x, y, w, h, 16, Color{23, 32, 48, 255});
        c.text(x + 24, y + 16, title, 2, kAccent);
        return y + 44;
    };
    auto line = [&](int x, int y, const std::string& s,
                    Color col = kText) { c.text(x, y, s, 2, col); };
    auto valueBox = [&](Rect r, const std::string& s, Color col = kText) {
        c.roundedRect(r.x, r.y, r.w, r.h, 16, Color{23, 32, 48, 255});
        c.textCentered(r.x + r.w / 2, r.y + r.h / 2 - 10, s, 3, col);
    };
    // Connection status lines shared by the Call tab info box
    // and the Browser tab header.
    auto connectionLine = [&]() {
        bool webAdapter =
            v.adapter == "browser" || v.adapter == "embedded";
        if (!webAdapter) return std::string(ui.connectionNotSelected);
        return std::string(v.adapter == "embedded" ? ui.embedded
                                                   : ui.browser) +
               (ja ? "：" : ": ") +
               (!v.browserStatus.empty()
                    ? localizeLine(v.language, v.browserStatus)
                    : std::string(ui.starting));
    };
    auto connectionDetail = [&]() {
        std::string kind = v.browserKind;
        for (char& ch : kind)
            ch = (char)std::toupper((unsigned char)ch);
        if (v.adapter == "embedded")
            return std::string(ui.engineWebView2);
        if (v.adapter == "browser")
            return std::string(ui.kindPrefix) + kind +
                   (v.browserRunning.empty()
                        ? std::string("")
                        : "  " + std::string(ui.runningPrefix) +
                              v.browserRunning);
        return std::string(ui.chooseConnection);
    };

    // ---- Tab bar (a42) ----
    {
        c.roundedRect(24, 100, kWidth - 48, 52, 16,
                      Color{23, 32, 48, 255});
        const DashboardButton tabs[] = {
            DashboardButton::TabCall, DashboardButton::TabDisplay,
            DashboardButton::TabInput, DashboardButton::TabBrowser,
            DashboardButton::TabOther};
        const char* labels[] = {ui.tabCall, ui.tabDisplay, ui.tabInput,
                                ui.tabBrowser, ui.tabOther};
        const SettingsTab ids[] = {SettingsTab::Call, SettingsTab::Display,
                                   SettingsTab::Input, SettingsTab::Browser,
                                   SettingsTab::Other};
        for (int i = 0; i < 5; ++i) {
            bool selected = v.tab == ids[i];
            Rect r = rectFor(tabs[i]);
            if (selected)
                c.roundedRect(r.x, r.y, r.w, r.h, 14,
                              Color{19, 78, 74, 255});
            else if (v.hover == tabs[i])
                c.roundedRect(r.x, r.y, r.w, r.h, 14, kButtonHover);
            if (selected)
                c.roundedRect(r.x + 18, r.y + r.h - 8, r.w - 36, 4, 2,
                              kAccent);
            c.textCentered(r.x + r.w / 2, r.y + r.h / 2 - 10, labels[i],
                           3, selected ? kText : kMutedText);
        }
    }

    if (v.tab == SettingsTab::Call) {
        sectionLabel(32, 164, ui.sectionConversation);
        button(DashboardButton::ToggleConversation,
               v.conversationActive ? ui.end : ui.start,
               v.conversationActive,
               v.conversationActive ? kDanger : kTalk);
        button(DashboardButton::ToggleMute,
               v.muted ? ui.unmute : ui.mute, v.muted,
               v.muted ? kDanger : kButton);

        sectionLabel(32, 252, ui.talkModeLabel);
        button(DashboardButton::TalkHold, ui.talkHold,
               v.talkMode == TalkMode::Hold);
        button(DashboardButton::TalkToggle, ui.talkToggle,
               v.talkMode == TalkMode::Toggle);

        sectionLabel(32, 340, ui.sectionConnection);
        button(DashboardButton::AdapterBrowser, ui.browser,
               v.adapter == "browser");
        button(DashboardButton::AdapterEmbedded, ui.embedded,
               v.adapter == "embedded");

        sectionLabel(32, 428, ui.sectionBrowserKind);
        button(DashboardButton::BrowserAuto, ui.autoKind,
               v.browserKind == "auto", kButton, 2);
        button(DashboardButton::BrowserChromium, "CHROMIUM",
               v.browserKind == "chromium", kButton, 2);
        button(DashboardButton::BrowserChrome, "CHROME",
               v.browserKind == "chrome", kButton, 2);
        button(DashboardButton::BrowserEdge, "EDGE",
               v.browserKind == "edge", kButton, 2);

        line(32, 516, ui.browserTabNote, kAccent);

        int y = infoBox(524, 164, 468, 168, ui.infoConnection);
        bool webAdapter =
            v.adapter == "browser" || v.adapter == "embedded";
        line(548, y, truncChars(connectionLine(), boxChars),
             webAdapter ? kAccent : kMutedText);
        line(548, y + 24, truncChars(connectionDetail(), boxChars));
        if (webAdapter && v.browserLoginWait)
            line(548, y + 48,
                 v.adapter == "embedded" ? ui.signInEmbedded
                                         : ui.signInBrowser,
                 kAccent);
        else if (webAdapter && !v.browserDetail.empty())
            line(548, y + 48, truncChars(v.browserDetail, boxChars), kAccent);
        button(DashboardButton::OpenBrowserTab, ui.openBrowserTab,
               false, kButton, 2);

        y = infoBox(524, 348, 468, 152, ui.infoCurrentState);
        auto stateRow = [&](int yy, const char* label,
                            const std::string& value) {
            line(548, yy, label, kMutedText);
            line(ja ? 668 : 724, yy,
                 truncChars(value, ja ? 19 : 20));
        };
        stateRow(y, ui.currentCall, st);
        stateRow(y + 28, ui.currentMic,
                 v.muted ? ui.micMutedHint : ui.micOpenHint);
        stateRow(y + 56, ui.currentAudio,
                 !v.browserDetail.empty()
                     ? v.browserDetail
                     : (!v.browserStatus.empty()
                            ? localizeLine(v.language, v.browserStatus)
                            : std::string(ui.starting)));

        y = infoBox(524, 516, 468, 112, ui.hintTitle);
        line(548, y, ui.hintLine1);
        line(548, y + 28, ui.hintLine2);
    } else if (v.tab == SettingsTab::Display) {
        sectionLabel(32, 164, ui.sectionHand);
        button(DashboardButton::HandLeft, ui.left, v.hand == "left");
        button(DashboardButton::HandRight, ui.right, v.hand == "right");

        sectionLabel(32, 252, ui.sectionPanelSize);
        button(DashboardButton::PanelSizeDown, "-", false);
        button(DashboardButton::PanelSizeUp, "+", false);
        {
            char buf[32];
            std::snprintf(buf, sizeof(buf), ja ? "%.2f m" : "%.2f M",
                          (double)clampPanelWidth(v.panelWidthMeters));
            valueBox({108, 272, 308, 52}, buf);
        }

        sectionLabel(32, 340, ui.sectionPlacement);
        button(DashboardButton::ResetPlacement, ui.resetPos,
               v.offsetCustomized);
        button(DashboardButton::ToggleWristPanel,
               v.wristPanelVisible ? ui.panelOn : ui.panelOff,
               v.wristPanelVisible);

        // a42: language lives on the Display tab only (it used
        // to sit in the footer). Labels stay in their own
        // language so they remain findable.
        sectionLabel(32, 428, ui.languageLabel);
        button(DashboardButton::LanguageEnglish, "ENGLISH",
               v.language == Language::English);
        button(DashboardButton::LanguageJapanese, "日本語",
               v.language == Language::Japanese);

        sectionLabel(524, 164, ui.sectionChatLog);
        button(DashboardButton::ToggleChatLog,
               v.chatLogEnabled ? ui.chatLogOn : ui.chatLogOff,
               v.chatLogEnabled);
        button(DashboardButton::ChatLogSecondsDown, "-", false);
        button(DashboardButton::ChatLogSecondsUp, "+", false);
        {
            std::string secs = std::to_string(v.chatLogSeconds) + " " +
                               ui.chatLogSeconds;
            c.roundedRect(820, 184, 108, 52, 16, Color{23, 32, 48, 255});
            c.textCentered(874, 200, secs, 2,
                           v.chatLogEnabled ? kText : kMutedText);
        }
        button(DashboardButton::ToggleChatKeepExpanded,
               v.chatLogKeepExpanded ? ui.chatKeepExpandedOn
                                     : ui.chatKeepExpandedOff,
               v.chatLogKeepExpanded, kButton, 2);

        // a43: chat-log text size (small = pre-a43 size).
        line(524, 327, ui.chatFontSize, kMutedText);
        button(DashboardButton::ChatFontSmall, ui.chatFontSmall,
               v.chatLogFontSize == ChatLogFontSize::Small, kButton,
               2);
        button(DashboardButton::ChatFontMedium, ui.chatFontMedium,
               v.chatLogFontSize == ChatLogFontSize::Medium, kButton,
               2);
        button(DashboardButton::ChatFontLarge, ui.chatFontLarge,
               v.chatLogFontSize == ChatLogFontSize::Large, kButton,
               2);

        // a44: chat-log popup size (medium = pre-a44 size).
        line(524, 379, ui.chatPopupSize, kMutedText);
        button(DashboardButton::ChatPopupSmall, ui.chatFontSmall,
               v.chatLogPopupSize == ChatLogPopupSize::Small,
               kButton, 2);
        button(DashboardButton::ChatPopupMedium, ui.chatFontMedium,
               v.chatLogPopupSize == ChatLogPopupSize::Medium,
               kButton, 2);
        button(DashboardButton::ChatPopupLarge, ui.chatFontLarge,
               v.chatLogPopupSize == ChatLogPopupSize::Large,
               kButton, 2);

        // a43: chat-log preview (real bubble rendering at the
        // selected text size), replacing the wrist-panel mini
        // preview that did not match the actual panel.
        // a44: shrunk to make room for the popup-size row;
        // the preview also scales with the popup size.
        int y = infoBox(524, 424, 468, 256, ui.chatPreview);
        drawChatLogPreview(c, v, 548, y, 420, 424 + 256 - y - 16);
        if (!v.chatDiag.empty())
            line(524, 692, truncChars(v.chatDiag, 29), kMutedText);
    } else if (v.tab == SettingsTab::Input) {
        sectionLabel(32, 164, ui.sectionOwnLaser);
        button(DashboardButton::ToggleOwnLaser,
               v.ownLaser ? ui.ownLaserOn : ui.ownLaserOff, v.ownLaser);

        sectionLabel(32, 252, ui.sectionLaserAngle);
        c.textCentered(368, 252, ui.laserYaw, 2, kMutedText);
        button(DashboardButton::LaserPitchDown, "-", false);
        button(DashboardButton::LaserPitchUp, "+", false);
        button(DashboardButton::LaserYawDown, "-", false);
        button(DashboardButton::LaserYawUp, "+", false);
        {
            char buf[32];
            std::snprintf(buf, sizeof(buf), "%+.0f",
                          (double)v.laserPitchDegrees);
            valueBox({92, 272, 92, 52}, buf);
            std::snprintf(buf, sizeof(buf), "%+.0f",
                          (double)v.laserYawDegrees);
            valueBox({320, 272, 92, 52}, buf);
        }
        button(DashboardButton::LaserAngleReset, ui.laserAngleReset,
               v.laserPitchDegrees == kLaserPitchDefaultDegrees &&
                   v.laserYawDegrees == kLaserYawDefaultDegrees,
               kButton, 2);

        sectionLabel(32, 408, ui.sectionInput);
        button(DashboardButton::InputLegacy, ui.legacy,
               v.inputMode == "legacy");
        button(DashboardButton::InputActionSet, ui.actionSet,
               v.inputMode == "actionset");

        // Explicit opt-in global input (see a4) + one-tap
        // binding UI (a40), side by side as in the mock.
        button(DashboardButton::ToggleGlobalInput,
               v.input.globalInputOn ? ui.globalInputOn
                                     : ui.enableGlobalInput,
               v.input.globalInputOn,
               v.input.globalInputOn ? kButton : kDanger, 2);
        button(DashboardButton::OpenBindingUi, ui.openBindingUi, false,
               kButton, 2);

        int y = infoBox(524, 164, 468, 196, ui.infoBindings);
        auto bindLine = [&](int yy, const std::string& text) {
            if (!ja) {
                line(548, yy, truncChars(text, 35));
                return;
            }
            const std::string sep = "　";
            size_t pos = text.find(sep);
            if (pos == std::string::npos) {
                line(548, yy, text);
                return;
            }
            line(548, yy, text.substr(0, pos));
            line(724, yy, text.substr(pos + sep.size()));
        };
        bindLine(y,
                 std::string(v.talkMode == TalkMode::Toggle
                                 ? ui.bindTalkToggle
                                 : ui.bindTalk) +
                     (v.museName.empty() ? std::string("MUSE")
                                         : v.museName.substr(0, 12)));
        bindLine(y + 24, ui.bindStartEnd);
        bindLine(y + 48, ui.bindMute);
        bindLine(y + 72, ui.bindPointer);
        line(548, y + 104,
             std::string(ui.talkModeLabel) + (ja ? "" : " ") +
                 (v.talkMode == TalkMode::Toggle ? ui.talkToggle
                                                 : ui.talkHold),
             kMutedText);
        line(548, y + 128, truncChars(ui.bindChange, boxChars), kMutedText);

        y = infoBox(524, 376, 468, 300, ui.infoDiagnostics);
        auto diagLine = [&](int yy, const std::string& name, bool active,
                            bool pressed) {
            c.circle(556, yy + 7, 6,
                     pressed ? kTalkActive : active ? kAccent : kDanger);
            line(572, yy, name);
            line(ja ? 732 : 780, yy,
                 std::string(active ? ui.active : ui.inactive) +
                     (pressed ? std::string("  ") + ui.pressed : ""));
        };
        diagLine(y, ui.diagTalk, v.input.talkActive,
                 v.input.talkPressed);
        diagLine(y + 24, ui.diagStartEnd, v.input.toggleActive,
                 v.input.togglePressed);
        diagLine(y + 48, ui.diagMute, v.input.muteActive,
                 v.input.mutePressed);
        line(548, y + 80,
             truncChars(std::string(ui.globalInputPrefix) +
                            (!v.input.globalInputKnown
                                 ? ui.unknown
                                 : v.input.globalInputOn
                                       ? (v.input.globalInputJustChanged
                                              ? ui.onRestart
                                              : ui.on)
                                       : ui.off) +
                            "  " + ui.dashPrefix +
                            (v.input.dashboardVisible ? ui.dashOpen
                                                      : ui.dashClosed),
                        boxChars),
             v.input.globalInputOn ? kText : kAccent);
        line(548, y + 104,
             truncChars((ja ? std::string(ui.lastPrefix) +
                                  v.input.lastEvent.substr(0, 12)
                            : std::string(ui.lastPrefix) +
                                  v.input.lastEvent) +
                            (v.input.lastEventAgeSec >= 0
                                 ? (ja ? "（" +
                                             std::to_string(
                                                 v.input.lastEventAgeSec) +
                                             "秒前）"
                                       : " AGE " +
                                             std::to_string(
                                                 v.input.lastEventAgeSec) +
                                             "S")
                                 : ""),
                        boxChars),
             kMutedText);
        line(548, y + 128,
             truncChars(std::string(ui.modePrefix) +
                            (v.input.legacyMode
                                 ? ui.legacy
                                 : ja ? "アクション方式" : "ACTSET") +
                            (v.inputRestartNeeded
                                 ? std::string(" ") + ui.restart
                                 : ""),
                        boxChars),
             v.inputRestartNeeded ? kAccent : kMutedText);
        line(548, y + 152,
             truncChars(std::string(ui.laserPrefix) +
                            (v.input.aimingAtPanel ? ui.laserAiming
                                                   : ui.laserOffPanel) +
                            (v.ownLaser ? ui.ownLaserOn
                                        : v.input.laserInteractive
                                              ? ui.laserInteractOn
                                              : ui.laserInteractOff),
                        boxChars),
             v.input.laserInteractive && !v.input.aimingAtPanel
                 ? kDanger
                 : kText);
        line(548, y + 176,
             v.input.inputAvailable ? ui.inputOk : ui.inputBlocked,
             v.input.inputAvailable ? kText : kDanger);
        line(548, y + 200,
             truncChars("DEV L" + std::to_string(v.input.leftDevice) +
                            " R" +
                            std::to_string(v.input.rightDevice) +
                            " SCENE " +
                            std::to_string(v.input.scenePid),
                        boxChars),
             kMutedText);
        line(548, y + 224,
             truncChars("RAW " + v.input.rawPressed, boxChars),
             kMutedText);
    } else if (v.tab == SettingsTab::Browser) {
        bool webAdapter =
            v.adapter == "browser" || v.adapter == "embedded";
        line(32, 164, truncChars(connectionLine(), ja ? 30 : 36),
             webAdapter ? kAccent : kMutedText);
        line(32, 188, truncChars(connectionDetail(), ja ? 30 : 36), kMutedText);
        // a11 manual recovery / show embedded window.
        button(DashboardButton::RelaunchBrowser,
               v.adapter == "embedded" ? ui.showEmbeddedWindow
                                       : ui.relaunchBrowser,
               false,
               webAdapter &&
                       v.browserStatus.rfind("ERROR", 0) == 0
                   ? kDanger
                   : kButton,
               2);
        button(DashboardButton::BrowserReload, ui.browserReload, false,
               kButton, 2);
        button(DashboardButton::BrowserSeparateWindow,
               v.browserSeparateWindow ? ui.browserInTab
                                       : ui.browserSeparate,
               v.browserSeparateWindow, kButton, 2);

        Rect br = browserRect();
        if (!v.browserHostedHere) {
            // Placeholder: in VR the WebView2 page cannot be
            // composited into this overlay texture, and the
            // external browser lives in its own window. The
            // embedded page itself is hosted in the desktop
            // settings window's Browser tab (a42); sign-in
            // happens there, call/audio keep running either
            // way.
            c.roundedRect(br.x, br.y, br.w, br.h, 16,
                          Color{23, 32, 48, 255});
            const char* l1 = v.adapter == "embedded"
                                 ? ui.browserDesktopOnly1
                                 : ui.browserExternal1;
            const char* l2 = v.adapter == "embedded"
                                 ? ui.browserDesktopOnly2
                                 : ui.browserExternal2;
            c.textCentered(kWidth / 2, 360, l1, 3, kText);
            c.textCentered(kWidth / 2, 404, l2, 3, kText);
            if (webAdapter && v.browserLoginWait)
                c.textCentered(kWidth / 2, 460,
                               v.adapter == "embedded"
                                   ? ui.signInEmbedded
                                   : ui.signInBrowser,
                               2, kAccent);
            else if (webAdapter && !v.browserDetail.empty())
                c.textCentered(kWidth / 2, 460,
                               truncChars(v.browserDetail, 40), 2,
                               kAccent);
            button(DashboardButton::OpenDesktopSettings,
                   ui.openDesktopSettings, false, kButton, 2);
        }
    } else {  // Other
        sectionLabel(32, 164, ui.sectionStartup);
        button(DashboardButton::ToggleAutoLaunch,
               v.autoLaunch ? ui.autoOn : ui.autoOff, v.autoLaunch);
        button(DashboardButton::ToggleDesktopWindow,
               v.desktopWindowVisible ? ui.desktopOn : ui.desktopOff,
               v.desktopWindowVisible);

        sectionLabel(32, 252, ui.sectionUpdate);
        c.roundedRect(32, 272, 460, 52, 16, Color{23, 32, 48, 255});
        line(56, 290,
             truncChars(localizeLine(v.language, v.updateStatus),
                           ja ? 26 : 34),
             v.updateAttention ? kAccent : kText);
        button(DashboardButton::UpdateAction,
               localizeLine(v.language, v.updateButtonLabel),
               v.updateAttention,
               v.updateAttention ? kDanger : kButton, 2);

        sectionLabel(32, 408, ui.sectionConfigFile);
        button(DashboardButton::OpenConfigFolder, ui.openConfigFolder,
               false, kButton, 2);

        int y = infoBox(524, 164, 468, 170, ui.infoVersion);
        auto infoRow = [&](int yy, const char* label,
                           const std::string& value) {
            line(548, yy, label, kMutedText);
            line(700, yy, truncChars(value, 17));
        };
        infoRow(y, ui.versionRow, v.version);
        infoRow(y + 28, ui.connectionRow,
                v.adapter == "embedded"
                    ? ui.embedded
                    : v.adapter == "browser" ? ui.browser
                                             : v.adapter);
        std::string cfg = v.configPath;
        if (cfg.find("AppData") != std::string::npos)
            cfg = "AppData (Local)";
        else if (cfg.size() > 17)
            cfg = "..." + cfg.substr(cfg.size() - 14);
        infoRow(y + 56, ui.configRow, cfg);

        y = infoBox(524, 350, 468, 190, ui.infoOther);
        line(548, y, ui.logGuide1);
        line(548, y + 28, ui.logGuide2);
        line(548, y + 56, ui.logGuide3);
    }

    // Footer (all tabs): auto-save note + version.
    c.text(32, 852, ui.settingsSaved, 2, kMutedText);
    std::string ver = std::string(ui.version) + v.version;
    c.text(kWidth - 32 - c.textWidth(ver, 2), 852, ver, 2, kMutedText);

    // Frame gate, same as Panel: identical pixels => no re-upload.
    if (hasFrame_ &&
        std::memcmp(scratch_.data(), pixels_.data(), pixels_.size()) == 0)
        return false;
    pixels_.swap(scratch_);
    hasFrame_ = true;
    return true;
}

}  // namespace muse_voice
