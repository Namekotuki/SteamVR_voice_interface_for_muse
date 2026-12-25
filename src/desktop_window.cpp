// Windows-desktop settings window (a8). Win32-only; see header.
// Reuses DashboardPanel software rendering verbatim: the desktop
// window and the SteamVR dashboard show pixel-identical UI and call
// the same button handler, so the two surfaces stay in sync.
#ifdef _WIN32
#include "desktop_window.hpp"
#include <cstdio>
#include "muse_voice/log.hpp"
#include <vector>
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shellapi.h>

namespace muse_voice {

struct DesktopSettingsWindow::Impl {
    ViewProvider view;
    ButtonHandler onButton;
    std::string version;
    QuitHandler onQuit;
    VolumeHandler onVolume;  // b3
    bool volumeDragging = false;
    HWND hwnd = nullptr;
    DashboardPanel panel;
    DashboardHoverTracker hover;
    SettingsTab lastTab = SettingsTab::Call;  // a42
    NOTIFYICONDATAA tray{};
    bool trayAdded = false;
    static constexpr UINT kTrayMessage = WM_APP + 1;
    static constexpr UINT_PTR kTimerId = 1;

    // a47: hit-test context from the live view (tab +
    // browser-kind row visibility/platform).
    DashboardPanel::HitContext hitContext() {
        DashboardView v = view();
        DashboardPanel::HitContext ctx;
        ctx.tab = v.tab;
        ctx.browserKindVisible = v.adapter == "browser";
        ctx.windowsBrowserKinds = v.windowsBrowserKinds;
        ctx.embeddedAvailable = v.embeddedAvailable;
        ctx.chatSeparated = !v.chatLogDocked;  // a48
        ctx.chatLogEnabled = v.chatLogEnabled;
        ctx.panelWristFollowing =
            v.followTarget != "hmd";  // b4
        return ctx;
    }

    // b3: unclamped conversion for volume dragging, so
    // pulling past either end clamps to 0 / 100 instead of
    // dropping the drag.
    bool toPanelRaw(int cx, int cy, int& px, int& py) const {
        RECT rc;
        GetClientRect(hwnd, &rc);
        int w = rc.right - rc.left, h = rc.bottom - rc.top;
        if (w <= 0 || h <= 0) return false;
        px = cx * DashboardPanel::kWidth / w;
        py = cy * DashboardPanel::kHeight / h;
        return true;
    }

    // Client-area point -> dashboard pixel coordinates.
    bool toPanel(int cx, int cy, int& px, int& py) const {
        RECT rc;
        GetClientRect(hwnd, &rc);
        int w = rc.right - rc.left, h = rc.bottom - rc.top;
        if (w <= 0 || h <= 0) return false;
        px = cx * DashboardPanel::kWidth / w;
        py = cy * DashboardPanel::kHeight / h;
        return px >= 0 && px < DashboardPanel::kWidth && py >= 0 &&
               py < DashboardPanel::kHeight;
    }

    void paint() {
        DashboardView v = view();
        if (v.tab != lastTab) hover.clear();  // switched in VR
        lastTab = v.tab;
        // a42: the embedded page is hosted over the Browser
        // tab's page area on this surface; do not draw the
        // VR placeholder underneath it.
        if (v.tab == SettingsTab::Browser &&
            v.adapter == "embedded" && !v.browserSeparateWindow)
            v.browserHostedHere = true;
        v.hover = hover.button();
        panel.render(v);
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(hwnd, &ps);
        RECT rc;
        GetClientRect(hwnd, &rc);
        // DashboardPanel is RGBA; GDI wants BGRA for 32bpp DIBs.
        static thread_local std::vector<uint8_t> bgra;
        bgra.resize((size_t)DashboardPanel::kWidth *
                    DashboardPanel::kHeight * 4);
        const uint8_t* src = panel.data();
        for (size_t i = 0; i < bgra.size(); i += 4) {
            bgra[i] = src[i + 2];
            bgra[i + 1] = src[i + 1];
            bgra[i + 2] = src[i];
            bgra[i + 3] = 255;
        }
        BITMAPINFO bmi{};
        bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        bmi.bmiHeader.biWidth = DashboardPanel::kWidth;
        bmi.bmiHeader.biHeight = -DashboardPanel::kHeight;  // top-down
        bmi.bmiHeader.biPlanes = 1;
        bmi.bmiHeader.biBitCount = 32;
        bmi.bmiHeader.biCompression = BI_RGB;
        SetStretchBltMode(dc, HALFTONE);
        StretchDIBits(dc, 0, 0, rc.right - rc.left, rc.bottom - rc.top,
                      0, 0, DashboardPanel::kWidth,
                      DashboardPanel::kHeight, bgra.data(), &bmi,
                      DIB_RGB_COLORS, SRCCOPY);
        EndPaint(hwnd, &ps);
    }

    static LRESULT CALLBACK wndProc(HWND hwnd, UINT msg, WPARAM wp,
                                    LPARAM lp) {
        Impl* self = reinterpret_cast<Impl*>(
            GetWindowLongPtrA(hwnd, GWLP_USERDATA));
        if (msg == WM_NCCREATE) {
            auto* cs = reinterpret_cast<CREATESTRUCTA*>(lp);
            self = static_cast<Impl*>(cs->lpCreateParams);
            SetWindowLongPtrA(hwnd, GWLP_USERDATA,
                              reinterpret_cast<LONG_PTR>(self));
            self->hwnd = hwnd;
        }
        if (!self) return DefWindowProcA(hwnd, msg, wp, lp);
        switch (msg) {
            case WM_PAINT:
                self->paint();
                return 0;
            case WM_ERASEBKGND:
                return 1;
            case WM_SIZE:
                // a42: the hosted browser rect follows the
                // window size (main loop re-sends it); repaint
                // the settings UI at the new scale.
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            case WM_TIMER:
                // Reflect state changed from VR / browser adapter.
                if (IsWindowVisible(hwnd))
                    InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            case WM_MOUSEMOVE: {
                int px, py;
                if (self->volumeDragging && self->onVolume) {
                    if (self->toPanelRaw((short)LOWORD(lp),
                                         (short)HIWORD(lp), px, py))
                        self->onVolume(
                            DashboardPanel::volumePercentForX(px),
                            false);
                    InvalidateRect(hwnd, nullptr, FALSE);
                    return 0;
                }
                if (self->toPanel((short)LOWORD(lp), (short)HIWORD(lp),
                                  px, py) &&
                    self->hover.update(px, py, self->hitContext()))
                    InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
            case WM_MOUSELEAVE:
                if (self->hover.clear())
                    InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            case WM_LBUTTONDOWN: {
                int px, py;
                if (self->toPanel((short)LOWORD(lp), (short)HIWORD(lp),
                                  px, py)) {
                    DashboardButton b = DashboardPanel::hitTest(
                        px, py, self->hitContext());
                    if (b == DashboardButton::VolumeBar &&
                        self->onVolume) {
                        // b3: grab the bar itself; capture so
                        // release outside still commits.
                        self->volumeDragging = true;
                        SetCapture(hwnd);
                        self->onVolume(
                            DashboardPanel::volumePercentForX(px),
                            false);
                        InvalidateRect(hwnd, nullptr, FALSE);
                    } else if (b != DashboardButton::None) {
                        self->onButton(b);
                        self->lastTab = self->view().tab;
                        InvalidateRect(hwnd, nullptr, FALSE);
                    }
                }
                return 0;
            }
            case WM_LBUTTONUP:
            case WM_CAPTURECHANGED:
                if (self->volumeDragging) {
                    self->volumeDragging = false;
                    if (msg == WM_LBUTTONUP) ReleaseCapture();
                    int px, py;
                    if (self->onVolume &&
                        self->toPanelRaw((short)LOWORD(lp),
                                         (short)HIWORD(lp), px, py))
                        self->onVolume(
                            DashboardPanel::volumePercentForX(px),
                            true);
                    InvalidateRect(hwnd, nullptr, FALSE);
                }
                return 0;
            case WM_CLOSE:
                // Hide only: app keeps running, tray/dashboard
                // button reopens the window.
                ShowWindow(hwnd, SW_HIDE);
                return 0;
            case kTrayMessage:
                if (lp == WM_LBUTTONUP || lp == WM_LBUTTONDBLCLK) {
                    if (IsWindowVisible(hwnd)) {
                        ShowWindow(hwnd, SW_HIDE);
                    } else {
                        ShowWindow(hwnd, SW_SHOW);
                        SetForegroundWindow(hwnd);
                    }
                } else if (lp == WM_RBUTTONUP) {
                    // a47: tray menu (show settings / exit).
                    // The debug console is gone, so Exit here
                    // is the desktop quit path.
                    bool ja = self->view().language ==
                              Language::Japanese;
                    HMENU menu = CreatePopupMenu();
                    AppendMenuW(menu, MF_STRING, 1,
                                ja ? L"設定画面を表示"
                                   : L"Show settings");
                    AppendMenuW(menu, MF_STRING, 2,
                                ja ? L"終了" : L"Exit");
                    POINT pt;
                    GetCursorPos(&pt);
                    SetForegroundWindow(hwnd);
                    UINT cmd = TrackPopupMenu(
                        menu, TPM_RETURNCMD | TPM_RIGHTBUTTON,
                        pt.x, pt.y, 0, hwnd, nullptr);
                    DestroyMenu(menu);
                    if (cmd == 1) {
                        ShowWindow(hwnd, SW_SHOW);
                        SetForegroundWindow(hwnd);
                    } else if (cmd == 2 && self->onQuit) {
                        self->onQuit();
                    }
                }
                return 0;
            case WM_DESTROY:
                if (self->trayAdded) {
                    Shell_NotifyIconA(NIM_DELETE, &self->tray);
                    self->trayAdded = false;
                }
                return 0;
        }
        return DefWindowProcA(hwnd, msg, wp, lp);
    }
};

DesktopSettingsWindow::DesktopSettingsWindow(ViewProvider view,
                                             ButtonHandler onButton,
                                             std::string version,
                                             QuitHandler onQuit,
                                             VolumeHandler onVolume)
    : impl_(new Impl{std::move(view), std::move(onButton),
                     std::move(version), std::move(onQuit),
                     std::move(onVolume)}) {}

DesktopSettingsWindow::~DesktopSettingsWindow() {
    if (impl_->hwnd) DestroyWindow(impl_->hwnd);
    delete impl_;
}

bool DesktopSettingsWindow::create() {
    HINSTANCE inst = GetModuleHandleA(nullptr);
    const char* className = "SteamVRVoiceInterfaceForMuseSettingsWindow";
    WNDCLASSA wc{};
    wc.lpfnWndProc = Impl::wndProc;
    wc.hInstance = inst;
    // a49: window/taskbar icon = the embedded app icon
    // (resource id 1, src/app.rc), same generic Muse mark
    // as the exe and the SteamVR dashboard tab. Falls back
    // to the stock icon if the resource is absent.
    wc.hIcon = LoadIconA(inst, MAKEINTRESOURCEA(1));
    wc.hCursor = LoadCursorA(nullptr, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    wc.lpszClassName = className;
    RegisterClassA(&wc);  // already-registered is fine

    std::string title =
        "SteamVR Voice Interface for Muse Settings " +
        impl_->version;
    RECT want{0, 0, DashboardPanel::kWidth, DashboardPanel::kHeight};
    DWORD style = WS_OVERLAPPEDWINDOW;
    AdjustWindowRect(&want, style, FALSE);
    impl_->hwnd = CreateWindowExA(
        0, className, title.c_str(), style, CW_USEDEFAULT, CW_USEDEFAULT,
        want.right - want.left, want.bottom - want.top, nullptr, nullptr,
        inst, impl_);
    if (!impl_->hwnd) {
        logPrintf("[muse-voice] desktop settings window creation failed\n");
        return false;
    }
    SetTimer(impl_->hwnd, Impl::kTimerId, 250, nullptr);

    // Tray icon: click toggles the window. Closing the window hides
    // it; the app itself keeps running in SteamVR.
    impl_->tray.cbSize = sizeof(NOTIFYICONDATAA);
    impl_->tray.hWnd = impl_->hwnd;
    impl_->tray.uID = 1;
    impl_->tray.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
    impl_->tray.uCallbackMessage = Impl::kTrayMessage;
    // a49: tray icon is the app icon too (was the stock
    // Windows application icon before).
    impl_->tray.hIcon = LoadIconA(inst, MAKEINTRESOURCEA(1));
    if (!impl_->tray.hIcon)
        impl_->tray.hIcon = LoadIconA(nullptr, IDI_APPLICATION);
    std::snprintf(impl_->tray.szTip, sizeof(impl_->tray.szTip),
                  "SteamVR Voice Interface for Muse %s - "
                  "click for settings, right-click to exit",
                  impl_->version.c_str());
    impl_->trayAdded =
        Shell_NotifyIconA(NIM_ADD, &impl_->tray) != FALSE;
    logPrintf("[muse-voice] desktop settings window ready (%s)\n",
                title.c_str());
    return true;
}

void DesktopSettingsWindow::show() {
    if (impl_->hwnd) {
        ShowWindow(impl_->hwnd, SW_SHOW);
        SetForegroundWindow(impl_->hwnd);
    }
}
void DesktopSettingsWindow::hide() {
    if (impl_->hwnd) ShowWindow(impl_->hwnd, SW_HIDE);
}
bool DesktopSettingsWindow::visible() const {
    return impl_->hwnd && IsWindowVisible(impl_->hwnd);
}
uintptr_t DesktopSettingsWindow::handle() const {
    return (uintptr_t)impl_->hwnd;
}
bool DesktopSettingsWindow::panelRectToClient(Panel::Rect r, int& x,
                                              int& y, int& w,
                                              int& h) const {
    if (!impl_->hwnd) return false;
    RECT rc;
    GetClientRect(impl_->hwnd, &rc);
    int cw = rc.right - rc.left, ch = rc.bottom - rc.top;
    if (cw <= 0 || ch <= 0) return false;
    x = r.x * cw / DashboardPanel::kWidth;
    y = r.y * ch / DashboardPanel::kHeight;
    w = r.w * cw / DashboardPanel::kWidth;
    h = r.h * ch / DashboardPanel::kHeight;
    return w > 0 && h > 0;
}
void DesktopSettingsWindow::pump() {
    MSG msg;
    while (PeekMessageA(&msg, nullptr, 0, 0, PM_REMOVE)) {
        TranslateMessage(&msg);
        DispatchMessageA(&msg);
    }
}

}  // namespace muse_voice
#endif  // _WIN32
