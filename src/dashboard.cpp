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
Rect convRect() { return {32, 184, 460, 52}; }
Rect talkHoldRect() { return {32, 272, 224, 52}; }
Rect talkToggleRect() { return {268, 272, 224, 52}; }
// Without the embedded option the external-browser
// choice takes the whole row (Windows preview layouts).
Rect adapterBrowserRect(bool embeddedAvailable) {
    return {32, 360, embeddedAvailable ? 224 : 460, 52};
}
Rect adapterEmbeddedRect() { return {268, 360, 224, 52}; }
// Windows kinds are Auto/Chrome/Edge in three wide slots.
// b12: off Windows there is no kind row at all, so these
// rects only ever describe the Windows layout.
Rect browserAutoRect() { return {32, 448, 148, 44}; }
Rect browserChromeRect() { return {188, 448, 148, 44}; }
Rect browserEdgeRect() { return {344, 448, 148, 44}; }
Rect openBrowserTabRect() { return {548, 272, 420, 44}; }
// b2: call volume row under the connection rows.
Rect volumeDownRect() { return {32, 560, 64, 52}; }
Rect volumeUpRect() { return {428, 560, 64, 52}; }
// b3: bar hit area (drawn track is 32,624,460x12; the hit
// rect is taller so a laser can grab it).
Rect volumeBarHitRect() { return {32, 612, 460, 36}; }

// Display+Input tab (a47), left column.
Rect followLeftRect() { return {32, 184, 148, 44}; }
Rect followRightRect() { return {188, 184, 148, 44}; }
Rect followHmdRect() { return {344, 184, 148, 44}; }
Rect sizeDownRect() { return {32, 288, 64, 44}; }
Rect sizeUpRect() { return {428, 288, 64, 44}; }
Rect wristRect() { return {32, 368, 460, 44}; }
// Language switch in the header, above the tab bar, so it
// is visible and operable from every tab.
Rect languageEnRect() { return {704, 58, 128, 34}; }
Rect languageJaRect() { return {840, 58, 128, 34}; }
// Laser angle rows, below the hide-when-not-looking rows
// (b7 moved those directly under the panel display row).
Rect laserPitchDownRect() { return {152, 544, 52, 40}; }
Rect laserPitchUpRect() { return {352, 544, 52, 40}; }
Rect laserYawDownRect() { return {152, 592, 52, 40}; }
Rect laserYawUpRect() { return {352, 592, 52, 40}; }
Rect laserAngleResetRect() { return {32, 640, 460, 40}; }
// "Open SteamVR binding settings" sits under the
// default-binding explanation (right column).
Rect openBindingUiRect() { return {524, 664, 468, 48}; }
// b4/b7: hide-when-not-looking rows (hand following
// only), directly below the panel display row
// (wristRect, y=368..412); the laser rows follow.
Rect panelHideNotLookingRect() { return {32, 420, 460, 40}; }
Rect panelLookSensDownRect() { return {300, 468, 52, 40}; }
Rect panelLookSensUpRect() { return {440, 468, 52, 40}; }
// Display+Input tab, right column: panel position rows
// (X/Y/Z/pitch/yaw/roll), reset under them.
Rect offsetDownRect(int row) { return {642, 184 + row * 42, 44, 36}; }
Rect offsetUpRect(int row) { return {904, 184 + row * 42, 44, 36}; }
Rect resetRect() { return {524, 438, 468, 38}; }
// b4: avatar re-fetch under the position reset (right
// column); the bindings box shrinks to fit.
Rect refetchAvatarRect() { return {524, 488, 468, 40}; }

// Chat Log tab (a47), left column; preview on the right.
Rect chatLogToggleRect() { return {32, 184, 200, 52}; }
Rect chatLogDownRect() { return {240, 184, 48, 52}; }
Rect chatLogUpRect() { return {444, 184, 48, 52}; }
// Display-time value box between the -/+ buttons. The
// "ログの表示時間" heading sits above this row (see
// dashboardChatLogDisplayTimeHeadingRect).
Rect chatLogSecondsValueRect() { return {296, 184, 140, 52}; }
Rect chatKeepExpandedRect() { return {32, 252, 460, 52}; }
Rect chatFontSmallRect() { return {32, 344, 148, 44}; }
Rect chatFontMediumRect() { return {188, 344, 148, 44}; }
Rect chatFontLargeRect() { return {344, 344, 148, 44}; }
Rect chatPopupSmallRect() { return {32, 424, 148, 44}; }
Rect chatPopupMediumRect() { return {188, 424, 148, 44}; }
Rect chatPopupLargeRect() { return {344, 424, 148, 44}; }
// a48: placement mode, follow target, avatar/expand toggles.
Rect chatDockedRect() { return {32, 488, 224, 44}; }
Rect chatSeparatedRect() { return {268, 488, 224, 44}; }
Rect chatFollowLeftRect() { return {32, 568, 148, 44}; }
Rect chatFollowRightRect() { return {188, 568, 148, 44}; }
Rect chatFollowHmdRect() { return {344, 568, 148, 44}; }
Rect chatAvatarRect() { return {32, 628, 252, 44}; }
// b3: max visible entries row at the column bottom.
Rect chatMax3Rect() { return {32, 748, 148, 40}; }
Rect chatMax5Rect() { return {188, 748, 148, 40}; }
Rect chatMax8Rect() { return {344, 748, 148, 40}; }
// b5: delayed follow replaces the removed full-text
// on/off toggle (separated only, beside the avatar
// toggle), with its speed row under it.
Rect chatLagFollowRect() { return {292, 628, 200, 44}; }
Rect chatLagSpeedDownRect() { return {300, 684, 52, 36}; }
Rect chatLagSpeedUpRect() { return {440, 684, 52, 36}; }
// a48: separated chat position rows, right column under
// the (shortened) preview.
Rect chatOffsetDownRect(int row) {
    return {642, 504 + row * 38, 44, 34};
}
Rect chatOffsetUpRect(int row) {
    return {904, 504 + row * 38, 44, 34};
}
Rect chatResetRect() { return {524, 742, 468, 38}; }

// Browser tab.
Rect relaunchBrowserRect() { return {484, 156, 190, 44}; }
Rect browserReloadRect() { return {682, 156, 140, 44}; }
Rect browserSeparateRect() { return {830, 156, 162, 44}; }
Rect openDesktopSettingsRect() { return {312, 560, 400, 52}; }

// Other tab (a47: auto-start and desktop settings separate).
Rect autoLaunchRect() { return {32, 184, 460, 52}; }
Rect desktopWindowRect() { return {32, 272, 460, 52}; }
Rect updateActionRect() { return {32, 420, 460, 52}; }
Rect openConfigFolderRect() { return {32, 508, 460, 52}; }
Rect quitAppRect() { return {32, 596, 460, 52}; }  // a48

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

// a43: chat-log preview for the Chat Log tab. Renders sample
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
    pv.maxVisible = v.chatLogMaxVisible;  // b3
    // a48: preview reflects separated placement extras.
    pv.showGrabBar =
        !v.chatLogDocked && v.chatLogFollowTarget != "hmd";
    pv.showAvatar = !v.chatLogDocked && v.chatLogShowAvatar;
    pv.avatar = v.avatar;
    // a47: preview uses obvious test sentences. a49: shared
    // with the in-VR position-adjustment preview
    // (chatLogPreviewEntries), so both show identical bubbles.
    pv.preview = true;  // b4: never ages out
    pv.entries = chatLogPreviewEntries(v.language, 100.0,
                                       v.chatLogMaxVisible);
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
    // b4: bottom-aligned in the preview box, matching
    // the overlay: more entries grow upward from the
    // same bottom edge instead of expanding both ways.
    int dx = x + (w - dw) / 2, dy = y + h - dh;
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

bool chatTabPreviewShown(SettingsTab tab, bool dashboardVisible,
                         bool dashboardTabVisible) {
    // Both edges required: the dashboard is open AND this
    // app's tab is the one showing. Either closing the
    // dashboard or switching to another dashboard tab ends
    // the preview (b14 standalone report: preview bubbles
    // stayed up after the dashboard was closed).
    return tab == SettingsTab::ChatLog && dashboardVisible &&
           dashboardTabVisible;
}

std::string chatLogSecondsValueLabel(Language language,
                                     int seconds) {
    if (language == Language::Japanese)
        return std::to_string(seconds) + "秒";
    return std::to_string(seconds) + "s";
}

std::string dashboardUpdateNoticeLabel(
    Language language, const std::string& latestVersion) {
    const UiStrings& ui = uiStrings(language);
    std::string label = ui.updateAvailable;
    if (!latestVersion.empty()) {
        // Cap the tag so the notice always fits in the
        // footer left of the version text.
        std::string tag = truncChars(latestVersion, 12);
        label += language == Language::Japanese
                     ? "（" + tag + "）"
                     : " (" + tag + ")";
    }
    return label;
}

namespace {
// Scale-2 text width, measured with the same
// Canvas metrics the renderer uses (no pixels touched).
int scale2TextWidth(Language language, const std::string& s) {
    Canvas c{nullptr, 0, 0};
    c.japaneseLatin = language == Language::Japanese;
    return c.textWidth(s, 2);
}
}  // namespace

Panel::Rect dashboardChatLogDisplayTimeHeadingRect(
    Language language) {
    // Same line as the section label (y=164), left-aligned
    // over the seconds controls (which start at x=240),
    // like the other headings sit above their rows. The
    // small inset keeps a gap from the section label in
    // English, whose section text is longer.
    int w = scale2TextWidth(
        language, uiStrings(language).chatDisplayTime);
    return {248, 164, w, 14};
}

int dashboardFooterVersionX(Language language,
                            const std::string& version) {
    std::string ver =
        std::string(uiStrings(language).version) + version;
    return DashboardPanel::kWidth - 32 -
           scale2TextWidth(language, ver);
}

Panel::Rect dashboardFooterUpdateNoticeRect(
    Language language, const std::string& version,
    const std::string& latestVersion) {
    std::string label =
        dashboardUpdateNoticeLabel(language, latestVersion);
    int w = scale2TextWidth(language, label);
    // Immediately left of the version, small gap between.
    int x = dashboardFooterVersionX(language, version) - 24 - w;
    return {x, 852, w, 14};
}

ControllerKind parseControllerKind(const std::string& type) {
    if (type == "frame_controller") return ControllerKind::SteamFrame;
    if (type == "oculus_touch") return ControllerKind::OculusTouch;
    if (type == "knuckles") return ControllerKind::Knuckles;
    return ControllerKind::Unknown;
}

ControllerKind chooseControllerKind(const std::string& leftType,
                                    const std::string& rightType) {
    ControllerKind left = parseControllerKind(leftType);
    if (left != ControllerKind::Unknown) return left;
    return parseControllerKind(rightType);
}

std::vector<std::string> dashboardBindingLines(
    ControllerKind kind, Language language, TalkMode talkMode,
    const std::string& museName) {
    const UiStrings& ui = uiStrings(language);
    const bool ja = language == Language::Japanese;
    const bool toggle = talkMode == TalkMode::Toggle;
    std::string name = museName.empty() ? "MUSE" : museName.substr(0, 12);
    auto talk = [&](const std::string& hold,
                    const std::string& tap) {
        return (toggle ? tap : hold) + name;
    };
    switch (kind) {
        case ControllerKind::SteamFrame:
            return {
                std::string(ui.infoBindings) +
                    (ja ? "（Steam Frame）" : " (STEAM FRAME)"),
                talk(ui.bindTalk, ui.bindTalkToggle),
                ui.bindStartEnd,
                ui.bindExpand,
                ui.bindPointer,
                ui.bindChange,
            };
        case ControllerKind::OculusTouch:
            return {
                std::string(ui.infoBindings) +
                    (ja ? "（Oculus Touch）" : " (OCULUS TOUCH)"),
                ja ? talk("左グリップ長押し　話しかける：",
                          "左グリップを押す　話しかける：")
                   : talk("L GRIP HOLD   TALK TO ",
                          "L GRIP TAP    TALK TO "),
                ja ? "左Yボタン　通話の開始／終了"
                   : "L Y BUTTON    START / END CALL",
                ja ? "右スティック押し込み　全文表示／折りたたみ"
                   : "R STICK CLICK FULL TEXT / FOLD",
                ui.bindPointer,
                ui.bindChange,
            };
        case ControllerKind::Knuckles:
            return {
                std::string(ui.infoBindings) +
                    (ja ? "（Index）" : " (INDEX)"),
                ja ? talk("左グリップ長押し　話しかける：",
                          "左グリップを押す　話しかける：")
                   : talk("L GRIP HOLD   TALK TO ",
                          "L GRIP TAP    TALK TO "),
                ja ? "左Bボタン　通話の開始／終了"
                   : "L B BUTTON    START / END CALL",
                ja ? "右スティック押し込み　全文表示／折りたたみ"
                   : "R STICK CLICK FULL TEXT / FOLD",
                ui.bindPointer,
                ui.bindChange,
            };
        case ControllerKind::Unknown:
            break;
    }
    // No shipped defaults for this controller (or none
    // detected yet): say so instead of showing another
    // controller's buttons.
    if (ja)
        return {ui.infoBindings,
                "コントローラー種別を判定できません",
                "SteamVRバインド設定で割り当てを",
                "確認してください",
                "",
                ui.bindChange};
    return {ui.infoBindings,
            "CONTROLLER TYPE: UNKNOWN",
            "CHECK ASSIGNMENTS IN STEAMVR",
            "BINDING SETTINGS",
            "",
            ui.bindChange};
}

float clampPanelWidth(float meters) {
    return std::clamp(meters, kPanelWidthMin, kPanelWidthMax);
}

Panel::Rect DashboardPanel::browserRect() {
    return {32, 216, 960, 608};
}

Panel::Rect DashboardPanel::volumeBarRect() {
    return volumeBarHitRect();
}

int DashboardPanel::volumePercentForX(int x) {
    // Track spans x=32..492 (460 px); round to nearest %.
    int pct = ((x - 32) * 100 + 230) / 460;
    return std::clamp(pct, 0, 100);
}

SettingsTab DashboardPanel::tabFor(DashboardButton b) {
    switch (b) {
        case DashboardButton::TabCall:
        case DashboardButton::ToggleConversation:
        case DashboardButton::AdapterLogging:
        case DashboardButton::AdapterHotkey:
        case DashboardButton::AdapterBrowser:
        case DashboardButton::AdapterEmbedded:
        case DashboardButton::BrowserAuto:
        case DashboardButton::BrowserChromium:
        case DashboardButton::BrowserFirefox:
        case DashboardButton::BrowserChrome:
        case DashboardButton::BrowserEdge:
        case DashboardButton::TalkHold:
        case DashboardButton::TalkToggle:
        case DashboardButton::VolumeDown:
        case DashboardButton::VolumeUp:
        case DashboardButton::VolumeBar:
        case DashboardButton::OpenBrowserTab:
            return SettingsTab::Call;
        case DashboardButton::TabDisplayInput:
        case DashboardButton::RefetchAvatar:
        case DashboardButton::TogglePanelHideNotLooking:
        case DashboardButton::PanelLookSensitivityDown:
        case DashboardButton::PanelLookSensitivityUp:
        case DashboardButton::FollowLeft:
        case DashboardButton::FollowRight:
        case DashboardButton::FollowHmd:
        case DashboardButton::PanelSizeDown:
        case DashboardButton::PanelSizeUp:
        case DashboardButton::ResetPlacement:
        case DashboardButton::ToggleWristPanel:
        case DashboardButton::LanguageEnglish:
        case DashboardButton::LanguageJapanese:
        case DashboardButton::OpenBindingUi:
        case DashboardButton::LaserPitchDown:
        case DashboardButton::LaserPitchUp:
        case DashboardButton::LaserYawDown:
        case DashboardButton::LaserYawUp:
        case DashboardButton::LaserAngleReset:
        case DashboardButton::OffsetXDown:
        case DashboardButton::OffsetXUp:
        case DashboardButton::OffsetYDown:
        case DashboardButton::OffsetYUp:
        case DashboardButton::OffsetZDown:
        case DashboardButton::OffsetZUp:
        case DashboardButton::OffsetPitchDown:
        case DashboardButton::OffsetPitchUp:
        case DashboardButton::OffsetYawDown:
        case DashboardButton::OffsetYawUp:
        case DashboardButton::OffsetRollDown:
        case DashboardButton::OffsetRollUp:
            return SettingsTab::DisplayInput;
        case DashboardButton::TabChatLog:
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
        case DashboardButton::ChatDocked:
        case DashboardButton::ChatSeparated:
        case DashboardButton::ChatFollowLeft:
        case DashboardButton::ChatFollowRight:
        case DashboardButton::ChatFollowHmd:
        case DashboardButton::ToggleChatAvatar:
        case DashboardButton::ToggleChatLagFollow:
        case DashboardButton::ChatLagSpeedDown:
        case DashboardButton::ChatLagSpeedUp:
        case DashboardButton::ChatOffsetXDown:
        case DashboardButton::ChatOffsetXUp:
        case DashboardButton::ChatOffsetYDown:
        case DashboardButton::ChatOffsetYUp:
        case DashboardButton::ChatOffsetZDown:
        case DashboardButton::ChatOffsetZUp:
        case DashboardButton::ChatOffsetPitchDown:
        case DashboardButton::ChatOffsetPitchUp:
        case DashboardButton::ChatOffsetYawDown:
        case DashboardButton::ChatOffsetYawUp:
        case DashboardButton::ChatOffsetRollDown:
        case DashboardButton::ChatOffsetRollUp:
        case DashboardButton::ResetChatPlacement:
        case DashboardButton::ChatMaxVisible3:
        case DashboardButton::ChatMaxVisible5:
        case DashboardButton::ChatMaxVisible8:
            return SettingsTab::ChatLog;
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
        case DashboardButton::QuitApp:
            return SettingsTab::Other;
        case DashboardButton::None:
            return SettingsTab::Call;
    }
    return SettingsTab::Call;
}

Panel::Rect DashboardPanel::rectFor(DashboardButton b,
                                    const HitContext& ctx) {
    switch (b) {
        case DashboardButton::TabCall: return tabRect(0);
        case DashboardButton::TabDisplayInput: return tabRect(1);
        case DashboardButton::TabChatLog: return tabRect(2);
        case DashboardButton::TabBrowser: return tabRect(3);
        case DashboardButton::TabOther: return tabRect(4);
        case DashboardButton::ToggleConversation: return convRect();
        case DashboardButton::AdapterLogging:
        case DashboardButton::AdapterHotkey:
            return {0, 0, 0, 0};  // a19: not shown in the UI
        case DashboardButton::AdapterBrowser:
            // b12: no connection choice off Windows.
            return ctx.windowsBrowserKinds
                       ? adapterBrowserRect(ctx.embeddedAvailable)
                       : Rect{0, 0, 0, 0};
        case DashboardButton::AdapterEmbedded:
            // b7: no embedded option off Windows.
            return ctx.embeddedAvailable
                       ? adapterEmbeddedRect()
                       : Rect{0, 0, 0, 0};
        case DashboardButton::BrowserAuto:
        case DashboardButton::BrowserChromium:
        case DashboardButton::BrowserFirefox:
        case DashboardButton::BrowserChrome:
        case DashboardButton::BrowserEdge:
            // b12: browser-kind choices exist on Windows
            // only (Auto/Chrome/Edge). Off Windows the
            // system Chromium is the only connection, so
            // no kind button has a rect there; Chromium
            // and Firefox are not Windows choices either.
            if (!ctx.windowsBrowserKinds) return {0, 0, 0, 0};
            if (b == DashboardButton::BrowserAuto)
                return browserAutoRect();
            if (b == DashboardButton::BrowserChrome)
                return browserChromeRect();
            if (b == DashboardButton::BrowserEdge)
                return browserEdgeRect();
            return {0, 0, 0, 0};
        case DashboardButton::TalkHold: return talkHoldRect();
        case DashboardButton::TalkToggle: return talkToggleRect();
        case DashboardButton::VolumeDown: return volumeDownRect();
        case DashboardButton::VolumeUp: return volumeUpRect();
        case DashboardButton::VolumeBar: return volumeBarHitRect();
        case DashboardButton::OpenBrowserTab:
            return openBrowserTabRect();
        case DashboardButton::FollowLeft: return followLeftRect();
        case DashboardButton::FollowRight: return followRightRect();
        case DashboardButton::FollowHmd: return followHmdRect();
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
        case DashboardButton::LaserPitchDown:
            return laserPitchDownRect();
        case DashboardButton::LaserPitchUp:
            return laserPitchUpRect();
        case DashboardButton::LaserYawDown: return laserYawDownRect();
        case DashboardButton::LaserYawUp: return laserYawUpRect();
        case DashboardButton::LaserAngleReset:
            return laserAngleResetRect();
        case DashboardButton::OpenBindingUi:
            return openBindingUiRect();
        case DashboardButton::OffsetXDown: return offsetDownRect(0);
        case DashboardButton::OffsetXUp: return offsetUpRect(0);
        case DashboardButton::OffsetYDown: return offsetDownRect(1);
        case DashboardButton::OffsetYUp: return offsetUpRect(1);
        case DashboardButton::OffsetZDown: return offsetDownRect(2);
        case DashboardButton::OffsetZUp: return offsetUpRect(2);
        case DashboardButton::OffsetPitchDown: return offsetDownRect(3);
        case DashboardButton::OffsetPitchUp: return offsetUpRect(3);
        case DashboardButton::OffsetYawDown: return offsetDownRect(4);
        case DashboardButton::OffsetYawUp: return offsetUpRect(4);
        case DashboardButton::OffsetRollDown: return offsetDownRect(5);
        case DashboardButton::OffsetRollUp: return offsetUpRect(5);
        case DashboardButton::RelaunchBrowser:
            return relaunchBrowserRect();
        case DashboardButton::BrowserReload:
        case DashboardButton::BrowserSeparateWindow:
        case DashboardButton::OpenDesktopSettings:
            // Embedded-page controls; absent where the
            // embedded connection does not exist (b7).
            if (!ctx.embeddedAvailable) return {0, 0, 0, 0};
            return b == DashboardButton::BrowserReload
                       ? browserReloadRect()
                       : b == DashboardButton::BrowserSeparateWindow
                             ? browserSeparateRect()
                             : openDesktopSettingsRect();
        case DashboardButton::ToggleAutoLaunch:
            return autoLaunchRect();
        case DashboardButton::ToggleDesktopWindow:
            // b12: the desktop settings window is Windows
            // only; no toggle off Windows.
            return ctx.windowsBrowserKinds
                       ? desktopWindowRect()
                       : Rect{0, 0, 0, 0};
        case DashboardButton::UpdateAction: return updateActionRect();
        case DashboardButton::OpenConfigFolder:
            return openConfigFolderRect();
        case DashboardButton::QuitApp: return quitAppRect();
        case DashboardButton::ChatDocked: return chatDockedRect();
        case DashboardButton::ChatSeparated:
            return chatSeparatedRect();
        case DashboardButton::ChatFollowLeft:
            return chatFollowLeftRect();
        case DashboardButton::ChatFollowRight:
            return chatFollowRightRect();
        case DashboardButton::ChatFollowHmd:
            return chatFollowHmdRect();
        case DashboardButton::ToggleChatAvatar:
            return chatAvatarRect();
        case DashboardButton::ToggleChatLagFollow:
            return chatLagFollowRect();
        case DashboardButton::ChatLagSpeedDown:
            return chatLagSpeedDownRect();
        case DashboardButton::ChatLagSpeedUp:
            return chatLagSpeedUpRect();
        case DashboardButton::ChatOffsetXDown:
            return chatOffsetDownRect(0);
        case DashboardButton::ChatOffsetXUp:
            return chatOffsetUpRect(0);
        case DashboardButton::ChatOffsetYDown:
            return chatOffsetDownRect(1);
        case DashboardButton::ChatOffsetYUp:
            return chatOffsetUpRect(1);
        case DashboardButton::ChatOffsetZDown:
            return chatOffsetDownRect(2);
        case DashboardButton::ChatOffsetZUp:
            return chatOffsetUpRect(2);
        case DashboardButton::ChatOffsetPitchDown:
            return chatOffsetDownRect(3);
        case DashboardButton::ChatOffsetPitchUp:
            return chatOffsetUpRect(3);
        case DashboardButton::ChatOffsetYawDown:
            return chatOffsetDownRect(4);
        case DashboardButton::ChatOffsetYawUp:
            return chatOffsetUpRect(4);
        case DashboardButton::ChatOffsetRollDown:
            return chatOffsetDownRect(5);
        case DashboardButton::ChatOffsetRollUp:
            return chatOffsetUpRect(5);
        case DashboardButton::ResetChatPlacement:
            return chatResetRect();
        case DashboardButton::ChatMaxVisible3:
            return chatMax3Rect();
        case DashboardButton::ChatMaxVisible5:
            return chatMax5Rect();
        case DashboardButton::ChatMaxVisible8:
            return chatMax8Rect();
        case DashboardButton::TogglePanelHideNotLooking:
            return panelHideNotLookingRect();
        case DashboardButton::PanelLookSensitivityDown:
            return panelLookSensDownRect();
        case DashboardButton::PanelLookSensitivityUp:
            return panelLookSensUpRect();
        case DashboardButton::RefetchAvatar:
            return refetchAvatarRect();
        case DashboardButton::None: break;
    }
    return {0, 0, 0, 0};
}

DashboardButton DashboardPanel::hitTest(int x, int y,
                                        const HitContext& ctx) {
    static const DashboardButton all[] = {
        DashboardButton::TabCall,    DashboardButton::TabDisplayInput,
        DashboardButton::TabChatLog, DashboardButton::TabBrowser,
        DashboardButton::TabOther,
        DashboardButton::ToggleConversation,
        DashboardButton::AdapterBrowser,
        DashboardButton::AdapterEmbedded,
        DashboardButton::BrowserAuto,        DashboardButton::BrowserChromium,
        DashboardButton::BrowserFirefox,
        DashboardButton::BrowserChrome,      DashboardButton::BrowserEdge,
        DashboardButton::TalkHold,           DashboardButton::TalkToggle,
        DashboardButton::VolumeDown,         DashboardButton::VolumeUp,
        DashboardButton::VolumeBar,
        DashboardButton::OpenBrowserTab,
        DashboardButton::FollowLeft,         DashboardButton::FollowRight,
        DashboardButton::FollowHmd,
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
        DashboardButton::LaserPitchDown,
        DashboardButton::LaserPitchUp,
        DashboardButton::LaserYawDown,
        DashboardButton::LaserYawUp,
        DashboardButton::LaserAngleReset,
        DashboardButton::OpenBindingUi,
        DashboardButton::OffsetXDown,        DashboardButton::OffsetXUp,
        DashboardButton::OffsetYDown,        DashboardButton::OffsetYUp,
        DashboardButton::OffsetZDown,        DashboardButton::OffsetZUp,
        DashboardButton::OffsetPitchDown,    DashboardButton::OffsetPitchUp,
        DashboardButton::OffsetYawDown,      DashboardButton::OffsetYawUp,
        DashboardButton::OffsetRollDown,     DashboardButton::OffsetRollUp,
        DashboardButton::RelaunchBrowser,
        DashboardButton::BrowserReload,
        DashboardButton::BrowserSeparateWindow,
        DashboardButton::OpenDesktopSettings,
        DashboardButton::ToggleAutoLaunch,
        DashboardButton::ToggleDesktopWindow,
        DashboardButton::UpdateAction,
        DashboardButton::OpenConfigFolder,
        DashboardButton::QuitApp,
        DashboardButton::ChatDocked,
        DashboardButton::ChatSeparated,
        DashboardButton::ChatFollowLeft,
        DashboardButton::ChatFollowRight,
        DashboardButton::ChatFollowHmd,
        DashboardButton::ToggleChatAvatar,
        DashboardButton::ToggleChatLagFollow,
        DashboardButton::ChatLagSpeedDown,
        DashboardButton::ChatLagSpeedUp,
        DashboardButton::ChatOffsetXDown,
        DashboardButton::ChatOffsetXUp,
        DashboardButton::ChatOffsetYDown,
        DashboardButton::ChatOffsetYUp,
        DashboardButton::ChatOffsetZDown,
        DashboardButton::ChatOffsetZUp,
        DashboardButton::ChatOffsetPitchDown,
        DashboardButton::ChatOffsetPitchUp,
        DashboardButton::ChatOffsetYawDown,
        DashboardButton::ChatOffsetYawUp,
        DashboardButton::ChatOffsetRollDown,
        DashboardButton::ChatOffsetRollUp,
        DashboardButton::ResetChatPlacement,
        DashboardButton::ChatMaxVisible3,
        DashboardButton::ChatMaxVisible5,
        DashboardButton::ChatMaxVisible8,
        DashboardButton::TogglePanelHideNotLooking,
        DashboardButton::PanelLookSensitivityDown,
        DashboardButton::PanelLookSensitivityUp,
        DashboardButton::RefetchAvatar,
    };
    for (DashboardButton b : all) {
        bool isTabButton = b >= DashboardButton::TabCall &&
                           b <= DashboardButton::TabOther;
        // Language switch lives in the header: hit-testable
        // from every tab, like the tab bar itself.
        bool isLanguageButton =
            b == DashboardButton::LanguageEnglish ||
            b == DashboardButton::LanguageJapanese;
        if (!isTabButton && !isLanguageButton &&
            tabFor(b) != ctx.tab)
            continue;
        // Log display off: only the on/off toggle remains
        // on the Chat Log tab; everything below it (and
        // the preview) is hidden.
        if (!ctx.chatLogEnabled &&
            tabFor(b) == SettingsTab::ChatLog &&
            b != DashboardButton::TabChatLog &&
            b != DashboardButton::ToggleChatLog)
            continue;
        // b12: connection/browser-kind choices exist on
        // Windows only. Off Windows the system Chromium
        // is the only connection, so none of these buttons
        // is hittable there. On Windows the kind row also
        // only exists for the external browser, and
        // Chromium/Firefox are not choices (b7).
        if (b == DashboardButton::AdapterBrowser ||
            b == DashboardButton::BrowserAuto ||
            b == DashboardButton::BrowserChromium ||
            b == DashboardButton::BrowserFirefox ||
            b == DashboardButton::BrowserChrome ||
            b == DashboardButton::BrowserEdge) {
            if (!ctx.windowsBrowserKinds) continue;
            if (b != DashboardButton::AdapterBrowser &&
                !ctx.browserKindVisible)
                continue;
            if (b == DashboardButton::BrowserChromium ||
                b == DashboardButton::BrowserFirefox)
                continue;
        }
        if (b == DashboardButton::ToggleDesktopWindow &&
            !ctx.windowsBrowserKinds)
            continue;
        // b7: embedded option and its Browser-tab controls
        // do not exist off Windows.
        if (!ctx.embeddedAvailable &&
            (b == DashboardButton::AdapterEmbedded ||
             b == DashboardButton::BrowserReload ||
             b == DashboardButton::BrowserSeparateWindow ||
             b == DashboardButton::OpenDesktopSettings))
            continue;
        // a48: separated-only chat rows are hidden (and
        // unhittable) while docked.
        if (!ctx.chatSeparated &&
            (b == DashboardButton::ChatFollowLeft ||
             b == DashboardButton::ChatFollowRight ||
             b == DashboardButton::ChatFollowHmd ||
             b == DashboardButton::ToggleChatAvatar ||
             b == DashboardButton::ToggleChatLagFollow ||
             b == DashboardButton::ChatLagSpeedDown ||
             b == DashboardButton::ChatLagSpeedUp ||
             b == DashboardButton::ResetChatPlacement ||
             (b >= DashboardButton::ChatOffsetXDown &&
              b <= DashboardButton::ChatOffsetRollUp)))
            continue;
        // b4: hide-when-not-looking rows are hidden (and
        // unhittable) while HMD-following.
        if (!ctx.panelWristFollowing &&
            (b == DashboardButton::TogglePanelHideNotLooking ||
             b == DashboardButton::PanelLookSensitivityDown ||
             b == DashboardButton::PanelLookSensitivityUp))
            continue;
        if (rectFor(b, ctx).contains(x, y)) return b;
    }
    return DashboardButton::None;
}

bool DashboardHoverTracker::update(
    int x, int y, const DashboardPanel::HitContext& ctx) {
    DashboardButton next = DashboardPanel::hitTest(x, y, ctx);
    if (next != button_ && button_ != DashboardButton::None &&
        next == DashboardButton::None) {
        // Same edge hysteresis as the wrist panel: hand tremor on a
        // button boundary must not toggle the highlight per frame.
        Rect r = DashboardPanel::rectFor(button_, ctx);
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
    // title, status pill, language switch. The version is
    // only in the footer (bottom-right) and the Other tab.
    drawMuseIcon(c, 64, 56, 34, v.avatar);
    c.text(116, 24, "STEAMVR VOICE INTERFACE", 4, kText);
    std::string sub = ja ? "Muse用" : "FOR MUSE";
    if (!v.museName.empty() && v.museName != "MUSE")
        sub += "  " + std::string(ui.connected) + v.museName;
    c.text(118, 68, sub, 2, kMutedText);
    std::string st = statusText(v.language, v.status);
    int pillW = c.textWidth(st, 3) + 60;
    int pillX = kWidth - 32 - pillW;
    c.roundedRect(pillX, 16, pillW, 38, 19, statusColor(v.status));
    c.circle(pillX + 24, 35, 8, kBg);
    c.text(pillX + 40, 24, st, 3, kBg);

    auto sectionLabel = [&](int x, int y, const std::string& s) {
        c.text(x, y, s, 2, kMutedText);
    };
    // Platform-dependent rows (connection choice, browser
    // kinds, embedded controls) lay out from the view.
    HitContext rectCtx;
    rectCtx.windowsBrowserKinds = v.windowsBrowserKinds;
    rectCtx.embeddedAvailable = v.embeddedAvailable;
    auto button = [&](DashboardButton id, const std::string& label,
                      bool selected, Color base = kButton,
                      int textScale = 3) {
        Rect r = rectFor(id, rectCtx);
        if (r.w <= 0 || r.h <= 0) return;  // not offered here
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
    // Adapter detail line (connection lost / sign in again /
    // page timed out ...): the adapters publish stable
    // English strings, so localize at display time like the
    // status line above.
    auto detailLine = [&]() {
        return localizeLine(v.language, v.browserDetail);
    };
    auto connectionDetail = [&]() {
        std::string kind = v.browserKind;
        for (char& ch : kind)
            ch = (char)std::toupper((unsigned char)ch);
        if (v.adapter == "embedded")
            return std::string(ui.engineWebView2);
        if (v.adapter == "browser" && !v.windowsBrowserKinds)
            // b12: no kind choice to report; name the
            // browser actually running (system Chromium).
            return std::string(ui.kindPrefix) +
                   (v.browserRunning.empty() ? "CHROMIUM"
                                             : v.browserRunning);
        if (v.adapter == "browser")
            return std::string(ui.kindPrefix) + kind +
                   (v.browserRunning.empty() ||
                            v.browserRunning == kind
                        ? std::string("")
                        : "  " + std::string(ui.runningPrefix) +
                              v.browserRunning);
        if (!v.embeddedAvailable && !ja)
            return std::string("CHOOSE EXTERNAL BROWSER");
        return std::string(ui.chooseConnection);
    };

    // ---- Tab bar (a42; a47 tab set) ----
    {
        c.roundedRect(24, 100, kWidth - 48, 52, 16,
                      Color{23, 32, 48, 255});
        const DashboardButton tabs[] = {
            DashboardButton::TabCall,
            DashboardButton::TabDisplayInput,
            DashboardButton::TabChatLog, DashboardButton::TabBrowser,
            DashboardButton::TabOther};
        const char* labels[] = {ui.tabCall, ui.tabDisplayInput,
                                ui.tabChatLog, ui.tabBrowser,
                                ui.tabOther};
        const SettingsTab ids[] = {SettingsTab::Call,
                                   SettingsTab::DisplayInput,
                                   SettingsTab::ChatLog,
                                   SettingsTab::Browser,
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
            int scale = 3;
            while (scale > 1 && c.textWidth(labels[i], scale) > r.w - 16)
                --scale;
            c.textCentered(r.x + r.w / 2,
                           r.y + r.h / 2 - (7 * scale) / 2, labels[i],
                           scale, selected ? kText : kMutedText);
        }
    }

    // Language switch: header, above the tab bar, visible
    // and operable from every tab (dashboard + desktop).
    {
        std::string label = ui.languageLabel;
        c.text(692 - c.textWidth(label, 2), 68, label, 2,
               kMutedText);
        button(DashboardButton::LanguageEnglish, "ENGLISH",
               v.language == Language::English, kButton, 2);
        button(DashboardButton::LanguageJapanese, "日本語",
               v.language == Language::Japanese, kButton, 2);
    }

    if (v.tab == SettingsTab::Call) {
        // a47: no mute button here (controller/panel mute
        // remains); one wide call-state start/end button.
        sectionLabel(32, 164, ui.sectionConversation);
        button(DashboardButton::ToggleConversation,
               v.conversationActive ? ui.callStateEnd
                                    : ui.callStateStart,
               v.conversationActive,
               v.conversationActive ? kDanger : kTalk);

        sectionLabel(32, 252, ui.talkModeLabel);
        button(DashboardButton::TalkHold, ui.talkHold,
               v.talkMode == TalkMode::Hold);
        button(DashboardButton::TalkToggle, ui.talkToggle,
               v.talkMode == TalkMode::Toggle);

        sectionLabel(32, 340, ui.sectionConnection);
        if (!v.windowsBrowserKinds) {
            // b12: standalone has exactly one connection
            // (system Chromium), so there is nothing to
            // choose: a static note instead of the
            // connection/browser-kind selectors.
            line(32, 368, ui.standaloneBrowser, kAccent);
        } else {
            button(DashboardButton::AdapterBrowser, ui.browser,
                   v.adapter == "browser");
            if (v.embeddedAvailable)
                button(DashboardButton::AdapterEmbedded,
                       ui.embedded, v.adapter == "embedded");
            // The browser-kind row only exists for the
            // external-browser connection (Windows:
            // Auto/Chrome/Edge).
            if (v.adapter == "browser") {
                sectionLabel(32, 428, ui.sectionBrowserKind);
                button(DashboardButton::BrowserAuto, ui.autoKind,
                       v.browserKind == "auto", kButton, 2);
                button(DashboardButton::BrowserChrome, "CHROME",
                       v.browserKind == "chrome", kButton, 2);
                button(DashboardButton::BrowserEdge, "EDGE",
                       v.browserKind == "edge", kButton, 2);
            } else if (v.embeddedAvailable &&
                       v.adapter == "embedded") {
                line(32, 448, ui.browserTabNote, kAccent);
            }
        }

        // b2: call-audio volume 0-100% (step 5). The probe
        // applies it to the page's call media elements.
        sectionLabel(32, 540, ui.volumeLabel);
        button(DashboardButton::VolumeDown, "-", false);
        button(DashboardButton::VolumeUp, "+", false);
        {
            int vol = std::clamp(v.callVolumePercent, 0, 100);
            char buf[16];
            std::snprintf(buf, sizeof(buf), "%d%%", vol);
            valueBox({108, 560, 308, 52}, buf);
            bool barHover = v.hover == DashboardButton::VolumeBar;
            c.roundedRect(32, 624, 460, 12, 6,
                          barHover ? Color{35, 48, 70, 255}
                                   : Color{23, 32, 48, 255});
            if (vol > 0)
                c.roundedRect(32, 624, 460 * vol / 100, 12, 6,
                              kAccent);
            // b3: knob showing the bar can be grabbed.
            int knobX = std::clamp(32 + 460 * vol / 100, 42, 482);
            c.circle(knobX, 630, barHover ? 13 : 11, kAccent);
            c.circle(knobX, 630, barHover ? 6 : 5,
                     Color{13, 36, 48, 255});
        }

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
            line(548, y + 48, truncChars(detailLine(), boxChars),
                 kAccent);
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
                 v.talkHeld ? ui.micOpenHint
                            : ui.micMutedHint);
        stateRow(y + 56, ui.currentAudio,
                 !v.browserDetail.empty()
                     ? detailLine()
                     : (!v.browserStatus.empty()
                            ? localizeLine(v.language, v.browserStatus)
                            : std::string(ui.starting)));

    } else if (v.tab == SettingsTab::DisplayInput) {
        // Display and Input merged. Left: follow target,
        // panel size/visibility, hide-when-not-looking
        // (directly under panel display, b7), laser pointer
        // angle. Right: panel
        // position adjustment, default bindings for the
        // connected controller, binding-settings button.
        // (Language lives in the header; input diagnostics
        // are log-only now.)
        sectionLabel(32, 164, ui.sectionFollow);
        button(DashboardButton::FollowLeft, ui.left,
               v.followTarget == "left", kButton, 2);
        button(DashboardButton::FollowRight, ui.right,
               v.followTarget == "right", kButton, 2);
        button(DashboardButton::FollowHmd, ui.hmd,
               v.followTarget == "hmd", kButton, 2);
        if (v.followTarget == "hmd")
            line(32, 240, ui.hmdFollowNote, kAccent);

        sectionLabel(32, 268, ui.sectionPanelSize);
        button(DashboardButton::PanelSizeDown, "-", false);
        button(DashboardButton::PanelSizeUp, "+", false);
        {
            char buf[32];
            std::snprintf(buf, sizeof(buf), ja ? "%.2f m" : "%.2f M",
                          (double)clampPanelWidth(v.panelWidthMeters));
            valueBox({108, 288, 308, 44}, buf);
        }

        sectionLabel(32, 348, ui.sectionPlacement);
        button(DashboardButton::ToggleWristPanel,
               v.wristPanelVisible ? ui.panelOn : ui.panelOff,
               v.wristPanelVisible, kButton, 2);

        // b7: hide-when-not-looking directly below the
        // panel display row (hand-following only).
        if (v.followTarget != "hmd") {
            button(DashboardButton::TogglePanelHideNotLooking,
                   v.panelHideWhenNotLooking
                       ? ui.panelHideNotLookingOn
                       : ui.panelHideNotLookingOff,
                   v.panelHideWhenNotLooking, kButton, 2);
            line(32, 479, ui.panelLookSensitivity,
                 v.panelHideWhenNotLooking ? kText
                                           : kMutedText);
            button(DashboardButton::PanelLookSensitivityDown,
                   "-", false);
            button(DashboardButton::PanelLookSensitivityUp,
                   "+", false);
            char buf[32];
            std::snprintf(buf, sizeof(buf), "%d%%",
                          clampPanelLookSensitivity(
                              v.panelLookSensitivity));
            valueBox({360, 468, 72, 40}, buf);
        }

        sectionLabel(32, 524, ui.sectionLaserAngle);
        line(32, 554, ui.laserPitch, kMutedText);
        line(32, 602, ui.laserYaw, kMutedText);
        button(DashboardButton::LaserPitchDown, "-", false);
        button(DashboardButton::LaserPitchUp, "+", false);
        button(DashboardButton::LaserYawDown, "-", false);
        button(DashboardButton::LaserYawUp, "+", false);
        {
            char buf[32];
            std::snprintf(buf, sizeof(buf), "%+.0f",
                          (double)v.laserPitchDegrees);
            valueBox({212, 544, 132, 40}, buf);
            std::snprintf(buf, sizeof(buf), "%+.0f",
                          (double)v.laserYawDegrees);
            valueBox({212, 592, 132, 40}, buf);
        }
        button(DashboardButton::LaserAngleReset, ui.laserAngleReset,
               v.laserPitchDegrees == kLaserPitchDefaultDegrees &&
                   v.laserYawDegrees == kLaserYawDefaultDegrees,
               kButton, 2);
        if (v.followTarget == "hmd") {
            line(32, 696,
                 ja ? "独自レーザーポインターは常時オンです"
                    : "OWN LASER POINTER: ALWAYS ON",
                 kMutedText);
            line(32, 724,
                 ja ? "グローバル入力はオフ固定です"
                    : "GLOBAL INPUT: FIXED OFF",
                 kMutedText);
        }

        // Panel position adjustment: six rows relative to
        // the follow target (move 1 cm / rotate 2 degrees
        // per press; saved automatically).
        sectionLabel(524, 164, ui.sectionPanelPosition);
        {
            const char* labels[6] = {ui.offsetX, ui.offsetY,
                                     ui.offsetZ, ui.offsetPitch,
                                     ui.offsetYaw, ui.offsetRoll};
            const DashboardButton downs[6] = {
                DashboardButton::OffsetXDown,
                DashboardButton::OffsetYDown,
                DashboardButton::OffsetZDown,
                DashboardButton::OffsetPitchDown,
                DashboardButton::OffsetYawDown,
                DashboardButton::OffsetRollDown};
            const DashboardButton ups[6] = {
                DashboardButton::OffsetXUp,
                DashboardButton::OffsetYUp,
                DashboardButton::OffsetZUp,
                DashboardButton::OffsetPitchUp,
                DashboardButton::OffsetYawUp,
                DashboardButton::OffsetRollUp};
            Vec3 euler =
                panelOffsetEulerDegrees(v.panelOffset.rotation);
            const float values[6] = {
                v.panelOffset.position.x * 100.0f,
                v.panelOffset.position.y * 100.0f,
                v.panelOffset.position.z * 100.0f,
                euler.x, euler.y, euler.z};
            for (int i = 0; i < 6; ++i) {
                int ry = 184 + i * 42;
                line(524, ry + 11, labels[i], kMutedText);
                button(downs[i], "-", false, kButton, 2);
                button(ups[i], "+", false, kButton, 2);
                char buf[32];
                std::snprintf(buf, sizeof(buf),
                              i < 3 ? "%+.0f cm" : "%+.0f",
                              (double)values[i]);
                valueBox({694, ry, 202, 36}, buf);
            }
        }
        button(DashboardButton::ResetPlacement, ui.resetPos,
               v.offsetCustomized, kButton, 2);
        button(DashboardButton::RefetchAvatar,
               v.avatarRefetching ? ui.avatarRefetching
                                  : ui.avatarRefetch,
               v.avatarRefetching, kButton, 2);

        {
            auto bindLines = dashboardBindingLines(
                v.controllerKind, v.language, v.talkMode,
                v.museName);
            int y = infoBox(524, 536, 468, 120,
                            bindLines.empty() ? ui.infoBindings
                                              : bindLines[0]);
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
            for (size_t i = 1; i < bindLines.size() && i <= 4; ++i)
                bindLine(y + (int)(i - 1) * 17, bindLines[i]);
            if (bindLines.size() > 5)
                line(548, y + 68,
                     truncChars(bindLines[5], boxChars),
                     kMutedText);
        }
        button(DashboardButton::OpenBindingUi, ui.openBindingUi,
               false, kButton, 2);
    } else if (v.tab == SettingsTab::ChatLog) {
        // a47: all chat-log settings in one tab, with the
        // live preview (test sentences) on the right.
        sectionLabel(32, 164, ui.sectionChatLog);
        button(DashboardButton::ToggleChatLog,
               v.chatLogEnabled ? ui.chatLogOn : ui.chatLogOff,
               v.chatLogEnabled, kButton, 2);
        // Log display off: everything below the toggle
        // (settings + preview) stays hidden; turning it
        // on expands the rest of the tab.
        if (v.chatLogEnabled) {
            // Heading above the seconds value, on the
            // section-label line: the value alone ("8秒")
            // did not say what the number meant, and a
            // label inside the value box was still unclear.
            Rect heading =
                dashboardChatLogDisplayTimeHeadingRect(
                    v.language);
            sectionLabel(heading.x, heading.y,
                         ui.chatDisplayTime);
            button(DashboardButton::ChatLogSecondsDown, "-", false);
            button(DashboardButton::ChatLogSecondsUp, "+", false);
            valueBox(chatLogSecondsValueRect(),
                     chatLogSecondsValueLabel(v.language,
                                              v.chatLogSeconds));
            button(DashboardButton::ToggleChatKeepExpanded,
                   v.chatLogKeepExpanded ? ui.chatKeepExpandedOn
                                         : ui.chatKeepExpandedOff,
                   v.chatLogKeepExpanded, kButton, 2);

            sectionLabel(32, 324, ui.chatFontSize);
            button(DashboardButton::ChatFontSmall, ui.chatFontSmall,
                   v.chatLogFontSize == ChatLogFontSize::Small, kButton,
                   2);
            button(DashboardButton::ChatFontMedium, ui.chatFontMedium,
                   v.chatLogFontSize == ChatLogFontSize::Medium, kButton,
                   2);
            button(DashboardButton::ChatFontLarge, ui.chatFontLarge,
                   v.chatLogFontSize == ChatLogFontSize::Large, kButton,
                   2);

            sectionLabel(32, 404, ui.chatPopupSize);
            button(DashboardButton::ChatPopupSmall, ui.chatFontSmall,
                   v.chatLogPopupSize == ChatLogPopupSize::Small,
                   kButton, 2);
            button(DashboardButton::ChatPopupMedium, ui.chatFontMedium,
                   v.chatLogPopupSize == ChatLogPopupSize::Medium,
                   kButton, 2);
            button(DashboardButton::ChatPopupLarge, ui.chatFontLarge,
                   v.chatLogPopupSize == ChatLogPopupSize::Large,
                   kButton, 2);

            // a48: placement mode + separated-only rows.
            sectionLabel(32, 468, ui.chatPlacement);
            button(DashboardButton::ChatDocked, ui.chatDocked,
                   v.chatLogDocked, kButton, 2);
            button(DashboardButton::ChatSeparated, ui.chatSeparated,
                   !v.chatLogDocked, kButton, 2);
            if (!v.chatLogDocked) {
                sectionLabel(32, 548, ui.chatFollow);
                button(DashboardButton::ChatFollowLeft, ui.left,
                       v.chatLogFollowTarget == "left", kButton, 2);
                button(DashboardButton::ChatFollowRight, ui.right,
                       v.chatLogFollowTarget == "right", kButton, 2);
                button(DashboardButton::ChatFollowHmd, ui.hmd,
                       v.chatLogFollowTarget == "hmd", kButton, 2);
                button(DashboardButton::ToggleChatAvatar,
                       v.chatLogShowAvatar ? ui.chatAvatarOn
                                           : ui.chatAvatarOff,
                       v.chatLogShowAvatar, kButton, 2);
                // b5: delayed follow (separated only): the
                // strip eases after the head/hand instead of
                // being rigidly attached.
                button(DashboardButton::ToggleChatLagFollow,
                       v.chatLogLagFollow ? ui.chatLagOn
                                          : ui.chatLagOff,
                       v.chatLogLagFollow, kButton, 2);
                line(32, 695, ui.chatLagSpeed,
                     v.chatLogLagFollow ? kText : kMutedText);
                button(DashboardButton::ChatLagSpeedDown, "-",
                       false);
                button(DashboardButton::ChatLagSpeedUp, "+",
                       false);
                {
                    char buf[32];
                    std::snprintf(buf, sizeof(buf), "%d%%",
                                  clampChatLagSpeed(
                                      v.chatLogLagSpeed));
                    valueBox({360, 684, 72, 36}, buf);
                }
            }
            // b3: max entries shown at once (3 / 5 / 8); the
            // preview on the right shows that many test bubbles.
            sectionLabel(32, 728, ui.chatMaxVisible);
            button(DashboardButton::ChatMaxVisible3,
                   ja ? "3件" : "3", v.chatLogMaxVisible == 3,
                   kButton, 2);
            button(DashboardButton::ChatMaxVisible5,
                   ja ? "5件" : "5", v.chatLogMaxVisible == 5,
                   kButton, 2);
            button(DashboardButton::ChatMaxVisible8,
                   ja ? "8件" : "8", v.chatLogMaxVisible == 8,
                   kButton, 2);
            // b3: docked leaves the right column below empty,
            // so the preview grows taller there (8 entries stay
            // readable); separated keeps room for position rows.
            int previewH = v.chatLogDocked ? 640 : 300;
            int y = infoBox(524, 164, 468, previewH, ui.chatPreview);
            drawChatLogPreview(c, v, 548, y, 420,
                               164 + previewH - y - 16);
            if (!v.chatLogDocked) {
                sectionLabel(524, 484, ui.sectionChatPosition);
                const char* labels[6] = {ui.offsetX, ui.offsetY,
                                         ui.offsetZ, ui.offsetPitch,
                                         ui.offsetYaw, ui.offsetRoll};
                const DashboardButton downs[6] = {
                    DashboardButton::ChatOffsetXDown,
                    DashboardButton::ChatOffsetYDown,
                    DashboardButton::ChatOffsetZDown,
                    DashboardButton::ChatOffsetPitchDown,
                    DashboardButton::ChatOffsetYawDown,
                    DashboardButton::ChatOffsetRollDown};
                const DashboardButton ups[6] = {
                    DashboardButton::ChatOffsetXUp,
                    DashboardButton::ChatOffsetYUp,
                    DashboardButton::ChatOffsetZUp,
                    DashboardButton::ChatOffsetPitchUp,
                    DashboardButton::ChatOffsetYawUp,
                    DashboardButton::ChatOffsetRollUp};
                Vec3 euler =
                    panelOffsetEulerDegrees(v.chatOffset.rotation);
                const float values[6] = {
                    v.chatOffset.position.x * 100.0f,
                    v.chatOffset.position.y * 100.0f,
                    v.chatOffset.position.z * 100.0f,
                    euler.x, euler.y, euler.z};
                for (int i = 0; i < 6; ++i) {
                    int ry = 504 + i * 38;
                    line(524, ry + 10, labels[i], kMutedText);
                    button(downs[i], "-", false, kButton, 2);
                    button(ups[i], "+", false, kButton, 2);
                    char buf[32];
                    std::snprintf(buf, sizeof(buf),
                                  i < 3 ? "%+.0f cm" : "%+.0f",
                                  (double)values[i]);
                    valueBox({694, ry, 202, 34}, buf);
                }
                button(DashboardButton::ResetChatPlacement,
                       ui.chatResetPos, v.chatOffsetCustomized,
                       kButton, 2);
            }
        }
    } else if (v.tab == SettingsTab::Browser) {
        bool webAdapter =
            v.adapter == "browser" || v.adapter == "embedded";
        line(32, 164, truncChars(connectionLine(), ja ? 30 : 36),
             webAdapter ? kAccent : kMutedText);
        line(32, 188, truncChars(connectionDetail(), ja ? 30 : 36),
             kMutedText);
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
        // b7: embedded-page controls only where the
        // embedded connection exists.
        if (v.embeddedAvailable) {
            button(DashboardButton::BrowserReload,
                   ui.browserReload, false, kButton, 2);
            button(DashboardButton::BrowserSeparateWindow,
                   v.browserSeparateWindow ? ui.browserInTab
                                           : ui.browserSeparate,
                   v.browserSeparateWindow, kButton, 2);
        }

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
                               truncChars(detailLine(), 40), 2,
                               kAccent);
            if (v.embeddedAvailable)
                button(DashboardButton::OpenDesktopSettings,
                       ui.openDesktopSettings, false, kButton, 2);
        }
    } else {  // Other
        // a47: auto-start and showing the settings window on
        // the desktop are separate items.
        sectionLabel(32, 164, ui.sectionStartup);
        button(DashboardButton::ToggleAutoLaunch,
               v.autoLaunch ? ui.autoOn : ui.autoOff, v.autoLaunch,
               kButton, 2);

        // b12: desktop settings window is Windows only.
        if (v.windowsBrowserKinds) {
            sectionLabel(32, 252, ui.sectionDesktopSettings);
            button(DashboardButton::ToggleDesktopWindow,
                   v.desktopWindowVisible
                       ? ui.desktopSettingsOn
                       : ui.desktopSettingsOff,
                   v.desktopWindowVisible, kButton, 2);
        }

        sectionLabel(32, 340, ui.sectionUpdate);
        c.roundedRect(32, 360, 460, 52, 16, Color{23, 32, 48, 255});
        line(56, 378,
             truncChars(localizeLine(v.language, v.updateStatus),
                        ja ? 26 : 34),
             v.updateAttention ? kAccent : kText);
        button(DashboardButton::UpdateAction,
               localizeLine(v.language, v.updateButtonLabel),
               v.updateAttention,
               v.updateAttention ? kDanger : kButton, 2);

        sectionLabel(32, 488, ui.sectionConfigFile);
        button(DashboardButton::OpenConfigFolder, ui.openConfigFolder,
               false, kButton, 2);

        // a48: full exit (hiding the desktop window only
        // hides it; this ends the task).
        button(DashboardButton::QuitApp, ui.quitApp, false,
               kDanger, 2);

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

    // Footer (all tabs): auto-save note + version, with
    // the update notice (when the startup/manual check
    // found a newer release) immediately left of the
    // version so it is visible from every tab.
    c.text(32, 852, ui.settingsSaved, 2, kMutedText);
    std::string ver = std::string(ui.version) + v.version;
    c.text(dashboardFooterVersionX(v.language, v.version), 852,
           ver, 2, kMutedText);
    if (v.updateNotice) {
        Panel::Rect nr = dashboardFooterUpdateNoticeRect(
            v.language, v.version, v.updateLatestVersion);
        c.text(nr.x, nr.y,
               dashboardUpdateNoticeLabel(v.language,
                                          v.updateLatestVersion),
               2, kAccent);
    }

    // Frame gate, same as Panel: identical pixels => no re-upload.
    if (hasFrame_ &&
        std::memcmp(scratch_.data(), pixels_.data(), pixels_.size()) == 0)
        return false;
    pixels_.swap(scratch_);
    hasFrame_ = true;
    return true;
}

}  // namespace muse_voice
