// Headless unit tests for the platform-independent core.
// No test framework dependency: plain asserts with a summary + exit code.
#include <cctype>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
#include "kleia/adapter.hpp"
#include "kleia/branding.hpp"
#include "kleia/browser_adapter.hpp"
#include "kleia/browser_launch.hpp"
#include "kleia/config.hpp"
#include "kleia/json.hpp"
#include "kleia/dashboard.hpp"
#include "kleia/embedded_adapter.hpp"
#include "kleia/legacy_input.hpp"
#include "kleia/naming.hpp"
#include "kleia/panel.hpp"
#include "kleia/placement.hpp"
#include <cmath>
#include "kleia/state.hpp"
#include "kleia/updater.hpp"
#include <filesystem>
#include <fstream>

using namespace kleia;
static int failures = 0, checks = 0;
#define CHECK(cond)                                                     \
    do {                                                                \
        ++checks;                                                       \
        if (!(cond)) {                                                  \
            ++failures;                                                 \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        }                                                               \
    } while (0)

static void testStateMachine() {
    ConversationState s;
    AdapterEvent out;
    CHECK(s.status() == Status::Idle);
    CHECK(!s.conversationActive());

    // Holding talk implicitly opens the conversation.
    CHECK(s.apply(UiEvent::TalkPressed, out));
    CHECK(out == AdapterEvent::TalkStarted);
    CHECK(s.status() == Status::Listening);
    CHECK(s.conversationActive());
    // Repeated press is a no-op (no duplicate adapter event).
    CHECK(!s.apply(UiEvent::TalkPressed, out));
    CHECK(s.apply(UiEvent::TalkReleased, out));
    CHECK(out == AdapterEvent::TalkStopped);
    // a11: session still open => IN CALL, matching the END button
    // (this used to read IDLE next to END on the settings screen).
    CHECK(s.status() == Status::InCall);
    CHECK(std::string(toString(s.status())) == "IN CALL");
    CHECK(!s.apply(UiEvent::TalkReleased, out));

    // Mute blocks talk and wins over other statuses.
    CHECK(s.apply(UiEvent::ToggleMute, out));
    CHECK(out == AdapterEvent::MuteOn);
    CHECK(s.status() == Status::Muted);
    CHECK(!s.apply(UiEvent::TalkPressed, out));
    CHECK(s.apply(UiEvent::ToggleMute, out));
    CHECK(out == AdapterEvent::MuteOff);

    // Muting mid-talk releases talk.
    CHECK(s.apply(UiEvent::TalkPressed, out));
    CHECK(s.apply(UiEvent::ToggleMute, out));
    CHECK(!s.talkHeld());
    CHECK(s.apply(UiEvent::ToggleMute, out));

    // Speaking feedback does not emit adapter events.
    CHECK(!s.apply(UiEvent::AdapterSpeakingStarted, out));
    CHECK(s.status() == Status::Speaking);
    CHECK(!s.apply(UiEvent::AdapterSpeakingStopped, out));
    CHECK(s.status() == Status::InCall);

    // Toggle conversation off.
    CHECK(s.apply(UiEvent::ToggleConversation, out));
    CHECK(out == AdapterEvent::ConversationStopped);
    CHECK(!s.conversationActive());
    CHECK(s.apply(UiEvent::ToggleConversation, out));
    CHECK(out == AdapterEvent::ConversationStarted);

    CHECK(!s.subtitle().empty());
}

static void testHotkeyParsing() {
    Hotkey hk;
    CHECK(parseHotkey("ctrl+shift+k", hk));
    CHECK(hk.ctrl && hk.shift && !hk.alt && hk.key == "k");
    CHECK(toString(hk) == "ctrl+shift+k");
    CHECK(parseHotkey("F9", hk) && hk.key == "f9");
    CHECK(parseHotkey("alt+space", hk) && hk.alt && hk.key == "space");
    CHECK(parseHotkey("", hk) && !hk.valid());  // empty = disabled
    CHECK(!parseHotkey("ctrl+", hk));
    CHECK(!parseHotkey("ctrl+banana", hk));
    CHECK(!parseHotkey("a+b", hk));
    CHECK(!parseHotkey("f13", hk));
}

static void testConfigDefaults() {
    Config c;
    std::string err;
    CHECK(loadConfig("/nonexistent/kleia.cfg", c, err));  // defaults
    // a19: platform default connection (embedded on Windows,
    // external browser elsewhere) so a fresh install can talk.
    CHECK(std::string(defaultAdapterForPlatform(true)) == "embedded");
    CHECK(std::string(defaultAdapterForPlatform(false)) == "browser");
    CHECK(c.adapter == defaultAdapterName());
    CHECK(c.adapter == "embedded" || c.adapter == "browser");
    CHECK(defaultConfig().adapter == c.adapter);
    CHECK(c.hand == "left");
    CHECK(c.hotkeys.talk.valid());

    // a19: connections not offered in the UI still work when set
    // explicitly in the config file (parser kept on purpose).
    const char* path = "kleia_test_explicit_adapter.cfg";
    for (const char* name : {"logging", "hotkey"}) {
        {
            FILE* f = std::fopen(path, "w");
            std::fprintf(f, "adapter = %s\ntalk_hotkey = f9\n", name);
            std::fclose(f);
        }
        Config loaded;
        CHECK(loadConfig(path, loaded, err));
        CHECK(loaded.adapter == name);
        CHECK(loaded.hotkeys.talk.key == "f9");
    }
    std::remove(path);
}

static void testPanelHitTestAndRender() {
    auto center = [](Panel::Rect r) {
        return std::pair<int, int>{r.x + r.w / 2, r.y + r.h / 2};
    };
    auto t = center(Panel::talkRect());
    auto c = center(Panel::conversationRect());
    auto m = center(Panel::muteRect());
    CHECK(Panel::hitTest(t.first, t.second) == PanelButton::Talk);
    CHECK(Panel::hitTest(c.first, c.second) ==
          PanelButton::ToggleConversation);
    CHECK(Panel::hitTest(m.first, m.second) == PanelButton::ToggleMute);
    CHECK(Panel::hitTest(4, 4) == PanelButton::None);
    // Grip bar + WRIST button, clear of the talk/side buttons.
    auto g = center(Panel::grabRect());
    auto r = center(Panel::resetRect());
    CHECK(Panel::hitTest(g.first, g.second) == PanelButton::GrabBar);
    CHECK(Panel::hitTest(r.first, r.second) ==
          PanelButton::ResetPlacement);
    CHECK(Panel::grabRect().y >=
          Panel::talkRect().y + Panel::talkRect().h);
    CHECK(Panel::hitTest(-10, -10) == PanelButton::None);
    CHECK(Panel::hitTest(Panel::kWidth + 10, 200) == PanelButton::None);

    Panel p;
    PanelView v;
    v.status = Status::Listening;
    v.talkHeld = true;
    v.conversationActive = true;
    v.subtitle = "LISTENING... RELEASE TO SEND";
    p.render(v);
    // Buffer is mostly opaque and not blank.
    long opaque = 0, nonBlack = 0;
    for (int i = 0; i < Panel::kWidth * Panel::kHeight; ++i) {
        const uint8_t* px = p.data() + i * 4;
        if (px[3] > 200) ++opaque;
        if (px[0] + px[1] + px[2] > 60) ++nonBlack;
    }
    CHECK(opaque > Panel::kWidth * Panel::kHeight * 9 / 10);
    CHECK(nonBlack > 10000);

    // Different states render differently (status pill / talk button).
    Panel p2;
    PanelView idle;
    idle.subtitle = "HOLD TALK OR PRESS START";
    p2.render(idle);
    CHECK(std::memcmp(p.data(), p2.data(),
                      Panel::kWidth * Panel::kHeight * 4) != 0);

    // PNG writer produces a file with PNG magic.
    const char* path = "kleia_test_panel.png";
    CHECK(writePng(path, p.data(), Panel::kWidth, Panel::kHeight));
    FILE* f = std::fopen(path, "rb");
    CHECK(f != nullptr);
    if (f) {
        unsigned char magic[8] = {0};
        CHECK(std::fread(magic, 1, 8, f) == 8);
        CHECK(magic[0] == 137 && magic[1] == 'P' && magic[2] == 'N' &&
              magic[3] == 'G');
        std::fclose(f);
        std::remove(path);
    }
}

// Regression test for the v0.2 laser-hover flicker: MouseMove fires
// constantly from hand tremor, and every pixel change used to mark
// the panel dirty and re-upload the overlay texture ~90x/s even
// though the rendered image only depends on the hovered button.
static void testHoverAndFrameGate() {
    auto center = [](Panel::Rect r) {
        return std::pair<int, int>{r.x + r.w / 2, r.y + r.h / 2};
    };
    HoverTracker hover;
    CHECK(hover.button() == PanelButton::None);
    CHECK(!hover.clear());  // leave with no hover: no change

    // Moving around empty panel area: never a visual change.
    for (int i = 0; i < 200; ++i)
        CHECK(!hover.update(40 + (i % 50), 150 + (i % 10)));
    CHECK(hover.button() == PanelButton::None);

    // Entering the talk button changes hover exactly once, then
    // jittering inside it (the flicker scenario) changes nothing.
    auto t = center(Panel::talkRect());
    CHECK(hover.update(t.first, t.second));
    CHECK(hover.button() == PanelButton::Talk);
    int changes = 0;
    for (int i = 0; i < 1000; ++i)
        if (hover.update(t.first + (i % 41) - 20,
                         t.second + (i % 31) - 15))
            ++changes;
    CHECK(changes == 0);

    // Hysteresis: slipping a few px past the edge keeps the button,
    // moving clearly away releases it (once).
    Panel::Rect talk = Panel::talkRect();
    CHECK(!hover.update(talk.x - 3, t.second));
    CHECK(hover.button() == PanelButton::Talk);
    CHECK(hover.update(talk.x - 40, talk.y - 20));
    CHECK(hover.button() == PanelButton::None);

    // Crossing onto another button, then leaving the panel.
    auto g = center(Panel::grabRect());
    CHECK(hover.update(g.first, g.second));
    CHECK(hover.button() == PanelButton::GrabBar);
    CHECK(!hover.update(g.first + 30, g.second + 5));
    CHECK(hover.clear());
    CHECK(hover.button() == PanelButton::None);
    CHECK(!hover.clear());

    // Frame gate: identical views render to "no change" so the
    // shell skips SetOverlayRaw; a hover/status change does not.
    Panel p;
    PanelView v;
    v.subtitle = "HOLD TALK OR PRESS START";
    CHECK(p.render(v));    // first frame always uploads
    CHECK(!p.render(v));   // same view: no re-upload
    CHECK(!p.render(v));
    v.hover = PanelButton::Talk;
    CHECK(p.render(v));    // highlight appeared
    CHECK(!p.render(v));
    v.hover = PanelButton::None;
    CHECK(p.render(v));    // highlight gone
    v.status = Status::Muted;
    v.muted = true;
    v.subtitle = "MIC MUTED - TAP MIC TO UNMUTE";
    CHECK(p.render(v));
    CHECK(!p.render(v));
    // a4: corner version label is a visible change, then stable.
    v.version = "a4";
    CHECK(p.render(v));
    CHECK(!p.render(v));
    v.version = "a5";
    CHECK(p.render(v));
}

static void testAdapters() {
    LoggingAdapter log;
    log.onEvent(AdapterEvent::TalkStarted);
    log.onEvent(AdapterEvent::TalkStopped);
    CHECK(log.history().size() == 2);

    // Hotkey adapter must not crash with default/empty bindings
    // (on non-Windows it logs instead of sending).
    HotkeyAdapter hk(defaultConfig().hotkeys);
    hk.onEvent(AdapterEvent::TalkStarted);
    hk.onEvent(AdapterEvent::TalkStopped);
    hk.onEvent(AdapterEvent::ConversationStarted);
    hk.onEvent(AdapterEvent::MuteOn);
    HotkeyAdapter empty(HotkeyConfig{});
    empty.onEvent(AdapterEvent::TalkStarted);
}

static bool near(float a, float b, float eps = 1e-4f) {
    return std::fabs(a - b) < eps;
}
static bool nearVec(const Vec3& a, const Vec3& b, float eps = 1e-4f) {
    return near(a.x, b.x, eps) && near(a.y, b.y, eps) && near(a.z, b.z, eps);
}
static Quat quatAxisAngle(float ax, float ay, float az, float deg) {
    float half = deg * 3.14159265f / 360.0f;
    float s = std::sin(half);
    return Quat{ax * s, ay * s, az * s, std::cos(half)}.normalized();
}

static void testPlacementMath() {
    // Matrix <-> transform round-trip with a non-trivial rotation.
    Transform t{{0.3f, 1.4f, -0.7f}, quatAxisAngle(0, 1, 0, 35)};
    Transform back = transformFromMat34(mat34FromTransform(t));
    CHECK(nearVec(back.position, t.position));
    Vec3 probe{0.1f, -0.2f, 0.05f};
    CHECK(nearVec(back.apply(probe), t.apply(probe), 1e-3f));
    // Inverse undoes the transform.
    CHECK(nearVec((t * t.inverse()).apply(probe), probe, 1e-3f));
}

static void testGrabDragSetsWristOffset() {
    Transform defaultOffset{{0, 0.04f, 0.02f}, quatAxisAngle(1, 0, 0, -55)};
    PanelPlacement pp(defaultOffset);
    CHECK(!pp.grabbing());
    CHECK(!pp.isCustomized());
    CHECK(pp.offset().approxEquals(defaultOffset));

    // Wrist at origin-ish; panel sits at wrist * offset.
    Transform wrist{{0, 1.2f, 0}, Quat{}};
    Transform panel = wrist * pp.offset();
    // Pointer (other hand) grabs it.
    Transform pointer{{0.3f, 1.3f, -0.2f}, Quat{}};
    pp.beginGrab(pointer, panel);
    CHECK(pp.grabbing());
    // No pointer motion => panel stays put.
    CHECK(nearVec(pp.updateGrab(pointer).position, panel.position));
    // Move pointer: panel follows rigidly by the same delta.
    Transform moved = pointer;
    moved.position = moved.position + Vec3{0.1f, 0.15f, -0.1f};
    Transform got = pp.updateGrab(moved);
    CHECK(nearVec(got.position,
                  panel.position + Vec3{0.1f, 0.15f, -0.1f}, 1e-3f));
    // Rotate pointer 90 deg about Y: panel swings around with it.
    Transform turned{pointer.position, quatAxisAngle(0, 1, 0, 90)};
    got = pp.updateGrab(turned);
    Vec3 rel = panel.position - pointer.position;
    Vec3 expect = pointer.position + Vec3{rel.z, rel.y, -rel.x};
    CHECK(nearVec(got.position, expect, 1e-3f));

    // Stick distance: push farther, then clamp at max/min.
    pp.updateGrab(pointer);
    float distBefore = (panel.position - pointer.position).length();
    got = pp.adjustDistance(0.3f);
    CHECK(near((got.position - pointer.position).length(),
               distBefore + 0.3f, 1e-3f));
    CHECK(got.position.z < panel.position.z);  // pushed away
    float pushedZ = got.position.z;
    // Distance survives subsequent pointer updates (no snap-back).
    got = pp.updateGrab(pointer);
    CHECK(near(got.position.z, pushedZ, 1e-3f));
    got = pp.adjustDistance(100.0f);
    CHECK(near((got.position - pointer.position).length(),
               PanelPlacement::kMaxGrabDistance, 1e-3f));
    got = pp.adjustDistance(-100.0f);
    CHECK(near((got.position - pointer.position).length(),
               PanelPlacement::kMinGrabDistance, 1e-3f));

    // Release: dropped spot becomes the new wrist-relative offset.
    // (Wrist has also moved meanwhile; offset is relative to it.)
    Transform wristNow{{0.05f, 1.25f, 0.02f}, quatAxisAngle(0, 1, 0, 30)};
    Transform dropped = pp.grabTransform();
    Transform off = pp.endGrab(wristNow);
    CHECK(!pp.grabbing());
    CHECK(pp.isCustomized());
    // Panel absolute position is unchanged at the drop instant...
    CHECK(nearVec((wristNow * off).position, dropped.position, 1e-3f));
    // ...and afterwards it follows the wrist rigidly with that offset.
    Transform wristLater{{-0.2f, 1.0f, 0.3f}, quatAxisAngle(0, 1, 0, -45)};
    CHECK(nearVec((wristLater * pp.offset()).position,
                  wristLater.apply(off.position), 1e-3f));

    // Cancel leaves the offset untouched.
    Transform before = pp.offset();
    pp.beginGrab(pointer, wristNow * before);
    pp.updateGrab(moved);
    pp.cancelGrab();
    CHECK(pp.offset().approxEquals(before));

    // Reset returns to the default offset.
    pp.resetToDefault();
    CHECK(!pp.isCustomized());
    CHECK(pp.offset().approxEquals(defaultOffset));
    // adjustDistance without a grab is a harmless no-op.
    pp.adjustDistance(1.0f);
    CHECK(pp.offset().approxEquals(defaultOffset));
}

static void testOffsetPersistence() {
    const char* path = "kleia_test_offset.cfg";
    std::remove(path);
    Transform offset{{0.12f, 0.2f, -0.3f}, quatAxisAngle(1, 0, 0, -30)};
    // Save into a fresh file, then load it back.
    CHECK(saveOffsetToConfig(path, offset));
    Config c;
    std::string err;
    CHECK(loadConfig(path, c, err));
    CHECK(c.hasSavedOffset);
    CHECK(nearVec(c.savedOffset.position, offset.position, 1e-3f));
    CHECK(nearVec(c.savedOffset.apply({0, 0, -1}),
                  offset.apply({0, 0, -1}), 1e-3f));

    // Default offset comes from offset_*/tilt_degrees.
    Config d = defaultConfig();
    Transform def = defaultWristOffset(d);
    CHECK(nearVec(def.position, {d.offsetX, d.offsetY, d.offsetZ}));
    CHECK(nearVec(def.rotation.rotate({0, 0, -1}),
                  quatAxisAngle(1, 0, 0, d.tiltDegrees).rotate({0, 0, -1}),
                  1e-3f));

    // Other settings in the file survive an offset save.
    {
        FILE* f = std::fopen(path, "a");
        std::fputs("hand = right\n", f);
        std::fclose(f);
    }
    CHECK(saveOffsetToConfig(path, def));
    CHECK(loadConfig(path, c, err));
    CHECK(c.hand == "right");
    CHECK(nearVec(c.savedOffset.position, def.position, 1e-3f));
    std::remove(path);
}

static void testDashboardPanel() {
    auto center = [](Panel::Rect r) {
        return std::pair<int, int>{r.x + r.w / 2, r.y + r.h / 2};
    };
    // Every button is hit-testable at its center and inside the panel.
    const DashboardButton all[] = {
        DashboardButton::ToggleConversation, DashboardButton::ToggleMute,
        DashboardButton::AdapterBrowser,     DashboardButton::AdapterEmbedded,
        DashboardButton::ToggleDesktopWindow,
        DashboardButton::HandLeft,           DashboardButton::HandRight,
        DashboardButton::PanelSizeDown,      DashboardButton::PanelSizeUp,
        DashboardButton::ResetPlacement,     DashboardButton::ToggleWristPanel,
        DashboardButton::ToggleAutoLaunch,   DashboardButton::ToggleGlobalInput,
    };
    for (DashboardButton b : all) {
        Panel::Rect r = DashboardPanel::rectFor(b);
        CHECK(r.w > 0 && r.h > 0);
        CHECK(r.x >= 0 && r.y >= 0 &&
              r.x + r.w <= DashboardPanel::kWidth &&
              r.y + r.h <= DashboardPanel::kHeight);
        auto c = center(r);
        CHECK(DashboardPanel::hitTest(c.first, c.second) == b);
    }
    CHECK(DashboardPanel::hitTest(4, 4) == DashboardButton::None);
    CHECK(DashboardPanel::hitTest(-1, 100) == DashboardButton::None);
    CHECK(DashboardPanel::hitTest(700, 400) == DashboardButton::None);

    // a19: config-file-only connections have no button anywhere
    // on the panel: zero rect, and no pixel hit-tests to them.
    for (DashboardButton b : {DashboardButton::AdapterLogging,
                              DashboardButton::AdapterHotkey}) {
        Panel::Rect r = DashboardPanel::rectFor(b);
        CHECK(r.w == 0 && r.h == 0);
    }
    for (int y = 0; y < DashboardPanel::kHeight; ++y)
        for (int x = 0; x < DashboardPanel::kWidth; ++x) {
            DashboardButton hit = DashboardPanel::hitTest(x, y);
            CHECK(hit != DashboardButton::AdapterLogging &&
                  hit != DashboardButton::AdapterHotkey);
        }
    // The two connection choices are wide, side by side.
    {
        Panel::Rect rb =
            DashboardPanel::rectFor(DashboardButton::AdapterBrowser);
        Panel::Rect re =
            DashboardPanel::rectFor(DashboardButton::AdapterEmbedded);
        CHECK(rb.w >= 200 && re.w >= 200 && rb.y == re.y &&
              rb.x + rb.w < re.x);
    }

    // Render + frame gate: identical view => no re-upload; a settings
    // or diagnostics change => new frame.
    DashboardPanel dash;
    DashboardView v;  // embedded selected by default (a19)
    CHECK(dash.render(v));
    CHECK(!dash.render(v));
    DashboardView v2 = v;
    v2.adapter = "browser";
    CHECK(dash.render(v2));
    DashboardView v3 = v2;
    v3.input.talkActive = true;
    v3.input.lastEvent = "PUSH_TO_TALK PRESSED";
    CHECK(dash.render(v3));
    CHECK(!dash.render(v3));
    // a4: version label (header + bottom-right corner), global-input
    // state and last-event age are all visible changes.
    DashboardView v4 = v3;
    v4.version = "a4";
    CHECK(dash.render(v4));
    CHECK(!dash.render(v4));
    DashboardView v5 = v4;
    v5.input.globalInputKnown = true;
    v5.input.globalInputOn = true;
    v5.input.lastEventAgeSec = 12;
    CHECK(dash.render(v5));
    CHECK(!dash.render(v5));
    InputDiagnostics d1, d2;
    CHECK(d1 == d2);
    d2.lastEventAgeSec = 3;
    CHECK(d1 != d2);
    d1 = d2;
    d2.globalInputJustChanged = true;
    CHECK(d1 != d2);

    // Hover changes only on button change, with edge hysteresis.
    DashboardHoverTracker hover;
    auto c = center(DashboardPanel::rectFor(DashboardButton::AdapterBrowser));
    CHECK(hover.update(c.first, c.second));
    CHECK(hover.button() == DashboardButton::AdapterBrowser);
    CHECK(!hover.update(c.first + 3, c.second + 2));  // jitter, same button
    Panel::Rect r = DashboardPanel::rectFor(DashboardButton::AdapterBrowser);
    CHECK(!hover.update(r.x + r.w + 3, c.second));  // within hysteresis
    CHECK(hover.button() == DashboardButton::AdapterBrowser);
    CHECK(hover.update(700, 400));
    CHECK(hover.button() == DashboardButton::None);
    CHECK(!hover.clear());

    // Thumbnail renders mostly opaque.
    std::vector<uint8_t> thumb(DashboardPanel::kThumbSize *
                               DashboardPanel::kThumbSize * 4, 0);
    DashboardPanel::renderThumbnail(thumb.data());
    int opaque = 0;
    for (int i = 0; i < DashboardPanel::kThumbSize * DashboardPanel::kThumbSize;
         ++i)
        if (thumb[i * 4 + 3] > 200) ++opaque;
    CHECK(opaque > DashboardPanel::kThumbSize * DashboardPanel::kThumbSize / 2);

    // Panel width clamp.
    CHECK(clampPanelWidth(0.01f) == kPanelWidthMin);
    CHECK(clampPanelWidth(9.0f) == kPanelWidthMax);
    CHECK(clampPanelWidth(0.32f) == 0.32f);
}

static void testSettingsPersistence() {
    const char* path = "kleia_test_settings.cfg";
    std::remove(path);
    // Existing file with a comment, hotkey and saved wrist offset:
    // dashboard settings must replace in place and preserve the rest.
    {
        FILE* f = std::fopen(path, "w");
        std::fputs("# my config\nadapter = logging\n"
                   "talk_hotkey = f9\nhand = left\n"
                   "wrist_offset_pos_x = 0.100000\n", f);
        std::fclose(f);
    }
    Config c = defaultConfig();
    c.adapter = "hotkey";
    c.hand = "right";
    c.panelWidthMeters = 0.44f;
    c.startVisible = false;
    CHECK(saveSettingsToConfig(path, c));
    Config loaded;
    std::string err;
    CHECK(loadConfig(path, loaded, err));
    CHECK(loaded.adapter == "hotkey");
    CHECK(loaded.hand == "right");
    CHECK(std::fabs(loaded.panelWidthMeters - 0.44f) < 1e-4f);
    CHECK(!loaded.startVisible);
    CHECK(loaded.hotkeys.talk.key == "f9");  // untouched
    CHECK(loaded.hasSavedOffset);            // untouched
    std::remove(path);

    // Creates the file when missing.
    CHECK(saveSettingsToConfig(path, c));
    CHECK(loadConfig(path, loaded, err));
    CHECK(loaded.adapter == "hotkey");
    std::remove(path);
}


static void testLegacyInput() {
    LegacyControllerState wrist, pointer;
    // Disconnected: nothing fires.
    LegacyActions a = mapLegacyActions(wrist, pointer);
    CHECK(!a.talk && !a.toggle && !a.mute && !a.grab);
    CHECK(describeLegacyPressed(wrist, pointer) == "L:OFF R:OFF");

    wrist.connected = true;
    pointer.connected = true;
    CHECK(describeLegacyPressed(wrist, pointer) == "L:- R:-");

    wrist.pressed = (1ull << kLegacyAppMenu);
    a = mapLegacyActions(wrist, pointer);
    CHECK(a.talk && !a.toggle && !a.mute);
    wrist.pressed = (1ull << kLegacyA);
    CHECK(mapLegacyActions(wrist, pointer).talk);
    // Grip alone must not be talk (held constantly in games).
    wrist.pressed = (1ull << kLegacyGrip);
    CHECK(!mapLegacyActions(wrist, pointer).talk);

    wrist.pressed = (1ull << kLegacyDpadUp) | (1ull << kLegacyDpadDown) |
                    (1ull << kLegacyDpadLeft);
    a = mapLegacyActions(wrist, pointer);
    CHECK(a.toggle && a.mute && a.reset);
    CHECK(describeLegacyPressed(wrist, pointer) ==
          "L:DPAD_LEFT+DPAD_UP+DPAD_DOWN R:-");

    pointer.pressed = (1ull << kLegacyAxis1);
    CHECK(mapLegacyActions(wrist, pointer).grab);
    pointer.pressed = (1ull << kLegacyGrip);
    CHECK(mapLegacyActions(wrist, pointer).grab);
    CHECK(describeLegacyPressed(wrist, pointer).find("R:GRIP") !=
          std::string::npos);

    // Stick Y: most-deflected axis wins.
    pointer.axisY[2] = 0.4f;
    pointer.axisY[0] = -0.9f;
    CHECK(std::fabs(mapLegacyActions(wrist, pointer).grabDistanceAxis +
                    0.9f) < 1e-6f);
    // Unknown bits still get a name for diagnostics.
    wrist.pressed = (1ull << 40);
    CHECK(describeLegacyPressed(wrist, pointer).find("BTN40") !=
          std::string::npos);

    // Config default + round trip.
    CHECK(defaultConfig().inputMode == "actionset");
    Config c = defaultConfig();
    c.inputMode = "actionset";
    const char* path = "kleia_test_input_mode.cfg";
    CHECK(saveSettingsToConfig(path, c));
    Config loaded;
    std::string err;
    CHECK(loadConfig(path, loaded, err));
    CHECK(loaded.inputMode == "actionset");
    std::remove(path);
    // a7 migration: an a5-era "input_mode = legacy" line must NOT
    // select legacy anymore (it silently kept a6 broken); only the
    // renamed button_input_mode key does.
    {
        const char* oldPath = "kleia_test_old_input_mode.cfg";
        {
            FILE* f = std::fopen(oldPath, "w");
            std::fputs("input_mode = legacy\n", f);
            std::fclose(f);
        }
        Config migrated;
        CHECK(loadConfig(oldPath, migrated, err));
        CHECK(migrated.inputMode == "actionset");
        {
            FILE* f = std::fopen(oldPath, "w");
            std::fputs("button_input_mode = legacy\n", f);
            std::fclose(f);
        }
        CHECK(loadConfig(oldPath, migrated, err));
        CHECK(migrated.inputMode == "legacy");
        std::remove(oldPath);
    }

    // a6: pointer-ray / panel intersection for laser-mouse gating.
    {
        Transform panel;  // at origin, facing +Z
        panel.position = {0, 0, -1};
        Transform pointer;  // at origin, forward -Z: dead-on hit
        CHECK(rayIntersectsPanel(pointer, panel, 0.32f, 0.20f, 1.0f));
        // Aiming 45 degrees away misses even with margin.
        Transform away;
        away.rotation = {0, 0.382683f, 0, 0.923880f};  // yaw 45 deg
        CHECK(!rayIntersectsPanel(away, panel, 0.32f, 0.20f, 1.7f));
        // Panel behind the pointer never intersects.
        Transform behind;
        behind.position = {0, 0, 1};
        CHECK(!rayIntersectsPanel(pointer, behind, 0.32f, 0.20f, 1.7f));
        // Edge hit: outside at margin 1.0, inside at margin 1.7
        // (enter/exit hysteresis band).
        Transform edge;
        edge.position = {0.22f, 0, -1};  // panel half-width is 0.16
        CHECK(!rayIntersectsPanel(pointer, edge, 0.32f, 0.20f, 1.0f));
        CHECK(rayIntersectsPanel(pointer, edge, 0.32f, 0.20f, 1.7f));
    }

    // Dashboard mode buttons hit-test.
    auto r = DashboardPanel::rectFor(DashboardButton::InputLegacy);
    CHECK(DashboardPanel::hitTest(r.x + r.w / 2, r.y + r.h / 2) ==
          DashboardButton::InputLegacy);
    r = DashboardPanel::rectFor(DashboardButton::InputActionSet);
    CHECK(DashboardPanel::hitTest(r.x + r.w / 2, r.y + r.h / 2) ==
          DashboardButton::InputActionSet);
}

static void testBrowserAdapter() {
    // Minimal JSON parser (CDP messages).
    Json root;
    CHECK(parseJson(
        "{\"id\":3,\"result\":{\"result\":{\"type\":\"string\","
        "\"value\":\"hi \\\"there\\\" \\u30af\\u30ec\\u30a4\\u30a2\"}},"
        "\"list\":[1,true,null]}",
        root));
    CHECK(root["id"].asNumber() == 3);
    CHECK(root["result"]["result"]["value"].asString().rfind("hi", 0) == 0);
    CHECK(root["list"][1].asBool());
    CHECK(root["missing"]["deep"].asString("fallback") == "fallback");
    CHECK(!parseJson("{not json", root));
    CHECK(!parseJson("", root));
    CHECK(jsonEscape("a\"b\\c\n") == "\"a\\\"b\\\\c\\n\"");

    // Action JS embeds configured selectors/patterns, so a Muse web
    // redesign can be fixed from kleia.cfg without recompiling.
    BrowserConfig cfg;
    cfg.startSelector = "#voice-start";
    cfg.startPatterns = "start voice,音声";
    std::string js = buildBrowserActionJs("start", cfg);
    CHECK(js.find("#voice-start") != std::string::npos);
    CHECK(js.find("start voice") != std::string::npos);
    CHECK(js.find("ACTION=\"start\"") != std::string::npos);
    std::string stateJs = buildBrowserActionJs("state", cfg);
    CHECK(stateJs.find("ACTION=\"state\"") != std::string::npos);

    // a9 login wait: the probe must bail out on a cheap login check
    // before any button scan, never click on the login page, and
    // avoid layout-forcing reads (innerText / getComputedStyle)
    // that could stall the sign-in form on a busy PC.
    CHECK(stateJs.find("loginForm()") != std::string::npos);
    CHECK(stateJs.find("login-wait") != std::string::npos);
    CHECK(stateJs.find("input[type=\"email\"]") != std::string::npos);
    CHECK(stateJs.find(".innerText") == std::string::npos);
    CHECK(stateJs.find("getComputedStyle(") == std::string::npos);
    std::string startJs = buildBrowserActionJs("start", cfg);
    CHECK(startJs.find("login-wait:ignored-") != std::string::npos);
    // The login guard runs before the click path.
    CHECK(startJs.find("loginForm()") <
          startJs.find("target.click()"));
    cfg.loginSelector = "#signin-form";
    CHECK(buildBrowserActionJs("state", cfg)
              .find("#signin-form") != std::string::npos);
    cfg.loginSelector.clear();

    // Poll cadence: normal 1s, login wait stretched and floored.
    CHECK(browserPollIntervalSeconds(cfg, false) == 1);
    CHECK(browserPollIntervalSeconds(cfg, true) == 10);
    cfg.loginPollSeconds = 1;  // config cannot defeat the floor
    CHECK(browserPollIntervalSeconds(cfg, true) == 5);
    cfg.loginPollSeconds = 999;
    CHECK(browserPollIntervalSeconds(cfg, true) == 60);
    cfg.pollSeconds = 0;
    CHECK(browserPollIntervalSeconds(cfg, false) == 1);

    // Page-state parsing from the probe script's JSON string.
    BrowserPageState page;
    CHECK(parseBrowserPageState(
        "{\"ok\":true,\"detail\":\"clicked:start\",\"loginLikely\":false,"
        "\"inCall\":true,\"mutedKnown\":true,\"muted\":true,"
        "\"caption\":\"hello\",\"title\":\"Muse\","
        "\"url\":\"https://muse.ai/\"}",
        page));
    CHECK(page.ok && page.inCall && page.muted && !page.loginLikely);
    CHECK(page.caption == "hello");
    CHECK(!parseBrowserPageState("not json", page));

    // Status summary wording used on dashboard/panel.
    BrowserStatus st;
    st.error = "BROWSER NOT REACHABLE";
    CHECK(st.summary().rfind("ERROR", 0) == 0);
    st = BrowserStatus{};
    st.connected = true;
    st.loginLikely = true;
    CHECK(st.summary() == "LOGIN WAIT IN BROWSER");
    st.loginLikely = false;
    st.inCall = true;
    st.mutedKnown = true;
    st.muted = true;
    CHECK(st.summary() == "IN CALL (MUTED)");

    // Browser config keys round-trip through loadConfig.
    const char* path = "kleia_test_browser.cfg";
    {
        FILE* f = std::fopen(path, "w");
        std::fputs(
            "adapter = browser\n"
            "browser_debug_port = 9444\n"
            "browser_auto_launch = false\n"
            "browser_max_launch_attempts = 3\n"
            "browser_relaunch_cooldown_seconds = 45\n"
            "browser_ptt_mode = none\n"
            "browser_start_muted = false\n"
            "browser_start_selector = #vs\n"
            "browser_mute_patterns = mute,消音\n"
            "browser_poll_seconds = 2\n"
            "browser_login_poll_seconds = 15\n"
            "browser_login_selector = #signin\n"
            "browser_kind = chromium\n"
            "browser_executable = /opt/chromium/chromium\n"
            "browser_extra_args = --use-gl=egl --mute-audio\n"
            "desktop_settings_window = false\n",
            f);
        std::fclose(f);
    }
    Config loaded;
    std::string err;
    CHECK(loadConfig(path, loaded, err));
    CHECK(loaded.adapter == "browser");
    CHECK(loaded.browser.debugPort == 9444);
    CHECK(!loaded.browser.autoLaunch);
    CHECK(loaded.browser.maxLaunchAttempts == 3);
    CHECK(loaded.browser.relaunchCooldownSeconds == 45);
    CHECK(loaded.browser.pttMode == "none");
    CHECK(!loaded.browser.startMuted);
    CHECK(loaded.browser.startSelector == "#vs");
    CHECK(loaded.browser.pollSeconds == 2);
    CHECK(loaded.browser.loginPollSeconds == 15);
    CHECK(loaded.browser.loginSelector == "#signin");
    CHECK(loaded.browser.url == "https://muse.ai");
    CHECK(loaded.browser.kind == "chromium");
    CHECK(loaded.browser.executable == "/opt/chromium/chromium");
    CHECK(loaded.browser.extraArgs == "--use-gl=egl --mute-audio");
    CHECK(!loaded.desktopSettingsWindow);
    CHECK(defaultConfig().desktopSettingsWindow);
    std::remove(path);

    // Dashboard reflects browser adapter + status as a visual change.
    DashboardPanel dash;
    DashboardView v;
    CHECK(dash.render(v));
    v.adapter = "browser";
    v.browserStatus = "CONNECTED - READY";
    CHECK(dash.render(v));
    CHECK(!dash.render(v));
    v.browserStatus = "IN CALL";
    CHECK(dash.render(v));
    // a9: login-wait guidance replaces the hotkey lines.
    v.browserStatus = "LOGIN WAIT IN BROWSER";
    v.browserLoginWait = true;
    CHECK(dash.render(v));
    CHECK(!dash.render(v));
    // a10: browser-kind selector + running browser are visual.
    v.browserLoginWait = false;
    v.browserKind = "chromium";
    v.browserRunning = "CHROMIUM";
    CHECK(dash.render(v));
    CHECK(!dash.render(v));
    for (DashboardButton b :
         {DashboardButton::BrowserAuto, DashboardButton::BrowserChromium,
          DashboardButton::BrowserChrome, DashboardButton::BrowserEdge}) {
        Panel::Rect r = DashboardPanel::rectFor(b);
        CHECK(r.w > 0 && r.h > 0);
        CHECK(DashboardPanel::hitTest(r.x + r.w / 2, r.y + r.h / 2) == b);
    }

    // a11 recovery policy: backoff is capped, auto-relaunch obeys
    // the attempt cap and cooldown, manual relaunch always fires.
    CHECK(browserReconnectDelaySeconds(0) == 2);
    CHECK(browserReconnectDelaySeconds(1) == 4);
    CHECK(browserReconnectDelaySeconds(2) == 8);
    CHECK(browserReconnectDelaySeconds(3) == 15);
    CHECK(browserReconnectDelaySeconds(4) == 30);
    CHECK(browserReconnectDelaySeconds(99) == 30);
    BrowserConfig rcfg;
    CHECK(browserShouldRelaunch(rcfg, false, 0, 0));
    CHECK(!browserShouldRelaunch(rcfg, false, 1, 5));   // cooldown
    CHECK(browserShouldRelaunch(rcfg, false, 1, 20));
    CHECK(!browserShouldRelaunch(rcfg, false, 5, 999));  // cap
    CHECK(browserShouldRelaunch(rcfg, true, 5, 0));      // manual
    rcfg.autoLaunch = false;
    CHECK(!browserShouldRelaunch(rcfg, false, 0, 999));
    CHECK(browserShouldRelaunch(rcfg, true, 0, 0));

    // DevToolsActivePort discovery (existing browser, real port).
    CHECK(parseDevToolsActivePort("9333\n/devtools/browser/abc\n") ==
          9333);
    CHECK(parseDevToolsActivePort("") == 0);
    CHECK(parseDevToolsActivePort("not-a-port\n") == 0);
    CHECK(parseDevToolsActivePort("99999\n") == 0);

    // a12: DevToolsActivePort second line = browser-level WS path,
    // used to bypass HTTP discovery when /json/* does not answer.
    CHECK(parseDevToolsActivePortPath(
              "9333\n/devtools/browser/abc-123\n") ==
          "/devtools/browser/abc-123");
    CHECK(parseDevToolsActivePortPath("9333\n") == "");
    CHECK(parseDevToolsActivePortPath("") == "");
    CHECK(parseDevToolsActivePortPath(
              "9333\nhttps://example.com/devtools/browser/x\n") == "");
    CHECK(parseDevToolsActivePortPath(
              "9333\n/devtools/browser/a b\n") == "");

    // a12 HTTP framing: a complete keep-alive response must be
    // recognised without waiting for the server to close (the
    // a11 client discarded it on recv timeout -> NO REPLY).
    {
        int status = 0;
        std::string body;
        std::string resp =
            "HTTP/1.1 200 OK\r\nContent-Type: application/json\r\n"
            "Content-Length: 2\r\n\r\n[]";
        CHECK(cdpHttpResponseComplete(resp));
        CHECK(parseCdpHttpResponse(resp, status, body));
        CHECK(status == 200 && body == "[]");
        // Incomplete body is not complete.
        CHECK(!cdpHttpResponseComplete(resp.substr(0, resp.size() - 1)));
        // Extra bytes after the body (keep-alive) are ignored.
        CHECK(parseCdpHttpResponse(resp + "HTTP/1.1 200 OK\r\n\r\n",
                                   status, body) &&
              body == "[]");
        // Chunked with terminator.
        std::string chunked =
            "HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n"
            "2\r\n[]\r\n0\r\n\r\n";
        CHECK(cdpHttpResponseComplete(chunked));
        CHECK(parseCdpHttpResponse(chunked, status, body) &&
              body == "[]");
        CHECK(!cdpHttpResponseComplete(
            chunked.substr(0, chunked.size() - 5)));
        // 404 from the inspect remote-debugging server parses too.
        CHECK(parseCdpHttpResponse(
                  "HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\n\r\n",
                  status, body) &&
              status == 404);
        CHECK(!cdpHttpResponseComplete(""));
        CHECK(!cdpHttpResponseComplete("HTTP/1.1 200 OK\r\n"));
    }

    // a12 tab guard helpers: only Muse or blank/NTP pages adopted.
    CHECK(isMusePageUrl("https://muse.ai/chat", "https://muse.ai"));
    CHECK(!isMusePageUrl("https://example.com/", "https://muse.ai"));
    CHECK(isBlankPageUrl("about:blank"));
    CHECK(isBlankPageUrl("edge://newtab/"));
    CHECK(isBlankPageUrl("chrome://newtab/"));
    CHECK(!isBlankPageUrl("https://muse.ai/"));

    // Recovery profile/port sidestep a profile held without a
    // debug port, without colliding with the normal pair.
    ResolvedBrowser rb;
    rb.kind = BrowserKind::Edge;
    rb.profileDir = "/tmp/kleia/browser-profile";
    rb.debugPort = 9333;
    CHECK(browserRecoveryProfileDir(rb) ==
          "/tmp/kleia/browser-profile-recovery");
    CHECK(browserRecoveryDebugPort(rb) == 9433);

    // RELAUNCH BROWSER button + recovery detail are visual.
    Panel::Rect rr =
        DashboardPanel::rectFor(DashboardButton::RelaunchBrowser);
    CHECK(rr.w > 0 && rr.h > 0);
    CHECK(DashboardPanel::hitTest(rr.x + rr.w / 2, rr.y + rr.h / 2) ==
          DashboardButton::RelaunchBrowser);
    v.browserStatus = "ERROR: PORT CLOSED";
    v.browserDetail = "PORT 9333 CLOSED: NO DEBUG PORT?";
    CHECK(dash.render(v));
    CHECK(!dash.render(v));
    v.browserDetail = "RECOVERY PROFILE: SIGN IN AGAIN";
    CHECK(dash.render(v));

    // a13 PTT mute gate: entering a call starts muted, talk hold
    // opens the mic, release mutes again, explicit mute wins, and
    // enforcement converges (with a retry cap) instead of leaving
    // the mic open when the call UI appears late.
    {
        MuteGate gate;
        CHECK(!gate.desiredKnown);
        gate.onEvent(AdapterEvent::ConversationStarted, true, true);
        CHECK(gate.desiredKnown && gate.desiredMuted);
        // Page just opened, mic still open: enforce mute.
        CHECK(muteGateAction(gate, true, true, false, 0) ==
              MuteAction::ClickMute);
        CHECK(muteGateAction(gate, true, true, true, 0) ==
              MuteAction::None);
        // Call UI not up yet: wait, do not click blindly.
        CHECK(muteGateAction(gate, false, false, false, 0) ==
              MuteAction::None);
        // Retry cap: readable-but-wrong state gets 3 attempts,
        // unverifiable state only 1 (no toggle-forever).
        CHECK(muteGateAction(gate, true, true, false, 3) ==
              MuteAction::None);
        CHECK(muteGateAction(gate, true, false, false, 0) ==
              MuteAction::ClickMute);
        CHECK(muteGateAction(gate, true, false, false, 1) ==
              MuteAction::None);
        gate.onEvent(AdapterEvent::TalkStarted, true, true);
        CHECK(gate.desiredKnown && !gate.desiredMuted);
        CHECK(muteGateAction(gate, true, true, true, 0) ==
              MuteAction::ClickUnmute);
        gate.onEvent(AdapterEvent::TalkStopped, true, true);
        CHECK(gate.desiredMuted);
        gate.onEvent(AdapterEvent::MuteOff, true, true);
        CHECK(!gate.desiredMuted);
        gate.onEvent(AdapterEvent::ConversationStopped, true, true);
        CHECK(!gate.desiredKnown);
        // Call started in the browser window: still starts muted
        // in PTT mode, untouched when startMuted is off.
        gate.onCallAppeared(true, true);
        CHECK(gate.desiredKnown && gate.desiredMuted);
        gate.onCallEnded();
        CHECK(!gate.desiredKnown);
        gate.onCallAppeared(true, false);
        CHECK(!gate.desiredKnown);
        // PTT mode off: talk events do not drive the gate, but
        // explicit mute still does.
        MuteGate gate2;
        gate2.onEvent(AdapterEvent::TalkStopped, false, true);
        CHECK(!gate2.desiredKnown);
        gate2.onEvent(AdapterEvent::MuteOn, false, true);
        CHECK(gate2.desiredKnown && gate2.desiredMuted);
    }

    // a13 probe JS: combined labels, toggle-state reading, button
    // diagnostics, and a settle wait after clicks so the reported
    // mute state is the post-click one.
    {
        BrowserConfig dc;
        std::string muteJs = buildBrowserActionJs("mute", dc);
        CHECK(muteJs.find("aria-pressed") != std::string::npos);
        CHECK(muteJs.find("buttonLabels") != std::string::npos);
        CHECK(muteJs.find("setTimeout") != std::string::npos);
        CHECK(muteJs.find("マイクをオフ") != std::string::npos);
        CHECK(muteJs.find("ミュートを解除") != std::string::npos);
        CHECK(dc.startMuted);
        BrowserPageState dp;
        CHECK(parseBrowserPageState(
            "{\"ok\":true,\"detail\":\"clicked:mute:x\","
            "\"inCall\":true,\"mutedKnown\":true,\"muted\":true,"
            "\"muteLabel\":\"mute\",\"unmuteLabel\":\"\","
            "\"endLabel\":\"end call\","
            "\"buttons\":\"mute | end call\"}",
            dp));
        CHECK(dp.muteLabel == "mute" && dp.endLabel == "end call");
        CHECK(dp.buttons == "mute | end call");
    }
}

static void testBrowserLaunch() {
    // Kind parsing / labels / inference from executable names.
    CHECK(parseBrowserKind("chromium") == BrowserKind::Chromium);
    CHECK(parseBrowserKind("Chrome") == BrowserKind::Chrome);
    CHECK(parseBrowserKind("edge") == BrowserKind::Edge);
    CHECK(parseBrowserKind("auto") == BrowserKind::Auto);
    CHECK(parseBrowserKind("nonsense") == BrowserKind::Auto);
    CHECK(toString(BrowserKind::Chromium) == "chromium");
    CHECK(browserKindLabel(BrowserKind::Edge) == "EDGE");
    CHECK(inferBrowserKind("C:\\Edge\\msedge.exe") ==
          BrowserKind::Edge);
    CHECK(inferBrowserKind("/usr/bin/chromium") ==
          BrowserKind::Chromium);
    CHECK(inferBrowserKind("/usr/bin/chromium-browser") ==
          BrowserKind::Chromium);
    CHECK(inferBrowserKind("google-chrome-stable") ==
          BrowserKind::Chrome);
    CHECK(inferBrowserKind("/opt/brave/brave") == BrowserKind::Custom);

    // Auto priority: Windows keeps the signed-in Edge profile first;
    // Linux/SteamOS prefers the system Chromium (standalone target).
    CHECK(browserKindPriority(true).front() == BrowserKind::Edge);
    CHECK(browserKindPriority(false).front() == BrowserKind::Chromium);
    CHECK(browserKindPriority(true).size() == 3);
    CHECK(browserKindPriority(false).size() == 3);

    // Per-kind CDP ports: Edge keeps the a8/a9 port so an already
    // running dedicated Edge is reused; other kinds never collide.
    BrowserConfig cfg;
    CHECK(browserDebugPort(cfg, BrowserKind::Edge) == 9333);
    CHECK(browserDebugPort(cfg, BrowserKind::Chrome) == 9334);
    CHECK(browserDebugPort(cfg, BrowserKind::Chromium) == 9335);
    CHECK(browserDebugPort(cfg, BrowserKind::Custom) == 9336);

    // Per-kind profiles; Edge keeps the a8/a9 directory (login
    // carries over), explicit profile_dir always wins.
    std::string edgeProfile = browserProfileDir(cfg, BrowserKind::Edge);
    std::string chromiumProfile =
        browserProfileDir(cfg, BrowserKind::Chromium);
    CHECK(edgeProfile.find("browser-profile") != std::string::npos);
    CHECK(edgeProfile.find("browser-profile-") == std::string::npos);
    CHECK(chromiumProfile.find("browser-profile-chromium") !=
          std::string::npos);
    CHECK(edgeProfile != chromiumProfile);
    cfg.profileDir = "/tmp/kleia-profile";
    CHECK(browserProfileDir(cfg, BrowserKind::Chromium) ==
          "/tmp/kleia-profile");
    cfg.profileDir.clear();

    // Explicit executable wins; kind inferred when auto, pinned
    // kind respected for profile/port otherwise.
    cfg.executable = "/usr/bin/chromium";
    ResolvedBrowser r = resolveBrowser(cfg);
    CHECK(r.kind == BrowserKind::Chromium);
    CHECK(r.executable == "/usr/bin/chromium");
    CHECK(r.debugPort == 9335);
    cfg.kind = "edge";
    r = resolveBrowser(cfg);
    CHECK(r.kind == BrowserKind::Edge);
    CHECK(r.debugPort == 9333);
    cfg.kind = "auto";
    cfg.executable.clear();
    cfg.browserPath = "/opt/brave/brave";  // legacy alias still works
    r = resolveBrowser(cfg);
    CHECK(r.kind == BrowserKind::Custom);
    CHECK(r.debugPort == 9336);
    cfg.browserPath.clear();

    // Launch args: loopback CDP, dedicated profile, extra args
    // before the URL, no automation flags.
    cfg.extraArgs = "--use-gl=egl  --mute-audio";
    ResolvedBrowser fake;
    fake.kind = BrowserKind::Chromium;
    fake.executable = "/usr/bin/chromium";
    fake.profileDir = "/tmp/kleia-profile-chromium";
    fake.debugPort = 9335;
    std::vector<std::string> args = browserLaunchArgs(cfg, fake);
    auto has = [&](const std::string& a) {
        for (const std::string& x : args)
            if (x == a) return true;
        return false;
    };
    CHECK(has("--remote-debugging-address=127.0.0.1"));
    CHECK(has("--remote-debugging-port=9335"));
    CHECK(has("--user-data-dir=/tmp/kleia-profile-chromium"));
    CHECK(has("--use-gl=egl"));
    CHECK(has("--mute-audio"));
    CHECK(!has("--enable-automation"));
    // a12: no URL argument. Passing it made every relaunch hand a
    // fresh muse.ai tab to the running browser (tabs piled up
    // while CDP was unreachable); the tab is opened once over CDP.
    CHECK(!has(cfg.url));

    // browser_kind persists through saveSettingsToConfig.
    const char* path = "kleia_test_browser_kind.cfg";
    Config c = defaultConfig();
    c.adapter = "browser";
    c.browser.kind = "chromium";
    CHECK(saveSettingsToConfig(path, c));
    Config loaded;
    std::string err;
    CHECK(loadConfig(path, loaded, err));
    CHECK(loaded.browser.kind == "chromium");
    std::remove(path);
}

static void testEmbeddedAdapter() {
    // ExecuteScript result unwrapping: the probe returns a JSON
    // string, ExecuteScript JSON-encodes it again.
    CHECK(unwrapExecuteScriptResult(
              "\"{\\\"ok\\\":true}\"") == "{\"ok\":true}");
    CHECK(unwrapExecuteScriptResult("null").empty());
    CHECK(unwrapExecuteScriptResult("").empty());
    CHECK(unwrapExecuteScriptResult("  {\"ok\":true}") ==
          "{\"ok\":true}");
    CHECK(unwrapExecuteScriptResult("\"pending\"") == "pending");
    CHECK(unwrapExecuteScriptResult("not json").empty());

    // The embedded wrapper must route the shared probe JS result
    // (a Promise after clicks) into window.__kleiaResult, since
    // ExecuteScript does not await promises.
    BrowserConfig bcfg;
    std::string js = buildEmbeddedActionJs("mute", bcfg);
    CHECK(js.find("window.__kleiaResult") != std::string::npos);
    CHECK(js.find("Promise.resolve") != std::string::npos);
    CHECK(js.find(buildBrowserActionJs("mute", bcfg)) !=
          std::string::npos);

    // Mic permission: only microphone (kind 1), only the Muse
    // origin, only when opted in. Everything else prompts.
    using EP = EmbeddedPermission;
    CHECK(embeddedPermissionDecision(1, "https://muse.ai/x",
                                     "https://muse.ai",
                                     "prompt") == EP::Default);
    CHECK(embeddedPermissionDecision(1, "https://muse.ai/x",
                                     "https://muse.ai",
                                     "allow") == EP::Allow);
    CHECK(embeddedPermissionDecision(1, "https://evil.example/",
                                     "https://muse.ai",
                                     "allow") == EP::Default);
    CHECK(embeddedPermissionDecision(2, "https://muse.ai/",
                                     "https://muse.ai",
                                     "allow") == EP::Default);
    CHECK(embeddedPermissionDecision(1, "https://muse.ai/",
                                     "https://muse.ai",
                                     "deny") == EP::Deny);

    // Config round-trip for embedded keys.
    const char* path = "kleia_test_embedded.cfg";
    {
        std::FILE* f = std::fopen(path, "w");
        std::fprintf(f,
                     "adapter = embedded\n"
                     "embedded_show_window = false\n"
                     "embedded_mic_permission = allow\n"
                     "embedded_profile_dir = D:\\kleia-profile\n");
        std::fclose(f);
    }
    Config cfg;
    std::string err;
    CHECK(loadConfig(path, cfg, err));
    CHECK(cfg.adapter == "embedded");
    CHECK(!cfg.embedded.showWindow);
    CHECK(cfg.embedded.micPermission == "allow");
    CHECK(cfg.embedded.profileDir == "D:\\kleia-profile");
    std::remove(path);

    // Dashboard offers EMBEDDED and hit-tests it.
    Panel::Rect r =
        DashboardPanel::rectFor(DashboardButton::AdapterEmbedded);
    CHECK(r.w > 0 && r.h > 0);
    CHECK(DashboardPanel::hitTest(r.x + r.w / 2, r.y + r.h / 2) ==
          DashboardButton::AdapterEmbedded);
    DashboardView v;
    v.adapter = "embedded";
    v.browserStatus = "CONNECTED - READY";
    DashboardPanel dash;
    CHECK(dash.render(v));
}

static void testUpdater() {
    // Version labels: alpha scheme compares numerically.
    CHECK(isNewerVersion("a14", "a15"));
    CHECK(isNewerVersion("a9", "a10"));
    CHECK(!isNewerVersion("a15", "a15"));
    CHECK(!isNewerVersion("a15", "a14"));
    CHECK(isNewerVersion("a14", "va15"));
    CHECK(isNewerVersion("1.2.3", "1.2.4"));
    CHECK(!isNewerVersion("a14", "banana"));
    CHECK(compareVersionLabels("a14", "a14") == 0);
    CHECK(compareVersionLabels("a14", "x") == 2);

    // Repo slug validation (also the URL injection guard).
    CHECK(validRepoSlug("owner/kleia-vr-overlay"));
    CHECK(validRepoSlug("Wolf-Warehouse/kleia.vr_overlay"));
    CHECK(!validRepoSlug(""));
    CHECK(!validRepoSlug("owner"));
    CHECK(!validRepoSlug("owner/repo/extra"));
    CHECK(!validRepoSlug("../etc"));
    CHECK(!validRepoSlug("owner/repo?x=1"));
    CHECK(githubLatestReleaseUrl("o/r") ==
          "https://api.github.com/repos/o/r/releases/latest");

    // SHA-256 known vectors.
    CHECK(sha256Hex((const uint8_t*)"", 0) ==
          "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
    CHECK(sha256Hex((const uint8_t*)"abc", 3) ==
          "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");

    // Hash extraction from notes / .sha256 files.
    std::string h1(64, 'a'), h2(64, 'b');
    CHECK(extractSha256FromText(h1 + "  kleia.zip\n", "kleia.zip") == h1);
    CHECK(extractSha256FromText("other.zip " + h2 + "\nkleia.zip " + h1,
                                "kleia.zip") == h1);
    CHECK(extractSha256FromText("SHA256: " + h2, "kleia.zip") == h2);
    CHECK(extractSha256FromText(h1 + "\n" + h2, "kleia.zip").empty());
    CHECK(extractSha256FromText("no hash here", "kleia.zip").empty());

    // GitHub latest-release JSON parsing.
    const std::string digest(64, 'c');
    std::string json =
        "{\"tag_name\":\"a15\",\"name\":\"a15\",\"draft\":false,"
        "\"prerelease\":true,"
        "\"html_url\":\"https://github.com/o/r/releases/tag/a15\","
        "\"body\":\"notes\","
        "\"assets\":["
        "{\"name\":\"kleia-vr-overlay-a15.zip\",\"size\":10,"
        "\"browser_download_url\":\"https://github.com/o/r/releases/"
        "download/a15/src.zip\"},"
        "{\"name\":\"kleia-vr-overlay-win64-a15.zip\",\"size\":12345,"
        "\"digest\":\"sha256:" + digest + "\","
        "\"browser_download_url\":\"https://github.com/o/r/releases/"
        "download/a15/kleia-vr-overlay-win64-a15.zip\"},"
        "{\"name\":\"kleia-vr-overlay-win64-a15.zip.sha256\",\"size\":90,"
        "\"browser_download_url\":\"https://github.com/o/r/releases/"
        "download/a15/x.sha256\"}]}";
    ReleaseInfo info;
    std::string err;
    CHECK(parseGitHubReleaseJson(json, "kleia-vr-overlay-win64-*.zip",
                                 info, err));
    CHECK(info.tag == "a15");
    CHECK(info.prerelease);
    CHECK(info.assetName == "kleia-vr-overlay-win64-a15.zip");
    CHECK(info.assetSize == 12345);
    CHECK(info.sha256 == digest);
    CHECK(info.checksumAssetName ==
          "kleia-vr-overlay-win64-a15.zip.sha256");
    // Body-hash fallback when no digest is published.
    std::string json2 = json;
    json2.replace(json2.find("\"digest\""), 8, "\"xigest\"");
    json2.replace(json2.find("\"notes\""), 7,
                  "\"SHA256 kleia-vr-overlay-win64-a15.zip " + h1 + "\"");
    CHECK(parseGitHubReleaseJson(json2, "kleia-vr-overlay-win64-*.zip",
                                 info, err));
    CHECK(info.sha256 == h1);
    // Draft / missing asset / API error / plain-http asset rejected.
    std::string draft = json;
    draft.replace(draft.find("\"draft\":false"), 14, "\"draft\":true ");
    CHECK(!parseGitHubReleaseJson(draft, "*.zip", info, err));
    CHECK(!parseGitHubReleaseJson(json, "nope-*.zip", info, err));
    CHECK(!parseGitHubReleaseJson(
        "{\"message\":\"API rate limit exceeded\"}", "*.zip", info, err));
    CHECK(err.find("rate limit") != std::string::npos);
    std::string http = json;
    size_t hp = http.find("https://github.com/o/r/releases/download/a15/k");
    http.replace(hp, 5, "http:");
    CHECK(!parseGitHubReleaseJson(http, "kleia-vr-overlay-win64-*.zip",
                                  info, err));

    // Release list: highest version wins, prereleases included
    // (/releases/latest would skip them).
    std::string listJson = "[" + json + "," +
        json.substr(0, json.find("\"assets\"")) +
        "\"assets\":[{\"name\":\"kleia-vr-overlay-win64-a17.zip\","
        "\"size\":1,\"browser_download_url\":"
        "\"https://github.com/o/r/releases/download/a17/x.zip\"}]}]";
    listJson.replace(listJson.rfind("\"tag_name\":\"a15\""),
                     16, "\"tag_name\":\"a17\"");
    CHECK(parseGitHubReleaseListJson(
        listJson, "kleia-vr-overlay-win64-*.zip", info, err));
    CHECK(info.tag == "a17");
    CHECK(!parseGitHubReleaseListJson("[]", "*.zip", info, err));
    CHECK(!parseGitHubReleaseListJson(
        "{\"message\":\"Not Found\"}", "*.zip", info, err));

    // Zip entry path safety.
    CHECK(isSafeZipEntryPath("kleia-vr-overlay-a15/kleia-vr-overlay.exe"));
    CHECK(!isSafeZipEntryPath("../evil.exe"));
    CHECK(!isSafeZipEntryPath("a/../../evil.exe"));
    CHECK(!isSafeZipEntryPath("/abs/evil.exe"));
    CHECK(!isSafeZipEntryPath("C:/evil.exe"));
    CHECK(!isSafeZipEntryPath("a\\..\\evil.exe"));
    CHECK(!isSafeZipEntryPath(""));

    // Build a small zip in memory: one stored entry, one deflated
    // entry (fixture generated with zlib raw deflate), wrapped in
    // a top-level folder like the real release zips.
    auto crc32 = [](const uint8_t* d, size_t n) {
        uint32_t crc = 0xFFFFFFFFu;
        for (size_t i = 0; i < n; ++i) {
            crc ^= d[i];
            for (int k = 0; k < 8; ++k)
                crc = (crc & 1) ? (0xEDB88320u ^ (crc >> 1)) : (crc >> 1);
        }
        return crc ^ 0xFFFFFFFFu;
    };
    struct TestEntry {
        std::string name;
        uint16_t method;
        std::vector<uint8_t> comp;
        std::vector<uint8_t> raw;
    };
    auto writeZip = [&](const std::string& path,
                        const std::vector<TestEntry>& entries) {
        std::ofstream out(path, std::ios::binary);
        auto u16 = [&](uint16_t v) {
            char b[2] = {(char)(v & 255), (char)(v >> 8)};
            out.write(b, 2);
        };
        auto u32 = [&](uint32_t v) {
            char b[4] = {(char)(v & 255), (char)((v >> 8) & 255),
                         (char)((v >> 16) & 255), (char)(v >> 24)};
            out.write(b, 4);
        };
        std::vector<uint32_t> offsets;
        for (const TestEntry& e : entries) {
            offsets.push_back((uint32_t)out.tellp());
            u32(0x04034b50); u16(20); u16(0); u16(e.method);
            u16(0); u16(0);
            u32(crc32(e.raw.data(), e.raw.size()));
            u32((uint32_t)e.comp.size()); u32((uint32_t)e.raw.size());
            u16((uint16_t)e.name.size()); u16(0);
            out.write(e.name.data(), e.name.size());
            out.write((const char*)e.comp.data(), e.comp.size());
        }
        uint32_t cdStart = (uint32_t)out.tellp();
        for (size_t i = 0; i < entries.size(); ++i) {
            const TestEntry& e = entries[i];
            u32(0x02014b50); u16(20); u16(20); u16(0); u16(e.method);
            u16(0); u16(0);
            u32(crc32(e.raw.data(), e.raw.size()));
            u32((uint32_t)e.comp.size()); u32((uint32_t)e.raw.size());
            u16((uint16_t)e.name.size()); u16(0); u16(0); u16(0); u16(0);
            u32(0); u32(offsets[i]);
            out.write(e.name.data(), e.name.size());
        }
        uint32_t cdSize = (uint32_t)out.tellp() - cdStart;
        u32(0x06054b50); u16(0); u16(0);
        u16((uint16_t)entries.size()); u16((uint16_t)entries.size());
        u32(cdSize); u32(cdStart); u16(0);
    };
    // Deflate fixture: raw deflate of
    // ("Kleia update payload. " * 40) + bytes 0..255 (1136 bytes).
    static const uint8_t deflated[] = {
        243,206,73,205,76,84,40,45,72,73,44,73,85,40,72,172,204,201,79,
        76,209,83,240,30,21,29,21,29,21,165,129,40,3,35,19,51,11,43,27,
        59,7,39,23,55,15,47,31,191,128,160,144,176,136,168,152,184,132,
        164,148,180,140,172,156,188,130,162,146,178,138,170,154,186,134,
        166,150,182,142,174,158,190,129,161,145,177,137,169,153,185,133,
        165,149,181,141,173,157,189,131,163,147,179,139,171,155,187,135,
        167,151,183,143,175,159,127,64,96,80,112,72,104,88,120,68,100,
        84,116,76,108,92,124,66,98,82,114,74,106,90,122,70,102,86,118,
        78,110,94,126,65,97,81,113,73,105,89,121,69,101,85,117,77,109,
        93,125,67,99,83,115,75,107,91,123,71,103,87,119,79,111,95,255,
        132,137,147,38,79,153,58,109,250,140,153,179,102,207,153,59,111,
        254,130,133,139,22,47,89,186,108,249,138,149,171,86,175,89,187,
        110,253,134,141,155,54,111,217,186,109,251,142,157,187,118,239,
        217,187,111,255,129,131,135,14,31,57,122,236,248,137,147,167,78,
        159,57,123,238,252,133,139,151,46,95,185,122,237,250,141,155,183,
        110,223,185,123,239,254,131,135,143,30,63,121,250,236,249,139,
        151,175,94,191,121,251,238,253,135,143,159,62,127,249,250,237,
        251,143,159,191,126,255,249,251,239,63,0};
    std::vector<uint8_t> payloadRaw;
    for (int i = 0; i < 40; ++i) {
        const char* phrase = "Kleia update payload. ";
        payloadRaw.insert(payloadRaw.end(), phrase, phrase + 22);
    }
    for (int i = 0; i < 256; ++i) payloadRaw.push_back((uint8_t)i);
    std::string exeText = "fake exe a15";
    std::vector<TestEntry> entries = {
        {"kleia-vr-overlay-a15/kleia-vr-overlay.exe", 0,
         std::vector<uint8_t>(exeText.begin(), exeText.end()),
         std::vector<uint8_t>(exeText.begin(), exeText.end())},
        {"kleia-vr-overlay-a15/data.bin", 8,
         std::vector<uint8_t>(deflated, deflated + sizeof(deflated)),
         payloadRaw},
    };
    namespace fs = std::filesystem;
    std::error_code ec;
    fs::remove_all("kleia_test_update", ec);
    fs::create_directories("kleia_test_update");
    writeZip("kleia_test_update/pkg.zip", entries);
    std::string root;
    CHECK(extractZipToStaging("kleia_test_update/pkg.zip",
                              "kleia_test_update/stage", root, err));
    CHECK(root == "kleia_test_update/stage/kleia-vr-overlay-a15");
    {
        std::ifstream in(root + "/data.bin", std::ios::binary);
        std::vector<uint8_t> got((std::istreambuf_iterator<char>(in)),
                                 std::istreambuf_iterator<char>());
        CHECK(got == payloadRaw);
    }
    // Traversal entry is rejected before anything is written.
    std::vector<TestEntry> evil = {
        {"../evil.txt", 0, {'x'}, {'x'}}};
    writeZip("kleia_test_update/evil.zip", evil);
    CHECK(!extractZipToStaging("kleia_test_update/evil.zip",
                               "kleia_test_update/evil-stage", root, err));
    CHECK(!fs::exists("kleia_test_update/evil.txt"));

    // Apply: files land in the install dir, kleia.cfg survives.
    fs::create_directories("kleia_test_update/install");
    {
        std::ofstream cfg("kleia_test_update/install/kleia.cfg");
        cfg << "adapter = embedded\n";
        std::ofstream old("kleia_test_update/install/kleia-vr-overlay.exe");
        old << "fake exe a14";
        std::ofstream stagedCfg(root + "/kleia.cfg");
        stagedCfg << "adapter = logging\n";
    }
    CHECK(applyStagedUpdate("kleia_test_update/install", root, err));
    {
        std::ifstream in("kleia_test_update/install/kleia-vr-overlay.exe");
        std::string got((std::istreambuf_iterator<char>(in)),
                        std::istreambuf_iterator<char>());
        CHECK(got == exeText);
        std::ifstream cfg("kleia_test_update/install/kleia.cfg");
        std::string cfgText((std::istreambuf_iterator<char>(cfg)),
                            std::istreambuf_iterator<char>());
        CHECK(cfgText == "adapter = embedded\n");
        CHECK(fs::exists("kleia_test_update/install/data.bin"));
    }
    fs::remove_all("kleia_test_update", ec);

    // Config round-trip + disabled-by-default manager.
    const char* path = "kleia_test_update.cfg";
    {
        std::FILE* f = std::fopen(path, "w");
        std::fprintf(f,
                     "update_repo = owner/kleia-vr-overlay\n"
                     "update_check_on_start = false\n"
                     "update_auto_download = true\n");
        std::fclose(f);
    }
    Config cfg;
    CHECK(loadConfig(path, cfg, err));
    CHECK(cfg.update.repo == "owner/kleia-vr-overlay");
    CHECK(!cfg.update.checkOnStart);
    CHECK(cfg.update.autoDownload);
    std::remove(path);
    Config def = defaultConfig();
    CHECK(def.update.repo == "Namekotuki/SteamVR_voice_interface_for_muse");
    UpdateManager mgr;
    UpdateConfig off;
    off.repo = "";
    mgr.init(off, "a16", ".");
    CHECK(!mgr.enabled());
    CHECK(mgr.status().state == UpdateState::Disabled);
    CHECK(mgr.buttonLabel() == "UPDATE OFF");
    std::string pressErr;
    CHECK(!mgr.pressButton(pressErr));
    UpdateConfig on;
    on.repo = "owner/kleia-vr-overlay";
    mgr.init(on, "a16", ".");
    CHECK(mgr.enabled());
    CHECK(mgr.status().state == UpdateState::Idle);
    CHECK(mgr.buttonLabel() == "CHECK UPDATE");

    // Dashboard UPDATE button hit-tests and renders.
    Panel::Rect r = DashboardPanel::rectFor(DashboardButton::UpdateAction);
    CHECK(r.w > 0 && r.h > 0);
    CHECK(DashboardPanel::hitTest(r.x + r.w / 2, r.y + r.h / 2) ==
          DashboardButton::UpdateAction);
    DashboardView v;
    v.updateStatus = "UPDATE: a16 AVAILABLE (NOW a15)";
    v.updateButtonLabel = "DOWNLOAD";
    v.updateAttention = true;
    DashboardPanel dash;
    CHECK(dash.render(v));
}


static void testNamingMigration() {
    // a18: user-visible names follow the project name; the
    // SteamVR app_key stays (bindings/auto-launch are keyed by it).
    CHECK(std::string(appBaseName()) ==
          "steamvr-voice-interface-for-muse");
    CHECK(std::string(configFileName()) ==
          "steamvr-voice-interface-for-muse.cfg");
    CHECK(std::string(defaultAssetPattern()) ==
          "steamvr-voice-interface-for-muse-win64-*.zip");
    CHECK(std::string(steamVrAppKey()) == "com.kleia.vr-overlay");
    CHECK(std::string(manifestRelPath(false)) ==
          "assets/steamvr-voice-interface-for-muse.vrmanifest");
    CHECK(std::string(manifestRelPath(true)) ==
          "assets/steamvr-voice-interface-for-muse-legacy.vrmanifest");

    // Legacy exe forwarding decision.
    CHECK(shouldForwardLegacyExe(legacyExeFileName(), true));
    CHECK(!shouldForwardLegacyExe(legacyExeFileName(), false));
    CHECK(!shouldForwardLegacyExe(exeFileName(), true));
    std::string upper = legacyExeFileName();
    for (char& c : upper) c = (char)std::toupper((unsigned char)c);
    CHECK(shouldForwardLegacyExe(upper, true));

    namespace fs = std::filesystem;
    std::error_code ec;
    const std::string base = "kleia_test_naming";
    fs::remove_all(base, ec);
    auto writeFile = [](const std::string& path, const std::string& text) {
        fs::create_directories(fs::path(path).parent_path());
        std::ofstream out(path);
        out << text;
    };
    auto readFile = [](const std::string& path) {
        std::ifstream in(path);
        return std::string((std::istreambuf_iterator<char>(in)),
                           std::istreambuf_iterator<char>());
    };

    // No config anywhere: new name next to the exe.
    fs::create_directories(base + "/exe");
    fs::create_directories(base + "/cwd");
    ResolvedConfigPath r =
        resolveConfigPath(base + "/exe", base + "/cwd");
    CHECK(r.path == base + "/exe/" + configFileName());
    CHECK(r.migratedFrom.empty());

    // Legacy config next to the exe: copied to the new name,
    // legacy file kept, content preserved.
    writeFile(base + "/exe/kleia.cfg", "adapter = embedded\n");
    r = resolveConfigPath(base + "/exe", base + "/cwd");
    CHECK(r.path == base + "/exe/" + configFileName());
    CHECK(r.migratedFrom == base + "/exe/kleia.cfg");
    CHECK(readFile(r.path) == "adapter = embedded\n");
    CHECK(fs::exists(base + "/exe/kleia.cfg"));

    // New config present: it wins, no re-migration over it.
    writeFile(base + "/exe/" + configFileName(), "adapter = browser\n");
    r = resolveConfigPath(base + "/exe", base + "/cwd");
    CHECK(r.path == base + "/exe/" + configFileName());
    CHECK(r.migratedFrom.empty());
    CHECK(readFile(r.path) == "adapter = browser\n");

    // Legacy config only in the CWD: migrated there.
    fs::remove_all(base + "/exe", ec);
    fs::create_directories(base + "/exe");
    writeFile(base + "/cwd/kleia.cfg", "hand = right\n");
    r = resolveConfigPath(base + "/exe", base + "/cwd");
    CHECK(r.path == base + "/cwd/" + configFileName());
    CHECK(readFile(r.path) == "hand = right\n");

    // Profile folder migration: legacy tree moves wholesale.
    writeFile(base + "/legacy/browser-profile/Cookies", "login");
    std::string used = migrateAppDataBaseDir(base + "/newdata",
                                             base + "/legacy");
    CHECK(used == base + "/newdata");
    CHECK(readFile(base + "/newdata/browser-profile/Cookies") == "login");
    CHECK(!fs::exists(base + "/legacy"));

    // Non-empty new folder wins; legacy is left untouched.
    writeFile(base + "/legacy2/browser-profile/Cookies", "old");
    used = migrateAppDataBaseDir(base + "/newdata", base + "/legacy2");
    CHECK(used == base + "/newdata");
    CHECK(fs::exists(base + "/legacy2/browser-profile/Cookies"));

    // Empty new folder does not orphan the legacy profile.
    fs::create_directories(base + "/emptynew");
    used = migrateAppDataBaseDir(base + "/emptynew", base + "/legacy2");
    CHECK(used == base + "/emptynew");
    CHECK(readFile(base + "/emptynew/browser-profile/Cookies") == "old");

    // Neither exists: new path, nothing created.
    used = migrateAppDataBaseDir(base + "/fresh", base + "/missing");
    CHECK(used == base + "/fresh");
    CHECK(!fs::exists(base + "/fresh"));

    // Apply never overwrites either config name.
    writeFile(base + "/install/" + configFileName(), "adapter = embedded\n");
    writeFile(base + "/install/kleia.cfg", "adapter = hotkey\n");
    writeFile(base + "/staged/" + configFileName(), "adapter = logging\n");
    writeFile(base + "/staged/kleia.cfg", "adapter = logging\n");
    writeFile(base + "/staged/" + exeFileName(), "new exe");
    std::string err;
    CHECK(applyStagedUpdate(base + "/install", base + "/staged", err));
    CHECK(readFile(base + "/install/" + configFileName()) ==
          "adapter = embedded\n");
    CHECK(readFile(base + "/install/kleia.cfg") == "adapter = hotkey\n");
    CHECK(readFile(base + "/install/" + exeFileName()) == "new exe");
    fs::remove_all(base, ec);

    // Config: the old default asset pattern is upgraded, a
    // custom pattern is preserved, the default is the new name.
    CHECK(defaultConfig().update.assetPattern == defaultAssetPattern());
    const char* path = "kleia_test_naming.cfg";
    {
        std::FILE* f = std::fopen(path, "w");
        std::fprintf(f, "update_asset_pattern = %s\n",
                     legacyAssetPattern());
        std::fclose(f);
    }
    Config cfg;
    CHECK(loadConfig(path, cfg, err));
    CHECK(cfg.update.assetPattern == defaultAssetPattern());
    {
        std::FILE* f = std::fopen(path, "w");
        std::fputs("update_asset_pattern = my-*-win64.zip\n", f);
        std::fclose(f);
    }
    CHECK(loadConfig(path, cfg, err));
    CHECK(cfg.update.assetPattern == "my-*-win64.zip");
    std::remove(path);

    // Release parsing with both zips attached (legacy listed
    // first): every canonical/custom pattern that can see both
    // picks the new-name zip and its own .sha256 asset.
    auto assetJson = [](const std::string& name) {
        return std::string("{\"name\":\"") + name +
               "\",\"size\":10,\"browser_download_url\":"
               "\"https://github.com/o/r/releases/download/a18/" +
               name + "\"}";
    };
    std::string dual =
        "{\"tag_name\":\"a18\",\"draft\":false,\"prerelease\":true,"
        "\"body\":\"notes\",\"assets\":[" +
        assetJson("kleia-vr-overlay-win64-a18.zip") + "," +
        assetJson("kleia-vr-overlay-win64-a18.zip.sha256") + "," +
        assetJson("steamvr-voice-interface-for-muse-win64-a18.zip") +
        "," +
        assetJson(
            "steamvr-voice-interface-for-muse-win64-a18.zip.sha256") +
        "]}";
    ReleaseInfo info;
    for (const char* pattern :
         {defaultAssetPattern(), legacyAssetPattern(), "",
          "*-win64-*.zip"}) {
        CHECK(parseGitHubReleaseJson(dual, pattern, info, err));
        CHECK(info.assetName ==
              "steamvr-voice-interface-for-muse-win64-a18.zip");
        CHECK(info.checksumAssetName ==
              "steamvr-voice-interface-for-muse-win64-a18.zip.sha256");
    }
    // Legacy-only release still updates an a18 install, and a
    // custom pattern naming only the legacy zip is honoured.
    std::string legacyOnly =
        "{\"tag_name\":\"a18\",\"draft\":false,\"body\":\"\","
        "\"assets\":[" +
        assetJson("kleia-vr-overlay-win64-a18.zip") + "]}";
    CHECK(parseGitHubReleaseJson(legacyOnly, defaultAssetPattern(),
                                 info, err));
    CHECK(info.assetName == "kleia-vr-overlay-win64-a18.zip");
    CHECK(parseGitHubReleaseJson(dual, "kleia-*.zip", info, err));
    CHECK(info.assetName == "kleia-vr-overlay-win64-a18.zip");
    CHECK(info.checksumAssetName ==
          "kleia-vr-overlay-win64-a18.zip.sha256");
}

static void testBranding() {
    // a17: project name + connected-Muse display name.
    CHECK(std::string(appName()) ==
          "SteamVR Voice Interface for Muse");
    // Resolution: config > detected > "Muse"; "auto" = detect.
    CHECK(resolveMuseName("", "") == "Muse");
    CHECK(resolveMuseName("auto", "Kleia") == "Kleia");
    CHECK(resolveMuseName("", "Kleia") == "Kleia");
    CHECK(resolveMuseName("Nair", "Kleia") == "Nair");
    CHECK(resolveMuseName("  Kleia  ", "") == "Kleia");
    CHECK(resolveMuseName("", "Muse") == "Muse");
    CHECK(resolveMuseName("", "Sign in") == "Muse");
    CHECK(resolveMuseName("https://example.com", "") == "Muse");
    // Sanitizing / generic rejection.
    CHECK(sanitizeMuseName("  Kleia   the  Panther ") ==
          "Kleia the Panther");
    CHECK(sanitizeMuseName("").empty());
    CHECK(sanitizeMuseName(std::string(41, 'x')).empty());
    CHECK(isGenericMuseName("Muse"));
    CHECK(isGenericMuseName("Meta AI"));
    CHECK(!isGenericMuseName("Kleia"));
    // Page-title extraction is conservative: chat titles are not
    // assistant names.
    CHECK(museNameFromPageTitle("Kleia | Muse") == "Kleia");
    CHECK(museNameFromPageTitle("Chat with Kleia - Muse") ==
          "Kleia");
    CHECK(museNameFromPageTitle("Talk to Kleia") == "Kleia");
    CHECK(museNameFromPageTitle("Muse").empty());
    CHECK(museNameFromPageTitle("Weekly shopping list | Muse")
              .empty());
    CHECK(museNameFromPageTitle("Sign in | Muse").empty());
    // ASCII reduction for the bitmap-font panels.
    CHECK(asciiDisplayName("Kleia") == "KLEIA");
    CHECK(asciiDisplayName("Muse") == "MUSE");
    CHECK(asciiDisplayName("\xe3\x82\xaf\xe3\x83\xac\xe3\x82\xa4\xe3\x82\xa2") ==
          "MUSE");  // Japanese-only name: panel fallback
    CHECK(asciiDisplayName("Kleia (Panther)") == "KLEIA PANTHER");
    // Probe JS carries name detection + selector, and the page
    // state parser reads the result back.
    BrowserConfig bc;
    bc.nameSelector = "#muse-name";
    std::string js = buildBrowserActionJs("state", bc);
    CHECK(js.find("#muse-name") != std::string::npos);
    CHECK(js.find("museName") != std::string::npos);
    CHECK(js.find("talk to") != std::string::npos);
    bc.detectName = false;
    CHECK(buildBrowserActionJs("state", bc)
              .find("detectName:false") != std::string::npos);
    BrowserPageState page;
    CHECK(parseBrowserPageState(
        "{\"ok\":true,\"museName\":\"Kleia\","
        "\"museNameSource\":\"talk-to\"}",
        page));
    CHECK(page.museName == "Kleia");
    CHECK(page.museNameSource == "talk-to");
    // Config keys round-trip.
    const char* path = "kleia_test_branding.cfg";
    {
        FILE* f = std::fopen(path, "w");
        std::fputs("display_name = Kleia\n"
                   "browser_name_selector = #who\n"
                   "browser_detect_name = false\n",
                   f);
        std::fclose(f);
    }
    Config cfg;
    std::string err;
    CHECK(loadConfig(path, cfg, err));
    CHECK(cfg.displayName == "Kleia");
    CHECK(cfg.browser.nameSelector == "#who");
    CHECK(!cfg.browser.detectName);
    CHECK(defaultConfig().displayName.empty());
    CHECK(defaultConfig().browser.detectName);
    std::remove(path);
    // Panel/dashboard headings react to the name as a visual
    // change (frame gate), and identical views do not re-render.
    Panel panel;
    PanelView pv;
    CHECK(panel.render(pv));
    pv.museName = "KLEIA";
    CHECK(panel.render(pv));
    CHECK(!panel.render(pv));
    DashboardPanel dash;
    DashboardView dv;
    CHECK(dash.render(dv));
    dv.museName = "KLEIA";
    CHECK(dash.render(dv));
    CHECK(!dash.render(dv));
}

int main() {
    testStateMachine();
    testHotkeyParsing();
    testConfigDefaults();
    testPanelHitTestAndRender();
    testHoverAndFrameGate();
    testAdapters();
    testPlacementMath();
    testGrabDragSetsWristOffset();
    testOffsetPersistence();
    testDashboardPanel();
    testSettingsPersistence();
    testLegacyInput();
    testBrowserAdapter();
    testBrowserLaunch();
    testEmbeddedAdapter();
    testUpdater();
    testNamingMigration();
    testBranding();
    std::printf("[steamvr_voice_interface_for_muse_tests] %d checks, %d failures\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
