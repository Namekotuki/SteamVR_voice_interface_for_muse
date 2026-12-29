#pragma once
// Windows-desktop settings window (a8).
//
// Shows exactly the SteamVR dashboard settings UI (same software
// rendering, same buttons) in a normal Win32 window, so settings
// can be changed with the mouse without putting the headset on.
// Both surfaces drive the same App state, so changes reflect on
// each other immediately.
//
// PLATFORM NOTE: this is Windows-PC-only by design. The Steam
// Frame standalone build omits this file entirely (it is only added
// to the executable on WIN32 in CMakeLists.txt); the dashboard UI
// in VR remains the settings surface there.
#ifdef _WIN32
#include <cstdint>
#include <functional>
#include <string>
#include "muse_voice/dashboard.hpp"

namespace muse_voice {

class DesktopSettingsWindow {
public:
    using ViewProvider = std::function<DashboardView()>;
    using ButtonHandler = std::function<void(DashboardButton)>;
    using QuitHandler = std::function<void()>;
    // b3: volume bar drag: raw percent + commit on release.
    using VolumeHandler =
        std::function<void(int percent, bool commit)>;
    // Chat-list scrollbar drag / mouse wheel: absolute
    // first-visible index + whether a thumb drag is in
    // progress (press feedback on the shared view).
    using ChatListScrollHandler =
        std::function<void(int scroll, bool dragging)>;
    // Button release (the Call-tab mute control in hold
    // mode talks while pressed, like the wrist panel).
    using ButtonReleaseHandler = std::function<void()>;

    // a47: onQuit is the tray menu's Exit item -- with the
    // debug console gone, the tray is the desktop quit path
    // (SteamVR quit still works too).
    DesktopSettingsWindow(
        ViewProvider view, ButtonHandler onButton,
        std::string version, QuitHandler onQuit = nullptr,
        VolumeHandler onVolume = nullptr,
        ChatListScrollHandler onChatListScroll = nullptr,
        ButtonReleaseHandler onButtonRelease = nullptr);
    ~DesktopSettingsWindow();
    DesktopSettingsWindow(const DesktopSettingsWindow&) = delete;
    DesktopSettingsWindow& operator=(const DesktopSettingsWindow&) =
        delete;

    // Creates the window (hidden) + tray icon. Returns false on
    // failure; the app keeps running without the desktop window.
    bool create();
    // Tray status line (waiting for SteamVR / HMD,
    // connected, paused...): shown in the tray tooltip
    // and as a disabled first item in the tray menu, so
    // a copy still waiting for VR_Init is visible and
    // explainable from the tray alone. UTF-8.
    void setStatusText(const std::string& status);
    // Waiting mode: while SteamVR/HMD connection is
    // pending, the window shows only the status text
    // (UTF-8), a hint line and a quit button instead of
    // the settings UI (not operable until connected).
    // Empty status clears waiting mode -> settings UI.
    void setWaitingText(const std::string& status,
                        const std::string& hint,
                        const std::string& quitLabel);
    void show();
    void hide();
    bool visible() const;
    // a42: Browser-tab hosting. handle() is the settings
    // window HWND (as an opaque value) for the embedded
    // browser controller to reparent into; panelRectToClient
    // maps a dashboard-pixel rect (DashboardPanel::browserRect)
    // to this window's client coordinates at its current size.
    uintptr_t handle() const;
    bool panelRectToClient(Panel::Rect r, int& x, int& y, int& w,
                           int& h) const;
    // Pumps Win32 messages; call every frame from the main loop.
    // Closing the window only hides it (tray icon / dashboard
    // button reopens); quitting is the tray menu's Exit item.
    void pump();

private:
    struct Impl;
    Impl* impl_;
};

}  // namespace muse_voice
#endif  // _WIN32
