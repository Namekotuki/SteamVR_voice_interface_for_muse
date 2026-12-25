// Headless unit tests for the platform-independent core.
// No test framework dependency: plain asserts with a summary + exit code.
#include <cctype>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
#include "muse_voice/adapter.hpp"
#include "muse_voice/avatar.hpp"
#include "muse_voice/branding.hpp"
#include "muse_voice/browser_adapter.hpp"
#include "muse_voice/browser_launch.hpp"
#include "muse_voice/chat_log.hpp"
#include "muse_voice/color_space.hpp"
#include "muse_voice/config.hpp"
#include "muse_voice/json.hpp"
#include "muse_voice/log.hpp"
#include "muse_voice/dashboard.hpp"
#include "muse_voice/embedded_adapter.hpp"
#include "muse_voice/i18n.hpp"
#include "muse_voice/naming.hpp"
#include "muse_voice/panel.hpp"
#include "muse_voice/placement.hpp"
#include <cmath>
#include "muse_voice/state.hpp"
#include "muse_voice/updater.hpp"
#include "../src/jp_font.hpp"
#include <filesystem>
#include <fstream>

using namespace muse_voice;
static int failures = 0, checks = 0;
#define CHECK(cond)                                                     \
    do {                                                                \
        ++checks;                                                       \
        if (!(cond)) {                                                  \
            ++failures;                                                 \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        }                                                               \
    } while (0)

// b7: feed a baseline snapshot and absorb the settle
// window (three changed snapshots) so a test starts from
// the steady state where new messages pop.
static void settleChatBaseline(
    ChatLogPopups& pop, std::vector<ChatMessage> base,
    double now) {
    pop.update(base, now);
    for (int i = 0; i < 3; ++i) {
        auto snap = base;
        snap.push_back({"muse", "settle" + std::to_string(i)});
        pop.update(snap, now + 0.1 * (i + 1));
        base = snap;
    }
}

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

    // b1: no explicit mute operation; talk is the only gate.
    CHECK(s.apply(UiEvent::TalkPressed, out));
    CHECK(out == AdapterEvent::TalkStarted);
    CHECK(s.apply(UiEvent::TalkReleased, out));
    CHECK(out == AdapterEvent::TalkStopped);
    CHECK(!s.talkHeld());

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

static void testTalkToggleMode() {
    // a23: parsing / codes / default.
    CHECK(parseTalkMode("toggle") == TalkMode::Toggle);
    CHECK(parseTalkMode("hold") == TalkMode::Hold);
    CHECK(parseTalkMode("") == TalkMode::Hold);
    CHECK(parseTalkMode("banana") == TalkMode::Hold);
    CHECK(std::string(talkModeCode(TalkMode::Toggle)) == "toggle");
    CHECK(std::string(talkModeCode(TalkMode::Hold)) == "hold");
    CHECK(defaultConfig().talkMode == TalkMode::Hold);

    ConversationState s;
    AdapterEvent out;
    CHECK(s.talkMode() == TalkMode::Hold);
    CHECK(!s.setTalkMode(TalkMode::Hold, out));  // same: no-op
    CHECK(!s.setTalkMode(TalkMode::Toggle, out));
    CHECK(s.talkMode() == TalkMode::Toggle);

    // Press flips on, release is ignored, next press flips off.
    CHECK(s.apply(UiEvent::TalkPressed, out));
    CHECK(out == AdapterEvent::TalkStarted);
    CHECK(s.talkHeld() && s.conversationActive());
    CHECK(s.status() == Status::Listening);
    CHECK(!s.apply(UiEvent::TalkReleased, out));
    CHECK(s.talkHeld());
    CHECK(s.apply(UiEvent::TalkPressed, out));
    CHECK(out == AdapterEvent::TalkStopped);
    CHECK(!s.talkHeld());
    CHECK(s.status() == Status::InCall);
    CHECK(!s.apply(UiEvent::TalkReleased, out));

    // b1: toggling talk off closes the gate; the next press
    // opens it again (no separate mute latch in between).
    CHECK(s.apply(UiEvent::TalkPressed, out));
    CHECK(out == AdapterEvent::TalkStarted);
    CHECK(s.apply(UiEvent::TalkPressed, out));
    CHECK(out == AdapterEvent::TalkStopped);
    CHECK(!s.talkHeld());
    CHECK(s.apply(UiEvent::TalkPressed, out));
    CHECK(out == AdapterEvent::TalkStarted);

    // Switching toggle->hold while on closes the gate.
    CHECK(s.setTalkMode(TalkMode::Hold, out));
    CHECK(out == AdapterEvent::TalkStopped);
    CHECK(!s.talkHeld());
    // Switching hold->toggle while held keeps the gate open;
    // the next press closes it.
    CHECK(s.apply(UiEvent::TalkPressed, out));
    CHECK(!s.setTalkMode(TalkMode::Toggle, out));
    CHECK(s.talkHeld());
    CHECK(!s.apply(UiEvent::TalkReleased, out));
    CHECK(s.apply(UiEvent::TalkPressed, out));
    CHECK(out == AdapterEvent::TalkStopped);

    CHECK(s.talkMode() == TalkMode::Toggle);
    CHECK(s.conversationActive());

    // Config round-trip: talk_mode saves and reloads.
    const char* path = "muse_voice_test_talk_mode.cfg";
    std::remove(path);
    Config c = defaultConfig();
    c.talkMode = TalkMode::Toggle;
    CHECK(saveSettingsToConfig(path, c));
    Config loaded;
    std::string err;
    CHECK(loadConfig(path, loaded, err));
    CHECK(loaded.talkMode == TalkMode::Toggle);
    std::remove(path);
    {
        FILE* f = std::fopen(path, "w");
        std::fputs("talk_mode = toggle\n", f);
        std::fclose(f);
    }
    CHECK(loadConfig(path, loaded, err));
    CHECK(loaded.talkMode == TalkMode::Toggle);
    std::remove(path);

    // a39: centre line is state only, fixed vocabulary.
    CHECK(subtitleText(Language::Japanese, Status::Idle, false,
                       "MUSE") == "待機中");
    // a48: an open call alone is standby; thinking needs
    // positive page evidence.
    CHECK(subtitleText(Language::Japanese, Status::InCall, true,
                       "MUSE") == "待機中");
    CHECK(subtitleText(Language::Japanese, Status::InCall, true,
                       "MUSE", TalkMode::Hold, true) ==
          "MUSEが思考中");
    CHECK(subtitleText(Language::English, Status::InCall, true,
                       "MUSE", TalkMode::Hold, true) ==
          "MUSE IS THINKING");
    CHECK(subtitleText(Language::Japanese, Status::Listening, true,
                       "MUSE") == "あなたが発言中");
    CHECK(subtitleText(Language::Japanese, Status::Speaking, true,
                       "MUSE") == "MUSEが発言中");
    CHECK(subtitleText(Language::English, Status::Idle, false,
                       "MUSE") == "STANDBY");
    CHECK(subtitleText(Language::English, Status::Listening, true,
                       "MUSE") == "YOU ARE SPEAKING");
    // Talk mode no longer changes the centre wording.
    CHECK(subtitleText(Language::Japanese, Status::Idle, false,
                       "MUSE", TalkMode::Toggle) ==
          subtitleText(Language::Japanese, Status::Idle, false,
                       "MUSE", TalkMode::Hold));

    // a23: raised default wrist offset; a saved offset still wins.
    Config d = defaultConfig();
    CHECK(std::fabs(d.offsetY - 0.09f) < 1e-6f);
    CHECK(std::fabs(defaultWristOffset(d).position.y - 0.09f) < 1e-6f);
    {
        FILE* f = std::fopen(path, "w");
        std::fputs("wrist_offset_pos_x = 0.000000\n"
                   "wrist_offset_pos_y = 0.040000\n"
                   "wrist_offset_pos_z = 0.020000\n",
                   f);
        std::fclose(f);
    }
    CHECK(loadConfig(path, loaded, err));
    CHECK(loaded.hasSavedOffset);
    CHECK(std::fabs(loaded.savedOffset.position.y - 0.04f) < 1e-6f);
    std::remove(path);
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
    CHECK(loadConfig("/nonexistent/app.cfg", c, err));  // defaults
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
    const char* path = "muse_voice_test_explicit_adapter.cfg";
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
    CHECK(Panel::hitTest(t.first, t.second) == PanelButton::Talk);
    CHECK(Panel::hitTest(c.first, c.second) ==
          PanelButton::ToggleConversation);
    // a43: no mute button on the wrist panel; the talk button
    // widened into its old spot (right side hits Talk now).
    CHECK(Panel::hitTest(550, 304) == PanelButton::Talk);
    CHECK(Panel::talkRect().x + Panel::talkRect().w ==
          Panel::resetRect().x + Panel::resetRect().w);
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
    // a22: generic Muse mark, top-left -- amber dot above the
    // center dip and a teal "M" stroke on the left leg.
    auto panelPx = [&](int x, int y) {
        return p.data() + (y * Panel::kWidth + x) * 4;
    };
    const uint8_t* dot = panelPx(88, 61);
    CHECK(dot[0] > 200 && dot[1] > 130 && dot[1] < 220 && dot[2] < 100);
    const uint8_t* leg = panelPx(61, 100);
    CHECK(leg[0] < 100 && leg[1] > 170 && leg[2] > 150);

    // Different states render differently (status pill / talk button).
    Panel p2;
    PanelView idle;
    idle.subtitle = "HOLD TALK OR PRESS START";
    p2.render(idle);
    CHECK(std::memcmp(p.data(), p2.data(),
                      Panel::kWidth * Panel::kHeight * 4) != 0);

    // PNG writer produces a file with PNG magic.
    const char* path = "muse_voice_test_panel.png";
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
    // b8: hover highlights only on the persistent-GPU-texture
    // path. On the SetOverlayRaw fallback a hover change would
    // re-upload the whole surface and blink it (the dashboard
    // flicker on the standalone build, which had no GPU path).
    CHECK(hoverHighlightEnabled(true));
    CHECK(!hoverHighlightEnabled(false));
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
    v.status = Status::InCall;
    v.subtitle = "IN CALL";
    CHECK(p.render(v));
    CHECK(!p.render(v));
    // a4: corner version label is a visible change, then stable.
    v.version = "a4";
    CHECK(p.render(v));
    CHECK(!p.render(v));
    v.version = "a5";
    CHECK(p.render(v));

    // b8 dashboard flicker: with hover stripped (the Raw
    // fallback), laser touches produce identical pixels, so the
    // frame gate suppresses the re-upload that blinked the
    // whole settings screen. Unstripped, hover is a real change.
    DashboardPanel dash;
    DashboardView dv;
    CHECK(dash.render(dv));
    CHECK(!dash.render(dv));
    dv.hover = DashboardButton::TalkHold;
    DashboardView stripped = dv;
    if (!hoverHighlightEnabled(false))
        stripped.hover = DashboardButton::None;
    CHECK(!dash.render(stripped));  // hover-only: no upload
    CHECK(dash.render(dv));         // highlight drawn on GPU path
    CHECK(!dash.render(dv));

    // Hover suppression must never swallow a genuine content
    // change: with hover stripped (Raw fallback), a tab switch
    // and a settings toggle still change the pixels and present.
    DashboardPanel dash2;
    DashboardView dv2;
    dv2.hover = DashboardButton::TabBrowser;
    DashboardView strip2 = dv2;
    strip2.hover = DashboardButton::None;
    CHECK(dash2.render(strip2));
    strip2.tab = SettingsTab::Browser;
    CHECK(dash2.render(strip2));  // tab switch presents
    CHECK(!dash2.render(strip2));
    strip2.chatLogEnabled = !strip2.chatLogEnabled;
    // (chat toggle lives on the Chat Log tab; switch there too)
    strip2.tab = SettingsTab::ChatLog;
    CHECK(dash2.render(strip2));
    strip2.chatLogEnabled = !strip2.chatLogEnabled;
    CHECK(dash2.render(strip2));  // toggle presents
    CHECK(!dash2.render(strip2));

    // SurfacePresentGate: the frozen-dashboard guard. A failed
    // present latches a forced retry of the same pixels (the
    // frame gate alone would call them unchanged forever);
    // hidden surfaces never present, dirty or not; the show
    // transition forces a fresh copy even with no dirty flag.
    SurfacePresentGate gate;
    CHECK(!gate.due(false, true));
    CHECK(gate.due(true, true));
    CHECK(!gate.due(true, false));   // hidden: keep dirty, no work
    CHECK(!gate.due(false, false));
    gate.presented(false);           // SteamVR rejected the frame
    CHECK(gate.forcePresent);
    CHECK(gate.due(false, true));    // retry same pixels
    CHECK(!gate.due(false, false));  // ...but not while hidden
    gate.presented(true);
    CHECK(!gate.forcePresent);
    CHECK(!gate.due(false, true));
    gate.requestForce();             // surface shown again
    CHECK(gate.due(false, true));
    gate.presented(true);
    CHECK(!gate.due(false, true));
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
    const char* path = "muse_voice_test_offset.cfg";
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
        DashboardButton::ToggleConversation,
        DashboardButton::AdapterBrowser,     DashboardButton::AdapterEmbedded,
        DashboardButton::ToggleDesktopWindow,
        DashboardButton::FollowLeft,         DashboardButton::FollowRight,
        DashboardButton::FollowHmd,
        DashboardButton::PanelSizeDown,      DashboardButton::PanelSizeUp,
        DashboardButton::ResetPlacement,     DashboardButton::ToggleWristPanel,
        DashboardButton::ToggleAutoLaunch,
        DashboardButton::LanguageEnglish,    DashboardButton::LanguageJapanese,
        DashboardButton::TalkHold,           DashboardButton::TalkToggle,
        DashboardButton::ToggleChatLog,
        DashboardButton::ChatLogSecondsDown,
        DashboardButton::ChatLogSecondsUp,
        DashboardButton::ToggleChatKeepExpanded,
        DashboardButton::ChatFontSmall,
        DashboardButton::ChatFontMedium,
        DashboardButton::ChatFontLarge,
        DashboardButton::OpenBindingUi,
        DashboardButton::LaserPitchDown,
        DashboardButton::LaserPitchUp,
        DashboardButton::LaserYawDown,
        DashboardButton::LaserYawUp,
        DashboardButton::LaserAngleReset,
        // a47: panel position adjustment.
        DashboardButton::OffsetXDown, DashboardButton::OffsetXUp,
        DashboardButton::OffsetYDown, DashboardButton::OffsetYUp,
        DashboardButton::OffsetZDown, DashboardButton::OffsetZUp,
        DashboardButton::OffsetPitchDown,
        DashboardButton::OffsetPitchUp,
        DashboardButton::OffsetYawDown, DashboardButton::OffsetYawUp,
        DashboardButton::OffsetRollDown, DashboardButton::OffsetRollUp,
        DashboardButton::ChatPopupSmall,
        DashboardButton::ChatPopupMedium,
        DashboardButton::ChatPopupLarge,
        // a42/a47: tab bar + tab-specific actions.
        DashboardButton::TabCall, DashboardButton::TabDisplayInput,
        DashboardButton::TabChatLog, DashboardButton::TabBrowser,
        DashboardButton::TabOther, DashboardButton::OpenBrowserTab,
        DashboardButton::BrowserReload,
        DashboardButton::BrowserSeparateWindow,
        DashboardButton::OpenDesktopSettings,
        DashboardButton::OpenConfigFolder,
        DashboardButton::BrowserAuto,
        DashboardButton::BrowserChrome, DashboardButton::BrowserEdge,
        DashboardButton::RelaunchBrowser, DashboardButton::UpdateAction,
    };
    for (DashboardButton b : all) {
        // b7: lay out as Windows (embedded available) so
        // every offered button has a rect on any build host.
        DashboardPanel::HitContext baseCtx;
        baseCtx.embeddedAvailable = true;
        baseCtx.windowsBrowserKinds = true;
        Panel::Rect r = DashboardPanel::rectFor(b, baseCtx);
        CHECK(r.w > 0 && r.h > 0);
        CHECK(r.x >= 0 && r.y >= 0 &&
              r.x + r.w <= DashboardPanel::kWidth &&
              r.y + r.h <= DashboardPanel::kHeight);
        auto c = center(r);
        // a42: hit on its owning tab; tab-bar buttons hit
        // from every tab, other buttons never leak across tabs.
        DashboardPanel::HitContext ownCtx = baseCtx;
        ownCtx.tab = DashboardPanel::tabFor(b);
        CHECK(DashboardPanel::hitTest(c.first, c.second,
                                      ownCtx) == b);
        bool isTabButton = b >= DashboardButton::TabCall &&
                           b <= DashboardButton::TabOther;
        for (SettingsTab t :
             {SettingsTab::Call, SettingsTab::DisplayInput,
              SettingsTab::ChatLog, SettingsTab::Browser,
              SettingsTab::Other}) {
            DashboardPanel::HitContext tCtx = baseCtx;
            tCtx.tab = t;
            DashboardButton hit =
                DashboardPanel::hitTest(c.first, c.second, tCtx);
            bool isLanguageButton =
                b == DashboardButton::LanguageEnglish ||
                b == DashboardButton::LanguageJapanese;
            if (isTabButton || isLanguageButton)
                CHECK(hit == b);
            else if (t != DashboardPanel::tabFor(b))
                CHECK(hit != b);
        }
    }
    CHECK(DashboardPanel::hitTest(4, 4) == DashboardButton::None);
    CHECK(DashboardPanel::hitTest(-1, 100) == DashboardButton::None);
    CHECK(DashboardPanel::hitTest(700, 400) == DashboardButton::None);
    // a47: language + follow + laser + position live on
    // Display+Input; chat settings on Chat Log; browser page
    // area inside the canvas and below the tab bar.
    CHECK(DashboardPanel::tabFor(DashboardButton::LanguageEnglish) ==
          SettingsTab::DisplayInput);
    CHECK(DashboardPanel::tabFor(DashboardButton::FollowHmd) ==
          SettingsTab::DisplayInput);
    CHECK(DashboardPanel::tabFor(DashboardButton::OffsetXUp) ==
          SettingsTab::DisplayInput);
    CHECK(DashboardPanel::tabFor(DashboardButton::ToggleChatLog) ==
          SettingsTab::ChatLog);
    CHECK(DashboardPanel::tabFor(DashboardButton::ChatPopupLarge) ==
          SettingsTab::ChatLog);
    CHECK(DashboardPanel::tabFor(DashboardButton::ToggleAutoLaunch) ==
          SettingsTab::Other);
    CHECK(DashboardPanel::tabFor(
              DashboardButton::ToggleDesktopWindow) ==
          SettingsTab::Other);
    // Browser-kind row only with the external browser,
    // and only on Windows (Auto/Chrome/Edge; b12 removed
    // the row off Windows). Chromium/Firefox have no rect
    // and are never hit anywhere.
    {
        DashboardPanel::HitContext ctx;
        ctx.tab = SettingsTab::Call;
        ctx.browserKindVisible = true;
        ctx.windowsBrowserKinds = true;
        ctx.embeddedAvailable = true;
        for (DashboardButton b :
             {DashboardButton::BrowserAuto,
              DashboardButton::BrowserChrome,
              DashboardButton::BrowserEdge}) {
            Panel::Rect r = DashboardPanel::rectFor(b, ctx);
            CHECK(r.w > 0 && r.h > 0);
            CHECK(DashboardPanel::hitTest(
                      r.x + r.w / 2, r.y + r.h / 2, ctx) == b);
        }
        CHECK(DashboardPanel::rectFor(
                  DashboardButton::BrowserChromium, ctx)
                  .w == 0);
        CHECK(DashboardPanel::rectFor(
                  DashboardButton::BrowserFirefox, ctx)
                  .w == 0);
        // b12: off Windows there is no connection or
        // browser-kind choice at all (system Chromium is
        // the only connection): zero rects, never hit.
        // The desktop-settings toggle is Windows-only too.
        ctx.windowsBrowserKinds = false;
        ctx.embeddedAvailable = false;
        for (DashboardButton b :
             {DashboardButton::AdapterBrowser,
              DashboardButton::AdapterEmbedded,
              DashboardButton::BrowserAuto,
              DashboardButton::BrowserChromium,
              DashboardButton::BrowserChrome,
              DashboardButton::BrowserEdge,
              DashboardButton::BrowserFirefox,
              DashboardButton::ToggleDesktopWindow}) {
            Panel::Rect r = DashboardPanel::rectFor(b, ctx);
            CHECK(r.w == 0 && r.h == 0);
        }
        // Former kind-row pixels hit nothing on Call tab.
        CHECK(DashboardPanel::hitTest(100, 470, ctx) ==
              DashboardButton::None);
        CHECK(DashboardPanel::hitTest(250, 386, ctx) ==
              DashboardButton::None);
        ctx.tab = SettingsTab::Other;
        CHECK(DashboardPanel::hitTest(250, 290, ctx) ==
              DashboardButton::None);
    }
    // a47: Call tab has one wide call-state button (no mute
    // button); auto-start and desktop-settings are separate
    // Other-tab items.
    {
        Panel::Rect conv = DashboardPanel::rectFor(
            DashboardButton::ToggleConversation);
        CHECK(conv.w >= 400);
        Panel::Rect al = DashboardPanel::rectFor(
            DashboardButton::ToggleAutoLaunch);
        DashboardPanel::HitContext dwCtx;
        dwCtx.windowsBrowserKinds = true;
        Panel::Rect dw = DashboardPanel::rectFor(
            DashboardButton::ToggleDesktopWindow, dwCtx);
        CHECK(al.y + al.h <= dw.y);
    }
    {
        Panel::Rect br = DashboardPanel::browserRect();
        CHECK(br.x >= 0 && br.y > 148 && br.w > 0 && br.h > 0 &&
              br.x + br.w <= DashboardPanel::kWidth &&
              br.y + br.h <= DashboardPanel::kHeight);
    }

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
    // The two connection choices are wide, side by side
    // (where embedded exists).
    {
        DashboardPanel::HitContext ctx;
        ctx.embeddedAvailable = true;
        ctx.windowsBrowserKinds = true;
        Panel::Rect rb = DashboardPanel::rectFor(
            DashboardButton::AdapterBrowser, ctx);
        Panel::Rect re = DashboardPanel::rectFor(
            DashboardButton::AdapterEmbedded, ctx);
        CHECK(rb.w >= 200 && re.w >= 200 && rb.y == re.y &&
              rb.x + rb.w < re.x);
    }

    // Render + frame gate: identical view => no re-upload; a settings
    // change => new frame.
    DashboardPanel dash;
    DashboardView v;  // embedded selected by default (a19)
    CHECK(dash.render(v));
    CHECK(!dash.render(v));
    DashboardView v2 = v;
    v2.adapter = "browser";
    CHECK(dash.render(v2));
    DashboardView v3 = v2;
    v3.tab = SettingsTab::DisplayInput;
    CHECK(dash.render(v3));
    CHECK(!dash.render(v3));
    // a4: version label (footer + Other tab) is a visible change.
    DashboardView v4 = v3;
    v4.tab = SettingsTab::Call;
    v4.version = "a4";
    CHECK(dash.render(v4));
    CHECK(!dash.render(v4));
    DashboardView v5 = v4;
    v5.tab = SettingsTab::DisplayInput;
    CHECK(dash.render(v5));
    CHECK(!dash.render(v5));

    // Hover changes only on button change, with edge hysteresis.
    DashboardHoverTracker hover;
    DashboardPanel::HitContext hoverCtx;
    hoverCtx.windowsBrowserKinds = true;
    hoverCtx.embeddedAvailable = true;
    auto c = center(DashboardPanel::rectFor(
        DashboardButton::AdapterBrowser, hoverCtx));
    CHECK(hover.update(c.first, c.second, hoverCtx));
    CHECK(hover.button() == DashboardButton::AdapterBrowser);
    CHECK(!hover.update(c.first + 3, c.second + 2, hoverCtx));
    Panel::Rect r = DashboardPanel::rectFor(
        DashboardButton::AdapterBrowser, hoverCtx);
    CHECK(!hover.update(r.x + r.w + 3, c.second, hoverCtx));
    CHECK(hover.button() == DashboardButton::AdapterBrowser);
    CHECK(hover.update(700, 400));
    CHECK(hover.button() == DashboardButton::None);
    CHECK(!hover.clear());

    // a42: every tab renders, and switching tabs is a visual
    // change; the Browser placeholder differs from hosted.
    {
        DashboardPanel tabs;
        DashboardView tv;
        tv.language = Language::Japanese;
        tv.embeddedAvailable = true;  // hosted-page case
        for (SettingsTab t :
             {SettingsTab::Call, SettingsTab::DisplayInput,
              SettingsTab::ChatLog, SettingsTab::Browser,
              SettingsTab::Other}) {
            tv.tab = t;
            CHECK(tabs.render(tv));
            CHECK(!tabs.render(tv));
        }
        // a43/a47: Chat Log tab preview + font selector react
        // to the text size.
        tv.tab = SettingsTab::ChatLog;
        tv.chatLogFontSize = ChatLogFontSize::Small;
        CHECK(tabs.render(tv));
        tv.chatLogFontSize = ChatLogFontSize::Medium;
        CHECK(tabs.render(tv));
        tv.chatLogFontSize = ChatLogFontSize::Large;
        CHECK(tabs.render(tv));
        CHECK(!tabs.render(tv));
        tv.tab = SettingsTab::Browser;
        tv.browserHostedHere = true;
        CHECK(tabs.render(tv));
        tv.browserSeparateWindow = true;
        CHECK(tabs.render(tv));
    }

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
    // a43: default wrist-panel width is 0.20 m everywhere.
    CHECK(kPanelWidthDefault == 0.20f);
    CHECK(defaultConfig().panelWidthMeters == kPanelWidthDefault);
    CHECK(DashboardView().panelWidthMeters == kPanelWidthDefault);
}

static void testSettingsPersistence() {
    const char* path = "muse_voice_test_settings.cfg";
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
    c.followTarget = "right";
    c.panelWidthMeters = 0.44f;
    c.startVisible = false;
    CHECK(saveSettingsToConfig(path, c));
    Config loaded;
    std::string err;
    CHECK(loadConfig(path, loaded, err));
    CHECK(loaded.adapter == "hotkey");
    CHECK(loaded.hand == "right");
    CHECK(loaded.followTarget == "right");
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


static void testInputAndLaser() {
    // a47: action input only. Old input_mode /
    // button_input_mode / own_laser keys are ignored (never
    // break startup) and dropped on the next settings save.
    {
        const char* path = "muse_voice_test_legacy_keys.cfg";
        {
            FILE* f = std::fopen(path, "w");
            std::fputs("input_mode = legacy\n"
                       "button_input_mode = legacy\n"
                       "own_laser = false\n",
                       f);
            std::fclose(f);
        }
        Config loaded;
        std::string err;
        CHECK(loadConfig(path, loaded, err));
        CHECK(saveSettingsToConfig(path, loaded));
        std::string text;
        {
            FILE* f = std::fopen(path, "r");
            char buf[4096];
            size_t n = std::fread(buf, 1, sizeof(buf) - 1, f);
            buf[n] = 0;
            text = buf;
            std::fclose(f);
        }
        CHECK(text.find("input_mode") == std::string::npos);
        CHECK(text.find("own_laser") == std::string::npos);
        std::remove(path);
    }
    // a47: follow target (left/right/HMD) + old hand compat.
    {
        const char* path = "muse_voice_test_follow.cfg";
        Config loaded;
        std::string err;
        auto writeCfg = [&](const char* body) {
            FILE* f = std::fopen(path, "w");
            std::fputs(body, f);
            std::fclose(f);
        };
        writeCfg("hand = right\n");
        CHECK(loadConfig(path, loaded, err));
        CHECK(loaded.followTarget == "right");
        CHECK(loaded.hand == "right");
        writeCfg("hand = right\npanel_follow = hmd\n");
        CHECK(loadConfig(path, loaded, err));
        CHECK(loaded.followTarget == "hmd");
        CHECK(loaded.hand == "right");  // last hand kept
        writeCfg("hand = hmd\n");
        CHECK(loadConfig(path, loaded, err));
        CHECK(loaded.followTarget == "hmd");
        // Round trip: panel_follow saved, hand kept for
        // older builds.
        loaded.followTarget = "hmd";
        loaded.hand = "left";
        CHECK(saveSettingsToConfig(path, loaded));
        Config again;
        CHECK(loadConfig(path, again, err));
        CHECK(again.followTarget == "hmd");
        CHECK(again.hand == "left");
        std::remove(path);
        // Defaults: HMD offset is in front/below, tilted.
        Transform hmd = defaultHmdOffset();
        CHECK(hmd.position.z < -0.4f && hmd.position.y < 0.0f);
        auto e = panelOffsetEulerDegrees(hmd.rotation);
        CHECK(std::fabs(e.x + 20.0f) < 0.5f);  // pitch
        CHECK(defaultFollowOffset(defaultConfig(), "hmd").position.z ==
              hmd.position.z);
    }
    // a47: hand and HMD offsets persist separately.
    {
        const char* path = "muse_voice_test_offsets.cfg";
        std::remove(path);
        Transform wrist;
        wrist.position = {0.1f, 0.2f, 0.3f};
        Transform hmd;
        hmd.position = {0.0f, -0.18f, -0.55f};
        CHECK(saveOffsetToConfig(path, wrist, false));
        CHECK(saveOffsetToConfig(path, hmd, true));
        Config loaded;
        std::string err;
        CHECK(loadConfig(path, loaded, err));
        CHECK(loaded.hasSavedOffset);
        CHECK(std::fabs(loaded.savedOffset.position.x - 0.1f) <
              1e-4f);
        CHECK(loaded.hasSavedHmdOffset);
        CHECK(std::fabs(loaded.savedHmdOffset.position.z +
                        0.55f) < 1e-4f);
        std::remove(path);
    }
    // a47: panel position adjustment (1 cm / 2 deg steps,
    // +-1 m clamp, Euler display round trip).
    {
        Transform t;
        adjustPanelOffset(t, 0, 1);
        CHECK(std::fabs(t.position.x - 0.01f) < 1e-6f);
        adjustPanelOffset(t, 1, -1);
        CHECK(std::fabs(t.position.y + 0.01f) < 1e-6f);
        adjustPanelOffset(t, 2, 1);
        CHECK(std::fabs(t.position.z - 0.01f) < 1e-6f);
        for (int i = 0; i < 200; ++i) adjustPanelOffset(t, 0, 1);
        CHECK(t.position.x == kPanelOffsetMaxMeters);
        Transform r;
        adjustPanelOffset(r, 3, 1);  // pitch +2
        auto e = panelOffsetEulerDegrees(r.rotation);
        CHECK(std::fabs(e.x - 2.0f) < 0.1f);
        adjustPanelOffset(r, 4, -1);  // yaw -2
        e = panelOffsetEulerDegrees(r.rotation);
        CHECK(std::fabs(e.y + 2.0f) < 0.1f);  // yaw
        Transform roll;
        adjustPanelOffset(roll, 5, 1);
        e = panelOffsetEulerDegrees(roll.rotation);
        CHECK(std::fabs(e.z - 2.0f) < 0.1f);  // roll
        // Default wrist offset Euler: pitch -55.
        e = panelOffsetEulerDegrees(
            defaultFollowOffset(defaultConfig(), "left").rotation);
        CHECK(std::fabs(e.x + 55.0f) < 0.5f);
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


    // a40: own-laser ray hit gives panel uv + distance, and the
    // click gate ignores a press that started off-panel (held
    // for the game) while always reporting the release.
    {
        Transform panel;
        panel.position = {0, 0, -1};
        Transform pointer;
        RayPanelHit hit;
        CHECK(rayHitPanel(pointer, panel, 0.32f, 0.20f, 1.0f, hit));
        CHECK(std::fabs(hit.u - 0.5f) < 1e-4f);
        CHECK(std::fabs(hit.v - 0.5f) < 1e-4f);
        CHECK(std::fabs(hit.distance - 1.0f) < 1e-4f);
        // Pointer left of centre / above centre: u<0.5, v<0.5.
        Transform off;
        off.position = {-0.08f, 0.05f, 0};
        CHECK(rayHitPanel(off, panel, 0.32f, 0.20f, 1.0f, hit));
        CHECK(hit.u < 0.5f && hit.v < 0.5f);
        CHECK(!rayHitPanel(off, panel, 0.32f, 0.20f, 0.1f, hit));

        PointerClickGate gate;
        CHECK(!gate.update(true, false).pressed);
        CHECK(gate.update(true, true).pressed);    // press on panel
        CHECK(!gate.update(true, true).pressed);   // held
        CHECK(gate.update(false, false).released); // release off panel
        // Press starts off-panel, ray moves on while held: no click.
        CHECK(!gate.update(false, true).pressed);
        CHECK(!gate.update(true, true).pressed);
        CHECK(gate.update(true, false).released);
        // Next press on-panel clicks again.
        CHECK(gate.update(true, true).pressed);
        gate.reset();
        CHECK(gate.update(true, true).pressed);

        // Grab-only action: a grab press/release must never look
        // like a click (grip must not press panel buttons), and
        // releasing one input must not release the other.
        PointerActionGate pg;
        auto e1 = pg.update(true, false, true);   // grip press
        CHECK(e1.grabPressed && !e1.clickPressed);
        auto e2 = pg.update(true, true, true);    // trigger too
        CHECK(e2.clickPressed && !e2.grabPressed);
        auto e3 = pg.update(true, true, false);   // grip released
        CHECK(e3.grabReleased && !e3.clickReleased);
        auto e4 = pg.update(true, false, false);  // trigger released
        CHECK(e4.clickReleased && !e4.grabReleased);
        // Press starting off-panel stays inert for both.
        CHECK(!pg.update(false, false, true).grabPressed);
        CHECK(!pg.update(true, false, true).grabPressed);
        CHECK(pg.update(true, false, false).grabReleased);
        CHECK(pg.update(true, false, true).grabPressed);
    }


    // a41: laser angle defaults match SteamVR's laser (pitched
    // down 40 degrees from the controller axis), clamps, and
    // round-trips via settings. Pitch positive = ray up, yaw
    // positive = ray right.
    {
        Config c = defaultConfig();
        CHECK(c.laserPitchDegrees == kLaserPitchDefaultDegrees);
        CHECK(c.laserPitchDegrees == -40.0f);
        CHECK(c.laserYawDegrees == 0.0f);
        CHECK(clampLaserPitch(-100.0f) == kLaserPitchMinDegrees);
        CHECK(clampLaserPitch(100.0f) == kLaserPitchMaxDegrees);
        CHECK(clampLaserYaw(-100.0f) == kLaserYawMinDegrees);
        CHECK(clampLaserYaw(100.0f) == kLaserYawMaxDegrees);
        Transform pointer;  // identity: forward -Z
        Vec3 down = laserPointerPose(pointer, -40.0f, 0.0f)
                        .rotation.rotate({0, 0, -1});
        CHECK(down.y < -0.6f && down.z < -0.7f);  // pitched down
        Vec3 up = laserPointerPose(pointer, 20.0f, 0.0f)
                      .rotation.rotate({0, 0, -1});
        CHECK(up.y > 0.3f);
        Vec3 right = laserPointerPose(pointer, 0.0f, 20.0f)
                         .rotation.rotate({0, 0, -1});
        CHECK(right.x > 0.3f);
        Vec3 left = laserPointerPose(pointer, 0.0f, -20.0f)
                        .rotation.rotate({0, 0, -1});
        CHECK(left.x < -0.3f);
        c.laserPitchDegrees = -34.0f;
        c.laserYawDegrees = 6.0f;
        const char* path = "muse_voice_test_laser_angle.cfg";
        std::remove(path);
        CHECK(saveSettingsToConfig(path, c));
        Config loaded;
        std::string err;
        CHECK(loadConfig(path, loaded, err));
        CHECK(std::fabs(loaded.laserPitchDegrees + 34.0f) < 1e-4f);
        CHECK(std::fabs(loaded.laserYawDegrees - 6.0f) < 1e-4f);
        std::remove(path);
        // a41: talk mode selector is full-size now (it used to
        // be small buttons inside the bindings box).
        Panel::Rect th =
            DashboardPanel::rectFor(DashboardButton::TalkHold);
        Panel::Rect tt =
            DashboardPanel::rectFor(DashboardButton::TalkToggle);
        CHECK(th.w >= 200 && th.h >= 44 && tt.w >= 200 &&
              tt.h >= 44 && th.y == tt.y);
    }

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
    // redesign can be fixed from the config file without recompiling.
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
    // a46: getComputedStyle is used once, for chat-role
    // inference (bubble background / text-align), which
    // only runs inside state() while a call is up -- after
    // the login guard above has already returned. It must
    // not creep into the login/button paths.
    CHECK(stateJs.find("getComputedStyle(") ==
          stateJs.rfind("getComputedStyle("));
    CHECK(stateJs.find("getComputedStyle(") >
          stateJs.find("function chatRoleInfo"));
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
    const char* path = "muse_voice_test_browser.cfg";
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
#ifdef _WIN32
    // a47: leftover Windows chromium falls back to auto.
    CHECK(loaded.browser.kind == "auto");
#else
    CHECK(loaded.browser.kind == "chromium");
#endif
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
    {
        DashboardPanel::HitContext kindCtx;
        kindCtx.windowsBrowserKinds = true;
        kindCtx.embeddedAvailable = true;
        for (DashboardButton b :
             {DashboardButton::BrowserAuto,
              DashboardButton::BrowserChrome,
              DashboardButton::BrowserEdge}) {
            Panel::Rect r = DashboardPanel::rectFor(b, kindCtx);
            CHECK(r.w > 0 && r.h > 0);
            CHECK(DashboardPanel::hitTest(
                      r.x + r.w / 2, r.y + r.h / 2, kindCtx) == b);
        }
    }
    {
        // b12: no browser-kind slot off Windows at all;
        // Chromium/Firefox are never offered on Windows.
        DashboardPanel::HitContext ctx;
        ctx.windowsBrowserKinds = false;
        Panel::Rect r = DashboardPanel::rectFor(
            DashboardButton::BrowserChromium, ctx);
        CHECK(r.w == 0);
        ctx.windowsBrowserKinds = true;
        CHECK(DashboardPanel::rectFor(
                  DashboardButton::BrowserChromium, ctx)
                  .w == 0);
        CHECK(DashboardPanel::rectFor(
                  DashboardButton::BrowserFirefox, ctx)
                  .w == 0);
    }

    // a11 recovery policy: backoff is capped, auto-relaunch obeys
    // the attempt cap and cooldown, manual relaunch always fires.
    CHECK(browserReconnectDelaySeconds(0) == 2);
    CHECK(browserReconnectDelaySeconds(1) == 4);
    CHECK(browserReconnectDelaySeconds(2) == 8);
    CHECK(browserReconnectDelaySeconds(3) == 15);
    CHECK(browserReconnectDelaySeconds(4) == 30);
    CHECK(browserReconnectDelaySeconds(99) == 30);
    // External-browser page-error auto-reload + CDP-stuck
    // restart escalation (standalone timeout report: the
    // timeout display never returned to reconnecting).
    CHECK(browserPageAutoReloadMaxAttempts() == 3);
    CHECK(browserPageAutoReloadDelaySeconds(0) == 5.0);
    CHECK(browserPageAutoReloadDelaySeconds(1) == 10.0);
    CHECK(browserPageAutoReloadDelaySeconds(2) == 20.0);
    CHECK(browserPageAutoReloadDelaySeconds(99) == 20.0);
    CHECK(browserPageAutoReloadAllowed(0, false, false));
    CHECK(browserPageAutoReloadAllowed(2, false, false));
    CHECK(!browserPageAutoReloadAllowed(3, false, false));
    CHECK(!browserPageAutoReloadAllowed(0, true, false));
    CHECK(!browserPageAutoReloadAllowed(0, false, true));
    CHECK(!browserCdpStuckRestartDue(4, 60, 0));
    CHECK(!browserCdpStuckRestartDue(5, 24, 0));
    CHECK(browserCdpStuckRestartDue(5, 25, 0));
    CHECK(browserCdpStuckRestartDue(9, 90, 1));
    CHECK(!browserCdpStuckRestartDue(9, 90, 2));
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
    rb.profileDir = "/tmp/muse-voice/browser-profile";
    rb.debugPort = 9333;
    CHECK(browserRecoveryProfileDir(rb) ==
          "/tmp/muse-voice/browser-profile-recovery");
    CHECK(browserRecoveryDebugPort(rb) == 9433);

    // RELAUNCH BROWSER button + recovery detail are visual.
    Panel::Rect rr =
        DashboardPanel::rectFor(DashboardButton::RelaunchBrowser);
    CHECK(rr.w > 0 && rr.h > 0);
    CHECK(DashboardPanel::hitTest(rr.x + rr.w / 2, rr.y + rr.h / 2,
                                  SettingsTab::Browser) ==
          DashboardButton::RelaunchBrowser);
    v.browserStatus = "ERROR: PORT CLOSED";
    v.browserDetail = "PORT 9333 CLOSED: NO DEBUG PORT?";
    CHECK(dash.render(v));
    CHECK(!dash.render(v));
    v.browserDetail = "RECOVERY PROFILE: SIGN IN AGAIN";
    CHECK(dash.render(v));

    // a13 PTT mute gate: entering a call starts muted, talk hold
    // opens the mic, release mutes again, and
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
        // PTT mode off: talk events do not drive the gate.
        MuteGate gate2;
        gate2.onEvent(AdapterEvent::TalkStopped, false, true);
        CHECK(!gate2.desiredKnown);
        gate2.onEvent(AdapterEvent::TalkStarted, false, true);
        CHECK(!gate2.desiredKnown);
    }

    // Mic-gate state is log-only: the label still exists for
    // muse-voice.log transitions, but the settings detail
    // line must not show it (it read as debug text under the
    // Browser tab note). Actionable details pass through.
    {
        MuteGate gate;
        CHECK(std::string(micGateStateLabel(gate, true, true))
                  .empty());
        gate.onEvent(AdapterEvent::ConversationStarted, true,
                     true);
        CHECK(std::string(micGateStateLabel(gate, true, true)) ==
              "MIC MUTED (PTT GATE)");
        CHECK(std::string(micGateStateLabel(gate, true, false)) ==
              "MIC OPEN? MUTING...");
        CHECK(std::string(micGateStateLabel(gate, false, false)) ==
              "MIC OPEN? MUTING...");
        gate.onEvent(AdapterEvent::TalkStarted, true, true);
        CHECK(std::string(micGateStateLabel(gate, true, false)) ==
              "MIC OPEN (TALK)");
        CHECK(std::string(micGateStateLabel(gate, true, true)) ==
              "MIC MUTED? UNMUTING...");
        for (const char* label :
             {"MIC OPEN (TALK)", "MIC MUTED (PTT GATE)",
              "MIC OPEN? MUTING...", "MIC MUTED? UNMUTING..."}) {
            CHECK(isMicGateDebugDetail(label));
            CHECK(settingsDetailLine(label).empty());
        }
        // Connection / login / recovery guidance stays visible.
        for (const char* detail :
             {"CONNECTION LOST: RECONNECTING",
              "RECOVERY PROFILE: SIGN IN AGAIN",
              "PAGE TIMED OUT: AUTO RELOADING (1/3)",
              "PAGE TIMED OUT: RELOAD IN BROWSER TAB",
              "PORT 9333 CLOSED: NO DEBUG PORT?",
              "TAB CLOSED: RELAUNCH = NEW TAB",
              "SIGN IN IN THE EMBEDDED WINDOW",
              "EMBEDDED: LOADING PAGE...",
              "EMBEDDED WINDOW: SIGN IN IF ASKED", ""}) {
            CHECK(!isMicGateDebugDetail(detail));
            CHECK(settingsDetailLine(detail) == detail);
        }
        // The embedded normal-state label is debug text of
        // the same kind and is dropped from settings too.
        CHECK(settingsDetailLine("EMBEDDED (WEBVIEW2)").empty());
    }

    // a38 call gate: a start/end press is a desired state,
    // enforced with retries instead of one droppable click
    // (on device the end press did nothing when a script was
    // already in flight, and the app toggle had flipped).
    {
        CallGate cg;
        CHECK(callGateAction(cg, true, false) == CallAction::None);
        cg.want(false);  // end pressed while in call
        CHECK(callGateAction(cg, true, false) ==
              CallAction::ClickEnd);
        // Click dispatched but page still in call: retry.
        cg.attempts = 1;
        CHECK(callGateAction(cg, true, false) ==
              CallAction::ClickEnd);
        // Cap: give up instead of clicking forever.
        cg.attempts = 6;
        CHECK(callGateAction(cg, true, false) == CallAction::None);
        // Page reaches the desired state: gate clears, so a
        // later manual start in the window is not fought.
        cg.onPageState(false);
        CHECK(!cg.desiredKnown && cg.attempts == 0);
        CHECK(callGateAction(cg, true, false) == CallAction::None);
        cg.want(true);
        CHECK(callGateAction(cg, false, false) ==
              CallAction::ClickStart);
        // Never click on the sign-in page.
        CHECK(callGateAction(cg, false, true) == CallAction::None);
        cg.onPageState(true);
        CHECK(!cg.desiredKnown);
    }

    // a44: rapid start/end flip (a43 log). Start click
    // dispatched, user presses end before the call UI
    // appears; the start click's own result still reads
    // inCall=0. That stale matching reading must not clear
    // the end desire -- the call then opens and enforcement
    // must end it, instead of the UI showing "ended" over a
    // live call.
    {
        CallGate cg;
        cg.want(true);
        cg.noteDispatched(true);  // start click dispatched
        cg.want(false);           // user flips to end
        CHECK(cg.transitionGuard);
        CHECK(cg.transitionPending(false));
        cg.onPageState(false);    // stale pre-call reading
        CHECK(cg.desiredKnown && !cg.desiredInCall);
        CHECK(callGateAction(cg, false, false) ==
              CallAction::None);  // wait, do not click yet
        cg.onPageState(true);     // call actually opened
        CHECK(!cg.transitionGuard);
        CHECK(callGateAction(cg, true, false) ==
              CallAction::ClickEnd);
        cg.noteDispatched(false);
        cg.onPageState(false);    // ended for real
        CHECK(!cg.desiredKnown);
        CHECK(!cg.transitionPending(false));
    }
    // a44: mirror image (end click dispatched, flip to start).
    {
        CallGate cg;
        cg.want(false);
        cg.noteDispatched(false);
        cg.want(true);
        cg.onPageState(true);     // stale in-call reading
        CHECK(cg.desiredKnown && cg.desiredInCall);
        cg.onPageState(false);    // call actually ended
        CHECK(callGateAction(cg, false, false) ==
              CallAction::ClickStart);
        cg.noteDispatched(true);
        cg.onPageState(true);
        CHECK(!cg.desiredKnown);
    }
    // a44: opposite click found no button -> nothing lands,
    // guard lifts and a matching reading clears the gate.
    {
        CallGate cg;
        cg.want(true);
        cg.noteDispatched(true);
        cg.want(false);
        cg.noteNotFound(true);
        CHECK(!cg.transitionGuard);
        cg.onPageState(false);
        CHECK(!cg.desiredKnown);
    }
    // a44: guard expires if the opposite state never shows
    // (click evidently never landed); gate must not stick.
    {
        CallGate cg;
        cg.want(true);
        cg.noteDispatched(true);
        cg.want(false);
        for (int i = 0; i < 20 && cg.desiredKnown; ++i)
            cg.onPageState(false);
        CHECK(!cg.desiredKnown);
    }
    // a47: once inCall=1 is observed after a start click,
    // the start button is never re-clicked, even if a later
    // poll flickers back to inCall=0. The latch tolerates a
    // few false readings, then clears so a real end is not
    // fought forever; a fresh want() re-arms.
    {
        CallGate cg;
        cg.want(true);
        CHECK(callGateAction(cg, false, false) ==
              CallAction::ClickStart);
        cg.noteDispatched(true);
        cg.onPageState(true);  // inCall=1 observed
        CHECK(cg.startObservedInCall);
        CHECK(callGateAction(cg, false, false) ==
              CallAction::None);  // flicker: no re-click
        cg.onPageState(false);
        CHECK(callGateAction(cg, false, false) ==
              CallAction::None);
        for (int i = 0; i < 20 && cg.desiredKnown; ++i)
            cg.onPageState(false);
        CHECK(!cg.desiredKnown);
        cg.want(true);
        CHECK(!cg.startObservedInCall);
        CHECK(callGateAction(cg, false, false) ==
              CallAction::ClickStart);
    }
    // a44: display sync to page truth (no adapter event).
    {
        ConversationState cs;
        CHECK(!cs.conversationActive());
        CHECK(cs.syncConversationActive(true));
        CHECK(cs.conversationActive());
        CHECK(!cs.syncConversationActive(true));
        CHECK(cs.syncConversationActive(false));
        CHECK(!cs.conversationActive());
    }

    // a13 probe JS: combined labels, toggle-state reading, button
    // diagnostics, and a settle wait after clicks so the reported
    // mute state is the post-click one.
    {
        BrowserConfig dc;
        // a47: in-page start guard (already in call).
        std::string startJs = buildBrowserActionJs("start", dc);
        CHECK(startJs.find("already-in-call:start") !=
              std::string::npos);
        std::string muteJs = buildBrowserActionJs("mute", dc);
        CHECK(muteJs.find("aria-pressed") != std::string::npos);
        CHECK(muteJs.find("buttonLabels") != std::string::npos);
        // a38: audio output diagnostics + repair in the probe.
        CHECK(muteJs.find("audioDiag") != std::string::npos);
        CHECK(muteJs.find("installAudioHook") !=
              std::string::npos);
        CHECK(muteJs.find("+unmuted") != std::string::npos);
        // a39: output-mute exclusion + repair + track diag.
        CHECK(muteJs.find("isOutputMute") != std::string::npos);
        CHECK(muteJs.find("通話音声") != std::string::npos);
        CHECK(muteJs.find("output-unmute") != std::string::npos);
        CHECK(muteJs.find("getAudioTracks") !=
              std::string::npos);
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
            "\"buttons\":\"mute | end call\","
            "\"outputMutedKnown\":true,"
            "\"outputMuted\":true,"
            "\"outputMuteLabel\":\"x\"}",
            dp));
        CHECK(dp.muteLabel == "mute" && dp.endLabel == "end call");
        CHECK(dp.buttons == "mute | end call");
        CHECK(dp.outputMutedKnown && dp.outputMuted);
        // a44: page-error code round-trips; probe JS has the
        // detector and only flags control-less pages.
        CHECK(muteJs.find("function pageError") !=
              std::string::npos);
        // Chromium's English ERR_TIMED_OUT page says "took
        // too long to respond", with no "timeout" word.
        CHECK(muteJs.find("took too long to respond") !=
              std::string::npos);
        BrowserPageState pe;
        CHECK(parseBrowserPageState(
            "{\"ok\":true,\"detail\":\"state\","
            "\"inCall\":false,\"pageError\":\"timed-out\"}",
            pe));
        CHECK(pe.pageError == "timed-out");
    }

    // a34: on device the probe adopted a chat message card
    // (body text mentioning ミュート) as the mute button,
    // reported a call that was not happening, and mute
    // enforcement kept clicking the card. Detection is now
    // gated to control-shaped elements with scored matching,
    // and the real start control (labelled just 通話) is in
    // the default patterns.
    {
        BrowserConfig dc;
        CHECK(dc.startPatterns.find("通話") != std::string::npos);
        // Generic words that matched unrelated UI are gone.
        CHECK(dc.endPatterns.find(",終了,") == std::string::npos);
        CHECK(dc.unmutePatterns.find(",解除,") ==
              std::string::npos);
        std::string js = buildBrowserActionJs("state", dc);
        CHECK(js.find("controlLike") != std::string::npos);
        CHECK(js.find("matchScore") != std::string::npos);
        CHECK(js.find("labelSources") != std::string::npos);
        CHECK(js.find("startLabel") != std::string::npos);
        // Candidate diagnostics are always reported (a
        // not-found:start used to list no buttons at all).
        CHECK(js.find("buttons:buttonLabels()") !=
              std::string::npos);
        BrowserPageState dp;
        CHECK(parseBrowserPageState(
            "{\"ok\":true,\"inCall\":false,"
            "\"startLabel\":\"通話\","
            "\"buttons\":\"通話 | 検索\"}",
            dp));
        CHECK(dp.startLabel == "通話");
        CHECK(!dp.inCall);
    }

    // a36: with the right-hand task list visible the probe
    // still opened the task detail -- a short task row whose
    // title mentions ミュート/通話 passed the a34 shape
    // checks. Task/activity/sidebar/navigation ancestors now
    // disqualify a candidate, plain links are not call
    // controls, wide right-panel rows are rejected, and only
    // exact/prefix label matches (score >= 80) are clicked.
    {
        BrowserConfig dc;
        std::string js = buildBrowserActionJs("state", dc);
        CHECK(js.find("ancestorHint") != std::string::npos);
        CHECK(js.find("task-ancestor") != std::string::npos);
        CHECK(js.find("describeEl") != std::string::npos);
        CHECK(js.find("bestScore<80") != std::string::npos);
        // Containment-only Japanese matches are capped by
        // label length, and explicit patterns cover the real
        // labels that used to rely on containment.
        CHECK(dc.mutePatterns.find("マイクをミュート") !=
              std::string::npos);
        CHECK(dc.unmutePatterns.find("ミュートを外す") !=
              std::string::npos);
    }

    // a37: a36 excluded the real start control too (on
    // device: not-found:start with an empty candidate list,
    // task list shown or hidden). A rescue tier accepts an
    // exact/prefix/suffix match on an unmistakable small
    // button even inside excluded chrome, ancestor walking
    // is depth-limited, and rejected pattern matches are
    // reported with their reason.
    {
        BrowserConfig dc;
        std::string js = buildBrowserActionJs("start", dc);
        CHECK(js.find("strongControl") != std::string::npos);
        CHECK(js.find("controlRejectReason") !=
              std::string::npos);
        CHECK(js.find("rejected:") != std::string::npos);
        CHECK(js.find("depth<12") != std::string::npos);
    }
}

static void testLogFile() {
    // a34: log file output (UTF-8 + BOM, one previous
    // generation kept) so on-device reports can attach the
    // file instead of a mojibake console copy-paste.
    CHECK(rotatedLogPath("muse-voice.log") ==
          "muse-voice.prev.log");
    CHECK(rotatedLogPath("/tmp/x/muse-voice.log") ==
          "/tmp/x/muse-voice.prev.log");
    CHECK(rotatedLogPath("log.txt") == "log.txt.prev");
    // a47: stdout echo can be disabled (GUI launch: file
    // only); default stays on for CLI/tests.
    CHECK(logToStdout());
    setLogToStdout(false);
    CHECK(!logToStdout());
    setLogToStdout(true);
    CHECK(logToStdout());
    const char* path = "muse_voice_test.log";
    std::remove(path);
    std::remove("muse_voice_test.prev.log");
    CHECK(initLogFileAt(path));
    CHECK(logFilePath() == path);
    logPrintf("[muse-voice] テスト 通話 ミュート\n");
    closeLogFile();
    CHECK(logFilePath().empty());
    auto readAll = [](const char* p) {
        std::ifstream in(p, std::ios::binary);
        return std::string(std::istreambuf_iterator<char>(in),
                           std::istreambuf_iterator<char>());
    };
    std::string first = readAll(path);
    CHECK(first.size() > 3);
    CHECK((unsigned char)first[0] == 0xEF &&
          (unsigned char)first[1] == 0xBB &&
          (unsigned char)first[2] == 0xBF);
    CHECK(first.find("テスト 通話 ミュート") !=
          std::string::npos);
    // Re-init rotates the previous run aside and starts fresh.
    CHECK(initLogFileAt(path));
    logPrintf("[muse-voice] second run\n");
    closeLogFile();
    CHECK(readAll("muse_voice_test.prev.log").find("テスト") !=
          std::string::npos);
    std::string second = readAll(path);
    CHECK(second.find("second run") != std::string::npos);
    CHECK(second.find("テスト") == std::string::npos);
    std::remove(path);
    std::remove("muse_voice_test.prev.log");
    // appendLogLine (refused duplicate launch): appends to
    // the existing muse-voice.log without rotating or
    // truncating the running copy's log.
    {
        std::error_code ec;
        std::filesystem::create_directories(
            "muse_voice_test_logdir", ec);
        const char* logPath =
            "muse_voice_test_logdir/muse-voice.log";
        {
            std::ofstream out(logPath, std::ios::binary);
            out << "existing line\n";
        }
        CHECK(appendLogLine("muse_voice_test_logdir",
                            "[muse-voice] refused\n"));
        std::string appended = readAll(logPath);
        CHECK(appended.find("existing line") !=
              std::string::npos);
        CHECK(appended.find("refused") != std::string::npos);
        CHECK(!std::filesystem::exists(
            "muse_voice_test_logdir/muse-voice.prev.log"));
        std::filesystem::remove_all("muse_voice_test_logdir",
                                    ec);
    }
}

static void testBrowserLaunch() {
    // Kind parsing / labels / inference from executable names.
    CHECK(parseBrowserKind("chromium") == BrowserKind::Chromium);
    CHECK(parseBrowserKind("firefox") == BrowserKind::Firefox);
    CHECK(toString(BrowserKind::Firefox) == "firefox");
    CHECK(browserKindLabel(BrowserKind::Firefox) == "FIREFOX");
    CHECK(inferBrowserKind("C:\\Mozilla Firefox\\firefox.exe") ==
          BrowserKind::Firefox);
    CHECK(inferBrowserKind("/usr/bin/firefox") ==
          BrowserKind::Firefox);
    // Firefox is not supported (no CDP; WebDriver BiDi
    // transport not implemented) and no longer offered.
    CHECK(!browserKindSupported(BrowserKind::Firefox));
    CHECK(browserKindSupported(BrowserKind::Edge));
    CHECK(browserKindSupported(BrowserKind::Chromium));
    // a47: Windows chromium leftover -> auto; Linux keeps it.
    CHECK(normalizeBrowserKind("chromium", true) == "auto");
    CHECK(normalizeBrowserKind("chromium", false) == "chromium");
    // b7: leftover firefox config falls back to auto.
    CHECK(normalizeBrowserKind("firefox", true) == "auto");
    CHECK(normalizeBrowserKind("firefox", false) == "auto");
    // b12: leftover Chrome/Edge kinds off Windows are
    // ignored (system Chromium via auto); Windows keeps
    // them, and custom stays an escape hatch.
    CHECK(normalizeBrowserKind("chrome", false) == "auto");
    CHECK(normalizeBrowserKind("edge", false) == "auto");
    CHECK(normalizeBrowserKind("chrome", true) == "chrome");
    CHECK(normalizeBrowserKind("edge", true) == "edge");
    // Dedicated-profile matching for update-restart browser
    // termination: exact --user-data-dir only, never a
    // substring or another profile (the user's own browser
    // must not be killed).
    {
        std::string prof = "/home/u/.local/share/app/"
                           "browser-profile-chromium";
        std::string cmd = "/app/chromium/chrome";
        cmd.push_back('\0');
        cmd += "--type=renderer";
        cmd.push_back('\0');
        cmd += "--user-data-dir=" + prof;
        cmd.push_back('\0');
        cmd += "--remote-debugging-port=9335";
        cmd.push_back('\0');
        CHECK(cmdlineUsesProfile(cmd, prof));
        std::string twoArg = "chrome";
        twoArg.push_back('\0');
        twoArg += "--user-data-dir";
        twoArg.push_back('\0');
        twoArg += prof;
        twoArg.push_back('\0');
        CHECK(cmdlineUsesProfile(twoArg, prof));
        CHECK(!cmdlineUsesProfile(cmd, prof + "-recovery"));
        CHECK(!cmdlineUsesProfile(
            cmd, "/home/u/.local/share/app/browser-profile"));
        std::string other = "chrome";
        other.push_back('\0');
        other += "--user-data-dir=/home/u/.config/chromium";
        other.push_back('\0');
        CHECK(!cmdlineUsesProfile(other, prof));
        CHECK(!cmdlineUsesProfile(cmd, ""));
        CHECK(!cmdlineUsesProfile("", prof));
    }
    CHECK(normalizeBrowserKind("custom", false) == "custom");
    CHECK(normalizeBrowserKind("Firefox", true) == "auto");
    CHECK(normalizeBrowserKind("nonsense", true) == "auto");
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

    // Auto priority: Windows Edge > Chrome (no Chromium);
    // Linux prefers the system Chromium.
    CHECK(browserKindPriority(true).front() == BrowserKind::Edge);
    CHECK(browserKindPriority(false).front() == BrowserKind::Chromium);
    CHECK(browserKindPriority(true).size() == 2);
    CHECK(browserKindPriority(false).size() == 3);
    for (BrowserKind k : browserKindPriority(true))
        CHECK(k != BrowserKind::Chromium &&
              k != BrowserKind::Firefox);

    // Per-kind CDP ports: Edge keeps the a8/a9 port so an already
    // running dedicated Edge is reused; other kinds never collide.
    BrowserConfig cfg;
    CHECK(browserDebugPort(cfg, BrowserKind::Edge) == 9333);
    CHECK(browserDebugPort(cfg, BrowserKind::Chrome) == 9334);
    CHECK(browserDebugPort(cfg, BrowserKind::Chromium) == 9335);
    CHECK(browserDebugPort(cfg, BrowserKind::Custom) == 9336);
    CHECK(browserDebugPort(cfg, BrowserKind::Firefox) == 9337);
    CHECK(browserProfileDir(cfg, BrowserKind::Firefox)
              .find("browser-profile-firefox") !=
          std::string::npos);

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
    cfg.profileDir = "/tmp/muse-voice-profile";
    CHECK(browserProfileDir(cfg, BrowserKind::Chromium) ==
          "/tmp/muse-voice-profile");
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
#ifdef _WIN32
    CHECK(r.kind == BrowserKind::Edge);
    CHECK(r.debugPort == 9333);
#else
    // b12: kind choice is ignored off Windows; the
    // explicit executable's kind is inferred instead.
    CHECK(r.kind == BrowserKind::Chromium);
    CHECK(r.debugPort == 9335);
#endif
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
    fake.profileDir = "/tmp/muse-voice-profile-chromium";
    fake.debugPort = 9335;
    std::vector<std::string> args = browserLaunchArgs(cfg, fake);
    auto has = [&](const std::string& a) {
        for (const std::string& x : args)
            if (x == a) return true;
        return false;
    };
    CHECK(has("--remote-debugging-address=127.0.0.1"));
    CHECK(has("--remote-debugging-port=9335"));
    CHECK(has("--user-data-dir=/tmp/muse-voice-profile-chromium"));
    CHECK(has("--use-gl=egl"));
    CHECK(has("--mute-audio"));
    CHECK(!has("--enable-automation"));
    // a12: no URL argument. Passing it made every relaunch hand a
    // fresh muse.ai tab to the running browser (tabs piled up
    // while CDP was unreachable); the tab is opened once over CDP.
    CHECK(!has(cfg.url));
    // Browser UI language follows the app UI language
    // (--lang at launch; default en, ja when configured,
    // anything else falls back to en). It sits before
    // extraArgs so the escape hatch can override it.
    CHECK(browserLaunchLanguage(cfg) == "en");
    CHECK(has("--lang=en"));
    CHECK(!has("--lang=ja"));
    {
        BrowserConfig jaCfg = cfg;
        jaCfg.uiLanguage = "ja";
        jaCfg.extraArgs = "--lang=fr";
        std::vector<std::string> jaArgs =
            browserLaunchArgs(jaCfg, fake);
        auto indexOf = [&](const std::string& a) {
            for (size_t i = 0; i < jaArgs.size(); ++i)
                if (jaArgs[i] == a) return (int)i;
            return -1;
        };
        CHECK(browserLaunchLanguage(jaCfg) == "ja");
        CHECK(indexOf("--lang=ja") >= 0);
        CHECK(indexOf("--lang=fr") > indexOf("--lang=ja"));
        BrowserConfig oddCfg = cfg;
        oddCfg.uiLanguage = "fr";
        CHECK(browserLaunchLanguage(oddCfg) == "en");
        oddCfg.uiLanguage.clear();
        CHECK(browserLaunchLanguage(oddCfg) == "en");
    }

    // Flatpak fallback (SteamOS: Chromium exists only as the
    // Flatpak app org.chromium.Chromium, no native executable).
    CHECK(flatpakAppIdForKind(BrowserKind::Chromium) ==
          "org.chromium.Chromium");
    CHECK(flatpakAppIdForKind(BrowserKind::Chrome) ==
          "com.google.Chrome");
    CHECK(flatpakAppIdForKind(BrowserKind::Edge).empty());
    CHECK(flatpakAppIdForKind(BrowserKind::Firefox).empty());
    CHECK(flatpakAppIdForKind(BrowserKind::Auto).empty());
    CHECK(flatpakAppIdForKind(BrowserKind::Custom).empty());
    {
        std::vector<std::string> dirs = flatpakAppCandidateDirs(
            "org.chromium.Chromium", "/home/steamos");
        CHECK(dirs.size() == 2);
        CHECK(dirs[0] ==
              "/home/steamos/.local/share/flatpak/app/"
              "org.chromium.Chromium");
        CHECK(dirs[1] ==
              "/var/lib/flatpak/app/org.chromium.Chromium");
        // No HOME: system install dir only.
        dirs = flatpakAppCandidateDirs("com.google.Chrome", "");
        CHECK(dirs.size() == 1);
        CHECK(dirs[0] == "/var/lib/flatpak/app/com.google.Chrome");
        CHECK(flatpakAppCandidateDirs("", "/home/steamos").empty());
    }
    // Native argv is executable + launch args, unchanged.
    {
        std::vector<std::string> argv = browserLaunchArgv(cfg, fake);
        CHECK(argv.size() == args.size() + 1);
        CHECK(argv[0] == "/usr/bin/chromium");
        CHECK(argv[1] == "--remote-debugging-address=127.0.0.1");
        // --lang rides with the browser args (after the
        // executable), in the app UI language.
        BrowserConfig jaCfg = cfg;
        jaCfg.uiLanguage = "ja";
        std::vector<std::string> jaArgv =
            browserLaunchArgv(jaCfg, fake);
        bool jaLangAfterExe = false;
        for (size_t i = 1; i < jaArgv.size(); ++i)
            if (jaArgv[i] == "--lang=ja") jaLangAfterExe = true;
        CHECK(jaLangAfterExe);
        CHECK(!fake.isFlatpak());
        CHECK(fake.describe() == "/usr/bin/chromium");
    }
    // Flatpak argv: flatpak run, filesystem grant for the
    // profile parent BEFORE the app id, then the usual
    // Chromium args (loopback CDP, dedicated profile).
    {
        ResolvedBrowser fp;
        fp.kind = BrowserKind::Chromium;
        fp.executable = "/usr/bin/flatpak";
        fp.flatpakAppId = "org.chromium.Chromium";
        fp.profileDir =
            "/home/steamos/.local/share/"
            "steamvr-voice-interface-for-muse/"
            "browser-profile-chromium";
        fp.debugPort = 9335;
        CHECK(fp.found());
        CHECK(fp.isFlatpak());
        CHECK(fp.describe().find("org.chromium.Chromium") !=
              std::string::npos);
        std::vector<std::string> argv = browserLaunchArgv(cfg, fp);
        CHECK(argv.size() >= 5);
        CHECK(argv[0] == "/usr/bin/flatpak");
        CHECK(argv[1] == "run");
        CHECK(argv[2] ==
              "--filesystem=/home/steamos/.local/share/"
              "steamvr-voice-interface-for-muse");
        CHECK(argv[3] == "org.chromium.Chromium");
        auto argvHas = [&](const std::string& a) {
            for (const std::string& x : argv)
                if (x == a) return true;
            return false;
        };
        CHECK(argvHas("--remote-debugging-address=127.0.0.1"));
        CHECK(argvHas("--remote-debugging-port=9335"));
        CHECK(argvHas("--user-data-dir=" + fp.profileDir));
        // --lang must come AFTER the app id so it reaches
        // Chromium, not flatpak itself; and it carries
        // the app UI language.
        {
            BrowserConfig jaCfg = cfg;
            jaCfg.uiLanguage = "ja";
            std::vector<std::string> jaArgv =
                browserLaunchArgv(jaCfg, fp);
            int appIdAt = -1, langAt = -1;
            for (size_t i = 0; i < jaArgv.size(); ++i) {
                if (jaArgv[i] == "org.chromium.Chromium")
                    appIdAt = (int)i;
                if (jaArgv[i] == "--lang=ja") langAt = (int)i;
            }
            CHECK(appIdAt >= 0);
            CHECK(langAt > appIdAt);
            CHECK(!argvHas("--lang=ja"));  // cfg here is en
            CHECK(argvHas("--lang=en"));
        }
        // Chromium's sandbox stays on inside Flatpak.
        CHECK(!argvHas("--no-sandbox"));
        CHECK(!argvHas(cfg.url));
        // Recovery profile (sibling dir) is covered by the
        // same parent grant.
        ResolvedBrowser rec = fp;
        rec.profileDir = browserRecoveryProfileDir(fp);
        std::vector<std::string> recArgv =
            browserLaunchArgv(cfg, rec);
        CHECK(recArgv[2] == argv[2]);
        // No flatpak binary recorded: bare name via PATH.
        fp.executable.clear();
        CHECK(fp.found());
        CHECK(browserLaunchArgv(cfg, fp)[0] == "flatpak");
    }

    // browser_kind persists through saveSettingsToConfig;
    // a leftover firefox value loads back as auto (b7).
    const char* path = "muse_voice_test_browser_kind.cfg";
    Config c = defaultConfig();
    c.adapter = "browser";
    c.browser.kind = "chrome";
    CHECK(saveSettingsToConfig(path, c));
    Config loaded;
    std::string err;
    CHECK(loadConfig(path, loaded, err));
#ifdef _WIN32
    CHECK(loaded.browser.kind == "chrome");
#else
    // b12: leftover kind loads as auto off Windows.
    CHECK(loaded.browser.kind == "auto");
#endif
    c.browser.kind = "firefox";
    CHECK(saveSettingsToConfig(path, c));
    CHECK(loadConfig(path, loaded, err));
    CHECK(loaded.browser.kind == "auto");
    std::remove(path);
    // Launching Firefox is refused with a clear error,
    // never with Chromium/CDP flags.
    {
        ResolvedBrowser ff;
        ff.kind = BrowserKind::Firefox;
        ff.executable = "/usr/bin/firefox";
        ff.profileDir = "/tmp/muse-voice-profile-firefox";
        ff.debugPort = 9337;
        std::string launchErr;
        CHECK(!launchBrowserProcess(cfg, ff, launchErr));
        CHECK(launchErr.find("FIREFOX NOT SUPPORTED") !=
              std::string::npos);
    }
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

    // a31: embedded script-slot watchdog budgets. A result wait
    // that never settles (navigation wiped the slot, script
    // parse failure) must be abandoned so later actions are
    // not silently dropped forever.
    CHECK(embeddedScriptTimeoutSeconds(false) == 3.0);
    CHECK(embeddedScriptTimeoutSeconds(true) == 8.0);
    CHECK(!embeddedScriptTimedOut(10.0, 12.9, false));
    CHECK(embeddedScriptTimedOut(10.0, 13.1, false));
    CHECK(!embeddedScriptTimedOut(10.0, 17.9, true));
    CHECK(embeddedScriptTimedOut(10.0, 18.1, true));
    CHECK(unwrapExecuteScriptResult("not json").empty());

    // a32: white-screen diagnosis/recovery helpers.
    CHECK(embeddedSanitizeUrlForLog(
              "https://muse.ai/login?token=secret#x") ==
          "https://muse.ai/login");
    CHECK(embeddedSanitizeUrlForLog(
              "https://user:pass@muse.ai/") ==
          "https://muse.ai/");
    CHECK(embeddedSanitizeUrlForLog("about:blank") ==
          "about:blank");
    CHECK(embeddedWebErrorName(0) == "UNKNOWN");
    CHECK(embeddedWebErrorName(12) == "CANNOT_CONNECT");
    CHECK(embeddedWebErrorName(13) == "HOST_NAME_NOT_RESOLVED");
    CHECK(embeddedWebErrorName(99) == "UNKNOWN(99)");
    CHECK(embeddedNavTimeoutSeconds() == 20.0);
    CHECK(embeddedNavMaxAttempts() == 3);
    CHECK(!embeddedNavTimedOut(0.0, 19.9, true));
    CHECK(embeddedNavTimedOut(0.0, 20.1, true));
    CHECK(!embeddedNavTimedOut(0.0, 100.0, false));
    // a44: timed-out page detection + bounded auto-reload.
    {
        BrowserPageState page;
        // The a43 shape: no buttons, no labels, empty title.
        CHECK(!embeddedPageLooksUsable(page));
        page.pageError = "timed-out";
        CHECK(!embeddedPageLooksUsable(page));
        page.pageError.clear();
        page.startLabel = "call";
        CHECK(embeddedPageLooksUsable(page));
        page.startLabel.clear();
        page.buttons = "call";
        CHECK(embeddedPageLooksUsable(page));
        page.buttons.clear();
        page.loginLikely = true;
        CHECK(embeddedPageLooksUsable(page));
        page.loginLikely = false;
        page.inCall = true;
        CHECK(embeddedPageLooksUsable(page));
        // An error code wins even if something looks present.
        page.pageError = "http-error";
        CHECK(!embeddedPageLooksUsable(page));
        CHECK(embeddedAutoReloadMaxAttempts() == 3);
        CHECK(embeddedAutoReloadDelaySeconds(0) == 5.0);
        CHECK(embeddedAutoReloadDelaySeconds(1) == 10.0);
        CHECK(embeddedAutoReloadDelaySeconds(2) == 20.0);
        CHECK(embeddedAutoReloadAllowed(0, false, false));
        CHECK(embeddedAutoReloadAllowed(2, false, false));
        CHECK(!embeddedAutoReloadAllowed(3, false, false));
        CHECK(!embeddedAutoReloadAllowed(0, true, false));
        CHECK(!embeddedAutoReloadAllowed(0, false, true));
    }
    {
        std::string html = embeddedErrorPageHtml(
            "https://muse.ai/?a=<b>", "CANNOT_CONNECT");
        CHECK(html.find("Retry") != std::string::npos);
        CHECK(html.find("CANNOT_CONNECT") != std::string::npos);
        // URL is escaped, never injected raw.
        CHECK(html.find("<b>") == std::string::npos);
        CHECK(html.find("&lt;b&gt;") != std::string::npos);
    }
    // a32: software rendering is the embedded default.
    CHECK(EmbeddedConfig{}.disableGpu);

    // a33: TargetCompatibleBrowserVersion must be a parseable
    // dotted version. Returning "" (a14-a32) made the WebView2
    // loader reject environment creation with E_INVALIDARG
    // (0x80070057) on every attempt, so the embedded window
    // stayed blank white.
    CHECK(embeddedWebView2VersionValid(
        embeddedWebView2TargetVersion()));
    CHECK(embeddedWebView2VersionValid("159.0.4402.50"));
    CHECK(embeddedWebView2VersionValid("89.0.765"));
    CHECK(!embeddedWebView2VersionValid(""));
    CHECK(!embeddedWebView2VersionValid("abc"));
    CHECK(!embeddedWebView2VersionValid("1..2"));
    CHECK(!embeddedWebView2VersionValid("1."));
    CHECK(!embeddedWebView2VersionValid(".1"));
    CHECK(!embeddedWebView2VersionValid("1.0-beta"));

    // The embedded wrapper must route the shared probe JS result
    // (a Promise after clicks) into window.__museVoiceResult, since
    // ExecuteScript does not await promises.
    BrowserConfig bcfg;
    std::string js = buildEmbeddedActionJs("mute", bcfg);
    CHECK(js.find("window.__museVoiceResult") != std::string::npos);
    CHECK(js.find("Promise.resolve") != std::string::npos);
    CHECK(js.find(buildBrowserActionJs("mute", bcfg)) !=
          std::string::npos);

    // Mic permission: only microphone (kind 1), only the Muse
    // origin, only in allow mode (the a36 default -- prompt
    // left the request unanswered in VR and a saved deny
    // then blocked getUserMedia silently). Everything else
    // prompts.
    {
        EmbeddedConfig ec;
        CHECK(ec.micPermission == "allow");
        CHECK(embeddedOriginOf("https://muse.ai/path?x=1") ==
              "https://muse.ai");
        CHECK(embeddedOriginOf("https://MUSE.AI") ==
              "https://muse.ai");
        CHECK(embeddedOriginOf("not a url").empty());
    }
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
    const char* path = "muse_voice_test_embedded.cfg";
    {
        std::FILE* f = std::fopen(path, "w");
        std::fprintf(f,
                     "adapter = embedded\n"
                     "embedded_show_window = false\n"
                     "embedded_mic_permission = allow\n"
                     "embedded_profile_dir = D:\\muse-voice-profile\n"
                     "embedded_disable_gpu = false\n"
                     "embedded_mute_audio = true\n");
        std::fclose(f);
    }
    Config cfg;
    std::string err;
    CHECK(loadConfig(path, cfg, err));
    // b7: embedded config falls back to browser off Windows.
#ifdef _WIN32
    CHECK(cfg.adapter == "embedded");
#else
    CHECK(cfg.adapter == "browser");
#endif
    CHECK(normalizeAdapterForPlatform("embedded", true) ==
          "embedded");
    CHECK(normalizeAdapterForPlatform("embedded", false) ==
          "browser");
    CHECK(normalizeAdapterForPlatform("browser", false) ==
          "browser");
    CHECK(defaultAdapterForPlatform(true) ==
          std::string("embedded"));
    CHECK(defaultAdapterForPlatform(false) ==
          std::string("browser"));
    CHECK(!cfg.embedded.showWindow);
    CHECK(cfg.embedded.micPermission == "allow");
    CHECK(cfg.embedded.profileDir == "D:\\muse-voice-profile");
    CHECK(!cfg.embedded.disableGpu);
    CHECK(cfg.embedded.muteAudio);
    CHECK(!EmbeddedConfig{}.muteAudio);
    std::remove(path);

    // Dashboard offers EMBEDDED where it exists (Windows)
    // and hit-tests it; off Windows it is absent (b7).
    DashboardPanel::HitContext ectx;
    ectx.embeddedAvailable = true;
    Panel::Rect r = DashboardPanel::rectFor(
        DashboardButton::AdapterEmbedded, ectx);
    CHECK(r.w > 0 && r.h > 0);
    CHECK(DashboardPanel::hitTest(r.x + r.w / 2, r.y + r.h / 2,
                                  ectx) ==
          DashboardButton::AdapterEmbedded);
    ectx.embeddedAvailable = false;
    CHECK(DashboardPanel::rectFor(
              DashboardButton::AdapterEmbedded, ectx)
              .w == 0);
    DashboardView v;
    v.adapter = "embedded";
    v.embeddedAvailable = true;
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
    // b1 beta scheme: every beta is newer than every alpha,
    // numbers compare numerically (b2 < b10).
    CHECK(isNewerVersion("a49", "b1"));
    CHECK(isNewerVersion("a49", "vb1"));
    CHECK(!isNewerVersion("b1", "a49"));
    CHECK(isNewerVersion("b1", "b2"));
    CHECK(isNewerVersion("b2", "b10"));
    CHECK(!isNewerVersion("b1", "b1"));
    CHECK(!isNewerVersion("b1", "banana"));
    CHECK(compareVersionLabels("a49", "b1") == -1);
    CHECK(compareVersionLabels("b10", "b2") == 1);
    CHECK(compareVersionLabels("a14", "a14") == 0);
    CHECK(compareVersionLabels("a14", "x") == 2);

    // Repo slug validation (also the URL injection guard).
    CHECK(validRepoSlug("owner/steamvr-voice-interface-for-muse"));
    CHECK(validRepoSlug("Wolf-Warehouse/steamvr_voice_overlay"));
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
    CHECK(extractSha256FromText(h1 + "  app.zip\n", "app.zip") == h1);
    CHECK(extractSha256FromText("other.zip " + h2 + "\napp.zip " + h1,
                                "app.zip") == h1);
    CHECK(extractSha256FromText("SHA256: " + h2, "app.zip") == h2);
    CHECK(extractSha256FromText(h1 + "\n" + h2, "app.zip").empty());
    CHECK(extractSha256FromText("no hash here", "app.zip").empty());

    // GitHub latest-release JSON parsing.
    const std::string digest(64, 'c');
    std::string json =
        "{\"tag_name\":\"a15\",\"name\":\"a15\",\"draft\":false,"
        "\"prerelease\":true,"
        "\"html_url\":\"https://github.com/o/r/releases/tag/a15\","
        "\"body\":\"notes\","
        "\"assets\":["
        "{\"name\":\"steamvr-voice-interface-for-muse-a20.zip\",\"size\":10,"
        "\"browser_download_url\":\"https://github.com/o/r/releases/"
        "download/a15/src.zip\"},"
        "{\"name\":\"steamvr-voice-interface-for-muse-win64-a15.zip\",\"size\":12345,"
        "\"digest\":\"sha256:" + digest + "\","
        "\"browser_download_url\":\"https://github.com/o/r/releases/"
        "download/a15/steamvr-voice-interface-for-muse-win64-a15.zip\"},"
        "{\"name\":\"steamvr-voice-interface-for-muse-win64-a15.zip.sha256\",\"size\":90,"
        "\"browser_download_url\":\"https://github.com/o/r/releases/"
        "download/a15/x.sha256\"}]}";
    ReleaseInfo info;
    std::string err;
    CHECK(parseGitHubReleaseJson(json, "steamvr-voice-interface-for-muse-win64-*.zip",
                                 info, err));
    CHECK(info.tag == "a15");
    CHECK(info.prerelease);
    CHECK(info.assetName == "steamvr-voice-interface-for-muse-win64-a15.zip");
    CHECK(info.assetSize == 12345);
    CHECK(info.sha256 == digest);
    CHECK(info.checksumAssetName ==
          "steamvr-voice-interface-for-muse-win64-a15.zip.sha256");
    // Body-hash fallback when no digest is published.
    std::string json2 = json;
    json2.replace(json2.find("\"digest\""), 8, "\"xigest\"");
    json2.replace(json2.find("\"notes\""), 7,
                  "\"SHA256 steamvr-voice-interface-for-muse-win64-a15.zip " + h1 + "\"");
    CHECK(parseGitHubReleaseJson(json2, "steamvr-voice-interface-for-muse-win64-*.zip",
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
    size_t hp = http.find("https://github.com/o/r/releases/download/a15/steamvr");
    http.replace(hp, 5, "http:");
    CHECK(!parseGitHubReleaseJson(http, "steamvr-voice-interface-for-muse-win64-*.zip",
                                  info, err));

    // Release list: highest version wins, prereleases included
    // (/releases/latest would skip them).
    std::string listJson = "[" + json + "," +
        json.substr(0, json.find("\"assets\"")) +
        "\"assets\":[{\"name\":\"steamvr-voice-interface-for-muse-win64-a17.zip\","
        "\"size\":1,\"browser_download_url\":"
        "\"https://github.com/o/r/releases/download/a17/x.zip\"}]}]";
    listJson.replace(listJson.rfind("\"tag_name\":\"a15\""),
                     16, "\"tag_name\":\"a17\"");
    CHECK(parseGitHubReleaseListJson(
        listJson, "steamvr-voice-interface-for-muse-win64-*.zip", info, err));
    CHECK(info.tag == "a17");
    CHECK(!parseGitHubReleaseListJson("[]", "*.zip", info, err));
    CHECK(!parseGitHubReleaseListJson(
        "{\"message\":\"Not Found\"}", "*.zip", info, err));

    // Zip entry path safety.
    CHECK(isSafeZipEntryPath("steamvr-voice-interface-for-muse-a20/steamvr-voice-interface-for-muse.exe"));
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
    // ("MyMuse update payload. " * 40) + bytes 0..255 (1176 bytes).
    static const uint8_t deflated[] = {
        243, 173, 244, 45, 45, 78, 85, 40, 45, 72, 73, 44, 73, 85, 40, 72, 172, 204,
        201, 79, 76, 209, 83, 240, 29, 21, 30, 21, 30, 21, 30, 56, 97, 6, 70, 38,
        102, 22, 86, 54, 118, 14, 78, 46, 110, 30, 94, 62, 126, 1, 65, 33, 97, 17,
        81, 49, 113, 9, 73, 41, 105, 25, 89, 57, 121, 5, 69, 37, 101, 21, 85, 53,
        117, 13, 77, 45, 109, 29, 93, 61, 125, 3, 67, 35, 99, 19, 83, 51, 115, 11,
        75, 43, 107, 27, 91, 59, 123, 7, 71, 39, 103, 23, 87, 55, 119, 15, 79, 47,
        111, 31, 95, 63, 255, 128, 192, 160, 224, 144, 208, 176, 240, 136, 200, 168, 232, 152,
        216, 184, 248, 132, 196, 164, 228, 148, 212, 180, 244, 140, 204, 172, 236, 156, 220, 188,
        252, 130, 194, 162, 226, 146, 210, 178, 242, 138, 202, 170, 234, 154, 218, 186, 250, 134,
        198, 166, 230, 150, 214, 182, 246, 142, 206, 174, 238, 158, 222, 190, 254, 9, 19, 39,
        77, 158, 50, 117, 218, 244, 25, 51, 103, 205, 158, 51, 119, 222, 252, 5, 11, 23,
        45, 94, 178, 116, 217, 242, 21, 43, 87, 173, 94, 179, 118, 221, 250, 13, 27, 55,
        109, 222, 178, 117, 219, 246, 29, 59, 119, 237, 222, 179, 119, 223, 254, 3, 7, 15,
        29, 62, 114, 244, 216, 241, 19, 39, 79, 157, 62, 115, 246, 220, 249, 11, 23, 47,
        93, 190, 114, 245, 218, 245, 27, 55, 111, 221, 190, 115, 247, 222, 253, 7, 15, 31,
        61, 126, 242, 244, 217, 243, 23, 47, 95, 189, 126, 243, 246, 221, 251, 15, 31, 63,
        125, 254, 242, 245, 219, 247, 31, 63, 127, 253, 254, 243, 247, 223, 127, 0};
    std::vector<uint8_t> payloadRaw;
    for (int i = 0; i < 40; ++i) {
        const char* phrase = "MyMuse update payload. ";
        payloadRaw.insert(payloadRaw.end(), phrase, phrase + 23);
    }
    for (int i = 0; i < 256; ++i) payloadRaw.push_back((uint8_t)i);
    std::string exeText = "fake exe a15";
    std::vector<TestEntry> entries = {
        {"steamvr-voice-interface-for-muse-a20/steamvr-voice-interface-for-muse.exe", 0,
         std::vector<uint8_t>(exeText.begin(), exeText.end()),
         std::vector<uint8_t>(exeText.begin(), exeText.end())},
        {"steamvr-voice-interface-for-muse-a20/data.bin", 8,
         std::vector<uint8_t>(deflated, deflated + sizeof(deflated)),
         payloadRaw},
    };
    namespace fs = std::filesystem;
    std::error_code ec;
    fs::remove_all("muse_voice_test_update", ec);
    fs::create_directories("muse_voice_test_update");
    writeZip("muse_voice_test_update/pkg.zip", entries);
    std::string root;
    CHECK(extractZipToStaging("muse_voice_test_update/pkg.zip",
                              "muse_voice_test_update/stage", root, err));
    CHECK(root == "muse_voice_test_update/stage/steamvr-voice-interface-for-muse-a20");
    {
        std::ifstream in(root + "/data.bin", std::ios::binary);
        std::vector<uint8_t> got((std::istreambuf_iterator<char>(in)),
                                 std::istreambuf_iterator<char>());
        CHECK(got == payloadRaw);
    }
    // Traversal entry is rejected before anything is written.
    std::vector<TestEntry> evil = {
        {"../evil.txt", 0, {'x'}, {'x'}}};
    writeZip("muse_voice_test_update/evil.zip", evil);
    CHECK(!extractZipToStaging("muse_voice_test_update/evil.zip",
                               "muse_voice_test_update/evil-stage", root, err));
    CHECK(!fs::exists("muse_voice_test_update/evil.txt"));

    // Apply: files land in the install dir, the config survives.
    fs::create_directories("muse_voice_test_update/install");
    {
        std::ofstream cfg("muse_voice_test_update/install/" +
                          std::string(configFileName()));
        cfg << "adapter = embedded\n";
        std::ofstream old("muse_voice_test_update/install/steamvr-voice-interface-for-muse.exe");
        old << "fake exe a14";
        std::ofstream stagedCfg(root + "/" + configFileName());
        stagedCfg << "adapter = logging\n";
    }
    CHECK(applyStagedUpdate("muse_voice_test_update/install", root, err));
    {
        std::ifstream in("muse_voice_test_update/install/steamvr-voice-interface-for-muse.exe");
        std::string got((std::istreambuf_iterator<char>(in)),
                        std::istreambuf_iterator<char>());
        CHECK(got == exeText);
        std::ifstream cfg("muse_voice_test_update/install/" +
                          std::string(configFileName()));
        std::string cfgText((std::istreambuf_iterator<char>(cfg)),
                            std::istreambuf_iterator<char>());
        CHECK(cfgText == "adapter = embedded\n");
        CHECK(fs::exists("muse_voice_test_update/install/data.bin"));
    }
    fs::remove_all("muse_voice_test_update", ec);

    // Config round-trip + disabled-by-default manager.
    const char* path = "muse_voice_test_update.cfg";
    {
        std::FILE* f = std::fopen(path, "w");
        std::fprintf(f,
                     "update_repo = owner/steamvr-voice-interface-for-muse\n"
                     "update_check_on_start = false\n"
                     "update_auto_download = true\n");
        std::fclose(f);
    }
    Config cfg;
    CHECK(loadConfig(path, cfg, err));
    CHECK(cfg.update.repo == "owner/steamvr-voice-interface-for-muse");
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
    on.repo = "owner/steamvr-voice-interface-for-muse";
    mgr.init(on, "a16", ".");
    CHECK(mgr.enabled());
    CHECK(mgr.status().state == UpdateState::Idle);
    CHECK(mgr.buttonLabel() == "CHECK UPDATE");

    // Dashboard UPDATE button hit-tests and renders.
    Panel::Rect r = DashboardPanel::rectFor(DashboardButton::UpdateAction);
    CHECK(r.w > 0 && r.h > 0);
    CHECK(DashboardPanel::hitTest(r.x + r.w / 2, r.y + r.h / 2,
                                  SettingsTab::Other) ==
          DashboardButton::UpdateAction);
    DashboardView v;
    v.tab = SettingsTab::Other;  // a42
    v.updateStatus = "UPDATE: a16 AVAILABLE (NOW a15)";
    v.updateButtonLabel = "DOWNLOAD";
    v.updateAttention = true;
    DashboardPanel dash;
    CHECK(dash.render(v));
}


static void testNaming() {
    // a20: every name follows the project name, including the
    // SteamVR app_key (bindings/auto-launch reset once), and
    // pre-a20 settings/profiles are not migrated.
    CHECK(std::string(appBaseName()) ==
          "steamvr-voice-interface-for-muse");
    CHECK(std::string(exeFileName()).find(appBaseName()) == 0);
    CHECK(std::string(configFileName()) ==
          "steamvr-voice-interface-for-muse.cfg");
    // Each platform downloads its own package: Windows zip,
    // standalone linux-arm64 tar.gz.
    CHECK(std::string(windowsAssetPattern()) ==
          "steamvr-voice-interface-for-muse-win64-*.zip");
    CHECK(std::string(standaloneAssetPattern()) ==
          "steamvr-voice-interface-for-muse-linux-arm64-*.tar.gz");
#ifdef _WIN32
    CHECK(std::string(defaultAssetPattern()) ==
          windowsAssetPattern());
#else
    CHECK(std::string(defaultAssetPattern()) ==
          standaloneAssetPattern());
#endif
    CHECK(std::string(steamVrAppKey()) ==
          "com.namekotuki.steamvr-voice-interface-for-muse");
    // a47: one action manifest only (legacy removed).
    CHECK(std::string(manifestRelPath()) ==
          "assets/steamvr-voice-interface-for-muse.vrmanifest");
    // --unregister derives the manifest path from the install
    // dir exactly like registration does, so SteamVR sees the
    // same path string for add and remove.
    CHECK(manifestPathForExeDir("/home/steamos/app") ==
          "/home/steamos/app/assets/"
          "steamvr-voice-interface-for-muse.vrmanifest");
    CHECK(manifestPathForExeDir("/home/steamos/app/") ==
          "/home/steamos/app/assets/"
          "steamvr-voice-interface-for-muse.vrmanifest");
    CHECK(manifestPathForExeDir("C:\\Apps\\muse\\") ==
          "C:\\Apps\\muse\\assets/"
          "steamvr-voice-interface-for-muse.vrmanifest");
    CHECK(manifestPathForExeDir("") == manifestRelPath());
    // Unregister success includes "was not registered"
    // (EVRApplicationError 104 UnknownApplication); real
    // refusals stay failures.
    CHECK(unregisterErrorIsBenign(0));
    CHECK(unregisterErrorIsBenign(104));
    CHECK(!unregisterErrorIsBenign(102));
    CHECK(!unregisterErrorIsBenign(105));
    CHECK(!unregisterErrorIsBenign(107));
    CHECK(appDataBaseDir().find("steamvr-voice-interface-for-muse") !=
              std::string::npos ||
          appDataBaseDir().find("SteamVRVoiceInterfaceForMuse") !=
              std::string::npos);

    namespace fs = std::filesystem;
    std::error_code ec;
    const std::string base = "muse_voice_test_naming";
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

    // a35: the config lives in the per-user data folder.
    // No config anywhere: data-folder path (created on first
    // save; resolving alone creates nothing).
    fs::create_directories(base + "/exe");
    fs::create_directories(base + "/cwd");
    const std::string appData = base + "/appdata";
    ResolvedConfigPath r =
        resolveConfigPath(base + "/exe", base + "/cwd", appData);
    CHECK(r.path == appData + "/" + configFileName());
    CHECK(r.migratedFrom.empty());
    CHECK(r.migrationError.empty());
    CHECK(!fs::exists(r.path));

    // A pre-a20 config name is ignored (no migration).
    writeFile(base + "/exe/old-name.cfg", "adapter = embedded\n");
    r = resolveConfigPath(base + "/exe", base + "/cwd", appData);
    CHECK(r.path == appData + "/" + configFileName());
    CHECK(!fs::exists(r.path));

    // Legacy config in the CWD migrates into the data folder
    // (copy; the original is kept).
    writeFile(base + "/cwd/" + configFileName(), "hand = right\n");
    r = resolveConfigPath(base + "/exe", base + "/cwd", appData);
    CHECK(r.path == appData + "/" + configFileName());
    CHECK(r.migratedFrom == base + "/cwd/" + configFileName());
    CHECK(readFile(r.path) == "hand = right\n");
    CHECK(readFile(base + "/cwd/" + configFileName()) ==
          "hand = right\n");

    // Once migrated, the data-folder config wins and no
    // further migration happens, even if a legacy file
    // appears next to the exe.
    writeFile(base + "/exe/" + configFileName(), "adapter = browser\n");
    r = resolveConfigPath(base + "/exe", base + "/cwd", appData);
    CHECK(r.path == appData + "/" + configFileName());
    CHECK(r.migratedFrom.empty());
    CHECK(readFile(r.path) == "hand = right\n");

    // Exe-adjacent legacy config wins over the CWD one as the
    // migration source.
    fs::remove_all(appData, ec);
    r = resolveConfigPath(base + "/exe", base + "/cwd", appData);
    CHECK(r.migratedFrom == base + "/exe/" + configFileName());
    CHECK(readFile(r.path) == "adapter = browser\n");

    // Migration failure (data folder path blocked by a file):
    // keep using the legacy file so settings are not lost.
    fs::remove_all(appData, ec);
    writeFile(appData, "not a directory\n");
    r = resolveConfigPath(base + "/exe", base + "/cwd", appData);
    CHECK(r.path == base + "/exe/" + configFileName());
    CHECK(!r.migrationError.empty());
    CHECK(r.migratedFrom.empty());
    fs::remove(appData, ec);

    // Data folder unavailable (""): legacy locations, as
    // before a35.
    r = resolveConfigPath(base + "/exe", base + "/cwd", "");
    CHECK(r.path == base + "/exe/" + configFileName());
    fs::remove(base + "/exe/" + configFileName(), ec);
    r = resolveConfigPath(base + "/exe", base + "/cwd", "");
    CHECK(r.path == base + "/cwd/" + configFileName());
    fs::remove(base + "/cwd/" + configFileName(), ec);
    r = resolveConfigPath(base + "/exe", base + "/cwd", "");
    CHECK(r.path == base + "/exe/" + configFileName());

    // Saving creates the data folder on first save.
    {
        Config scfg = defaultConfig();
        scfg.hand = "right";
        scfg.followTarget = "right";
        const std::string nested =
            base + "/fresh-appdata/" + configFileName();
        CHECK(saveSettingsToConfig(nested, scfg));
        Config loaded;
        std::string lerr;
        CHECK(loadConfig(nested, loaded, lerr));
        CHECK(loaded.hand == "right");
    }

    // Apply never overwrites the config file.
    writeFile(base + "/install/" + configFileName(),
              "adapter = embedded\n");
    writeFile(base + "/staged/" + configFileName(),
              "adapter = logging\n");
    writeFile(base + "/staged/" + exeFileName(), "new exe");
    std::string err;
    CHECK(applyStagedUpdate(base + "/install", base + "/staged", err));
    CHECK(readFile(base + "/install/" + configFileName()) ==
          "adapter = embedded\n");
    CHECK(readFile(base + "/install/" + exeFileName()) == "new exe");
    fs::remove_all(base, ec);

    // Config: default asset pattern is the project-name zip; a
    // custom pattern is preserved as written.
    CHECK(defaultConfig().update.assetPattern == defaultAssetPattern());
    const char* path = "muse_voice_test_naming.cfg";
    {
        std::FILE* f = std::fopen(path, "w");
        std::fputs("update_asset_pattern = my-*-win64.zip\n", f);
        std::fclose(f);
    }
    Config cfg;
    CHECK(loadConfig(path, cfg, err));
    CHECK(cfg.update.assetPattern == "my-*-win64.zip");
    std::remove(path);

    // Release parsing: one project-name package per platform
    // ships (a20+; standalone tar.gz alongside the Windows
    // zip). The canonical pattern, an empty pattern and a
    // broad wildcard all pick this platform's package and
    // its own .sha256 asset, even when another package is
    // listed first.
    auto assetJson = [](const std::string& name) {
        return std::string("{\"name\":\"") + name +
               "\",\"size\":10,\"browser_download_url\":" 
               "\"https://github.com/o/r/releases/download/a20/" +
               name + "\"}";
    };
    // This platform's package name / a same-shaped other
    // package, so the test means the same on both.
#ifdef _WIN32
    const std::string pkgName =
        "steamvr-voice-interface-for-muse-win64-a20.zip";
    const std::string otherName = "other-win64-a20.zip";
    const char* broadPattern = "*-win64-*.zip";
#else
    const std::string pkgName =
        "steamvr-voice-interface-for-muse-linux-arm64-a20.tar.gz";
    const std::string otherName = "other-linux-arm64-a20.tar.gz";
    const char* broadPattern = "*-linux-arm64-*.tar.gz";
#endif
    std::string dual =
        "{\"tag_name\":\"a20\",\"draft\":false,\"prerelease\":false,"
        "\"body\":\"notes\",\"assets\":[" +
        assetJson(otherName) + "," + assetJson(pkgName) + "," +
        assetJson(pkgName + ".sha256") + "]}";
    ReleaseInfo info;
    for (const char* pattern :
         {defaultAssetPattern(), "", broadPattern}) {
        CHECK(parseGitHubReleaseJson(dual, pattern, info, err));
        CHECK(info.assetName == pkgName);
        CHECK(info.checksumAssetName == pkgName + ".sha256");
    }
    // A custom pattern naming only the other package is
    // honoured (and never picks the .sha256 companion).
    CHECK(parseGitHubReleaseJson(dual, "other-*", info, err));
    CHECK(info.assetName == otherName);
}

// Steam Frame standalone (Linux ARM64) in-app update: the
// tar.gz package from the same GitHub release, extracted
// in-process and applied with the same staging/backup rules
// as the Windows zip.
static void testStandaloneUpdate() {
    namespace fs = std::filesystem;
    std::error_code ec;
    std::string err;

    // Version labels embedded in package names, both
    // platforms, with and without the checksum suffix.
    CHECK(versionFromUpdateAssetName(
              "steamvr-voice-interface-for-muse-win64-b9.zip") ==
          "b9");
    CHECK(versionFromUpdateAssetName(
              "steamvr-voice-interface-for-muse-linux-arm64-b9"
              ".tar.gz") == "b9");
    CHECK(versionFromUpdateAssetName(
              "steamvr-voice-interface-for-muse-linux-arm64-b10"
              ".tar.gz.sha256") == "b10");
    CHECK(versionFromUpdateAssetName(
              "steamvr-voice-interface-for-muse-linux-arm64-a49"
              ".tgz") == "a49");
    CHECK(versionFromUpdateAssetName("random.tar.gz").empty());
    CHECK(versionFromUpdateAssetName(
              "steamvr-voice-interface-for-muse-linux-arm64-b9"
              ".zip.sha256") == "b9");
    CHECK(versionFromUpdateAssetName("notes.txt").empty());
    CHECK(versionFromUpdateAssetName("").empty());

    // Release parsing with both platforms' packages (and
    // both checksums) in one release: each pattern picks
    // its own package and its own .sha256 companion.
    auto assetJson = [](const std::string& name, int size) {
        return std::string("{\"name\":\"") + name +
               "\",\"size\":" + std::to_string(size) +
               ",\"browser_download_url\":"
               "\"https://github.com/o/r/releases/download/b10/" +
               name + "\"}";
    };
    const std::string winPkg =
        "steamvr-voice-interface-for-muse-win64-b10.zip";
    const std::string linPkg =
        "steamvr-voice-interface-for-muse-linux-arm64-b10.tar.gz";
    std::string both =
        "{\"tag_name\":\"b10\",\"draft\":false,"
        "\"prerelease\":false,\"body\":\"notes\",\"assets\":[" +
        assetJson(winPkg, 100) + "," +
        assetJson(winPkg + ".sha256", 90) + "," +
        assetJson(linPkg, 200) + "," +
        assetJson(linPkg + ".sha256", 110) + "]}";
    ReleaseInfo info;
    CHECK(parseGitHubReleaseJson(both, standaloneAssetPattern(),
                                 info, err));
    CHECK(info.assetName == linPkg);
    CHECK(info.assetSize == 200);
    CHECK(info.checksumAssetName == linPkg + ".sha256");
    CHECK(parseGitHubReleaseJson(both, windowsAssetPattern(),
                                 info, err));
    CHECK(info.assetName == winPkg);
    CHECK(info.checksumAssetName == winPkg + ".sha256");
    CHECK(parseGitHubReleaseJson(both, defaultAssetPattern(),
                                 info, err));
#ifdef _WIN32
    CHECK(info.assetName == winPkg);
#else
    CHECK(info.assetName == linPkg);
#endif
    // A release without the standalone package is a clean
    // "no asset" error on the standalone pattern, not a
    // wrong-platform download.
    std::string winOnly =
        "{\"tag_name\":\"b10\",\"draft\":false,"
        "\"prerelease\":false,\"body\":\"notes\",\"assets\":[" +
        assetJson(winPkg, 100) + "]}";
    CHECK(!parseGitHubReleaseJson(winOnly,
                                  standaloneAssetPattern(), info,
                                  err));

    // ---- tar.gz fixture builders (stored-deflate gzip) ----
    auto crc32 = [](const uint8_t* d, size_t n) {
        uint32_t crc = 0xFFFFFFFFu;
        for (size_t i = 0; i < n; ++i) {
            crc ^= d[i];
            for (int k = 0; k < 8; ++k)
                crc = (crc & 1) ? (0xEDB88320u ^ (crc >> 1))
                                : (crc >> 1);
        }
        return crc ^ 0xFFFFFFFFu;
    };
    struct TarEntry {
        std::string name;
        char type = '0';
        int mode = 0644;
        std::string body;
        std::string linkName;
    };
    auto buildTar = [](const std::vector<TarEntry>& entries) {
        std::vector<uint8_t> tar;
        auto putStr = [&](size_t off, size_t len,
                          const std::string& v) {
            size_t at = tar.size() - 512 + off;
            for (size_t i = 0; i < len && i < v.size(); ++i)
                tar[at + i] = (uint8_t)v[i];
        };
        auto putOct = [&](size_t off, size_t len, uint64_t v) {
            char buf[32];
            std::snprintf(buf, sizeof(buf), "%0*llo",
                          (int)len - 1, (unsigned long long)v);
            putStr(off, len - 1, buf);
        };
        for (const TarEntry& e : entries) {
            tar.insert(tar.end(), 512, 0);
            putStr(0, 100, e.name);
            putOct(100, 8, (uint64_t)e.mode);
            putOct(108, 8, 0);
            putOct(116, 8, 0);
            putOct(124, 12, e.body.size());
            putOct(136, 12, 0);
            for (int i = 148; i < 156; ++i)
                tar[tar.size() - 512 + i] = ' ';
            tar[tar.size() - 512 + 156] = (uint8_t)e.type;
            putStr(157, 100, e.linkName);
            putStr(257, 6, "ustar");
            tar[tar.size() - 512 + 263] = '0';
            tar[tar.size() - 512 + 264] = '0';
            uint64_t sum = 0;
            for (size_t i = tar.size() - 512; i < tar.size(); ++i)
                sum += tar[i];
            char buf[16];
            std::snprintf(buf, sizeof(buf), "%06llo",
                          (unsigned long long)sum);
            putStr(148, 6, buf);
            tar[tar.size() - 512 + 154] = 0;
            tar[tar.size() - 512 + 155] = ' ';
            tar.insert(tar.end(), e.body.begin(), e.body.end());
            size_t pad = (512 - (e.body.size() % 512)) % 512;
            tar.insert(tar.end(), pad, 0);
        }
        tar.insert(tar.end(), 1024, 0);  // end-of-archive
        return tar;
    };
    auto buildGzip = [&](const std::vector<uint8_t>& raw) {
        std::vector<uint8_t> gz = {0x1f, 0x8b, 8, 0, 0,
                                   0,    0,    0, 0, 3};
        size_t pos = 0;
        do {
            size_t chunk =
                std::min<size_t>(raw.size() - pos, 65535);
            bool last = pos + chunk == raw.size();
            gz.push_back(last ? 1 : 0);  // stored, final?
            gz.push_back((uint8_t)(chunk & 255));
            gz.push_back((uint8_t)(chunk >> 8));
            uint16_t nlen = (uint16_t)~(uint16_t)chunk;
            gz.push_back((uint8_t)(nlen & 255));
            gz.push_back((uint8_t)(nlen >> 8));
            gz.insert(gz.end(), raw.begin() + pos,
                      raw.begin() + pos + chunk);
            pos += chunk;
        } while (pos < raw.size());
        uint32_t crc = crc32(raw.data(), raw.size());
        uint32_t isize = (uint32_t)raw.size();
        for (int i = 0; i < 4; ++i)
            gz.push_back((uint8_t)(crc >> (8 * i)));
        for (int i = 0; i < 4; ++i)
            gz.push_back((uint8_t)(isize >> (8 * i)));
        return gz;
    };
    auto writeBytes = [](const std::string& path,
                         const std::vector<uint8_t>& bytes) {
        fs::create_directories(fs::path(path).parent_path());
        std::ofstream out(path, std::ios::binary);
        out.write((const char*)bytes.data(),
                  (std::streamsize)bytes.size());
    };
    auto readText = [](const std::string& path) {
        std::ifstream in(path, std::ios::binary);
        return std::string((std::istreambuf_iterator<char>(in)),
                           std::istreambuf_iterator<char>());
    };

    const std::string base = "muse_voice_test_standalone";
    fs::remove_all(base, ec);
    const std::string top = "steamvr-voice-interface-for-muse-b10/";
    std::vector<TarEntry> good = {
        {top, '5', 0755, "", ""},
        {top + "steamvr-voice-interface-for-muse", '0', 0755,
         "fake standalone b10", ""},
        {top + "libopenvr_api.so", '0', 0755, "fake lib", ""},
        {top + "assets/input/actions.json", '0', 0644, "{}", ""},
        {top + std::string(configFileName()), '0', 0644,
         "adapter = logging\n", ""},
    };
    writeBytes(base + "/pkg.tar.gz", buildGzip(buildTar(good)));
    std::string root;
    CHECK(extractTarGzToStaging(base + "/pkg.tar.gz",
                                base + "/stage", root, err));
    CHECK(root == base + "/stage/" +
                      "steamvr-voice-interface-for-muse-b10");
    CHECK(readText(root + "/steamvr-voice-interface-for-muse") ==
          "fake standalone b10");
    CHECK(readText(root + "/assets/input/actions.json") == "{}");
#ifndef _WIN32
    // The executable bit survives extraction.
    CHECK((fs::status(root + "/steamvr-voice-interface-for-muse",
                      ec)
               .permissions() &
           fs::perms::owner_exec) != fs::perms::none);
#endif
    // Dispatch by package name.
    std::string root2;
    CHECK(extractPackageToStaging(base + "/pkg.tar.gz",
                                  base + "/stage2", root2, err));
    CHECK(readText(root2 + "/libopenvr_api.so") == "fake lib");

    // GNU longname and pax path entries name the next file.
    std::string longPath = top + std::string(120, 'd') + "/deep.txt";
    std::vector<TarEntry> longEntries = {
        {"./@LongLink", 'L', 0644, longPath + '\0', ""},
        {top + "truncated", '0', 0644, "deep", ""},
    };
    writeBytes(base + "/long.tar.gz",
               buildGzip(buildTar(longEntries)));
    CHECK(extractTarGzToStaging(base + "/long.tar.gz",
                                base + "/long-stage", root, err));
    CHECK(readText(base + "/long-stage/" + longPath) == "deep");
    std::string paxBody = "30 path=" + top + "pax.txt\n";
    // Fix the record length prefix to the real length.
    paxBody = std::to_string(paxBody.size()) + paxBody.substr(2);
    std::vector<TarEntry> paxEntries = {
        {"pax-header", 'x', 0644, paxBody, ""},
        {top + "placeholder", '0', 0644, "pax", ""},
    };
    writeBytes(base + "/pax.tar.gz",
               buildGzip(buildTar(paxEntries)));
    CHECK(extractTarGzToStaging(base + "/pax.tar.gz",
                                base + "/pax-stage", root, err));
    CHECK(readText(base + "/pax-stage/" + top + "pax.txt") ==
          "pax");

    // Hostile archives are rejected before anything escapes
    // the staging folder.
    auto expectReject = [&](const std::string& name,
                            const std::vector<TarEntry>& entries) {
        writeBytes(base + "/" + name + ".tar.gz",
                   buildGzip(buildTar(entries)));
        std::string r;
        CHECK(!extractTarGzToStaging(base + "/" + name + ".tar.gz",
                                     base + "/" + name + "-stage",
                                     r, err));
    };
    expectReject("evil-dotdot", {{"../evil.txt", '0', 0644, "x", ""}});
    expectReject("evil-abs", {{"/abs/evil.txt", '0', 0644, "x", ""}});
    expectReject("evil-nested",
                 {{top + "a/../../evil.txt", '0', 0644, "x", ""}});
    expectReject("evil-symlink",
                 {{top + "link", '2', 0777, "", "/etc/passwd"}});
    expectReject("evil-hardlink",
                 {{top + "link", '1', 0644, "", "/etc/passwd"}});
    expectReject("evil-device",
                 {{top + "dev", '3', 0644, "", ""}});
    CHECK(!fs::exists(base + "/evil.txt"));
    CHECK(!fs::exists("evil.txt"));

    // Corrupt gzip (trailer CRC flipped, truncated, not
    // gzip at all) is rejected.
    {
        std::vector<uint8_t> gz = buildGzip(buildTar(good));
        gz[gz.size() - 8] ^= 0xff;
        writeBytes(base + "/badcrc.tar.gz", gz);
        CHECK(!extractTarGzToStaging(base + "/badcrc.tar.gz",
                                     base + "/badcrc-stage", root,
                                     err));
        gz = buildGzip(buildTar(good));
        gz.resize(gz.size() / 2);
        writeBytes(base + "/trunc.tar.gz", gz);
        CHECK(!extractTarGzToStaging(base + "/trunc.tar.gz",
                                     base + "/trunc-stage", root,
                                     err));
        writeBytes(base + "/notgz.tar.gz",
                   {'n', 'o', 't', ' ', 'g', 'z', 'i', 'p'});
        CHECK(!extractTarGzToStaging(base + "/notgz.tar.gz",
                                     base + "/notgz-stage", root,
                                     err));
    }

    // Apply over a running standalone install: new program
    // and library land, the config survives, and the old
    // files remain as .update-old backups until cleanup.
    {
        std::string install = base + "/install";
        fs::create_directories(install + "/assets/input");
        std::ofstream(install +
                      "/steamvr-voice-interface-for-muse")
            << "fake standalone b9";
        std::ofstream(install + "/libopenvr_api.so") << "old lib";
        std::ofstream(install + "/" + configFileName())
            << "adapter = browser\n";
        std::string stagedRoot;
        CHECK(extractTarGzToStaging(base + "/pkg.tar.gz",
                                    base + "/apply-stage",
                                    stagedRoot, err));
        CHECK(applyStagedUpdate(install, stagedRoot, err));
        CHECK(readText(install +
                       "/steamvr-voice-interface-for-muse") ==
              "fake standalone b10");
        CHECK(readText(install + "/libopenvr_api.so") ==
              "fake lib");
        CHECK(readText(install + "/" + configFileName()) ==
              "adapter = browser\n");
        CHECK(readText(install +
                       "/steamvr-voice-interface-for-muse"
                       ".update-old") == "fake standalone b9");
        CHECK(readText(install + "/libopenvr_api.so.update-old") ==
              "old lib");
#ifndef _WIN32
        CHECK((fs::status(install +
                              "/steamvr-voice-interface-for-muse",
                          ec)
                   .permissions() &
               fs::perms::owner_exec) != fs::perms::none);
#endif
        // New version started: backups and the downloaded
        // b10 package/staging are leftovers; a pending b11
        // package is kept.
        fs::create_directories(install + "/updates");
        std::ofstream(install + "/updates/" + linPkg) << "x";
        std::ofstream(install + "/updates/" + linPkg + ".sha256")
            << "x";
        std::ofstream(install +
                      "/updates/steamvr-voice-interface-for-muse-"
                      "linux-arm64-b11.tar.gz")
            << "x";
        int removed = cleanupUpdateArtifacts(install, "b10");
        CHECK(removed >= 4);
        CHECK(!fs::exists(install +
                          "/steamvr-voice-interface-for-muse"
                          ".update-old"));
        CHECK(!fs::exists(install + "/updates/" + linPkg));
        CHECK(fs::exists(
            install + "/updates/steamvr-voice-interface-for-"
                      "muse-linux-arm64-b11.tar.gz"));
    }

    // Apply failure rolls the previous tree back: a staged
    // file under a path that is a regular file in the
    // install cannot be copied, and the already-replaced
    // file returns to its old contents.
    {
        std::string install = base + "/install2";
        fs::create_directories(install);
        std::ofstream(install + "/aaa.txt") << "old aaa";
        std::ofstream(install + "/blocker") << "a file";
        std::string staged = base + "/staged2";
        fs::create_directories(staged + "/blocker");
        std::ofstream(staged + "/aaa.txt") << "new aaa";
        std::ofstream(staged + "/blocker/inner.txt") << "inner";
        CHECK(!applyStagedUpdate(install, staged, err));
        CHECK(readText(install + "/aaa.txt") == "old aaa");
        CHECK(readText(install + "/blocker") == "a file");
    }
    fs::remove_all(base, ec);
}

static void testBranding() {
    // a17: project name + connected-Muse display name.
    CHECK(std::string(appName()) ==
          "SteamVR Voice Interface for Muse");
    // Resolution: config > detected > "Muse"; "auto" = detect.
    CHECK(resolveMuseName("", "") == "Muse");
    CHECK(resolveMuseName("auto", "MyMuse") == "MyMuse");
    CHECK(resolveMuseName("", "MyMuse") == "MyMuse");
    CHECK(resolveMuseName("Other", "MyMuse") == "Other");
    CHECK(resolveMuseName("  MyMuse  ", "") == "MyMuse");
    CHECK(resolveMuseName("", "Muse") == "Muse");
    CHECK(resolveMuseName("", "Sign in") == "Muse");
    CHECK(resolveMuseName("https://example.com", "") == "Muse");
    // Sanitizing / generic rejection.
    CHECK(sanitizeMuseName("  MyMuse   the  Wolf ") ==
          "MyMuse the Wolf");
    CHECK(sanitizeMuseName("").empty());
    CHECK(sanitizeMuseName(std::string(41, 'x')).empty());
    CHECK(isGenericMuseName("Muse"));
    CHECK(isGenericMuseName("Meta AI"));
    CHECK(!isGenericMuseName("MyMuse"));
    // Page-title extraction is conservative: chat titles are not
    // assistant names.
    CHECK(museNameFromPageTitle("MyMuse | Muse") == "MyMuse");
    CHECK(museNameFromPageTitle("Chat with MyMuse - Muse") ==
          "MyMuse");
    CHECK(museNameFromPageTitle("Talk to MyMuse") == "MyMuse");
    CHECK(museNameFromPageTitle("Muse").empty());
    CHECK(museNameFromPageTitle("Weekly shopping list | Muse")
              .empty());
    CHECK(museNameFromPageTitle("Sign in | Muse").empty());
    // ASCII reduction for the bitmap-font panels.
    CHECK(asciiDisplayName("MyMuse") == "MYMUSE");
    CHECK(asciiDisplayName("Muse") == "MUSE");
    CHECK(asciiDisplayName("サンプル") ==
          "MUSE");  // Japanese-only name: panel fallback
    CHECK(asciiDisplayName("MyMuse (Wolf)") == "MYMUSE WOLF");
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
        "{\"ok\":true,\"museName\":\"MyMuse\","
        "\"museNameSource\":\"talk-to\"}",
        page));
    CHECK(page.museName == "MyMuse");
    CHECK(page.museNameSource == "talk-to");
    // Config keys round-trip.
    const char* path = "muse_voice_test_branding.cfg";
    {
        FILE* f = std::fopen(path, "w");
        std::fputs("display_name = MyMuse\n"
                   "browser_name_selector = #who\n"
                   "browser_detect_name = false\n",
                   f);
        std::fclose(f);
    }
    Config cfg;
    std::string err;
    CHECK(loadConfig(path, cfg, err));
    CHECK(cfg.displayName == "MyMuse");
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
    pv.museName = "MYMUSE";
    CHECK(panel.render(pv));
    CHECK(!panel.render(pv));
    DashboardPanel dash;
    DashboardView dv;
    CHECK(dash.render(dv));
    dv.museName = "MYMUSE";
    CHECK(dash.render(dv));
    CHECK(!dash.render(dv));
}

static void testI18n() {
    // a21: language parsing + codes.
    CHECK(parseLanguage("ja") == Language::Japanese);
    CHECK(parseLanguage("japanese") == Language::Japanese);
    CHECK(parseLanguage("en") == Language::English);
    CHECK(parseLanguage("") == Language::English);
    CHECK(parseLanguage("fr") == Language::English);
    CHECK(std::string(languageCode(Language::Japanese)) == "ja");
    CHECK(std::string(languageCode(Language::English)) == "en");
    // String tables differ and are non-empty.
    CHECK(std::string(uiStrings(Language::English).start) ==
          "START CALL");
    // a38: 通話を開始／通話を終了 wording (not 会話を...).
    CHECK(std::string(uiStrings(Language::Japanese).start) ==
          "通話を開始");
    CHECK(std::string(uiStrings(Language::Japanese).end) ==
          "通話を終了");
    CHECK(std::string(uiStrings(Language::Japanese).start) != "START CALL");
    CHECK(std::string(statusText(Language::English, Status::Idle)) ==
          "IDLE");
    CHECK(std::string(statusText(Language::Japanese, Status::Idle)) !=
          "IDLE");
    CHECK(subtitleText(Language::Japanese, Status::Speaking, true,
                       "MUSE")
              .find("MUSE") != std::string::npos);
    // Known dynamic lines localize; unknown pass through.
    CHECK(localizeLine(Language::Japanese, "CONNECTED - READY") !=
          "CONNECTED - READY");
    CHECK(localizeLine(Language::Japanese, "CHECK UPDATE") !=
          "CHECK UPDATE");
    CHECK(localizeLine(Language::Japanese, "SOME ERROR DETAIL") ==
          "SOME ERROR DETAIL");
    CHECK(localizeLine(Language::English, "CONNECTED - READY") ==
          "CONNECTED - READY");
    // Settings detail line: actionable states localize,
    // variable parts (attempts / ports / seconds) survive,
    // and the English UI keeps the original strings.
    {
        const std::pair<const char*, const char*> details[] = {
            {"CONNECTION LOST: RECONNECTING",
             "接続が切れました：再接続中"},
            {"RECOVERY PROFILE: SIGN IN AGAIN",
             "復旧用プロファイル：再ログインを"},
            {"RECOVERY PROFILE: SIGN IN (1/3)",
             "復旧用プロファイル：ログインを（1/3）"},
            {"PAGE TIMED OUT: AUTO RELOADING (2/3)",
             "ページ応答なし：自動再読込中（2/3）"},
            {"PAGE TIMED OUT: AUTO RELOADING",
             "ページ応答なし：自動再読込中"},
            {"PAGE TIMED OUT: RELOAD IN BROWSER TAB",
             "ページ応答なし：タブで再読込を"},
            {"MANUAL RELAUNCH...",
             "ブラウザーを再起動しています…"},
            {"LAUNCHED CHROMIUM - WAITING FOR PORT 9335 (1/3)",
             "ブラウザー起動：接続待ち（1/3）"},
            {"LAUNCH FAILED: CHECK KIND/EXE",
             "起動失敗：種類／実行ファイル確認"},
            {"AUTO-LAUNCH OFF: PRESS RELAUNCH",
             "自動起動OFF：再起動で開始"},
            {"LIMIT HIT: CLOSE, THEN RELAUNCH",
             "起動上限：閉じてから再起動を"},
            {"BROWSER CLOSED? RELAUNCH 12S",
             "ブラウザー終了？12秒後に再起動"},
            {"PORT 9335 CLOSED: NO DEBUG PORT?",
             "ポート9335に接続できません"},
            {"CDP TIMEOUT P9335: RETRYING, AUTO RESTART IF "
             "STUCK",
             "ブラウザー応答なし：再試行中"},
            {"TAB CLOSED: RELAUNCH = NEW TAB",
             "タブが閉じました：再起動で新規"},
            {"RETRY IN 5S (TRY 3)", "5秒後に再試行（3回目）"},
            {"EXISTING BROWSER, PORT 9333",
             "起動中のブラウザーに接続中"},
            {"USE CHROMIUM / CHROME / EDGE",
             "Chromium／Chrome／Edgeを選択"},
            {"EMBEDDED: LOADING PAGE...",
             "ページを読み込んでいます…"},
            {"EMBEDDED WINDOW: SIGN IN IF ASKED",
             "必要なら内蔵画面でログインを"},
            {"SIGN IN IN THE EMBEDDED WINDOW",
             "内蔵画面でログインしてください"},
            {"EMBEDDED: SCRIPT ERROR (RETRYING)",
             "内蔵画面エラー：再試行中"},
            {"EMBEDDED: SCRIPT TIMEOUT (RETRYING)",
             "内蔵画面応答なし：再試行中"},
            {"RELAUNCH = RETRY",
             "「ブラウザーを再起動」で再試行"},
            {"RECOVERING (RELAUNCH = RETRY NOW)",
             "復旧中（再起動で今すぐ再試行）"},
            {"USE EXTERNAL BROWSER",
             "外部ブラウザーを使ってください"},
            {"USE BROWSER ADAPTER OR REBUILD WITH WEBVIEW2",
             "外部ブラウザーを使ってください"},
            {"WEBVIEW2LOADER.DLL NEXT TO EXE?",
             "WebView2Loader.dllがありません"},
            {"ENTRY POINT NOT FOUND",
             "WebView2の読み込みに失敗"},
            {"INSTALL EDGE WEBVIEW2 RUNTIME",
             "WebView2ランタイムが必要です"},
            {"TIMEOUT HTTP 503 (AUTO RELOADING...)",
             "ページ読み込み失敗（HTTP 503）：自動再読込中"},
            {"NAV TIMEOUT (RETRYING...)",
             "ページ読み込み失敗：再試行中"},
            {"SERVER_UNREACHABLE (RELAUNCH = RETRY)",
             "ページ読み込み失敗：再起動で再試行"},
        };
        for (const auto& [enLine, jaLine] : details) {
            CHECK(localizeLine(Language::Japanese, enLine) ==
                  jaLine);
            CHECK(localizeLine(Language::English, enLine) ==
                  enLine);
            // Fits the settings detail box (26 chars).
            size_t chars = 0;
            for (unsigned char ch : std::string(jaLine))
                if ((ch & 0xC0) != 0x80) ++chars;
            CHECK(chars <= 26);
        }
    }
    // a29: natural Japanese settings wording (no literal
    // calques like the old hand / global-input labels).
    const UiStrings& ja = uiStrings(Language::Japanese);
    // a47 wording.
    CHECK(std::string(ja.sectionFollow) ==
          "オーバーレイウィンドウの追従先");
    CHECK(std::string(ja.hmdFollowNote) ==
          "HMDに追従中はパネルの直接操作が無効になります");
    CHECK(std::string(ja.callStateStart) == "通話状態を起動");
    CHECK(std::string(ja.callStateEnd) == "通話状態を終了");
    CHECK(std::string(ja.tabDisplayInput) == "表示と入力");
    CHECK(std::string(ja.tabChatLog) == "チャットログ");
    CHECK(std::string(ja.desktopSettingsOn) ==
          "デスクトップに設定画面を表示：ON");
    CHECK(std::string(ja.desktopSettingsOff) ==
          "デスクトップに設定画面を表示：OFF");
    // b7: embedded-browser note wording.
    CHECK(std::string(ja.browserTabNote) ==
          "※内蔵ブラウザーの画面は「ブラウザー」タブで確認可能");
    CHECK(localizeLine(Language::Japanese,
                       "ERROR: FIREFOX NOT SUPPORTED YET") ==
          "エラー：Firefoxは未対応です");
    const UiStrings& en = uiStrings(Language::English);
    CHECK(std::string(en.sectionLaserAngle) ==
          "LASER POINTER ANGLE CHANGE");
    CHECK(std::string(en.browserTabNote) ==
          "NOTE: EMBEDDED VIEW IN BROWSER TAB");
    CHECK(std::string(en.openBindingUi) ==
          "OPEN STEAMVR BINDING SETTINGS");
    CHECK(std::string(en.tabDisplayInput) == "DISPLAY+INPUT");
    CHECK(std::string(ja.sectionBrowserKind).find("切り替えると") !=
          std::string::npos);
    CHECK(std::string(ja.openBindingUi) ==
          "SteamVRバインド設定を開く");
    // a41: talk mode / laser angle wording.
    CHECK(std::string(ja.talkModeLabel) == "話し方：");
    CHECK(std::string(ja.talkHold) == "長押し");
    CHECK(std::string(ja.talkToggle) == "トグル");
    CHECK(std::string(ja.sectionLaserAngle) ==
          "レーザーポインターの角度変更");
    CHECK(std::string(ja.chatKeepExpandedOn).find("全文表示中") == 0);
    // a30: user-specified wording.
    CHECK(std::string(ja.chatLogOn) == "ログの表示：オン");
    CHECK(std::string(ja.chatLogOff) == "ログの表示：オフ");
    CHECK(std::string(ja.embedded) == "内蔵ブラウザー");
    CHECK(std::string(ja.chatKeepExpandedOn) ==
          "全文表示中はログを消さない：ON");
    CHECK(std::string(ja.chatKeepExpandedOff) ==
          "全文表示中はログを消さない：OFF");
    CHECK(localizeLine(Language::Japanese, "UPDATE: NOT CHECKED") ==
          "アプリの更新：未確認");
    CHECK(localizeLine(Language::Japanese, "CHECK UPDATE") ==
          "更新を確認する");
    // Config round-trip: language = ja saves and reloads.
    const char* path = "muse_voice_test_language.cfg";
    std::remove(path);
    Config c = defaultConfig();
    CHECK(c.language == Language::English);
    c.language = Language::Japanese;
    CHECK(saveSettingsToConfig(path, c));
    Config loaded;
    std::string err;
    CHECK(loadConfig(path, loaded, err));
    CHECK(loaded.language == Language::Japanese);
    std::remove(path);
    // Rendering Japanese changes pixels (glyphs really drawn),
    // and the frame gate still holds for identical views.
    Panel panel;
    PanelView pv;
    pv.subtitle = subtitleText(Language::English, Status::Idle, false,
                               "MUSE");
    CHECK(panel.render(pv));
    std::vector<uint8_t> enFrame(panel.data(),
                                 panel.data() +
                                     Panel::kWidth * Panel::kHeight * 4);
    pv.language = Language::Japanese;
    pv.subtitle = subtitleText(Language::Japanese, Status::Idle, false,
                               "MUSE");
    CHECK(panel.render(pv));
    CHECK(std::memcmp(enFrame.data(), panel.data(), enFrame.size()) != 0);
    CHECK(!panel.render(pv));
    DashboardPanel dash;
    DashboardView dv;
    CHECK(dash.render(dv));
    dv.language = Language::Japanese;
    CHECK(dash.render(dv));
    CHECK(!dash.render(dv));
}

static void testAvatar() {
    // a24: base64 + fetch-result parsing (page renders pixels,
    // app never decodes PNG/JPEG itself).
    std::vector<uint8_t> bytes;
    CHECK(decodeBase64("aGVsbG8=", bytes));
    CHECK(std::string(bytes.begin(), bytes.end()) == "hello");
    CHECK(decodeBase64("aGVsbG8", bytes));  // padding optional
    CHECK(!decodeBase64("aGVs!G8=", bytes));
    CHECK(!decodeBase64("a===", bytes) || bytes.size() <= 1);
    // 2x2 red/green/blue/white image, base64 by hand via the
    // known encoding of the raw bytes.
    AvatarImage img;
    std::string why;
    // 8x8 solid teal (0,128,128,255) repeated: build the JSON
    // with a tiny local base64 encoder to avoid a giant literal.
    {
        std::vector<uint8_t> raw;
        for (int i = 0; i < 64; ++i) {
            raw.insert(raw.end(), {0, 128, 128, 255});
        }
        static const char* tbl =
            "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz"
            "0123456789+/";
        std::string b64;
        for (size_t i = 0; i < raw.size(); i += 3) {
            uint32_t v = raw[i] << 16;
            int n = 1;
            if (i + 1 < raw.size()) { v |= raw[i + 1] << 8; ++n; }
            if (i + 2 < raw.size()) { v |= raw[i + 2]; ++n; }
            b64 += tbl[(v >> 18) & 63];
            b64 += tbl[(v >> 12) & 63];
            b64 += n > 1 ? tbl[(v >> 6) & 63] : '=';
            b64 += n > 2 ? tbl[v & 63] : '=';
        }
        CHECK(parseAvatarFetchResult(
            "{\"ok\":true,\"w\":8,\"h\":8,\"rgba\":\"" + b64 + "\"}",
            img, &why));
        CHECK(img.valid() && img.width == 8 && img.height == 8);
        CHECK(img.rgba[1] == 128 && img.rgba[3] == 255);
    }
    CHECK(!parseAvatarFetchResult(
        "{\"ok\":false,\"error\":\"timeout\"}", img, &why));
    CHECK(why == "timeout");
    CHECK(!parseAvatarFetchResult("not json", img, &why));
    CHECK(!parseAvatarFetchResult(
        "{\"ok\":true,\"w\":9999,\"h\":8,\"rgba\":\"\"}", img, &why));
    CHECK(!parseAvatarFetchResult(
        "{\"ok\":true,\"w\":8,\"h\":8,\"rgba\":\"aGVsbG8=\"}", img,
        &why));  // size mismatch

    // Fetch policy: new URL fetches, same URL retries at
    // growing intervals forever (a48), fetched URL never
    // refetches.
    CHECK(avatarFetchDue("u1", "", "", 0, 0));
    CHECK(!avatarFetchDue("", "", "", 0, 999));
    CHECK(!avatarFetchDue("u1", "u1", "u1", 1, 999));
    CHECK(!avatarFetchDue("u1", "", "u1", 1, 5));
    CHECK(avatarFetchDue("u1", "", "u1", 1, 20));
    CHECK(!avatarFetchDue("u1", "", "u1", 3, 60));
    CHECK(avatarFetchDue("u1", "", "u1", 3, 120));
    CHECK(avatarFetchDue("u1", "", "u1", 9, 999));
    CHECK(avatarFetchDue("u2", "u1", "u1", 3, 0));  // changed

    // Probe JS carries avatar detection + selector; fetch JS
    // embeds the URL and renders via canvas.
    BrowserConfig bc;
    bc.avatarSelector = "#muse-avatar";
    std::string js = buildBrowserActionJs("state", bc);
    CHECK(js.find("#muse-avatar") != std::string::npos);
    CHECK(js.find("avatarCandidate") != std::string::npos);
    CHECK(js.find("avatarUrl") != std::string::npos);
    // a31: heuristic scans are guarded so a throw cannot break
    // core state reporting, and the avatar scan is cached
    // instead of re-walking layout on every poll.
    CHECK(js.find("try{ av=avatarCandidate(); }") !=
          std::string::npos);
    CHECK(js.find("try{ ch=inCall?chatMessages()") !=
          std::string::npos);
    CHECK(js.find("__museVoiceAvatarCache") != std::string::npos);
    bc.detectAvatar = false;
    CHECK(buildBrowserActionJs("state", bc)
              .find("detectAvatar:false") != std::string::npos);
    std::string fetchJs =
        buildBrowserAvatarFetchJs("https://example.com/a.png");
    CHECK(fetchJs.find("https://example.com/a.png") !=
          std::string::npos);
    CHECK(fetchJs.find("getImageData") != std::string::npos);
    CHECK(buildEmbeddedAvatarFetchJs("https://example.com/a.png")
              .find("__museVoiceResult") != std::string::npos);
    BrowserPageState page;
    CHECK(parseBrowserPageState(
        "{\"ok\":true,\"avatarUrl\":\"https://example.com/a.png\","
        "\"avatarSource\":\"img\",\"avatarDiag\":\"imgs=3 best=90\"}",
        page));
    CHECK(page.avatarSource == "img");
    CHECK(page.avatarDiag == "imgs=3 best=90");

    // Config keys round-trip.
    const char* path = "muse_voice_test_avatar.cfg";
    {
        FILE* f = std::fopen(path, "w");
        std::fputs("browser_avatar_selector = #who img\n"
                   "browser_detect_avatar = false\n",
                   f);
        std::fclose(f);
    }
    Config cfg;
    std::string err;
    CHECK(loadConfig(path, cfg, err));
    CHECK(cfg.browser.avatarSelector == "#who img");
    CHECK(!cfg.browser.detectAvatar);
    CHECK(defaultConfig().browser.detectAvatar);
    std::remove(path);

    // Rendering: avatar replaces the generic mark in panel,
    // dashboard and thumbnail; removing it restores the mark.
    // (Abstract preview image only -- no character design.)
    Panel panel;
    PanelView pv;
    pv.subtitle = "HOLD TALK OR PRESS START";
    CHECK(panel.render(pv));
    std::vector<uint8_t> generic(panel.data(),
                                 panel.data() + Panel::kWidth *
                                                    Panel::kHeight * 4);
    pv.avatar = makePreviewAvatarImage();
    CHECK(panel.render(pv));
    CHECK(std::memcmp(generic.data(), panel.data(),
                      generic.size()) != 0);
    CHECK(!panel.render(pv));  // frame gate still holds
    // Center of the icon is avatar-colored, not the mark's
    // dark inner disc / amber dot.
    const uint8_t* center =
        panel.data() + (88 * Panel::kWidth + 88) * 4;
    CHECK(center[3] > 200);
    CHECK(center[2] > 100);  // preview gradient is blue-ish
    pv.avatar = nullptr;
    CHECK(panel.render(pv));
    CHECK(std::memcmp(generic.data(), panel.data(),
                      generic.size()) == 0);

    DashboardPanel dash;
    DashboardView dv;
    CHECK(dash.render(dv));
    dv.avatar = makePreviewAvatarImage();
    CHECK(dash.render(dv));
    CHECK(!dash.render(dv));

    std::vector<uint8_t> thumbGeneric(
        DashboardPanel::kThumbSize * DashboardPanel::kThumbSize * 4);
    std::vector<uint8_t> thumbAvatar(thumbGeneric.size());
    DashboardPanel::renderThumbnail(thumbGeneric.data());
    DashboardPanel::renderThumbnail(thumbAvatar.data(),
                                    makePreviewAvatarImage());
    CHECK(std::memcmp(thumbGeneric.data(), thumbAvatar.data(),
                      thumbGeneric.size()) != 0);
}

static void testChatLog() {
    // a25: seconds clamp + preset stepping.
    CHECK(clampChatLogSeconds(0) == kChatLogSecondsMin);
    CHECK(clampChatLogSeconds(999) == kChatLogSecondsMax);
    CHECK(clampChatLogSeconds(8) == 8);
    CHECK(chatLogSecondsStep(8, 1) == 10);
    CHECK(chatLogSecondsStep(8, -1) == 5);
    CHECK(chatLogSecondsStep(60, 1) == 60);
    CHECK(chatLogSecondsStep(3, -1) == 3);
    CHECK(chatLogSecondsStep(7, 1) == 8);
    CHECK(chatLogSecondsStep(7, -1) == 5);

    // Baseline: existing history does not pop up. b7: the
    // settle window after the baseline is absorbed first
    // (settle0..2 join the snapshot), so the checks below
    // start from the steady state.
    ChatLogPopups pop;
    pop.setEnabled(true);
    pop.setSeconds(8);
    settleChatBaseline(pop,
                       {{"user", "old"}, {"muse", "history"}}, 0);
    CHECK(pop.entries().empty());
    // A new message pops; identical snapshot is a no-op.
    CHECK(pop.update({{"user", "old"}, {"muse", "history"},
                      {"muse", "settle0"}, {"muse", "settle1"},
                      {"muse", "settle2"}, {"user", "hello"}},
                     1));
    CHECK(pop.entries().size() == 1);
    CHECK(pop.entries()[0].role == "user");
    CHECK(!pop.update({{"user", "old"}, {"muse", "history"},
                       {"muse", "settle0"}, {"muse", "settle1"},
                       {"muse", "settle2"}, {"user", "hello"}},
                      2));
    // Streaming: the last message growing refreshes its popup
    // in place and pushes the expiry out.
    CHECK(pop.update({{"user", "old"}, {"muse", "history"},
                      {"muse", "settle0"}, {"muse", "settle1"},
                      {"muse", "settle2"}, {"user", "hello"},
                      {"muse", "Hi"}},
                     3));
    CHECK(pop.entries().size() == 2);
    CHECK(pop.update({{"user", "old"}, {"muse", "history"},
                      {"muse", "settle0"}, {"muse", "settle1"},
                      {"muse", "settle2"}, {"user", "hello"},
                      {"muse", "Hi there"}},
                     6));
    CHECK(pop.entries().size() == 2);
    CHECK(pop.entries()[1].text == "Hi there");
    CHECK(pop.entries()[1].updatedAt == 6);
    // Expiry is per entry, seconds after its last update.
    CHECK(!pop.expire(8.9));       // user entry: 1+8=9 not yet
    CHECK(pop.expire(9.0));        // user entry expires
    CHECK(pop.entries().size() == 1);
    CHECK(!pop.expire(13.9));      // muse entry: 6+8=14
    CHECK(pop.expire(14.0));
    CHECK(pop.entries().empty());
    CHECK(!pop.visible());

    // Disabled: no popups, and re-enabling does not replay.
    pop.setEnabled(false);
    CHECK(!pop.update({{"user", "while off"}}, 20));
    CHECK(pop.entries().empty());
    pop.setEnabled(true);
    // b7: re-enabling re-arms the baseline and its settle
    // window, so the backlog (and the settle polls) stay
    // silent; only a message after that pops.
    settleChatBaseline(pop, {{"user", "while off"}}, 21);
    CHECK(pop.entries().empty());
    CHECK(pop.update({{"user", "while off"},
                      {"muse", "settle0"}, {"muse", "settle1"},
                      {"muse", "settle2"}, {"muse", "back"}},
                     22));
    CHECK(pop.entries().size() == 1);
    // Turning off clears live popups immediately.
    pop.setEnabled(false);
    CHECK(pop.entries().empty());

    // At most kMaxVisible bubbles; oldest fall off.
    ChatLogPopups many;
    many.setSeconds(60);
    settleChatBaseline(many, {{"user", "1"}}, 0);
    many.update({{"user", "1"}, {"muse", "settle0"},
                 {"muse", "settle1"}, {"muse", "settle2"},
                 {"muse", "2"}, {"user", "3"}, {"muse", "4"}},
                1);
    CHECK(many.entries().size() == ChatLogPopups::kMaxVisible);
    CHECK(many.entries()[0].text == "2");

    // Wrapping: English breaks at spaces, Japanese anywhere,
    // overlong text ellipsizes within maxLines.
    auto lines = wrapChatText("hello world this is a test", 120, 3);
    CHECK(lines.size() >= 2);
    for (const std::string& l : lines) CHECK(l.size() <= 12);
    auto ja = wrapChatText(
        "手首のUIの上にチャットのログを表示できる？", 160, 3);
    CHECK(ja.size() >= 2 && ja.size() <= 3);
    std::string longText;
    for (int i = 0; i < 40; ++i) longText += "word ";
    auto ell = wrapChatText(longText, 120, 2);
    CHECK(ell.size() == 2);
    CHECK(ell[1].size() >= 3 &&
          ell[1].compare(ell[1].size() - 3, 3, "…") == 0);

    // Kinsoku (a27): 、。small kana / ー must not start a
    // line (squeezed onto the previous line), and an opening
    // bracket must not end a line. Width 64px = 4 Japanese
    // cells at the popup scale.
    auto kin = wrapChatText("あいうえ。かき", 64, 3);
    CHECK(kin.size() == 2);
    CHECK(kin[0] == "あいうえ。");
    CHECK(kin[1] == "かき");
    auto kin2 = wrapChatText("あいうえ、かき", 64, 3);
    CHECK(kin2.size() == 2 && kin2[0] == "あいうえ、");
    auto kin3 = wrapChatText("あいうえっか", 64, 3);
    CHECK(kin3.size() == 2 && kin3[0] == "あいうえっ");
    auto kin4 = wrapChatText("あいう（えお", 64, 3);
    CHECK(kin4.size() == 2);
    CHECK(kin4[0] == "あいう");
    CHECK(kin4[1] == "（えお");

    // Japanese-mode Latin (a28): ASCII glyphs come from the
    // embedded Japanese face with proportional advances, so
    // Latin inside Japanese text matches the Japanese type.
    // English mode keeps the fixed 12px advance at scale 2.
    CHECK(jpGlyphPixel('A', 0, 0) >= 0);
    CHECK(jpGlyphPixel('a', 0, 0) >= 0);
    CHECK(jpLatinAdvancePx('i', 2) < jpLatinAdvancePx('M', 2));
    CHECK(jpLatinAdvancePx(' ', 2) > 0);
    CHECK(jpLatinAdvancePx(' ', 2) < jpLatinAdvancePx('A', 2));
    // Digits are tabular in this face (version labels and
    // counters do not jitter), and advances scale with the
    // text scale.
    CHECK(jpLatinAdvancePx('0', 2) == jpLatinAdvancePx('9', 2));
    CHECK(jpLatinAdvancePx('M', 4) >= 2 * jpLatinAdvancePx('M', 2) - 1);
    CHECK(jpLatinAdvancePx('M', 4) <= 2 * jpLatinAdvancePx('M', 2) + 1);
    CHECK(jpLatinAdvancePx(0x3042, 2) == -1);  // not ASCII
    // Wrapping measures Japanese-mode Latin proportionally:
    // narrow letters fit more per line than the fixed cell.
    auto jaLatin = wrapChatText("iiiiiiiiiiiiiiiiiiii", 120, 3,
                                Language::Japanese);
    auto enLatin = wrapChatText("iiiiiiiiiiiiiiiiiiii", 120, 3,
                                Language::English);
    CHECK(jaLatin.size() == 1);
    CHECK(enLatin.size() >= 2);

    // Glyph placement (a27): punctuation keeps its natural
    // position in the em box instead of being centered.
    // 。、 sit bottom-left, （ hugs the right edge, ） the
    // left, and っ sits low.
    // a45: glyphs are 48x48 now (16x16 before); thresholds
    // below are the old ones x3.
    auto inkBox = [](uint32_t cp, int& x0, int& y0, int& x1,
                     int& y1) {
        x0 = y0 = 48;
        x1 = y1 = -1;
        for (int y = 0; y < 48; ++y)
            for (int x = 0; x < 48; ++x)
                if (jpGlyphPixel(cp, x, y) > 0) {
                    x0 = std::min(x0, x);
                    y0 = std::min(y0, y);
                    x1 = std::max(x1, x);
                    y1 = std::max(y1, y);
                }
    };
    int x0, y0, x1, y1;
    inkBox(0x3002, x0, y0, x1, y1);  // 。
    CHECK(x1 <= 23 && y0 >= 27);
    inkBox(0x3001, x0, y0, x1, y1);  // 、
    CHECK(x1 <= 23 && y0 >= 27);
    inkBox(0xFF08, x0, y0, x1, y1);  // （
    CHECK(x0 >= 24);
    inkBox(0xFF09, x0, y0, x1, y1);  // ）
    CHECK(x1 <= 23);
    inkBox(0x3063, x0, y0, x1, y1);  // っ
    CHECK(y0 >= 12);
    // a45: out-of-cell glyph reads are rejected, and the
    // 48px source carries intermediate gray levels (smooth
    // edges), not just on/off pixels.
    CHECK(jpGlyphPixel('A', 48, 0) == -1);
    CHECK(jpGlyphPixel('A', 0, 48) == -1);
    bool hasGray = false;
    for (int y = 0; y < 48 && !hasGray; ++y)
        for (int x = 0; x < 48; ++x) {
            int v = jpGlyphPixel(0x3042, x, y);  // あ
            if (v > 0 && v < 255) hasGray = true;
        }
    CHECK(hasGray);

    // Rendering: bubbles draw (incl. kanji outside the old UI
    // subset), frame gate holds, empty view is transparent.
    ChatPopupPanel panel;
    ChatPopupView v;
    v.now = 100;
    v.seconds = 8;
    v.language = Language::Japanese;
    v.museName = "MyMuse";
    v.entries = {{"user", "猫と龍の話をしよう", 99, 99},
                 {"muse", "いいね、聞かせて。", 99.5, 99.5}};
    CHECK(panel.render(v));
    CHECK(!panel.render(v));
    int opaque = 0;
    for (int i = 0; i < ChatPopupPanel::kWidth *
                            ChatPopupPanel::kHeight;
         ++i)
        if (panel.data()[i * 4 + 3] > 200) ++opaque;
    CHECK(opaque > 10000);
    v.entries.clear();
    CHECK(panel.render(v));
    opaque = 0;
    for (int i = 0; i < ChatPopupPanel::kWidth *
                            ChatPopupPanel::kHeight;
         ++i)
        if (panel.data()[i * 4 + 3] > 0) ++opaque;
    CHECK(opaque == 0);

    // a28: Latin-only chat text renders differently in
    // Japanese mode (embedded face) vs English mode (5x7
    // pixel font), even with no Japanese characters present.
    {
        ChatPopupPanel latinPanel;
        ChatPopupView lv;
        lv.now = 100;
        lv.seconds = 8;
        lv.museName = "MyMuse";
        lv.entries = {{"muse", "WebView2 UI a28", 99, 99}};
        lv.language = Language::English;
        CHECK(latinPanel.render(lv));
        std::vector<uint8_t> enFrame(
            latinPanel.data(),
            latinPanel.data() + ChatPopupPanel::kWidth *
                                    ChatPopupPanel::kHeight * 4);
        lv.language = Language::Japanese;
        CHECK(latinPanel.render(lv));
        CHECK(std::memcmp(enFrame.data(), latinPanel.data(),
                          enFrame.size()) != 0);
        CHECK(!latinPanel.render(lv));
    }

    // a26: long entries collapse to 3 lines (4th line onward
    // hidden), the arrow expands to the full text, and
    // collapsing folds back to 3 lines.
    {
        std::string longJa;
        for (int i = 0; i < 12; ++i)
            longJa += "これは長い返答のテストです。";
        ChatPopupView lv;
        lv.now = 100;
        lv.seconds = 8;
        lv.language = Language::Japanese;
        lv.entries = {{"muse", longJa, 99, 99, false}};
        auto layout = chatPopupLayout(lv);
        CHECK(layout.size() == 1);
        CHECK(layout[0].expandable);
        CHECK(!layout[0].expanded);
        CHECK(layout[0].lines.size() == 3);  // exactly 3 lines
        int collapsedH = layout[0].h;
        // Arrow hit-test: centre hits, bubble body misses.
        int ax = layout[0].arrowX + layout[0].arrowW / 2;
        int ay = layout[0].arrowY + layout[0].arrowH / 2;
        CHECK(ChatPopupPanel::hitTestArrow(lv, ax, ay) == 0);
        CHECK(ChatPopupPanel::hitTestArrow(
                  lv, layout[0].x + 30, layout[0].y + 40) == -1);
        // Expanded: every line shows, bubble grows upward
        // (bottom edge stays put, top moves up).
        lv.entries[0].expanded = true;
        auto layout2 = chatPopupLayout(lv);
        CHECK(layout2.size() == 1);
        CHECK(layout2[0].expanded);
        CHECK(layout2[0].lines.size() > 3);
        CHECK(layout2[0].h > collapsedH);
        CHECK(layout2[0].y + layout2[0].h ==
              layout[0].y + layout[0].h);
        CHECK(layout2[0].y >= 4);
        // Short entries get no arrow.
        lv.entries = {{"muse", "short", 99, 99, false}};
        auto layout3 = chatPopupLayout(lv);
        CHECK(layout3.size() == 1);
        CHECK(!layout3[0].expandable);
        CHECK(ChatPopupPanel::hitTestArrow(lv, ax, ay) == -1);
        // Rendering both forms changes pixels (arrow drawn).
        ChatPopupPanel lp;
        lv.entries = {{"muse", longJa, 99, 99, false}};
        CHECK(lp.render(lv));
        lv.entries[0].expanded = true;
        lv.hoverEntry = 0;
        CHECK(lp.render(lv));
    }
    // a26: keep-expanded pins an expanded entry past its
    // display seconds; collapsing restarts the timer. With
    // keep-expanded off, expanded entries expire normally.
    {
        ChatLogPopups pin;
        pin.setSeconds(8);
        pin.setKeepExpanded(true);
        settleChatBaseline(pin, {{"user", "before"}}, 0);
        pin.update({{"user", "before"}, {"muse", "settle0"},
                    {"muse", "settle1"}, {"muse", "settle2"},
                    {"muse", "long reply"}},
                   1);
        CHECK(pin.entries().size() == 1);
        CHECK(!pin.toggleExpanded(5, 2));  // out of range
        CHECK(pin.toggleExpanded(0, 2));
        CHECK(pin.entries()[0].expanded);
        CHECK(!pin.expire(100));  // pinned: never expires
        CHECK(pin.entries().size() == 1);
        // New messages do not evict the pinned entry.
        pin.update({{"user", "before"}, {"muse", "settle0"},
                    {"muse", "settle1"}, {"muse", "settle2"},
                    {"muse", "long reply"}, {"user", "a"},
                    {"muse", "b"}, {"user", "c"}},
                   101);
        bool stillThere = false;
        for (const auto& e : pin.entries())
            if (e.text == "long reply" && e.expanded)
                stillThere = true;
        CHECK(stillThere);
        // Collapse: timer restarts from the collapse moment.
        size_t idx = 0;
        for (size_t i = 0; i < pin.entries().size(); ++i)
            if (pin.entries()[i].text == "long reply") idx = i;
        CHECK(pin.toggleExpanded(idx, 200));
        CHECK(!pin.entries()[idx].expanded);
        pin.expire(207.9);  // other entries may expire here
        bool survived = false;
        for (const auto& e : pin.entries())
            if (e.text == "long reply") survived = true;
        CHECK(survived);  // timer restarted at collapse (200+8)
        CHECK(pin.expire(208.0));
        survived = false;
        for (const auto& e : pin.entries())
            if (e.text == "long reply") survived = true;
        CHECK(!survived);
        // Keep-expanded off: expanded still expires.
        ChatLogPopups nopin;
        nopin.setSeconds(8);
        nopin.setKeepExpanded(false);
        settleChatBaseline(nopin, {{"user", "before"}}, 0);
        nopin.update({{"user", "before"}, {"muse", "settle0"},
                      {"muse", "settle1"}, {"muse", "settle2"},
                      {"muse", "long reply"}},
                     1);
        CHECK(nopin.toggleExpanded(0, 2));
        CHECK(nopin.expire(9.0));
        CHECK(nopin.entries().empty());
    }

    // a43: chat-log text size (small = pre-a43 geometry).
    {
        CHECK(parseChatLogFontSize("small") ==
              ChatLogFontSize::Small);
        CHECK(parseChatLogFontSize("medium") ==
              ChatLogFontSize::Medium);
        CHECK(parseChatLogFontSize("large") ==
              ChatLogFontSize::Large);
        CHECK(parseChatLogFontSize("") == ChatLogFontSize::Small);
        CHECK(parseChatLogFontSize("bogus") ==
              ChatLogFontSize::Small);
        CHECK(std::string(chatLogFontSizeCode(
                  ChatLogFontSize::Medium)) == "medium");
        CHECK(chatFontMetrics(ChatLogFontSize::Small).textScale == 2);
        CHECK(chatFontMetrics(ChatLogFontSize::Medium).textScale == 3);
        CHECK(chatFontMetrics(ChatLogFontSize::Large).textScale == 4);
        // Bigger text wraps to more lines at the same width.
        std::string text;
        for (int i = 0; i < 10; ++i)
            text += "これは文字サイズのテストです。";
        auto wSmall = wrapChatText(text, 568, 30, Language::Japanese,
                                   ChatLogFontSize::Small);
        auto wLarge = wrapChatText(text, 568, 30, Language::Japanese,
                                   ChatLogFontSize::Large);
        CHECK(wLarge.size() > wSmall.size());
        // Layout: collapsed stays 3 lines, bubble grows with
        // the font; expanded large still fits the strip.
        ChatPopupView fv;
        fv.now = 100;
        fv.seconds = 8;
        fv.language = Language::Japanese;
        fv.entries = {{"muse", text, 99, 99, false}};
        int prevH = 0;
        for (ChatLogFontSize size :
             {ChatLogFontSize::Small, ChatLogFontSize::Medium,
              ChatLogFontSize::Large}) {
            fv.fontSize = size;
            auto lay = chatPopupLayout(fv);
            CHECK(lay.size() == 1);
            CHECK(lay[0].expandable);
            CHECK(lay[0].lines.size() == 3);
            CHECK(lay[0].h > prevH);
            prevH = lay[0].h;
            CHECK(ChatPopupPanel::hitTestArrow(
                      fv, lay[0].arrowX + lay[0].arrowW / 2,
                      lay[0].arrowY + lay[0].arrowH / 2) == 0);
        }
        fv.fontSize = ChatLogFontSize::Large;
        fv.entries[0].expanded = true;
        auto layBig = chatPopupLayout(fv);
        CHECK(layBig.size() == 1);
        CHECK(layBig[0].y >= 4);
        CHECK(layBig[0].lines.size() > 3);
        // Rendering differs per size.
        ChatPopupPanel fp;
        fv.entries[0].expanded = false;
        fv.fontSize = ChatLogFontSize::Small;
        CHECK(fp.render(fv));
        fv.fontSize = ChatLogFontSize::Medium;
        CHECK(fp.render(fv));
        fv.fontSize = ChatLogFontSize::Large;
        CHECK(fp.render(fv));
        CHECK(!fp.render(fv));
    }

    // a44: chat-log popup size (medium = pre-a44 size, the
    // default), independent of the text size.
    {
        CHECK(parseChatLogPopupSize("small") ==
              ChatLogPopupSize::Small);
        CHECK(parseChatLogPopupSize("medium") ==
              ChatLogPopupSize::Medium);
        CHECK(parseChatLogPopupSize("large") ==
              ChatLogPopupSize::Large);
        CHECK(parseChatLogPopupSize("") ==
              ChatLogPopupSize::Medium);
        CHECK(parseChatLogPopupSize("bogus") ==
              ChatLogPopupSize::Medium);
        CHECK(std::string(chatLogPopupSizeCode(
                  ChatLogPopupSize::Medium)) == "medium");
        CHECK(chatLogPopupScale(ChatLogPopupSize::Medium) ==
              1.0f);
        CHECK(chatLogPopupScale(ChatLogPopupSize::Small) < 1.0f);
        CHECK(chatLogPopupScale(ChatLogPopupSize::Large) > 1.0f);
        CHECK(chatLogPopupWidthMeters(
                  0.20f, ChatLogPopupSize::Medium) == 0.20f);
        CHECK(chatLogPopupWidthMeters(
                  0.20f, ChatLogPopupSize::Small) < 0.20f);
        CHECK(chatLogPopupWidthMeters(
                  0.20f, ChatLogPopupSize::Large) > 0.20f);
        CHECK(Config{}.chatLogPopupSize ==
              ChatLogPopupSize::Medium);
        // a45: texture size follows the popup size at a
        // constant pixels-per-meter, so glyphs keep their
        // physical size when only the popup size changes.
        CHECK(chatPopupTextureWidth(ChatLogPopupSize::Medium) ==
              ChatPopupPanel::kWidth);
        CHECK(chatPopupTextureHeight(ChatLogPopupSize::Medium) ==
              ChatPopupPanel::kHeight);
        CHECK(chatPopupTextureWidth(ChatLogPopupSize::Small) <
              ChatPopupPanel::kWidth);
        CHECK(chatPopupTextureWidth(ChatLogPopupSize::Large) >
              ChatPopupPanel::kWidth);
        for (ChatLogPopupSize ps :
             {ChatLogPopupSize::Small, ChatLogPopupSize::Medium,
              ChatLogPopupSize::Large}) {
            float ppm = chatPopupTextureWidth(ps) /
                        chatLogPopupWidthMeters(0.20f, ps);
            CHECK(std::fabs(ppm - ChatPopupPanel::kWidth / 0.20f) <
                  20.0f);
        }
        // Every text-size x popup-size combination lays out
        // inside the strip and renders.
        std::string text;
        for (int i = 0; i < 10; ++i)
            text += "これはポップアップのテストです。";
        for (ChatLogFontSize fs :
             {ChatLogFontSize::Small, ChatLogFontSize::Medium,
              ChatLogFontSize::Large}) {
            for (ChatLogPopupSize ps :
                 {ChatLogPopupSize::Small,
                  ChatLogPopupSize::Medium,
                  ChatLogPopupSize::Large}) {
                ChatPopupView v;
                v.now = 100;
                v.seconds = 8;
                v.language = Language::Japanese;
                v.fontSize = fs;
                v.popupSize = ps;
                v.entries = {{"muse", text, 99, 99, true}};
                auto lay = chatPopupLayout(v);
                CHECK(lay.size() == 1);
                CHECK(lay[0].y >= 4);
                CHECK(lay[0].y + lay[0].h <=
                      chatPopupTextureHeight(ps));
                CHECK(lay[0].x + lay[0].w <=
                      chatPopupTextureWidth(ps));
                ChatPopupPanel panel;
                CHECK(panel.render(v));
                CHECK(panel.width() == chatPopupTextureWidth(ps));
                CHECK(panel.height() ==
                      chatPopupTextureHeight(ps));
                CHECK(!panel.render(v));
            }
        }
        // a45 independence: at a fixed text size, a larger
        // popup is a wider bubble fitting more text per line
        // (fewer wrapped lines), while the glyph metrics are
        // untouched; at a fixed popup size, a larger text
        // size wraps to more lines in the same bubble width.
        {
            ChatPopupView v;
            v.now = 100;
            v.seconds = 8;
            v.language = Language::Japanese;
            v.fontSize = ChatLogFontSize::Medium;
            v.entries = {{"muse", text, 99, 99, true}};
            v.popupSize = ChatLogPopupSize::Small;
            auto layS = chatPopupLayout(v);
            v.popupSize = ChatLogPopupSize::Large;
            auto layL = chatPopupLayout(v);
            CHECK(layS.size() == 1 && layL.size() == 1);
            CHECK(layL[0].w > layS[0].w);
            CHECK(layL[0].lines.size() < layS[0].lines.size());
            v.popupSize = ChatLogPopupSize::Medium;
            v.fontSize = ChatLogFontSize::Small;
            auto layFs = chatPopupLayout(v);
            v.fontSize = ChatLogFontSize::Large;
            auto layFl = chatPopupLayout(v);
            CHECK(layFs[0].w == layFl[0].w);
            CHECK(layFl[0].lines.size() > layFs[0].lines.size());
            CHECK(layFl[0].h > layFs[0].h);
            // Collapsed stays 3 lines at every combination,
            // and the arrow hit-test follows the layout.
            v.entries[0].expanded = false;
            for (ChatLogFontSize fs :
                 {ChatLogFontSize::Small, ChatLogFontSize::Medium,
                  ChatLogFontSize::Large})
                for (ChatLogPopupSize ps :
                     {ChatLogPopupSize::Small,
                      ChatLogPopupSize::Medium,
                      ChatLogPopupSize::Large}) {
                    v.fontSize = fs;
                    v.popupSize = ps;
                    auto lay = chatPopupLayout(v);
                    CHECK(lay.size() == 1);
                    CHECK(lay[0].lines.size() == 3);
                    CHECK(ChatPopupPanel::hitTestArrow(
                              v, lay[0].arrowX + lay[0].arrowW / 2,
                              lay[0].arrowY + lay[0].arrowH / 2) ==
                          0);
                }
        }
        // Display tab: popup-size buttons hit-test on the
        // display tab only, and the preview changes with it.
        DashboardView dv;
        dv.language = Language::Japanese;
        dv.tab = SettingsTab::ChatLog;
        auto hitPopup = [&](DashboardButton want) {
            for (int y = 0; y < DashboardPanel::kHeight; y += 2)
                for (int x = 0; x < DashboardPanel::kWidth;
                     x += 2)
                    if (DashboardPanel::hitTest(x, y, dv.tab) == want)
                        return true;
            return false;
        };
        CHECK(hitPopup(DashboardButton::ChatPopupSmall));
        CHECK(hitPopup(DashboardButton::ChatPopupMedium));
        CHECK(hitPopup(DashboardButton::ChatPopupLarge));
        dv.tab = SettingsTab::Call;
        CHECK(!hitPopup(DashboardButton::ChatPopupLarge));
        dv.tab = SettingsTab::ChatLog;
        DashboardPanel dp;
        dv.chatLogPopupSize = ChatLogPopupSize::Small;
        CHECK(dp.render(dv));
        dv.chatLogPopupSize = ChatLogPopupSize::Medium;
        CHECK(dp.render(dv));
        dv.chatLogPopupSize = ChatLogPopupSize::Large;
        CHECK(dp.render(dv));
        CHECK(!dp.render(dv));
    }

    // a46: role resolution + animation smoothness.
    {
        // A role that resolves a poll late is adopted into
        // the live popup, not re-popped as a duplicate.
        ChatLogPopups rp;
        rp.setEnabled(true);
        rp.setSeconds(8);
        settleChatBaseline(rp, {{"muse", "history"}}, 0);
        CHECK(rp.entries().empty());
        // b12: an unknown-role tail turn is held, not
        // popped with the unknown-speaker label; it pops
        // once the role resolves (next poll here).
        CHECK(!rp.update({{"muse", "history"},
                          {"muse", "settle0"}, {"muse", "settle1"},
                          {"muse", "settle2"}, {"", "hello"}},
                         1));
        CHECK(rp.entries().empty());
        rp.update({{"muse", "history"}, {"muse", "settle0"},
                   {"muse", "settle1"}, {"muse", "settle2"},
                   {"user", "hello"}},
                  2);
        CHECK(rp.entries().size() == 1);
        CHECK(rp.entries()[0].role == "user");
        // Streaming growth with a late role resolution too.
        rp.update({{"muse", "history"}, {"muse", "settle0"},
                   {"muse", "settle1"}, {"muse", "settle2"},
                   {"user", "hello there"}},
                  3);
        CHECK(rp.entries().size() == 1);
        CHECK(rp.entries()[0].text == "hello there");

        // Unknown role renders neutrally, not as Muse: the
        // pixels differ from both user (blue) and muse.
        auto renderRole = [](const std::string& role) {
            ChatPopupPanel panel;
            ChatPopupView v;
            v.now = 100;
            v.seconds = 60;
            v.language = Language::Japanese;
            v.entries = {{role, "テストです", 90, 90, false}};
            panel.render(v);
            return std::vector<uint8_t>(
                panel.data(),
                panel.data() + (size_t)panel.width() *
                                   panel.height() * 4);
        };
        auto pxUser = renderRole("user");
        auto pxMuse = renderRole("muse");
        auto pxUnknown = renderRole("");
        CHECK(pxUser != pxMuse);
        CHECK(pxUnknown != pxMuse);
        CHECK(pxUnknown != pxUser);

        // Animation: a new bubble eases in over several
        // 60 fps frames (pixels keep changing, animating()
        // true), then settles; the remaining-time bar keeps
        // it animating while unpinned, and a pinned entry
        // goes fully static (frame gate, no uploads).
        ChatPopupPanel ap;
        ChatPopupView av;
        av.seconds = 8;
        av.language = Language::Japanese;
        av.entries = {{"user", "こんにちは", 10.0, 10.0, false}};
        int changedFrames = 0;
        for (int i = 0; i < 30; ++i) {
            av.now = 10.0 + i / 60.0;
            if (ap.render(av)) ++changedFrames;
        }
        CHECK(changedFrames >= 10);  // not a 1-frame pop
        CHECK(ap.animating());       // bar still moving
        // Removal fades out as a ghost instead of vanishing.
        av.entries.clear();
        av.now = 10.5;
        CHECK(ap.render(av));
        CHECK(ap.animating());
        bool ghostChanged = false;
        for (int i = 1; i < 40; ++i) {
            av.now = 10.5 + i / 60.0;
            if (ap.render(av)) ghostChanged = true;
        }
        CHECK(ghostChanged);
        CHECK(!ap.animating());  // ghost finished
        CHECK(!ap.render(av));   // static: frame gate holds
        // Pinned expanded entry: static after settling.
        ChatPopupPanel pp;
        ChatPopupView pv2;
        pv2.seconds = 8;
        pv2.language = Language::Japanese;
        std::string longText;
        for (int i = 0; i < 10; ++i)
            longText += "これは全文表示のテストです。";
        pv2.entries = {{"muse", longText, 0.0, 0.0, true}};
        for (int i = 0; i < 180; ++i) {
            pv2.now = i / 60.0;
            pp.render(pv2);
        }
        CHECK(!pp.animating());
        pv2.now = 3.0 + 1.0 / 60.0;
        CHECK(!pp.render(pv2));
        // Static preview (fixed now) snaps and stays gated.
        ChatPopupPanel sp;
        ChatPopupView sv;
        sv.now = 100;
        sv.seconds = 60;
        sv.entries = {{"user", "プレビュー", 90, 90, false},
                      {"muse", "サンプルです", 95, 95, false}};
        CHECK(sp.render(sv));
        CHECK(!sp.animating());
        CHECK(!sp.render(sv));
    }

    // Config round-trip: enabled/seconds + chat selector keys.
    const char* path = "muse_voice_test_chatlog.cfg";
    {
        FILE* f = std::fopen(path, "w");
        std::fputs("chat_log_enabled = false\n"
                   "chat_log_seconds = 15\n"
                   "chat_log_keep_expanded = false\n"
                   "chat_log_font_size = large\n"
                   "chat_log_popup_size = large\n"
                   "browser_chat_selector = #transcript\n"
                   "browser_detect_chat = false\n",
                   f);
        std::fclose(f);
    }
    Config cfg;
    std::string err;
    CHECK(loadConfig(path, cfg, err));
    CHECK(!cfg.chatLogEnabled);
    CHECK(cfg.chatLogSeconds == 15);
    CHECK(!cfg.chatLogKeepExpanded);
    CHECK(cfg.chatLogFontSize == ChatLogFontSize::Large);
    CHECK(cfg.chatLogPopupSize == ChatLogPopupSize::Large);
    CHECK(cfg.browser.chatSelector == "#transcript");
    CHECK(!cfg.browser.detectChat);
    cfg.chatLogEnabled = true;
    cfg.chatLogSeconds = 20;
    cfg.chatLogKeepExpanded = true;
    cfg.chatLogFontSize = ChatLogFontSize::Medium;
    CHECK(saveSettingsToConfig(path, cfg));
    Config loaded;
    CHECK(loadConfig(path, loaded, err));
    CHECK(loaded.chatLogEnabled);
    CHECK(loaded.chatLogSeconds == 20);
    CHECK(loaded.chatLogKeepExpanded);
    CHECK(loaded.chatLogFontSize == ChatLogFontSize::Medium);
    std::remove(path);
    CHECK(defaultConfig().chatLogFontSize ==
          ChatLogFontSize::Small);
    CHECK(defaultConfig().chatLogEnabled);
    CHECK(defaultConfig().chatLogSeconds == kChatLogSecondsDefault);
    CHECK(defaultConfig().chatLogKeepExpanded);

    // Probe JS carries chat extraction; page-state parsing
    // reads the chat array (roles sanitized).
    BrowserConfig bc;
    bc.chatSelector = "#transcript";
    std::string js = buildBrowserActionJs("state", bc);
    CHECK(js.find("chatMessages") != std::string::npos);
    CHECK(js.find("#transcript") != std::string::npos);
    CHECK(js.find("detectChat") != std::string::npos);
    // a46: role inference signals + breakdown diagnostics.
    CHECK(js.find("chatRoleInfo") != std::string::npos);
    CHECK(js.find("data-message-author-role") !=
          std::string::npos);
    CHECK(js.find("justify-end") != std::string::npos);
    CHECK(js.find("geometry") != std::string::npos);
    CHECK(js.find("chatRoleDiag") != std::string::npos);
    CHECK(js.find("roles u=") != std::string::npos);
    BrowserPageState page;
    CHECK(parseBrowserPageState(
        "{\"ok\":true,\"inCall\":true,\"chatSource\":\"dom\","
        "\"chatRoleDiag\":\"roles u=1 m=1 ?=1 [geometry:1]\","
        "\"chat\":[{\"role\":\"user\",\"text\":\"hi\"},"
        "{\"role\":\"muse\",\"text\":\"hello\"},"
        "{\"role\":\"bogus\",\"text\":\"?\"},"
        "{\"role\":\"muse\",\"text\":\"\"}]}",
        page));
    CHECK(page.chatSource == "dom");
    CHECK(page.chatRoleDiag ==
          "roles u=1 m=1 ?=1 [geometry:1]");
    CHECK(page.chatMessages.size() == 3);
    CHECK(page.chatMessages[0].role == "user");
    CHECK(page.chatMessages[1].text == "hello");
    CHECK(page.chatMessages[2].role.empty());
}

void testA48() {
    // Thinking probe + parse.
    BrowserConfig bc;
    bc.thinkingSelector = "#typing";
    std::string js = buildBrowserActionJs("state", bc);
    CHECK(js.find("thinkingInfo") != std::string::npos);
    CHECK(js.find("#typing") != std::string::npos);
    CHECK(js.find("aria-busy") != std::string::npos);
    BrowserPageState page;
    CHECK(parseBrowserPageState(
        "{\"ok\":true,\"thinking\":true,"
        "\"thinkingDiag\":\"aria-busy\"}", page));
    CHECK(page.thinking);
    CHECK(page.thinkingDiag == "aria-busy");
    CHECK(parseBrowserPageState("{\"ok\":true}", page));
    CHECK(!page.thinking);

    // Panel: HMD follow has no hit areas; wrist does.
    CHECK(Panel::hitTest(Panel::grabRect().x + 10,
                         Panel::grabRect().y + 10, true) ==
          PanelButton::None);
    CHECK(Panel::hitTest(Panel::grabRect().x + 10,
                         Panel::grabRect().y + 10, false) ==
          PanelButton::GrabBar);
    Panel wrist, hmd;
    PanelView v;
    v.language = Language::Japanese;
    v.museName = "テスト";
    CHECK(wrist.render(v));
    v.followHmd = true;
    CHECK(hmd.render(v));
    CHECK(wrist.data() != hmd.data());

    // Dashboard: quit on Other; separated-only chat rows
    // hidden while docked, hittable when separated.
    CHECK(DashboardPanel::tabFor(DashboardButton::QuitApp) ==
          SettingsTab::Other);
    CHECK(DashboardPanel::tabFor(DashboardButton::ChatSeparated) ==
          SettingsTab::ChatLog);
    {
        Panel::Rect r = DashboardPanel::rectFor(
            DashboardButton::ToggleChatAvatar);
        DashboardPanel::HitContext ctx;
        ctx.tab = SettingsTab::ChatLog;
        ctx.chatSeparated = false;
        CHECK(DashboardPanel::hitTest(r.x + r.w / 2,
                                      r.y + r.h / 2, ctx) !=
              DashboardButton::ToggleChatAvatar);
        ctx.chatSeparated = true;
        CHECK(DashboardPanel::hitTest(r.x + r.w / 2,
                                      r.y + r.h / 2, ctx) ==
              DashboardButton::ToggleChatAvatar);
        Panel::Rect q =
            DashboardPanel::rectFor(DashboardButton::QuitApp);
        ctx.tab = SettingsTab::Other;
        CHECK(DashboardPanel::hitTest(q.x + q.w / 2,
                                      q.y + q.h / 2, ctx) ==
              DashboardButton::QuitApp);
    }

    // Config: placement keys + chat offsets round-trip;
    // old files without them keep docked defaults.
    const char* path = "muse_voice_test_a48.cfg";
    {
        FILE* f = std::fopen(path, "w");
        std::fputs("chat_log_docked = false\n"
                   "chat_log_follow = hmd\n"
                   "chat_log_show_avatar = true\n"
                   "chat_log_expand_button = false\n"
                   "browser_thinking_selector = #typing\n",
                   f);
        std::fclose(f);
    }
    Config cfg;
    std::string err;
    CHECK(loadConfig(path, cfg, err));
    CHECK(!cfg.chatLogDocked);
    CHECK(cfg.chatLogFollowTarget == "hmd");
    CHECK(cfg.chatLogShowAvatar);
    CHECK(cfg.chatLogLagFollow);  // b5 default on
    CHECK(cfg.browser.thinkingSelector == "#typing");
    CHECK(saveSettingsToConfig(path, cfg));
    Transform off;
    off.position = {0.1f, 0.2f, -0.5f};
    CHECK(saveChatOffsetToConfig(path, off, true));
    Config loaded;
    CHECK(loadConfig(path, loaded, err));
    CHECK(!loaded.chatLogDocked);
    CHECK(loaded.hasSavedChatHmdOffset);
    CHECK(std::fabs(loaded.savedChatHmdOffset.position.y - 0.2f) <
          1e-5f);
    std::remove(path);
    CHECK(defaultConfig().chatLogDocked);
    CHECK(defaultConfig().chatLogLagFollow);
    CHECK(defaultConfig().chatLogLagSpeed == 50);
    CHECK(defaultChatFollowOffset(defaultConfig(), "hmd")
              .position.z < 0);

    // b1 expand toggle: first press expands collapsed
    // entries, second folds them back; short entries untouched.
    ChatLogPopups pops;
    pops.setEnabled(true);
    pops.setSeconds(60);
    std::string longText;
    for (int i = 0; i < 30; ++i) longText += "長い文章です。";
    settleChatBaseline(pops, {{"user", "短い"}}, 99.0);
    pops.update({{"user", "短い"}, {"muse", "settle0"},
                 {"muse", "settle1"}, {"muse", "settle2"},
                 {"muse", longText}},
                100.0);
    CHECK(pops.entries().size() == 1);  // only the long one is new
    ChatPopupView cv;
    cv.now = 101.0;
    cv.seconds = 60;
    cv.language = Language::Japanese;
    cv.entries = pops.entries();
    CHECK(pops.toggleAllCollapsed(cv, 101.0) == 1);
    CHECK(pops.entries()[0].expanded);
    cv.entries = pops.entries();
    CHECK(pops.toggleAllCollapsed(cv, 102.0) == -1);
    CHECK(!pops.entries()[0].expanded);
    // Folding restarts the display timer.
    CHECK(pops.entries()[0].updatedAt == 102.0);
    cv.entries = pops.entries();
    CHECK(pops.toggleAllCollapsed(cv, 103.0) == 1);
    CHECK(pops.entries()[0].expanded);

    // Separated layout: avatar column shifts bubbles right,
    // grab bar reserves the bottom and is hittable.
    cv.entries = pops.entries();
    auto plain = chatPopupLayout(cv);
    cv.showAvatar = true;
    cv.showGrabBar = true;
    auto separated = chatPopupLayout(cv);
    CHECK(!plain.empty() && !separated.empty());
    CHECK(separated[0].x > plain[0].x);
    Panel::Rect grab = ChatPopupPanel::grabBarRect(cv);
    CHECK(grab.w > 0 && grab.h > 0);
    CHECK(ChatPopupPanel::hitTestGrabBar(
        cv, grab.x + grab.w / 2, grab.y + grab.h / 2));
    cv.showGrabBar = false;
    CHECK(ChatPopupPanel::grabBarRect(cv).w == 0);
}


static void testA49() {
    // 1) Own bubbles carry no role label / header row; Muse
    // bubbles keep theirs, so an own bubble is shorter.
    {
        ChatPopupView v;
        v.now = 100.0;
        v.seconds = 60;
        v.language = Language::Japanese;
        v.entries = {{"user", "こんにちは", 90.0, 90.0},
                     {"muse", "こんにちは", 95.0, 95.0}};
        auto layout = chatPopupLayout(v);
        CHECK(layout.size() == 2);
        CHECK(layout[0].headerH <
              chatFontMetrics(v.fontSize).headerHeight);
        CHECK(layout[1].headerH ==
              chatFontMetrics(v.fontSize).headerHeight);
        CHECK(layout[0].h < layout[1].h);
        // Unknown role keeps a label row too.
        v.entries = {{"", "こんにちは", 90.0, 90.0}};
        layout = chatPopupLayout(v);
        CHECK(layout.size() == 1);
        CHECK(layout[0].headerH ==
              chatFontMetrics(v.fontSize).headerHeight);
    }
    // 2) Preview test sentences are shared (settings preview
    // and position-adjustment preview show identical text).
    {
        // b3: default count is the max-visible default (3),
        // long Muse reply last.
        auto ja = chatLogPreviewEntries(Language::Japanese, 100.0);
        CHECK(ja.size() == 3);
        CHECK(ja[0].role == "user" && ja.back().role == "muse");
        CHECK(ja[0].text.find("プレビュー") != std::string::npos);
        CHECK(ja[0].shownAt == 85.0 && ja.back().shownAt == 95.0);
        auto en = chatLogPreviewEntries(Language::English, 50.0);
        CHECK(en.size() == 3);
        CHECK(en[0].text.find("preview") != std::string::npos);
        CHECK(kChatPositionPreviewSeconds > 0);
    }
    // 4) Name from the chat-page title form; the
    // parenthesised romanisation is dropped.
    CHECK(museNameFromPageTitle("チャット — サンプル (Sample)") ==
          "サンプル");
    CHECK(museNameFromPageTitle("チャット — サンプル") ==
          "サンプル");
    CHECK(museNameFromPageTitle("Chat — Sample Muse (Sample)") ==
          "Sample Muse");
    CHECK(museNameFromPageTitle("Chat - Sample") == "Sample");
    CHECK(museNameFromPageTitle("チャット — Muse").empty());
    CHECK(museNameFromPageTitle("チャット").empty());
    CHECK(museNameFromPageTitle("週間レポート — サンプル")
              .empty());
    {
        BrowserConfig bc;
        std::string js = buildBrowserActionJs("state", bc);
        // Probe carries the same title pattern, the rescan
        // action and the expanded avatar diagnostics.
        CHECK(js.find("チャット|chat") != std::string::npos);
        CHECK(js.find("state-rescan") != std::string::npos);
        CHECK(js.find("__museVoiceAvatarCache=null") !=
              std::string::npos);
        CHECK(js.find("tagged=") != std::string::npos);
        CHECK(js.find("nourl=") != std::string::npos);
        CHECK(js.find("why=") != std::string::npos);
        BrowserPageState page;
        CHECK(!browserPageLooksUsable(page));
        page.buttons = "通話";
        CHECK(browserPageLooksUsable(page));
        page.pageError = "timed-out";
        CHECK(!browserPageLooksUsable(page));
    }
    // 4) Avatar cache: round-trip, broken caches rejected.
    {
        namespace fs = std::filesystem;
        std::string dir = "muse_voice_test_a49_avatar";
        fs::remove_all(dir);
        std::string path = avatarCachePath(dir);
        CHECK(path == dir + "/avatar-cache.rgba");
        CHECK(avatarCachePath("").empty());
        CHECK(!loadAvatarCache(path));  // missing: no crash
        AvatarImage img;
        img.width = 16;
        img.height = 16;
        img.rgba.resize(16 * 16 * 4);
        for (size_t i = 0; i < img.rgba.size(); ++i)
            img.rgba[i] = (uint8_t)(i % 251);
        CHECK(saveAvatarCache(path, img));
        AvatarImagePtr loaded = loadAvatarCache(path);
        CHECK(loaded && loaded->valid());
        CHECK(loaded->width == 16 && loaded->height == 16);
        CHECK(loaded->rgba == img.rgba);
        // Truncated cache: rejected, not a startup failure.
        {
            std::ofstream out(path, std::ios::binary |
                                        std::ios::trunc);
            out << "MVA1\x10\x00";
        }
        CHECK(!loadAvatarCache(path));
        // Wrong magic / trailing junk: rejected.
        CHECK(saveAvatarCache(path, img));
        {
            std::ofstream out(path, std::ios::binary |
                                        std::ios::app);
            out << "junk";
        }
        CHECK(!loadAvatarCache(path));
        CHECK(!saveAvatarCache("", img));
        AvatarImage bad;
        CHECK(!saveAvatarCache(path, bad));
        fs::remove_all(dir);
    }
    // 5) Update-leftover cleanup: known patterns only, a
    // pending (newer) staged update is kept.
    {
        namespace fs = std::filesystem;
        std::string base = "muse_voice_test_a49_cleanup";
        fs::remove_all(base);
        auto touch = [](const std::string& path) {
            fs::create_directories(
                fs::path(path).parent_path());
            std::ofstream(path) << "x";
        };
        touch(base + "/steamvr-voice-interface-for-muse.exe");
        touch(base + "/steamvr-voice-interface-for-muse.exe"
                     ".update-old");
        touch(base + "/openvr_api.dll.update-old2");
        touch(base + "/assets/input/actions.json.update-new");
        touch(base + "/keep.txt");
        touch(base + "/notes.update-old.txt");  // not a pattern
        touch(base + "/updates/"
                     "steamvr-voice-interface-for-muse-win64-"
                     "a48.zip");
        touch(base + "/updates/a48/"
                     "steamvr-voice-interface-for-muse-a48/"
                     "steamvr-voice-interface-for-muse.exe");
        touch(base + "/updates/"
                     "steamvr-voice-interface-for-muse-win64-"
                     "a50.zip");  // pending: newer than a49
        touch(base + "/updates/a50/staged.txt");
        touch(base + "/updates/random.zip");  // unknown: keep
        touch(base + "/updates/readme.txt");
        std::vector<std::string> removed;
        int n = cleanupUpdateArtifacts(base, "a49", &removed);
        CHECK(n == 5);
        CHECK(removed.size() == 5);
        CHECK(!fs::exists(base + "/steamvr-voice-interface-for-"
                                 "muse.exe.update-old"));
        CHECK(!fs::exists(base + "/openvr_api.dll.update-old2"));
        CHECK(!fs::exists(base +
                          "/assets/input/actions.json"
                          ".update-new"));
        CHECK(!fs::exists(base + "/updates/a48"));
        CHECK(fs::exists(base + "/steamvr-voice-interface-for-"
                                "muse.exe"));
        CHECK(fs::exists(base + "/keep.txt"));
        CHECK(fs::exists(base + "/notes.update-old.txt"));
        CHECK(fs::exists(base + "/updates/"
                                "steamvr-voice-interface-for-"
                                "muse-win64-a50.zip"));
        CHECK(fs::exists(base + "/updates/a50/staged.txt"));
        CHECK(fs::exists(base + "/updates/random.zip"));
        CHECK(fs::exists(base + "/updates/readme.txt"));
        // Second run: nothing left to remove.
        CHECK(cleanupUpdateArtifacts(base, "a49") == 0);
        // Once a50 is the running version, its leftovers go
        // too, but unrecognised files still keep updates/.
        CHECK(cleanupUpdateArtifacts(base, "a50") == 2);
        CHECK(fs::exists(base + "/updates/random.zip"));
        fs::remove_all(base);
        CHECK(cleanupUpdateArtifacts("", "a49") == 0);
        CHECK(cleanupUpdateArtifacts("no_such_dir_a49", "a49") ==
              0);
    }
}


static void testB1() {
    // 1) Preview long sentence folds past 3 lines (ja + en),
    // so the fold/expand behaviour is visible in preview.
    for (Language lang : {Language::Japanese, Language::English}) {
        ChatPopupView cv;
        cv.now = 100.0;
        cv.seconds = 60;
        cv.language = lang;
        cv.entries = chatLogPreviewEntries(lang, 100.0);
        auto layout = chatPopupLayout(cv);
        CHECK(layout.size() == 3);
        CHECK(layout.back().expandable);
        CHECK(layout.back().lines.size() == 3);
        cv.entries.back().expanded = true;
        layout = chatPopupLayout(cv);
        CHECK(layout.back().lines.size() > 3);
    }
    // 2) Avatar stage labels (early may be the default
    // avatar; named is the re-fetch after the name is known).
    CHECK(std::string(avatarStageLabel(false)) == "early");
    CHECK(std::string(avatarStageLabel(true)) == "named");
    // 3) Old config with the removed mute hotkey still loads,
    // and saving drops the dead key.
    {
        const char* path = "muse_voice_test_b1.cfg";
        {
            FILE* f = std::fopen(path, "w");
            std::fputs("toggle_mute_hotkey = ctrl+shift+m\n"
                       "talk_mode = toggle\n",
                       f);
            std::fclose(f);
        }
        Config cfg;
        std::string err;
        CHECK(loadConfig(path, cfg, err));
        CHECK(cfg.talkMode == TalkMode::Toggle);
        CHECK(saveSettingsToConfig(path, cfg));
        std::ifstream in(path);
        std::string body((std::istreambuf_iterator<char>(in)),
                         std::istreambuf_iterator<char>());
        CHECK(body.find("toggle_mute_hotkey") ==
              std::string::npos);
        std::remove(path);
    }
    // 4) Update cleanup across the alpha->beta boundary:
    // running b1 removes a49/b1 leftovers, keeps pending b2.
    {
        namespace fs = std::filesystem;
        std::string base = "muse_voice_test_b1_cleanup";
        fs::remove_all(base);
        auto touch = [](const std::string& path) {
            fs::create_directories(
                fs::path(path).parent_path());
            std::ofstream(path) << "x";
        };
        touch(base + "/updates/"
                     "steamvr-voice-interface-for-muse-win64-"
                     "a49.zip");
        touch(base + "/updates/"
                     "steamvr-voice-interface-for-muse-win64-"
                     "b1.zip");
        touch(base + "/updates/b1/staged.txt");
        touch(base + "/updates/"
                     "steamvr-voice-interface-for-muse-win64-"
                     "b2.zip");  // pending
        touch(base + "/updates/b2/staged.txt");
        touch(base + "/updates/keep.txt");
        CHECK(cleanupUpdateArtifacts(base, "b1") == 3);
        CHECK(fs::exists(base + "/updates/"
                                "steamvr-voice-interface-for-"
                                "muse-win64-b2.zip"));
        CHECK(fs::exists(base + "/updates/b2/staged.txt"));
        CHECK(fs::exists(base + "/updates/keep.txt"));
        fs::remove_all(base);
    }
}

static void testB2() {
    // 1) Release-date based update judgement: a future
    // label scheme this build cannot parse still counts as
    // newer when published after the running build.
    CHECK(parseIso8601Utc("1970-01-01T00:00:00Z") == 0 + 0 ||
          parseIso8601Utc("1970-01-01T00:00:01Z") == 1);
    CHECK(parseIso8601Utc("2026-12-25T02:26:00Z") ==
          parseIso8601Utc("2026-12-25T11:26:00+09:00"));
    CHECK(parseIso8601Utc("2026-12-25T02:26:00.500Z") ==
          parseIso8601Utc("2026-12-25T02:26:00Z"));
    CHECK(parseIso8601Utc("") == 0);
    CHECK(parseIso8601Utc("banana") == 0);
    CHECK(parseIso8601Utc("2026-13-01T00:00:00Z") == 0);
    {
        ReleaseInfo cand;
        cand.tag = "release-2027";  // unparseable future scheme
        cand.publishedEpoch =
            parseIso8601Utc("2027-01-10T00:00:00Z");
        int64_t cur = parseIso8601Utc("2026-12-25T02:26:00Z");
        CHECK(isNewerRelease("b2", cur, cand));
        // Older date never counts, whatever the label says.
        cand.tag = "b99";
        cand.publishedEpoch =
            parseIso8601Utc("2026-12-01T00:00:00Z");
        CHECK(!isNewerRelease("b2", cur, cand));
        // Same instant: label decides (no update loop on a
        // re-published older build).
        cand.publishedEpoch = cur;
        CHECK(isNewerRelease("b2", cur, cand));   // b99 > b2
        cand.tag = "b1";
        CHECK(!isNewerRelease("b2", cur, cand));
        // Running date unknown: label fallback only.
        cand.tag = "b3";
        cand.publishedEpoch = 0;
        CHECK(isNewerRelease("b2", 0, cand));
        cand.tag = "release-2027";
        CHECK(!isNewerRelease("b2", 0, cand));
        // Own tag is never an update.
        cand.tag = "b2";
        cand.publishedEpoch = cur + 86400;
        CHECK(!isNewerRelease("b2", cur, cand));
    }
    // Release list: newest by date wins over label order,
    // the running build's date is reported, and an
    // unparseable tag with a date is usable.
    {
        auto rel = [](const char* tag, const char* date) {
            return std::string("{\"tag_name\":\"") + tag +
                   "\",\"published_at\":\"" + date +
                   "\",\"draft\":false,\"assets\":[{\"name\":"
                   "\"steamvr-voice-interface-for-muse-win64-" +
                   tag +
                   ".zip\",\"size\":1,\"browser_download_url\":"
                   "\"https://github.com/o/r/x.zip\"}]}";
        };
        std::string list = "[" +
            rel("b9", "2026-12-20T00:00:00Z") + "," +
            rel("b2", "2026-12-25T02:26:00Z") + "," +
            rel("release-2027", "2027-01-10T00:00:00Z") + "]";
        ReleaseInfo info;
        std::string err;
        int64_t curEpoch = -1;
        CHECK(parseGitHubReleaseListJson(
            list, "steamvr-voice-interface-for-muse-win64-*.zip",
            info, err, "b2", &curEpoch));
        CHECK(info.tag == "release-2027");
        CHECK(curEpoch ==
              parseIso8601Utc("2026-12-25T02:26:00Z"));
        CHECK(isNewerRelease("b2", curEpoch, info));
        // Without dates the label order still decides.
        std::string noDates = "[" + rel("b2", "") + "," +
                              rel("b10", "") + "]";
        CHECK(parseGitHubReleaseListJson(
            noDates,
            "steamvr-voice-interface-for-muse-win64-*.zip",
            info, err));
        CHECK(info.tag == "b10");
    }
    // 2) Speaker prefix stripping: 自分： and friends.
    CHECK(stripChatSpeakerPrefix("自分：こんにちは") ==
          "こんにちは");
    CHECK(stripChatSpeakerPrefix("自分: こんにちは") ==
          "こんにちは");
    CHECK(stripChatSpeakerPrefix("あなた：やあ") == "やあ");
    CHECK(stripChatSpeakerPrefix("You said: hello") == "hello");
    CHECK(stripChatSpeakerPrefix("自分は思う") == "自分は思う");
    CHECK(stripChatSpeakerPrefix("普通の文") == "普通の文");
    CHECK(chatSpeakerPrefixIsSelf("自分：やあ"));
    CHECK(!chatSpeakerPrefixIsSelf("Muse：やあ"));
    {
        ChatLogPopups popups;
        settleChatBaseline(popups, {{"user", "最初の発言"}}, 0.0);
        popups.update({{"user", "最初の発言"},
                       {"muse", "settle0"}, {"muse", "settle1"},
                       {"muse", "settle2"}, {"", "自分：二つ目"}},
                      1.0);
        CHECK(popups.entries().size() == 1);
        CHECK(popups.entries()[0].text == "二つ目");
        CHECK(popups.entries()[0].role == "user");
    }
    // Probe carries the 自分 strip + role hint, the volume
    // value, and the close-up avatar preference.
    {
        BrowserConfig bc;
        bc.volumePercent = 35;
        std::string js = buildBrowserActionJs("state", bc);
        CHECK(js.find("自分") != std::string::npos);
        CHECK(js.find("volume:0.35") != std::string::npos);
        CHECK(js.find("tagged-closeup") != std::string::npos);
        CHECK(js.find("-fullbody") != std::string::npos);
        std::string fetch = buildBrowserAvatarFetchJs(
            "https://example.invalid/a.png");
        CHECK(fetch.find("viaElement") != std::string::npos);
        CHECK(fetch.find("objectFit") != std::string::npos);
        std::string live = buildBrowserLiveAvatarJs(bc);
        CHECK(live.find("no-large-live-avatar") !=
              std::string::npos);
        CHECK(live.find("live-tagged") != std::string::npos);
    }
    // 3) Empty log hides the left avatar; a showing bubble
    // brings it back (separated view, no grab bar).
    {
        ChatPopupView v;
        v.now = 100.0;
        v.seconds = 60;
        v.showAvatar = true;
        v.avatar = makePreviewAvatarImage();
        ChatPopupPanel panel;
        panel.render(v);
        bool anyPixel = false;
        for (int i = 0; i < panel.width() * panel.height(); ++i)
            if (panel.data()[i * 4 + 3] > 0) anyPixel = true;
        CHECK(!anyPixel);
        v.entries = {{"muse", "こんにちは", 95.0, 95.0}};
        panel.render(v);
        bool avatarPixel = false;
        for (int y = 0; y < panel.height(); ++y)
            for (int x = 0; x < 112; ++x)
                if (panel.data()[(y * panel.width() + x) * 4 + 3] >
                    0)
                    avatarPixel = true;
        CHECK(avatarPixel);
    }
    // 4) Call volume: clamp, config round-trip, dashboard
    // buttons on the Call tab.
    CHECK(clampCallVolumePercent(-5) == 0);
    CHECK(clampCallVolumePercent(0) == 0);
    CHECK(clampCallVolumePercent(55) == 55);
    CHECK(clampCallVolumePercent(100) == 100);
    CHECK(clampCallVolumePercent(250) == 100);
    {
        const char* path = "muse_voice_test_b2.cfg";
        {
            FILE* f = std::fopen(path, "w");
            std::fputs("call_volume_percent = 35\n", f);
            std::fclose(f);
        }
        Config cfg;
        std::string err;
        CHECK(loadConfig(path, cfg, err));
        CHECK(cfg.callVolumePercent == 35);
        cfg.callVolumePercent = 0;
        CHECK(saveSettingsToConfig(path, cfg));
        Config cfg2;
        CHECK(loadConfig(path, cfg2, err));
        CHECK(cfg2.callVolumePercent == 0);
        // Out-of-range / malformed values never break load.
        {
            FILE* f = std::fopen(path, "w");
            std::fputs("call_volume_percent = 999\n", f);
            std::fclose(f);
        }
        CHECK(loadConfig(path, cfg2, err));
        CHECK(cfg2.callVolumePercent == 100);
        {
            FILE* f = std::fopen(path, "w");
            std::fputs("call_volume_percent = loud\n", f);
            std::fclose(f);
        }
        CHECK(loadConfig(path, cfg2, err));
        CHECK(cfg2.callVolumePercent == 100);
        std::remove(path);
    }
    {
        DashboardPanel::HitContext ctx;
        ctx.tab = SettingsTab::Call;
        Panel::Rect down =
            DashboardPanel::rectFor(DashboardButton::VolumeDown);
        Panel::Rect up =
            DashboardPanel::rectFor(DashboardButton::VolumeUp);
        CHECK(down.w > 0 && up.w > 0);
        CHECK(DashboardPanel::hitTest(down.x + down.w / 2,
                                      down.y + down.h / 2,
                                      ctx) ==
              DashboardButton::VolumeDown);
        CHECK(DashboardPanel::hitTest(up.x + up.w / 2,
                                      up.y + up.h / 2, ctx) ==
              DashboardButton::VolumeUp);
        CHECK(DashboardPanel::tabFor(DashboardButton::VolumeUp) ==
              SettingsTab::Call);
        DashboardView v;
        v.tab = SettingsTab::Call;
        v.language = Language::Japanese;
        v.callVolumePercent = 35;
        DashboardPanel dash;
        CHECK(dash.render(v));
        v.callVolumePercent = 100;
        CHECK(dash.render(v));  // bar/value changed pixels
    }
}


static void testB3() {
    // 1) Default-avatar suspicion: flat generic pixels,
    // fingerprint equality, source hints, verify cadence.
    {
        AvatarImage flat;
        flat.width = flat.height = 128;
        flat.rgba.assign((size_t)128 * 128 * 4, 0);
        for (size_t i = 0; i < flat.rgba.size(); i += 4) {
            flat.rgba[i] = 200;
            flat.rgba[i + 1] = 200;
            flat.rgba[i + 2] = 210;
            flat.rgba[i + 3] = 255;
        }
        int colors = -1;
        CHECK(avatarLooksGeneric(flat, &colors));
        CHECK(colors >= 1 && colors <= 28);
        auto rich = makePreviewAvatarImage();
        CHECK(!avatarLooksGeneric(*rich, &colors));
        CHECK(colors > 28);
        CHECK(avatarFingerprint(flat) ==
              avatarFingerprint(flat));
        AvatarImage flat2 = flat;
        flat2.rgba[0] = 201;
        CHECK(avatarFingerprint(flat) !=
              avatarFingerprint(flat2));
        CHECK(avatarSourceSuspectDefault(
            "tagged-closeup+default-hint", ""));
        CHECK(avatarSourceSuspectDefault(
            "tagged", "imgs=2 defaultHint=1"));
        CHECK(!avatarSourceSuspectDefault("tagged-closeup",
                                          "defaultHint=0"));
        CHECK(avatarVerifyDelaySeconds(true) <
              avatarVerifyDelaySeconds(false));
        // Suspect recovery is prompt (b17 standalone log:
        // the icon-like default sat on screen for the old
        // 45 s verify window).
        CHECK(avatarVerifyDelaySeconds(true) <= 10);
        CHECK(!avatarVerifyDue(false, false, true, true,
                              9999));
        CHECK(!avatarVerifyDue(true, false, false, true,
                              9999));
        CHECK(avatarVerifyDue(true, false, true, true,
                              avatarVerifyDelaySeconds(true)));
        CHECK(!avatarVerifyDue(true, false, true, false,
                               avatarVerifyDelaySeconds(true)));
        CHECK(avatarVerifyDue(true, false, true, false,
                              avatarVerifyDelaySeconds(false)));
        // Provisional (pre-name) fetches re-verify at the
        // suspect cadence even if the name never appears.
        CHECK(!avatarVerifyDue(
            false, true, true, false,
            avatarVerifyDelaySeconds(true) - 1));
        CHECK(avatarVerifyDue(false, true, true, false,
                              avatarVerifyDelaySeconds(true)));
        CHECK(avatarFetchSource(
                  "{\"ok\":true,\"source\":\"live-x\"}") ==
              "live-x");
        BrowserConfig bc;
        std::string js = buildBrowserActionJs("state", bc);
        CHECK(js.find("defaultHint") != std::string::npos);
        CHECK(js.find("+default-hint") != std::string::npos);
        // Live capture: large call figure, portrait frame,
        // small right-side picture penalised / rejected.
        std::string live = buildBrowserLiveAvatarJs(bc);
        CHECK(live.find("WOUT=144,HOUT=192") !=
              std::string::npos);
        CHECK(live.find("no-large-live-avatar") !=
              std::string::npos);
        CHECK(live.find("cx>vw*0.68") != std::string::npos);
        CHECK(live.find("-large") != std::string::npos);
    }
    // 2) Max visible 3/5/8: snap, config round-trip, old
    // config, popup trimming, pinned expanded kept.
    CHECK(snapChatLogMaxVisible(0) == 3);
    CHECK(snapChatLogMaxVisible(3) == 3);
    CHECK(snapChatLogMaxVisible(4) == 3);
    CHECK(snapChatLogMaxVisible(5) == 5);
    CHECK(snapChatLogMaxVisible(7) == 5);
    CHECK(snapChatLogMaxVisible(8) == 8);
    CHECK(snapChatLogMaxVisible(99) == 8);
    {
        const char* path = "muse_voice_test_b3.cfg";
        {
            FILE* f = std::fopen(path, "w");
            std::fputs("language = ja\n", f);  // old config
            std::fclose(f);
        }
        Config cfg;
        std::string err;
        CHECK(loadConfig(path, cfg, err));
        CHECK(cfg.chatLogMaxVisible == 3);
        cfg.chatLogMaxVisible = 8;
        CHECK(saveSettingsToConfig(path, cfg));
        Config cfg2;
        CHECK(loadConfig(path, cfg2, err));
        CHECK(cfg2.chatLogMaxVisible == 8);
        {
            FILE* f = std::fopen(path, "w");
            std::fputs("chat_log_max_visible = many\n", f);
            std::fclose(f);
        }
        CHECK(loadConfig(path, cfg2, err));
        CHECK(cfg2.chatLogMaxVisible == 3);
        std::remove(path);
    }
    {
        ChatLogPopups popups;
        popups.setMaxVisible(5);
        CHECK(popups.maxVisible() == 5);
        std::vector<ChatMessage> msgs;
        for (int i = 0; i < 8; ++i)
            msgs.push_back(
                {"muse", "msg " + std::to_string(i)});
        settleChatBaseline(popups, {msgs[0], msgs[1], msgs[2]},
                           0.0);
        std::vector<ChatMessage> snap = {
            msgs[0], msgs[1], msgs[2], {"muse", "settle0"},
            {"muse", "settle1"}, {"muse", "settle2"}};
        snap.insert(snap.end(), msgs.begin() + 3, msgs.end());
        popups.update(snap, 1.0);
        CHECK(popups.entries().size() == 5);
        CHECK(popups.entries().back().text == "msg 7");
        popups.setMaxVisible(3);
        CHECK(popups.entries().size() == 3);
        // Pinned expanded entry survives trimming.
        popups.toggleExpanded(0, 2.0);
        popups.setMaxVisible(8);
        std::vector<ChatMessage> more = snap;
        more.push_back({"muse", "msg 8"});
        more.push_back({"muse", "msg 9"});
        more.push_back({"muse", "msg 10"});
        popups.update(more, 3.0);
        bool pinnedKept = false;
        for (const auto& e : popups.entries())
            if (e.expanded) pinnedKept = true;
        CHECK(pinnedKept);
    }
    // Texture height grows with the count; preview entries
    // match the count and layout keeps them all.
    CHECK(chatPopupTextureHeight(ChatLogPopupSize::Medium, 3) ==
          ChatPopupPanel::kHeight);
    CHECK(chatPopupTextureHeight(ChatLogPopupSize::Medium, 5) >
          chatPopupTextureHeight(ChatLogPopupSize::Medium, 3));
    CHECK(chatPopupTextureHeight(ChatLogPopupSize::Medium, 8) >
          chatPopupTextureHeight(ChatLogPopupSize::Medium, 5));
    for (int count : {3, 5, 8}) {
        auto entries = chatLogPreviewEntries(
            Language::Japanese, 100.0, count);
        CHECK((int)entries.size() == count);
        ChatPopupView v;
        v.entries = entries;
        v.now = 100.0;
        v.seconds = 60;
        v.language = Language::Japanese;
        v.maxVisible = count;
        auto layout = chatPopupLayout(v);
        CHECK((int)layout.size() == count);
        ChatPopupPanel panel;
        panel.render(v);
        CHECK(panel.height() ==
              chatPopupTextureHeight(v.popupSize, count));
    }
    // Dashboard buttons for the count, on the Chat Log tab.
    {
        DashboardPanel::HitContext ctx;
        ctx.tab = SettingsTab::ChatLog;
        for (DashboardButton b :
             {DashboardButton::ChatMaxVisible3,
              DashboardButton::ChatMaxVisible5,
              DashboardButton::ChatMaxVisible8}) {
            Panel::Rect r = DashboardPanel::rectFor(b);
            CHECK(r.w > 0 && r.h > 0);
            CHECK(DashboardPanel::hitTest(r.x + r.w / 2,
                                          r.y + r.h / 2,
                                          ctx) == b);
            CHECK(DashboardPanel::tabFor(b) ==
                  SettingsTab::ChatLog);
        }
        DashboardView v;
        v.tab = SettingsTab::ChatLog;
        v.language = Language::Japanese;
        v.chatLogMaxVisible = 8;
        DashboardPanel dash;
        CHECK(dash.render(v));
        v.chatLogMaxVisible = 3;
        CHECK(dash.render(v));
    }
    // 3) Live avatar rectangle: wider column, bubbles
    // narrow, empty log still hides it.
    {
        ChatPopupView v;
        v.now = 100.0;
        v.seconds = 60;
        v.showAvatar = true;
        v.avatar = makePreviewAvatarImage();
        v.entries = {{"muse", "こんにちは", 95.0, 95.0}};
        auto roundLayout = chatPopupLayout(v);
        v.avatarLive = true;
        auto liveLayout = chatPopupLayout(v);
        CHECK(!roundLayout.empty() && !liveLayout.empty());
        CHECK(liveLayout[0].x > roundLayout[0].x);
        CHECK(liveLayout[0].w < roundLayout[0].w);
        ChatPopupPanel panel;
        panel.render(v);
        bool rectPixel = false;
        for (int y = panel.height() - 240; y < panel.height();
             ++y)
            for (int x = 16; x < 200; ++x)
                if (panel.data()[(y * panel.width() + x) * 4 +
                                 3] > 0)
                    rectPixel = true;
        CHECK(rectPixel);
        v.entries.clear();
        ChatPopupPanel empty;
        empty.render(v);
        bool anyPixel = false;
        for (int i = 0; i < empty.width() * empty.height(); ++i)
            if (empty.data()[i * 4 + 3] > 0) anyPixel = true;
        CHECK(!anyPixel);
    }
    // 4) Volume bar: x mapping, hit test, hover render.
    CHECK(DashboardPanel::volumePercentForX(32) == 0);
    CHECK(DashboardPanel::volumePercentForX(262) == 50);
    CHECK(DashboardPanel::volumePercentForX(491) == 100);
    CHECK(DashboardPanel::volumePercentForX(-100) == 0);
    CHECK(DashboardPanel::volumePercentForX(2000) == 100);
    {
        DashboardPanel::HitContext ctx;
        ctx.tab = SettingsTab::Call;
        Panel::Rect bar = DashboardPanel::volumeBarRect();
        CHECK(bar.w == 460 && bar.h >= 30);
        CHECK(DashboardPanel::hitTest(bar.x + bar.w / 2,
                                      bar.y + bar.h / 2, ctx) ==
              DashboardButton::VolumeBar);
        ctx.tab = SettingsTab::ChatLog;
        CHECK(DashboardPanel::hitTest(bar.x + bar.w / 2,
                                      bar.y + bar.h / 2, ctx) !=
              DashboardButton::VolumeBar);
        CHECK(DashboardPanel::tabFor(
                  DashboardButton::VolumeBar) ==
              SettingsTab::Call);
        DashboardView v;
        v.tab = SettingsTab::Call;
        v.callVolumePercent = 50;
        DashboardPanel dash;
        CHECK(dash.render(v));
        v.hover = DashboardButton::VolumeBar;
        CHECK(dash.render(v));  // knob/track highlight
    }
    // 5) Preview rule (b4): only the SteamVR dashboard
    // counts; the desktop Chat Log tab never does, so
    // closing the dashboard always returns to normal.
    CHECK(chatTabPreviewShown(SettingsTab::ChatLog, true, true));
    CHECK(!chatTabPreviewShown(SettingsTab::ChatLog, false, true));
    // Dashboard closed / another tab showing: no preview,
    // even with the Chat Log tab still selected (b14 report).
    CHECK(!chatTabPreviewShown(SettingsTab::ChatLog, true, false));
    CHECK(!chatTabPreviewShown(SettingsTab::ChatLog, false, false));
    CHECK(!chatTabPreviewShown(SettingsTab::Call, true, true));
}


static void testB4() {
    // 1) Live avatar ~10 fps gate.
    CHECK(liveAvatarIntervalMs() == 100);
    CHECK(!liveAvatarDue(0));
    CHECK(!liveAvatarDue(99));
    CHECK(liveAvatarDue(100));
    CHECK(liveAvatarDue(250));
    // Live JS prefers animated elements over a static img
    // and scans video/canvas before img (on device a static
    // img won while a playing video sat in the page).
    {
        BrowserConfig bc;
        std::string live = buildBrowserLiveAvatarJs(bc);
        CHECK(live.find("score+=170") != std::string::npos);
        CHECK(live.find("score+=150") != std::string::npos);
        CHECK(live.find("querySelectorAll('video,canvas')") !=
              std::string::npos);
        CHECK(live.find("querySelectorAll('video,canvas')") <
              live.find("querySelectorAll('img')"));
        CHECK(live.find("WOUT=144,HOUT=192") !=
              std::string::npos);
    }
    // 2) Same-as-early suspicion never clears by repetition:
    // only changed pixels (or a fresh early stage) do.
    CHECK(avatarSameAsEarly(true, 12345, 12345));
    CHECK(!avatarSameAsEarly(true, 999, 12345));
    CHECK(!avatarSameAsEarly(false, 12345, 12345));
    CHECK(!avatarSameAsEarly(true, 12345, 0));
    // Suspect fetches still verify soon (recovery path).
    CHECK(avatarVerifyDue(true, false, true, true,
                          avatarVerifyDelaySeconds(true)));
    // 3) Icon recovery crop from a live frame: square,
    // top-centre (head), invalid frames rejected.
    {
        AvatarImage frame;
        frame.width = 144;
        frame.height = 192;
        frame.rgba.resize((size_t)144 * 192 * 4);
        for (int y = 0; y < 192; ++y)
            for (int x = 0; x < 144; ++x) {
                size_t o = ((size_t)y * 144 + x) * 4;
                frame.rgba[o] = (uint8_t)x;        // R: column
                frame.rgba[o + 1] = (uint8_t)y;    // G: row
                frame.rgba[o + 2] = 7;
                frame.rgba[o + 3] = 255;
            }
        auto icon = avatarIconFromLiveFrame(frame);
        CHECK(icon && icon->valid());
        CHECK(icon->width == 128 && icon->height == 128);
        // Top row comes from the frame top (G small), the
        // centre column from the frame centre (R ~72).
        size_t topCentre = (size_t)64 * 4;
        CHECK(icon->rgba[topCentre + 1] < 8);
        CHECK(icon->rgba[topCentre] > 60 &&
              icon->rgba[topCentre] < 84);
        // Bottom of the icon is the frame's upper square,
        // not the feet (G stays under the 144 crop).
        size_t bottomCentre =
            ((size_t)127 * 128 + 64) * 4;
        CHECK(icon->rgba[bottomCentre + 1] > 120 &&
              icon->rgba[bottomCentre + 1] < 150);
        AvatarImage bad;
        CHECK(!avatarIconFromLiveFrame(bad));
        // Derived icon round-trips through the cache, so a
        // recovered icon survives restart / reload.
        namespace fs = std::filesystem;
        std::string dir = "muse_voice_test_b4_avatar";
        fs::remove_all(dir);
        std::string path = avatarCachePath(dir);
        CHECK(saveAvatarCache(path, *icon));
        auto loaded = loadAvatarCache(path);
        CHECK(loaded && loaded->rgba == icon->rgba);
        // Recovery overwrites a default picture already
        // in the cache (the b3 log situation), and a
        // derived icon identical to the suspect still
        // fetch / flat generic is not trusted.
        AvatarImage flat;
        flat.width = flat.height = 128;
        flat.rgba.assign((size_t)128 * 128 * 4, 200);
        for (size_t i = 3; i < flat.rgba.size(); i += 4)
            flat.rgba[i] = 255;
        CHECK(avatarLooksGeneric(flat));
        CHECK(!avatarLiveIconUsable(flat, 0));
        CHECK(avatarLiveIconUsable(
            *icon, avatarFingerprint(flat)));
        CHECK(!avatarLiveIconUsable(
            *icon, avatarFingerprint(*icon)));
        fs::remove_all(dir);
        CHECK(saveAvatarCache(path, flat));  // default cached
        CHECK(saveAvatarCache(path, *icon));  // recovery wins
        auto overwritten = loadAvatarCache(path);
        CHECK(overwritten &&
              overwritten->rgba == icon->rgba);
        CHECK(avatarFingerprint(*overwritten) !=
              avatarFingerprint(flat));
        fs::remove_all(dir);
    }
    // 4) A new live frame changes chat-strip pixels (the
    // shell forces a redraw on the pointer change; here
    // the render itself must report the change), and an
    // identical frame does not.
    {
        ChatPopupView v;
        v.now = 100.0;
        v.seconds = 60;
        v.showAvatar = true;
        v.avatarLive = true;
        v.entries = {{"muse", "hello", 95.0, 95.0}};
        auto frameA = makePreviewAvatarImage();
        v.avatar = frameA;
        ChatPopupPanel panel;
        CHECK(panel.render(v));
        CHECK(!panel.render(v));  // identical: no upload
        auto frameB = makePreviewAvatarImage();
        // Shift every pixel: a visibly different frame.
        auto shifted = std::make_shared<AvatarImage>(*frameB);
        for (size_t i = 0; i + 2 < shifted->rgba.size();
             i += 4) {
            shifted->rgba[i] =
                (uint8_t)(255 - shifted->rgba[i]);
            shifted->rgba[i + 1] =
                (uint8_t)(255 - shifted->rgba[i + 1]);
        }
        v.avatar = shifted;
        CHECK(panel.render(v));  // animated frame lands
    }
    // 5) Hide-when-not-looking: two angle conditions and
    // sensitivity widening both.
    {
        float front = 0, gaze = 0;
        panelLookThresholds(0, front, gaze);
        CHECK(front == 35.0f && gaze == 25.0f);
        panelLookThresholds(50, front, gaze);
        CHECK(front == 60.0f && gaze == 45.0f);
        panelLookThresholds(100, front, gaze);
        CHECK(front == 85.0f && gaze == 65.0f);
        CHECK(clampPanelLookSensitivity(-5) == 0);
        CHECK(clampPanelLookSensitivity(250) == 100);

        Transform panel;  // origin, normal +Z
        Transform hmd;
        hmd.position = {0, 0, 0.5f};  // front, gaze -Z
        CHECK(panelLookAngles(panel, hmd, front, gaze));
        CHECK(front < 0.1f && gaze < 0.1f);
        CHECK(panelLookedAt(panel, hmd, 0, false));
        // Behind the panel, looking at its back: hidden.
        Transform behind;
        behind.position = {0, 0, -0.5f};
        behind.rotation = {0, 1, 0, 0};  // gaze +Z
        CHECK(!panelLookedAt(panel, behind, 100, false));
        // In front but gaze turned away: hidden.
        Transform away = hmd;
        away.rotation = {0, 1, 0, 0};
        CHECK(!panelLookedAt(panel, away, 100, false));
        // Front angle 50 deg, gaze straight at the panel:
        // strict sensitivity hides, middle shows.
        float rad = 50.0f * 3.14159265f / 180.0f;
        Transform angled;
        angled.position = {std::sin(rad) * 0.5f, 0,
                           std::cos(rad) * 0.5f};
        float half = rad * 0.5f;
        angled.rotation = {0, std::sin(half), 0,
                           std::cos(half)};
        CHECK(panelLookAngles(panel, angled, front, gaze));
        CHECK(front > 49.0f && front < 51.0f);
        CHECK(gaze < 1.0f);
        CHECK(!panelLookedAt(panel, angled, 0, false));
        CHECK(panelLookedAt(panel, angled, 50, false));
        // Gaze 50 deg off at sensitivity 50 (max 45):
        // hidden, but hysteresis keeps a shown panel up.
        Transform gazeOff = hmd;
        gazeOff.rotation = {0, std::sin(half), 0,
                            std::cos(half)};
        CHECK(!panelLookedAt(panel, gazeOff, 50, false));
        CHECK(panelLookedAt(panel, gazeOff, 50, true));
        CHECK(panelLookedAt(panel, gazeOff, 100, false));
        // Gate: immediate show, short hold, then hide;
        // force (grabbing/aiming/dashboard) never hides.
        PanelLookGate gate;
        CHECK(gate.update(panel, hmd, 50, 0.0, false));
        CHECK(gate.update(panel, away, 50, 0.10, false));
        CHECK(!gate.update(panel, away, 50, 0.20, false));
        CHECK(gate.update(panel, away, 50, 0.25, true));
        CHECK(gate.shown());
    }
    // 6) Settings rows: hand following only; config
    // defaults / round-trip / malformed value.
    {
        DashboardPanel::HitContext ctx;
        ctx.tab = SettingsTab::DisplayInput;
        ctx.panelWristFollowing = true;
        for (DashboardButton b :
             {DashboardButton::TogglePanelHideNotLooking,
              DashboardButton::PanelLookSensitivityDown,
              DashboardButton::PanelLookSensitivityUp}) {
            Panel::Rect r = DashboardPanel::rectFor(b);
            CHECK(r.w > 0 && r.h > 0);
            CHECK(DashboardPanel::hitTest(r.x + r.w / 2,
                                          r.y + r.h / 2,
                                          ctx) == b);
            CHECK(DashboardPanel::tabFor(b) ==
                  SettingsTab::DisplayInput);
            ctx.panelWristFollowing = false;  // HMD: gone
            CHECK(DashboardPanel::hitTest(r.x + r.w / 2,
                                          r.y + r.h / 2,
                                          ctx) != b);
            ctx.panelWristFollowing = true;
        }
        // b7: hide row directly below the panel display
        // row, sensitivity under it, laser rows below both.
        {
            Panel::Rect wrist = DashboardPanel::rectFor(
                DashboardButton::ToggleWristPanel);
            Panel::Rect hide = DashboardPanel::rectFor(
                DashboardButton::TogglePanelHideNotLooking);
            Panel::Rect sens = DashboardPanel::rectFor(
                DashboardButton::PanelLookSensitivityDown);
            Panel::Rect laser = DashboardPanel::rectFor(
                DashboardButton::LaserPitchDown);
            CHECK(hide.y >= wrist.y + wrist.h);
            CHECK(hide.y - (wrist.y + wrist.h) <= 16);
            CHECK(sens.y >= hide.y + hide.h);
            CHECK(laser.y >= sens.y + sens.h);
        }
        DashboardView v;
        v.tab = SettingsTab::DisplayInput;
        v.language = Language::Japanese;
        v.followTarget = "left";
        v.panelHideWhenNotLooking = true;
        v.panelLookSensitivity = 50;
        DashboardPanel dash;
        CHECK(dash.render(v));
        v.followTarget = "hmd";  // rows disappear
        CHECK(dash.render(v));
        // b4: avatar re-fetch button (always on this tab,
        // wrist or HMD follow alike).
        {
            Panel::Rect r = DashboardPanel::rectFor(
                DashboardButton::RefetchAvatar);
            CHECK(r.w > 0 && r.h > 0);
            DashboardPanel::HitContext ctx2;
            ctx2.tab = SettingsTab::DisplayInput;
            ctx2.panelWristFollowing = false;
            CHECK(DashboardPanel::hitTest(r.x + r.w / 2,
                                          r.y + r.h / 2,
                                          ctx2) ==
                  DashboardButton::RefetchAvatar);
            CHECK(DashboardPanel::tabFor(
                      DashboardButton::RefetchAvatar) ==
                  SettingsTab::DisplayInput);
            ctx2.tab = SettingsTab::Call;
            CHECK(DashboardPanel::hitTest(r.x + r.w / 2,
                                          r.y + r.h / 2,
                                          ctx2) !=
                  DashboardButton::RefetchAvatar);
            v.avatarRefetching = true;  // label switches
            CHECK(dash.render(v));
            LoggingAdapter logging;
            CHECK(!logging.requestAvatarRefetch());
        }

        const char* path = "muse_voice_test_b4.cfg";
        {
            FILE* f = std::fopen(path, "w");
            std::fputs("language = ja\n", f);  // old config
            std::fclose(f);
        }
        Config cfg;
        std::string err;
        CHECK(loadConfig(path, cfg, err));
        CHECK(!cfg.panelHideWhenNotLooking);
        CHECK(cfg.panelLookSensitivity == 50);
        cfg.panelHideWhenNotLooking = true;
        cfg.panelLookSensitivity = 80;
        CHECK(saveSettingsToConfig(path, cfg));
        Config cfg2;
        CHECK(loadConfig(path, cfg2, err));
        CHECK(cfg2.panelHideWhenNotLooking);
        CHECK(cfg2.panelLookSensitivity == 80);
        {
            FILE* f = std::fopen(path, "w");
            std::fputs("panel_look_sensitivity = many\n", f);
            std::fclose(f);
        }
        CHECK(loadConfig(path, cfg2, err));
        CHECK(cfg2.panelLookSensitivity == 50);
        std::remove(path);
    }
    // 7) Preview bubbles never consume display time, and
    // folding still works in preview.
    {
        ChatPopupView v;
        v.now = 1000.0;
        v.seconds = 3;  // long past expiry
        v.preview = true;
        v.entries = chatLogPreviewEntries(
            Language::Japanese, 0.0, 8);
        v.entries.back().expanded = true;
        auto layout = chatPopupLayout(v);
        CHECK(!layout.empty() && layout.back().expanded);
        ChatPopupPanel panel;
        CHECK(panel.render(v));
        CHECK(!panel.animating());
        int maxAlpha = 0;
        for (int i = 0; i < panel.width() * panel.height();
             ++i)
            maxAlpha = std::max(
                maxAlpha,
                (int)panel.data()[(size_t)i * 4 + 3]);
        CHECK(maxAlpha > 200);  // still fully shown
        // Same entries without preview have faded away.
        v.preview = false;
        v.keepExpanded = false;  // else expanded stays pinned
        ChatPopupPanel live;
        live.render(v);
        int liveAlpha = 0;
        for (int i = 0; i < live.width() * live.height();
             ++i)
            liveAlpha = std::max(
                liveAlpha,
                (int)live.data()[(size_t)i * 4 + 3]);
        CHECK(liveAlpha < 10);
    }
    // 8) Bottom-anchored growth: strip height rises with
    // the count, the newest bubble's bottom stays the
    // same distance from the strip bottom, and the
    // separated centre shift keeps the physical bottom.
    {
        float h3 = chatStripHeightMeters(
            0.20f, ChatLogPopupSize::Medium, 3);
        float h5 = chatStripHeightMeters(
            0.20f, ChatLogPopupSize::Medium, 5);
        float h8 = chatStripHeightMeters(
            0.20f, ChatLogPopupSize::Medium, 8);
        CHECK(h3 > 0 && h5 > h3 && h8 > h5);
        for (int count : {3, 5, 8}) {
            ChatPopupView v;
            v.now = 100.0;
            v.seconds = 60;
            v.preview = true;
            v.maxVisible = count;
            v.entries = chatLogPreviewEntries(
                Language::Japanese, 100.0, count);
            auto layout = chatPopupLayout(v);
            CHECK(!layout.empty());
            int texH = chatPopupTextureHeight(
                v.popupSize, count);
            CHECK(layout.back().y + layout.back().h ==
                  texH - 8);
        }
        Transform off;
        off.position = {0.1f, 1.0f, -0.2f};
        Transform grown =
            chatBottomAnchoredOffset(off, h3, h8);
        float bottomBefore = off.position.y - h3 * 0.5f;
        float bottomAfter = grown.position.y - h8 * 0.5f;
        CHECK(std::fabs(bottomBefore - bottomAfter) < 1e-5f);
        CHECK(grown.position.y > off.position.y);
        // Shrinking back restores the stored centre.
        Transform back =
            chatBottomAnchoredOffset(grown, h8, h3);
        CHECK(back.approxEquals(off));
        // Rotated strip: shift follows local up.
        Transform tilted = off;
        float q = 0.70710678f;
        tilted.rotation = {q, 0, 0, q};  // up -> +Z
        Transform tiltedGrown =
            chatBottomAnchoredOffset(tilted, h3, h8);
        CHECK(tiltedGrown.position.z > tilted.position.z);
        CHECK(std::fabs(tiltedGrown.position.y -
                        tilted.position.y) < 1e-5f);
    }

}


static void testB5() {
    // 1) Panel fade: eases out/in over ~0.28 s, reverses
    // mid-fade, snaps on demand.
    {
        PanelFade fade;
        CHECK(fade.alpha() == 1.0f && fade.visible());
        float a1 = fade.update(false, 0.07);
        CHECK(a1 < 1.0f && a1 > 0.5f && fade.visible());
        float a2 = fade.update(false, 0.07);
        CHECK(a2 < a1 && a2 > 0.0f);
        // Reverse mid-fade: heads back up, no jump.
        float a3 = fade.update(true, 0.07);
        CHECK(a3 > a2 && a3 < 1.0f);
        for (int i = 0; i < 10; ++i) fade.update(true, 0.05);
        CHECK(fade.alpha() == 1.0f && !fade.fading());
        for (int i = 0; i < 10; ++i) fade.update(false, 0.05);
        CHECK(fade.alpha() == 0.0f && !fade.visible());
        fade.snap(true);
        CHECK(fade.alpha() == 1.0f);
        fade.snap(false);
        CHECK(fade.alpha() == 0.0f && !fade.visible());
    }
    // 2) Panel subtitle wording, both languages.
    for (Language lang : {Language::English, Language::Japanese}) {
        const UiStrings& ui = uiStrings(lang);
        CHECK(std::string(ui.productSub) ==
              "Voice Interface for Muse");
        CHECK(std::string(ui.productSubNamed) ==
              "Voice Interface for Muse");
    }
    // 3) Chat diff: empty polls never consume the baseline
    // or erase the snapshot (the call-start burst).
    {
        ChatLogPopups pop;
        pop.setSeconds(60);
        CHECK(!pop.update({}, 0));
        CHECK(!pop.update({}, 1));
        // First real reading is the silent baseline (b7:
        // plus its settle window, absorbed by the helper).
        settleChatBaseline(pop,
                           {{"user", "old"}, {"muse", "hist"}}, 2);
        CHECK(pop.entries().empty());
        // A transient empty reading changes nothing.
        CHECK(!pop.update({}, 3));
        CHECK(pop.update({{"user", "old"}, {"muse", "hist"},
                          {"muse", "settle0"},
                          {"muse", "settle1"},
                          {"muse", "settle2"}, {"user", "new"}},
                         4));
        CHECK(pop.entries().size() == 1);
        CHECK(pop.entries()[0].text == "new");
        CHECK(!pop.update({}, 5));
        CHECK(!pop.update({{"user", "old"}, {"muse", "hist"},
                           {"muse", "settle0"},
                           {"muse", "settle1"},
                           {"muse", "settle2"}, {"user", "new"}},
                          6));
        CHECK(pop.entries().size() == 1);
    }
    // Sliding window: once the tail window is full, each
    // new message shifts it; only the new one pops.
    {
        ChatLogPopups pop;
        pop.setSeconds(60);
        pop.setMaxVisible(8);
        std::vector<ChatMessage> win;
        for (int i = 0; i < 16; ++i)
            win.push_back({"muse", "m" + std::to_string(i)});
        pop.update(win, 0);  // baseline
        // b7: absorb the settle window with role flips on
        // the oldest message instead of settleChatBaseline,
        // whose extra messages would shift the full 16-wide
        // window this test is about. Each flip is a changed
        // snapshot, so all three settle polls are consumed
        // and the window itself is unchanged (the flipped
        // message is the one shifted out next anyway).
        for (int i = 0; i < 3; ++i) {
            auto variant = win;
            variant[0].role = (i % 2 == 0) ? "user" : "muse";
            CHECK(!pop.update(variant, 0.1 * (i + 1)));
        }
        CHECK(pop.entries().empty());
        win.erase(win.begin());
        win.push_back({"user", "fresh"});
        CHECK(pop.update(win, 1));
        CHECK(pop.entries().size() == 1);
        CHECK(pop.entries()[0].text == "fresh");
        win.erase(win.begin());
        win.push_back({"muse", "fresher"});
        CHECK(pop.update(win, 2));
        CHECK(pop.entries().size() == 2);
        CHECK(pop.entries()[1].text == "fresher");
    }
    // Missed-then-found message inserted mid-sequence pops
    // alone; older history prepended above never pops;
    // exact repeats are kept by count.
    {
        ChatLogPopups pop;
        pop.setSeconds(60);
        settleChatBaseline(pop, {{"user", "a"}, {"muse", "c"}},
                           0);
        CHECK(pop.update({{"user", "a"}, {"muse", "b"},
                          {"muse", "c"}, {"muse", "settle0"},
                          {"muse", "settle1"},
                          {"muse", "settle2"}},
                         1));
        CHECK(pop.entries().size() == 1);
        CHECK(pop.entries()[0].text == "b");
        CHECK(!pop.update({{"user", "older"}, {"user", "a"},
                           {"muse", "b"}, {"muse", "c"},
                           {"muse", "settle0"},
                           {"muse", "settle1"},
                           {"muse", "settle2"}},
                          2));
        CHECK(pop.entries().size() == 1);
        CHECK(pop.update({{"user", "older"}, {"user", "a"},
                          {"muse", "b"}, {"muse", "c"},
                          {"muse", "settle0"},
                          {"muse", "settle1"},
                          {"muse", "settle2"}, {"user", "ok"},
                          {"user", "ok"}},
                         3));
        CHECK(pop.entries().size() == 3);
        CHECK(pop.entries()[1].text == "ok");
        CHECK(pop.entries()[2].text == "ok");
    }
    // Replaced transcript (no overlap): only the newest
    // pops, never the whole window.
    {
        ChatLogPopups pop;
        pop.setSeconds(60);
        settleChatBaseline(pop, {{"user", "a"}, {"muse", "b"}},
                           0);
        // No overlap at all, settle messages included.
        CHECK(pop.update({{"user", "x"}, {"muse", "y"},
                          {"user", "z"}},
                         1));
        CHECK(pop.entries().size() == 1);
        CHECK(pop.entries()[0].text == "z");
    }
    // Streaming growth still refreshes in place.
    {
        ChatLogPopups pop;
        pop.setSeconds(60);
        settleChatBaseline(pop, {{"user", "a"}}, 0);
        pop.update({{"user", "a"}, {"muse", "settle0"},
                    {"muse", "settle1"}, {"muse", "settle2"},
                    {"muse", "Hi"}},
                   1);
        CHECK(pop.update({{"user", "a"}, {"muse", "settle0"},
                          {"muse", "settle1"},
                          {"muse", "settle2"},
                          {"muse", "Hi there"}},
                         2));
        CHECK(pop.entries().size() == 1);
        CHECK(pop.entries()[0].text == "Hi there");
    }
    // b7: settle window after the baseline. Old history
    // whose role only resolves over the next polls (the
    // call-start reading) is absorbed silently instead of
    // popping as new with the neutral "CHAT" label; a
    // genuinely new turn inside the window is absorbed
    // too. After the window, new messages pop normally.
    {
        ChatLogPopups pop;
        pop.setSeconds(60);
        CHECK(!pop.update({{"", "old one"}, {"", "old two"}}, 0));
        CHECK(pop.entries().empty());
        CHECK(!pop.update(
            {{"user", "old one"}, {"", "old two"}}, 1));
        CHECK(!pop.update(
            {{"user", "old one"}, {"muse", "old two"}}, 2));
        CHECK(!pop.update({{"user", "old one"},
                           {"muse", "old two"},
                           {"user", "during settle"}},
                          3));
        CHECK(pop.entries().empty());
        CHECK(pop.update({{"user", "old one"},
                          {"muse", "old two"},
                          {"user", "during settle"},
                          {"muse", "fresh"}},
                         4));
        CHECK(pop.entries().size() == 1);
        CHECK(pop.entries()[0].text == "fresh");
        CHECK(pop.entries()[0].role == "muse");
    }
    // b7: identical snapshots do not consume the settle
    // window; the three changed snapshots after them are
    // still absorbed.
    {
        ChatLogPopups pop;
        pop.setSeconds(60);
        CHECK(!pop.update({{"", "old"}}, 0));  // baseline
        for (int i = 1; i <= 5; ++i)
            CHECK(!pop.update({{"", "old"}}, i));
        CHECK(!pop.update({{"user", "old"}}, 10));
        CHECK(!pop.update(
            {{"user", "old"}, {"muse", "settle a"}}, 11));
        CHECK(!pop.update({{"user", "old"},
                           {"muse", "settle a"},
                           {"user", "settle b"}},
                          12));
        CHECK(pop.entries().empty());
        CHECK(pop.update({{"user", "old"},
                          {"muse", "settle a"},
                          {"user", "settle b"},
                          {"muse", "fresh"}},
                         13));
        CHECK(pop.entries().size() == 1);
        CHECK(pop.entries()[0].text == "fresh");
        // reset() re-arms the baseline and settle window.
        pop.reset();
        CHECK(pop.entries().empty());
        CHECK(!pop.update({{"", "old again"}}, 20));
        CHECK(!pop.update({{"muse", "old again"}}, 21));
        CHECK(pop.entries().empty());
    }
    // Old history re-popping as new (standalone report):
    // the probe's geometry role flips known roles back and
    // forth long after the settle window, and history can
    // re-enter the window after staged rendering or a
    // reconnect. Neither may pop; genuinely new turns --
    // including an identical repeat that raises the
    // simultaneous count -- still do.
    {
        ChatLogPopups pop;
        pop.setSeconds(60);
        settleChatBaseline(pop,
                           {{"user", "old q"}, {"muse", "old a"}},
                           0);
        // Role flip on old history, both directions.
        CHECK(!pop.update({{"muse", "old q"}, {"user", "old a"},
                           {"muse", "settle0"},
                           {"muse", "settle1"},
                           {"muse", "settle2"}},
                          1));
        CHECK(pop.entries().empty());
        CHECK(!pop.update({{"user", "old q"}, {"muse", "old a"},
                           {"muse", "settle0"},
                           {"muse", "settle1"},
                           {"muse", "settle2"}},
                          2));
        CHECK(pop.entries().empty());
        // A message leaves the window, then re-enters
        // mid-sequence: still old, no popup.
        CHECK(!pop.update({{"user", "old q"},
                           {"muse", "settle0"},
                           {"muse", "settle1"},
                           {"muse", "settle2"}},
                          3));
        CHECK(!pop.update({{"user", "old q"}, {"muse", "old a"},
                           {"muse", "settle0"},
                           {"muse", "settle1"},
                           {"muse", "settle2"}},
                          4));
        CHECK(pop.entries().empty());
        // Genuinely new turn pops promptly, with its role.
        CHECK(pop.update({{"user", "old q"}, {"muse", "old a"},
                          {"muse", "settle0"},
                          {"muse", "settle1"},
                          {"muse", "settle2"},
                          {"muse", "fresh reply"}},
                         5));
        CHECK(pop.entries().size() == 1);
        CHECK(pop.entries()[0].text == "fresh reply");
        CHECK(pop.entries()[0].role == "muse");
    }
    {
        // Reconnect / adapter switch: reset() re-baselines,
        // but staged old history arriving after the settle
        // window is remembered from before the reset.
        ChatLogPopups pop;
        pop.setSeconds(60);
        settleChatBaseline(pop,
                           {{"user", "before"}, {"muse", "seen"}},
                           0);
        pop.reset();
        // Partial history first (baseline + settle), then
        // the rest of the old transcript renders late.
        settleChatBaseline(pop, {{"user", "before"}}, 10);
        CHECK(!pop.update({{"user", "before"},
                           {"muse", "settle0"},
                           {"muse", "settle1"},
                           {"muse", "settle2"},
                           {"muse", "seen"}},
                          11));
        CHECK(pop.entries().empty());
        // No-overlap reading whose newest is old history:
        // no popup either.
        CHECK(!pop.update({{"user", "unrelated"},
                           {"muse", "seen"}},
                          12));
        CHECK(pop.entries().empty());
        // But a truly new message after that still pops.
        CHECK(pop.update({{"user", "unrelated"},
                          {"muse", "seen"},
                          {"user", "brand new"}},
                         13));
        CHECK(pop.entries().size() == 1);
        CHECK(pop.entries()[0].text == "brand new");
    }
    {
        // Identical repeats: a second simultaneous copy is
        // a new turn and pops; so is a third.
        ChatLogPopups pop;
        pop.setSeconds(60);
        pop.setMaxVisible(8);
        settleChatBaseline(pop, {{"muse", "ok"}}, 0);
        CHECK(pop.update({{"muse", "ok"}, {"muse", "settle0"},
                          {"muse", "settle1"},
                          {"muse", "settle2"}, {"user", "ok"}},
                         1));
        CHECK(pop.entries().size() == 1);
        CHECK(pop.entries()[0].text == "ok");
        CHECK(pop.entries()[0].role == "user");
        CHECK(pop.update({{"muse", "ok"}, {"muse", "settle0"},
                          {"muse", "settle1"},
                          {"muse", "settle2"}, {"user", "ok"},
                          {"muse", "ok"}},
                         2));
        CHECK(pop.entries().size() == 2);
        CHECK(pop.entries()[1].text == "ok");
    }
    {
        // b10 standalone log pattern: a full 16-message
        // window whose role counts flip u=7/m=9 <-> u=8/m=8
        // between reads (one message's speaker detection
        // alternates), with an unknown-role phase. No read
        // after the baseline may pop anything.
        ChatLogPopups pop;
        pop.setSeconds(60);
        std::vector<ChatMessage> win;
        for (int i = 0; i < 16; ++i)
            win.push_back({i % 2 ? "muse" : "user",
                           "history " + std::to_string(i)});
        // 8 user / 8 muse as built; make it 7/9.
        win[14].role = "muse";
        CHECK(!pop.update(win, 0));  // baseline
        for (int i = 0; i < 6; ++i) {
            auto variant = win;
            // The unstable message alternates attribution;
            // the first three changed reads are the settle
            // window, the rest are steady state.
            variant[14].role = (i % 2 == 0) ? "user" : "muse";
            if (i == 4) {  // unknown-role phase (u=5/m=8/?=3
                           // style reading)
                variant[10].role = "";
                variant[12].role = "";
                variant[14].role = "";
            }
            CHECK(!pop.update(variant, 1 + i));
            CHECK(pop.entries().empty());
        }
        // A genuinely new 17th turn shifts the window and
        // pops alone.
        win.erase(win.begin());
        win.push_back({"user", "new turn"});
        CHECK(pop.update(win, 10));
        CHECK(pop.entries().size() == 1);
        CHECK(pop.entries()[0].text == "new turn");
    }
    {
        // b11 standalone log pattern: 16-message window,
        // unknowns resolving slowly (8 -> 0 over 11 changed
        // reads), with old-message readings changing along
        // the way (a mid-window old text gains page chrome,
        // another is replaced by a re-rendered variant).
        // Nothing old may pop; the known-role greeting
        // appended at the tail during resolution pops; a
        // later unknown tail turn is held until its role
        // resolves; unknowns returning mid-window after
        // settle (the log's late ?=2) stay silent.
        ChatLogPopups pop;
        pop.setSeconds(60);
        pop.setMaxVisible(8);
        std::vector<ChatMessage> win;
        for (int i = 0; i < 16; ++i)
            win.push_back({"", "history message number " +
                                    std::to_string(i) +
                                    " with enough text"});
        // Baseline: u=2 m=6 ?=8.
        for (int i = 0; i < 16; ++i)
            win[i].role = i < 2 ? "user" : i < 8 ? "muse" : "";
        CHECK(!pop.update(win, 0));
        CHECK(pop.entries().empty());
        // Resolution reads: one unknown resolves per read;
        // at read 4 a mid-window old text gains chrome
        // (containment identity), at read 6 another old
        // text is re-read as a different variant while
        // still unknown (mid-window unknown: suppressed).
        double t = 0;
        for (int read = 0; read < 8; ++read) {
            t += 7;
            // Greeting appended at the tail on read 2
            // (window shifts, unknowns still present).
            if (read == 2) {
                win.erase(win.begin());
                win.push_back({"muse", "greeting at call start"});
            }
            // After the greeting shift the remaining
            // unknowns sit one index lower.
            win[(read < 2 ? 8 : 7) + read].role =
                read % 2 ? "muse" : "user";
            if (read == 3)
                win[5].text = "React Reply " + win[5].text;
            if (read == 5)
                win[12].text = "re-rendered old variant text";
            pop.update(win, t);
            if (read < 2) CHECK(pop.entries().empty());
        }
        // Only the greeting popped, exactly once.
        CHECK(pop.entries().size() == 1);
        CHECK(pop.entries()[0].text == "greeting at call start");
        CHECK(pop.entries()[0].role == "muse");
        // Settle is done (unknowns resolved); role flips
        // and returning mid-window unknowns stay silent,
        // even with a changed old reading.
        win[3].role = "user";
        win[4].role = "";
        win[6].text = "another re-read old variant";
        win[6].role = "";
        CHECK(!pop.update(win, t + 7));
        CHECK(pop.entries().size() == 1);
        // New unknown tail turn: held, then pops resolved.
        win.erase(win.begin());
        win.push_back({"", "fresh unknown turn"});
        CHECK(!pop.update(win, t + 14));
        CHECK(pop.entries().size() == 1);
        win.back().role = "user";
        CHECK(pop.update(win, t + 15));
        CHECK(pop.entries().size() == 2);
        CHECK(pop.entries()[1].text == "fresh unknown turn");
        CHECK(pop.entries()[1].role == "user");
        // Unknown tail turn that never resolves pops after
        // a few seconds still at the tail.
        win.erase(win.begin());
        win.push_back({"", "never attributed turn"});
        CHECK(!pop.update(win, t + 21));
        CHECK(pop.entries().size() == 2);
        CHECK(pop.update(win, t + 27));
        CHECK(pop.entries().size() == 3);
        CHECK(pop.entries()[2].text == "never attributed turn");
        CHECK(pop.entries()[2].role.empty());
    }
    // Probe JS: repeats kept, long messages truncated not
    // skipped, tail window widened.
    {
        BrowserConfig bc;
        std::string js = buildBrowserActionJs("state", bc);
        CHECK(js.find("slice(-16)") != std::string::npos);
        CHECK(js.find("seen[t]") == std::string::npos);
        CHECK(js.find("raw.length>1500&&") !=
              std::string::npos);
    }
    // 4) Lag follow config: defaults, round-trip, old
    // expand key ignored and dropped on save.
    {
        const char* path = "muse_voice_test_b5.cfg";
        {
            FILE* f = std::fopen(path, "w");
            std::fputs("chat_log_expand_button = false\n"
                       "chat_log_lag_follow = false\n"
                       "chat_log_lag_speed = 80\n",
                       f);
            std::fclose(f);
        }
        Config cfg;
        std::string err;
        CHECK(loadConfig(path, cfg, err));
        CHECK(!cfg.chatLogLagFollow);
        CHECK(cfg.chatLogLagSpeed == 80);
        CHECK(saveSettingsToConfig(path, cfg));
        {
            FILE* f = std::fopen(path, "r");
            std::string body;
            char buf[256];
            while (std::fgets(buf, sizeof(buf), f)) body += buf;
            std::fclose(f);
            CHECK(body.find("chat_log_expand_button") ==
                  std::string::npos);
            CHECK(body.find("chat_log_lag_follow = false") !=
                  std::string::npos);
            CHECK(body.find("chat_log_lag_speed = 80") !=
                  std::string::npos);
        }
        Config cfg2;
        CHECK(loadConfig(path, cfg2, err));
        CHECK(!cfg2.chatLogLagFollow && cfg2.chatLogLagSpeed == 80);
        {
            FILE* f = std::fopen(path, "w");
            std::fputs("chat_log_lag_speed = many\n", f);
            std::fclose(f);
        }
        CHECK(loadConfig(path, cfg2, err));
        CHECK(cfg2.chatLogLagSpeed == kChatLagSpeedDefault);
        std::remove(path);
        CHECK(clampChatLagSpeed(-5) == 0);
        CHECK(clampChatLagSpeed(250) == 100);
    }
    // Lag interpolation: eases toward the target, faster
    // speed converges sooner, disabled snaps, big jumps
    // snap, rotation follows.
    {
        LaggedTransform lag;
        Transform origin;
        Transform target;
        target.position = {0.3f, 0, 0};
        CHECK(lag.update(origin, 0.016, 50, true)
                  .position.x == 0.0f);
        Transform mid = lag.update(target, 0.016, 50, true);
        CHECK(mid.position.x > 0.0f && mid.position.x < 0.3f);
        for (int i = 0; i < 240; ++i)
            mid = lag.update(target, 1.0 / 60.0, 50, true);
        CHECK(std::fabs(mid.position.x - 0.3f) < 0.001f);
        LaggedTransform slow, fast;
        slow.snap(origin);
        fast.snap(origin);
        float sx = slow.update(target, 0.1, 0, true).position.x;
        float fx = fast.update(target, 0.1, 100, true).position.x;
        CHECK(fx > sx && sx > 0.0f);
        CHECK(chatLagTimeConstantSeconds(0) >
              chatLagTimeConstantSeconds(50));
        CHECK(chatLagTimeConstantSeconds(50) >
              chatLagTimeConstantSeconds(100));
        // Frame pacing / pose prediction: one display frame,
        // 90 Hz fallback for unknown rates, capped at 120 Hz.
        CHECK(std::fabs(chatLagFramePeriodSeconds(72.0) -
                        1.0 / 72.0) < 1e-9);
        CHECK(std::fabs(chatLagFramePeriodSeconds(0.0) -
                        1.0 / 90.0) < 1e-9);
        CHECK(std::fabs(chatLagFramePeriodSeconds(144.0) -
                        1.0 / 120.0) < 1e-9);
        CHECK(chatLagPosePredictionSeconds(90.0) ==
              chatLagFramePeriodSeconds(90.0));
        LaggedTransform off;
        off.snap(origin);
        CHECK(off.update(target, 0.016, 50, false)
                  .position.x == 0.3f);
        LaggedTransform jump;
        jump.snap(origin);
        Transform far;
        far.position = {3.0f, 0, 0};
        CHECK(jump.update(far, 0.016, 50, true).position.x ==
              3.0f);
        LaggedTransform rot;
        rot.snap(origin);
        Transform turned;
        float h = 0.70710678f;
        turned.rotation = {0, h, 0, h};  // yaw 90 deg
        Transform r = rot.update(turned, 0.016, 50, true);
        CHECK(r.rotation.y > 0.0f && r.rotation.y < h);
        // Phase-aligned prediction: sampled just after a
        // vsync -> almost a full period; a quarter period
        // in -> three quarters; late in the frame -> the
        // half-period floor; unknown phase -> full period.
        double period = chatLagFramePeriodSeconds(90.0);
        CHECK(std::fabs(chatLagPosePredictionForPhaseSeconds(
                            0.0, 90.0) -
                        period) < 1e-9);
        CHECK(std::fabs(chatLagPosePredictionForPhaseSeconds(
                            period * 0.25, 90.0) -
                        period * 0.75) < 1e-9);
        CHECK(std::fabs(chatLagPosePredictionForPhaseSeconds(
                            period * 0.9, 90.0) -
                        period * 0.5) < 1e-9);
        CHECK(std::fabs(chatLagPosePredictionForPhaseSeconds(
                            -1.0, 90.0) -
                        period) < 1e-9);
        // Pacing diagnostics aggregation: counts, maxima,
        // worst section, and reset between windows.
        {
            LagPacingStats st;
            st.addFrame(11.1, 4.0, 5.0, false, false);
            st.addFrame(23.4, 18.2, 6.1, true, true);
            st.addFrame(11.0, 3.0, 4.0, false, false);
            CHECK(st.frames == 3 && st.overrun == 1 &&
                  st.missedVsync == 1);
            CHECK(std::fabs(st.intervalMaxMs - 23.4) < 1e-9);
            CHECK(std::fabs(st.workMaxMs - 18.2) < 1e-9);
            CHECK(std::fabs(st.phaseMaxMs - 6.1) < 1e-9);
            st.addSection(LagPacingSection::ChatPresent, 9.8);
            st.addSection(LagPacingSection::ChatPresent, 2.0);
            st.addSection(LagPacingSection::DeviceCheck, 1.5);
            CHECK(st.worstSection() ==
                  LagPacingSection::ChatPresent);
            CHECK(std::fabs(st.worstSectionMs() - 9.8) < 1e-9);
            CHECK(std::string(lagPacingSectionName(
                      st.worstSection())) == "chatPresent");
            CHECK(st.sectionCount[(int)
                      LagPacingSection::ChatPresent] == 2);
            CHECK(st.sectionCount[(int)
                      LagPacingSection::DeviceCheck] == 1);
            st.reset();
            CHECK(st.frames == 0 && st.overrun == 0 &&
                  st.worstSectionMs() == 0.0);
        }
        // Critically damped spring: a step never overshoots
        // and the per-frame step grows then shrinks
        // smoothly (velocity starts at rest instead of
        // jumping, unlike the old exponential filter).
        {
            LaggedTransform spring;
            spring.snap(origin);
            float prev = 0.0f, prevStep = 0.0f;
            bool stepGrew = false, stepShrankAfterGrowth = false;
            for (int i = 0; i < 180; ++i) {
                float x = spring
                              .update(target, 1.0 / 90.0, 50,
                                      true)
                              .position.x;
                CHECK(x >= prev && x <= 0.3f);
                float step = x - prev;
                if (step > prevStep + 1e-7f) stepGrew = true;
                if (stepGrew && step < prevStep - 1e-7f)
                    stepShrankAfterGrowth = true;
                prev = x;
                prevStep = step;
            }
            CHECK(stepGrew && stepShrankAfterGrowth);
            CHECK(std::fabs(prev - 0.3f) < 0.001f);
        }
        // Constant-speed target: the steady-state lag is
        // tau seconds of travel (the speed setting's old
        // meaning), at any frame rate, and the strip does
        // not jitter once settled into the ramp.
        for (double fps : {30.0, 60.0, 90.0, 120.0}) {
            LaggedTransform ramp;
            ramp.snap(origin);
            double dt = 1.0 / fps;
            double tau = chatLagTimeConstantSeconds(50);
            float x = 0.0f;
            for (int i = 1; i <= (int)(3.0 * fps); ++i) {
                Transform moving;
                moving.position = {(float)(0.5 * i * dt), 0, 0};
                x = ramp.update(moving, dt, 50, true)
                        .position.x;
            }
            double lagMeters = 0.5 * 3.0 - x;
            CHECK(std::fabs(lagMeters - 0.5 * tau) < 0.01);
        }
        // Frame-rate independence: the same step sampled
        // at 30/60/120 fps lands at nearly the same place
        // after the same elapsed time.
        {
            float at30 = 0.0f, at60 = 0.0f, at120 = 0.0f;
            for (auto [fps, out] :
                 {std::pair{30.0, &at30},
                  std::pair{60.0, &at60},
                  std::pair{120.0, &at120}}) {
                LaggedTransform f;
                f.snap(origin);
                for (int i = 0; i < (int)(0.4 * fps); ++i)
                    *out = f.update(target, 1.0 / fps, 50, true)
                               .position.x;
            }
            CHECK(std::fabs(at30 - at120) < 0.005f);
            CHECK(std::fabs(at60 - at120) < 0.005f);
        }
        // Static target: no tremor -- once converged the
        // strip stays put to sub-micron steps, and a
        // snap() clears the spring velocity so re-enabling
        // does not lurch.
        {
            LaggedTransform still;
            still.snap(origin);
            Transform cur;
            for (int i = 0; i < 360; ++i)
                cur = still.update(target, 1.0 / 90.0, 50,
                                   true);
            float settled = cur.position.x;
            for (int i = 0; i < 90; ++i)
                cur = still.update(target, 1.0 / 90.0, 50,
                                   true);
            CHECK(std::fabs(cur.position.x - settled) < 1e-5f);
            LaggedTransform lurch;
            lurch.snap(origin);
            for (int i = 0; i < 30; ++i)
                lurch.update(target, 1.0 / 90.0, 50, true);
            lurch.snap(target);
            Transform after =
                lurch.update(target, 1.0 / 90.0, 50, true);
            CHECK(std::fabs(after.position.x - 0.3f) < 1e-6f);
        }
        // Rotation ramp: constant yaw rate settles to a
        // tau-seconds angular lag without overshoot.
        {
            LaggedTransform yaw;
            yaw.snap(origin);
            double dt = 1.0 / 90.0;
            double tau = chatLagTimeConstantSeconds(50);
            Transform cur;
            for (int i = 1; i <= 270; ++i) {
                double ang = 1.0 * i * dt;  // 1 rad/s
                Transform moving;
                moving.rotation = {0, (float)std::sin(ang / 2),
                                   0, (float)std::cos(ang / 2)};
                cur = yaw.update(moving, dt, 50, true);
            }
            double curAng =
                2.0 * std::atan2(cur.rotation.y, cur.rotation.w);
            double lagAng = 3.0 - curAng;
            CHECK(lagAng > 0.0 &&
                  std::fabs(lagAng - tau) < 0.03);
        }
    }
    // Dashboard lag rows: Chat Log tab, separated only.
    {
        DashboardPanel::HitContext ctx;
        ctx.tab = SettingsTab::ChatLog;
        ctx.chatSeparated = true;
        for (DashboardButton b :
             {DashboardButton::ToggleChatLagFollow,
              DashboardButton::ChatLagSpeedDown,
              DashboardButton::ChatLagSpeedUp}) {
            Panel::Rect r = DashboardPanel::rectFor(b);
            CHECK(r.w > 0 && r.h > 0);
            CHECK(DashboardPanel::hitTest(r.x + r.w / 2,
                                          r.y + r.h / 2,
                                          ctx) == b);
            CHECK(DashboardPanel::tabFor(b) ==
                  SettingsTab::ChatLog);
            ctx.chatSeparated = false;  // docked: gone
            CHECK(DashboardPanel::hitTest(r.x + r.w / 2,
                                          r.y + r.h / 2,
                                          ctx) != b);
            ctx.chatSeparated = true;
        }
        DashboardView v;
        v.tab = SettingsTab::ChatLog;
        v.language = Language::Japanese;
        v.chatLogDocked = false;
        v.chatLogLagFollow = true;
        v.chatLogLagSpeed = 50;
        DashboardPanel dash;
        CHECK(dash.render(v));
        v.chatLogLagFollow = false;
        CHECK(dash.render(v));
    }
    // 5) Opposite-hand ray geometry: a ray from the panel
    // hand (left) reaches the separated log on the right,
    // and vice versa. (The shell evaluates both hands;
    // this pins the geometry it relies on.)
    {
        Transform chatRight;
        chatRight.position = {0.35f, 1.2f, -0.45f};
        Transform leftHand;
        leftHand.position = {-0.25f, 1.1f, -0.1f};
        // Aim the left hand at the strip centre.
        Vec3 d = chatRight.position - leftHand.position;
        float yaw = std::atan2(-d.x, -d.z);
        float pitch = std::atan2(d.y, std::sqrt(d.x * d.x +
                                                d.z * d.z));
        Quat qy{0, std::sin(yaw / 2), 0, std::cos(yaw / 2)};
        Quat qx{std::sin(pitch / 2), 0, 0,
                std::cos(-pitch / 2)};
        leftHand.rotation = (qy * qx).normalized();
        RayPanelHit hit;
        CHECK(rayHitPanel(laserPointerPose(leftHand, 0, 0),
                          chatRight, 0.24f, 0.18f, 1.0f, hit));
        Transform chatLeft;
        chatLeft.position = {-0.35f, 1.2f, -0.45f};
        Transform rightHand;
        rightHand.position = {0.25f, 1.1f, -0.1f};
        d = chatLeft.position - rightHand.position;
        yaw = std::atan2(-d.x, -d.z);
        pitch = std::atan2(d.y,
                           std::sqrt(d.x * d.x + d.z * d.z));
        qy = {0, std::sin(yaw / 2), 0, std::cos(yaw / 2)};
        qx = {std::sin(pitch / 2), 0, 0, std::cos(pitch / 2)};
        rightHand.rotation = (qy * qx).normalized();
        CHECK(rayHitPanel(laserPointerPose(rightHand, 0, 0),
                          chatLeft, 0.24f, 0.18f, 1.0f, hit));
    }
}


// Settings-screen revision after b5 (preview round):
// opposite-hand chat laser beam, hidden diagnostics/hint,
// header language switch, controller-aware binding text,
// binding button under the bindings, wording, and the
// log-display-off collapse.
static void testSettingsRevision() {
    const UiStrings& ja = uiStrings(Language::Japanese);
    const UiStrings& en = uiStrings(Language::English);
    // Wording (user-specified).
    CHECK(std::string(ja.sectionChatLog) ==
          "チャットログの表示設定");
    CHECK(std::string(ja.chatLogOn) == "ログの表示：オン");
    CHECK(std::string(ja.chatLogOff) == "ログの表示：オフ");
    CHECK(std::string(ja.chatAvatarOn) ==
          "ログの左にアバターを表示：ON");
    CHECK(std::string(ja.chatAvatarOff) ==
          "ログの左にアバターを表示：OFF");
    // Shorter than the Japanese heading's literal
    // translation so the display-time heading fits on
    // the same line without overlapping it.
    CHECK(std::string(en.sectionChatLog) ==
          "CHAT LOG SETTINGS");
    CHECK(std::string(en.chatLogOn) == "SHOW LOG: ON");
    CHECK(std::string(en.chatAvatarOn) ==
          "LOG LEFT AVATAR: ON");

    // Language switch: header (above the tab bar), hit
    // from every tab.
    {
        Panel::Rect enR = DashboardPanel::rectFor(
            DashboardButton::LanguageEnglish);
        Panel::Rect jaR = DashboardPanel::rectFor(
            DashboardButton::LanguageJapanese);
        Panel::Rect tabR =
            DashboardPanel::rectFor(DashboardButton::TabCall);
        CHECK(enR.y + enR.h <= tabR.y);
        CHECK(jaR.y + jaR.h <= tabR.y);
        for (SettingsTab t :
             {SettingsTab::Call, SettingsTab::DisplayInput,
              SettingsTab::ChatLog, SettingsTab::Browser,
              SettingsTab::Other}) {
            CHECK(DashboardPanel::hitTest(
                      enR.x + enR.w / 2, enR.y + enR.h / 2, t) ==
                  DashboardButton::LanguageEnglish);
            CHECK(DashboardPanel::hitTest(
                      jaR.x + jaR.w / 2, jaR.y + jaR.h / 2, t) ==
                  DashboardButton::LanguageJapanese);
        }
    }

    // Binding-settings button under the bindings box
    // (right column), below the reset/avatar rows.
    {
        Panel::Rect bind = DashboardPanel::rectFor(
            DashboardButton::OpenBindingUi);
        Panel::Rect reset = DashboardPanel::rectFor(
            DashboardButton::ResetPlacement);
        CHECK(bind.x >= 524);
        CHECK(bind.y > reset.y + reset.h);
        CHECK(DashboardPanel::hitTest(
                  bind.x + bind.w / 2, bind.y + bind.h / 2,
                  SettingsTab::DisplayInput) ==
              DashboardButton::OpenBindingUi);
    }

    // Controller kind parsing / choice.
    CHECK(parseControllerKind("frame_controller") ==
          ControllerKind::SteamFrame);
    CHECK(parseControllerKind("oculus_touch") ==
          ControllerKind::OculusTouch);
    CHECK(parseControllerKind("knuckles") ==
          ControllerKind::Knuckles);
    CHECK(parseControllerKind("vive_controller") ==
          ControllerKind::Unknown);
    CHECK(parseControllerKind("") == ControllerKind::Unknown);
    CHECK(chooseControllerKind("oculus_touch",
                               "frame_controller") ==
          ControllerKind::OculusTouch);  // left wins
    CHECK(chooseControllerKind("", "knuckles") ==
          ControllerKind::Knuckles);
    CHECK(chooseControllerKind("vive_controller", "") ==
          ControllerKind::Unknown);

    // Binding explanation follows the controller family.
    {
        auto frame = dashboardBindingLines(
            ControllerKind::SteamFrame, Language::Japanese,
            TalkMode::Hold, "MUSE");
        CHECK(frame.size() == 6);
        CHECK(frame[0].find("Steam Frame") !=
              std::string::npos);
        CHECK(frame[1].find("左バンパー") != std::string::npos);
        auto oculus = dashboardBindingLines(
            ControllerKind::OculusTouch, Language::Japanese,
            TalkMode::Hold, "MUSE");
        CHECK(oculus[0].find("Oculus Touch") !=
              std::string::npos);
        CHECK(oculus[1].find("左グリップ") != std::string::npos);
        CHECK(oculus[2].find("左Y") != std::string::npos);
        CHECK(oculus[3].find("右スティック押し込み") !=
              std::string::npos);
        auto index = dashboardBindingLines(
            ControllerKind::Knuckles, Language::Japanese,
            TalkMode::Toggle, "MUSE");
        CHECK(index[0].find("Index") != std::string::npos);
        CHECK(index[1].find("左グリップを押す") !=
              std::string::npos);
        CHECK(index[2].find("左B") != std::string::npos);
        auto unknown = dashboardBindingLines(
            ControllerKind::Unknown, Language::Japanese,
            TalkMode::Hold, "MUSE");
        CHECK(unknown[1].find("判定できません") !=
              std::string::npos);
        CHECK(unknown[2].find("SteamVRバインド設定") !=
              std::string::npos);
        // No other controller's buttons in the fallback.
        for (const auto& l : unknown) {
            CHECK(l.find("バンパー") == std::string::npos);
            CHECK(l.find("グリップ") == std::string::npos);
        }
        auto oculusEn = dashboardBindingLines(
            ControllerKind::OculusTouch, Language::English,
            TalkMode::Hold, "MUSE");
        CHECK(oculusEn[1].find("L GRIP") != std::string::npos);
        CHECK(oculusEn[2].find("L Y") != std::string::npos);
    }

    // Log display off: only the toggle (plus tab bar and
    // language) is hittable on the Chat Log tab.
    {
        DashboardPanel::HitContext ctx;
        ctx.tab = SettingsTab::ChatLog;
        ctx.chatSeparated = true;
        ctx.chatLogEnabled = false;
        Panel::Rect toggle = DashboardPanel::rectFor(
            DashboardButton::ToggleChatLog);
        CHECK(DashboardPanel::hitTest(
                  toggle.x + toggle.w / 2,
                  toggle.y + toggle.h / 2, ctx) ==
              DashboardButton::ToggleChatLog);
        for (DashboardButton b :
             {DashboardButton::ChatLogSecondsDown,
              DashboardButton::ChatLogSecondsUp,
              DashboardButton::ToggleChatKeepExpanded,
              DashboardButton::ChatFontSmall,
              DashboardButton::ChatPopupLarge,
              DashboardButton::ChatDocked,
              DashboardButton::ChatSeparated,
              DashboardButton::ChatFollowLeft,
              DashboardButton::ToggleChatAvatar,
              DashboardButton::ToggleChatLagFollow,
              DashboardButton::ChatLagSpeedUp,
              DashboardButton::ChatMaxVisible8,
              DashboardButton::ChatOffsetXUp,
              DashboardButton::ResetChatPlacement}) {
            Panel::Rect r = DashboardPanel::rectFor(b);
            CHECK(DashboardPanel::hitTest(r.x + r.w / 2,
                                          r.y + r.h / 2,
                                          ctx) != b);
        }
        ctx.chatLogEnabled = true;
        Panel::Rect max8 = DashboardPanel::rectFor(
            DashboardButton::ChatMaxVisible8);
        CHECK(DashboardPanel::hitTest(max8.x + max8.w / 2,
                                      max8.y + max8.h / 2,
                                      ctx) ==
              DashboardButton::ChatMaxVisible8);
    }

    // Controller kind changes the bindings box pixels;
    // log off collapses the Chat Log settings + preview.
    {
        auto pixelsEqual = [](DashboardView a, DashboardView b) {
            DashboardPanel pa, pb;
            pa.render(a);
            pb.render(b);
            return std::memcmp(pa.data(), pb.data(),
                               (size_t)DashboardPanel::kWidth *
                                   DashboardPanel::kHeight * 4) ==
                   0;
        };
        DashboardView v;
        v.language = Language::Japanese;
        v.tab = SettingsTab::DisplayInput;
        DashboardView w = v;
        w.controllerKind = ControllerKind::OculusTouch;
        v.controllerKind = ControllerKind::SteamFrame;
        CHECK(!pixelsEqual(v, w));
        // Log off collapses settings + preview.
        v.tab = SettingsTab::ChatLog;
        v.chatLogEnabled = true;
        w = v;
        w.chatLogEnabled = false;
        CHECK(!pixelsEqual(v, w));
    }

    // Chat laser selection: a hit is always "near" (beam
    // shown), from either hand, whichever hand the log
    // follows. Regression: the hit path used to skip the
    // near check, so a left-hand log aimed at from the
    // right hand showed no beam away from the panel.
    {
        auto aimAt = [](Transform hand, Vec3 target) {
            Vec3 d = target - hand.position;
            float yaw = std::atan2(-d.x, -d.z);
            float pitch = std::atan2(
                d.y, std::sqrt(d.x * d.x + d.z * d.z));
            Quat qy{0, std::sin(yaw / 2), 0,
                    std::cos(yaw / 2)};
            Quat qx{std::sin(pitch / 2), 0, 0,
                    std::cos(pitch / 2)};
            hand.rotation = (qy * qx).normalized();
            return hand;
        };
        // Left-hand log, right hand aiming (panel left).
        Transform chatLeft;
        chatLeft.position = {-0.35f, 1.2f, -0.45f};
        Transform rightHand;
        rightHand.position = {0.25f, 1.1f, -0.1f};
        rightHand = aimAt(rightHand, chatLeft.position);
        Transform leftHand;
        leftHand.position = {-0.25f, 1.1f, -0.1f};
        // Left hand points away (identity forward).
        auto sel = selectChatLaser(
            {{3, leftHand}, {4, rightHand}}, chatLeft, 0.24f,
            0.18f, 0.0f, 0.0f);
        CHECK(sel.aiming);
        CHECK(sel.nearStrip);
        CHECK(sel.device == 4);
        // Right-hand log, left hand aiming (panel right).
        Transform chatRight;
        chatRight.position = {0.35f, 1.2f, -0.45f};
        Transform leftAim;
        leftAim.position = {-0.25f, 1.1f, -0.1f};
        leftAim = aimAt(leftAim, chatRight.position);
        Transform rightAway;
        rightAway.position = {0.25f, 1.1f, -0.1f};
        sel = selectChatLaser({{4, rightAway}, {3, leftAim}},
                              chatRight, 0.24f, 0.18f, 0.0f,
                              0.0f);
        CHECK(sel.aiming && sel.nearStrip && sel.device == 3);
        // Pointer hand absent: both hands still evaluated.
        sel = selectChatLaser({{-1, Transform{}}, {4, rightHand}},
                              chatLeft, 0.24f, 0.18f, 0.0f,
                              0.0f);
        CHECK(sel.aiming && sel.nearStrip && sel.device == 4);
        // Nobody aiming: no beam device claim.
        sel = selectChatLaser({{3, leftHand}, {4, rightAway}},
                              chatLeft, 0.24f, 0.18f, 0.0f,
                              0.0f);
        CHECK(!sel.aiming);
        // Near miss still shows the beam (near margin).
        Transform nearHand;
        nearHand.position = {0.25f, 1.1f, -0.1f};
        Vec3 off = chatLeft.position;
        off.x += 0.20f;  // just beside the strip
        nearHand = aimAt(nearHand, off);
        sel = selectChatLaser({{4, nearHand}}, chatLeft, 0.24f,
                              0.18f, 0.0f, 0.0f);
        CHECK(sel.nearStrip);
        CHECK(!sel.aiming);
    }

    // Display time: a "ログの表示時間" heading above the
    // seconds value (a label inside the value box alone
    // was still unclear), the bare value under it, and
    // -/+ hittable either side of the value box.
    CHECK(std::string(ja.chatDisplayTime) ==
          "ログの表示時間");
    CHECK(std::string(en.chatDisplayTime) ==
          "LOG DISPLAY TIME");
    CHECK(chatLogSecondsValueLabel(Language::Japanese, 8) ==
          "8秒");
    CHECK(chatLogSecondsValueLabel(Language::Japanese, 60) ==
          "60秒");
    CHECK(chatLogSecondsValueLabel(Language::English, 8) ==
          "8s");
    CHECK(chatLogSecondsValueLabel(Language::English, 60) ==
          "60s");
    for (Language lang :
         {Language::Japanese, Language::English}) {
        Panel::Rect heading =
            dashboardChatLogDisplayTimeHeadingRect(lang);
        Panel::Rect down = DashboardPanel::rectFor(
            DashboardButton::ChatLogSecondsDown);
        Panel::Rect up = DashboardPanel::rectFor(
            DashboardButton::ChatLogSecondsUp);
        // On the section-label line, above the controls,
        // within the control group's span, and clear of
        // the section label on its left.
        CHECK(heading.y == 164);
        CHECK(heading.y + heading.h <= down.y);
        CHECK(heading.x >= down.x);
        CHECK(heading.x + heading.w <= up.x + up.w);
        CHECK(heading.w > 0);
    }
    {
        DashboardPanel::HitContext ctx;
        ctx.tab = SettingsTab::ChatLog;
        ctx.chatLogEnabled = true;
        for (DashboardButton b :
             {DashboardButton::ToggleChatLog,
              DashboardButton::ChatLogSecondsDown,
              DashboardButton::ChatLogSecondsUp}) {
            Panel::Rect r = DashboardPanel::rectFor(b);
            CHECK(DashboardPanel::hitTest(r.x + r.w / 2,
                                          r.y + r.h / 2,
                                          ctx) == b);
        }
        Panel::Rect down = DashboardPanel::rectFor(
            DashboardButton::ChatLogSecondsDown);
        Panel::Rect up = DashboardPanel::rectFor(
            DashboardButton::ChatLogSecondsUp);
        // Value box room between the buttons.
        CHECK(up.x - (down.x + down.w) >= 140);
        // Log display off: the heading goes away with
        // the rest of the settings below the toggle.
        DashboardView v;
        v.language = Language::Japanese;
        v.tab = SettingsTab::ChatLog;
        v.chatLogEnabled = true;
        DashboardView w = v;
        w.chatLogEnabled = false;
        DashboardPanel pa, pb;
        pa.render(v);
        pb.render(w);
        Panel::Rect heading =
            dashboardChatLogDisplayTimeHeadingRect(
                Language::Japanese);
        bool headingDiffers = false;
        for (int y = heading.y; y < heading.y + heading.h;
             ++y)
            for (int x = heading.x;
                 x < heading.x + heading.w; ++x) {
                size_t i = ((size_t)y *
                                DashboardPanel::kWidth +
                            x) *
                           4;
                if (std::memcmp(pa.data() + i, pb.data() + i,
                                4) != 0)
                    headingDiffers = true;
            }
        CHECK(headingDiffers);
    }

    // Footer update notice: label, position left of the
    // version, shown only when a newer release is known.
    CHECK(dashboardUpdateNoticeLabel(Language::Japanese, "b6") ==
          "更新があります（b6）");
    CHECK(dashboardUpdateNoticeLabel(Language::Japanese, "") ==
          "更新があります");
    CHECK(dashboardUpdateNoticeLabel(Language::English, "b6") ==
          "UPDATE AVAILABLE (b6)");
    CHECK(dashboardUpdateNoticeLabel(Language::English, "") ==
          "UPDATE AVAILABLE");
    CHECK(std::string(ja.updateAvailable) == "更新があります");
    CHECK(localizeLine(Language::Japanese,
                       "UPDATE: b6 AVAILABLE (NOW b5)") ==
          "アプリの更新：b6があります（現在 b5）");
    CHECK(std::string(en.updateAvailable) ==
          "UPDATE AVAILABLE");
    // Long tags are capped so the footer cannot overflow.
    CHECK(dashboardUpdateNoticeLabel(
              Language::English, "a-very-long-release-tag")
              .size() <= std::string("UPDATE AVAILABLE ()").size() + 12);
    for (Language lang : {Language::Japanese, Language::English}) {
        Panel::Rect nr = dashboardFooterUpdateNoticeRect(
            lang, "b5", "b6");
        int vx = dashboardFooterVersionX(lang, "b5");
        CHECK(nr.y == 852);
        CHECK(nr.w > 0);
        CHECK(nr.x + nr.w < vx);          // left of version
        CHECK(vx - (nr.x + nr.w) == 24);  // small gap
        CHECK(nr.x > 340);  // clear of the auto-save note
        CHECK(vx < DashboardPanel::kWidth - 32);
    }
    // State -> notice: only a known newer release shows.
    CHECK(updateNoticeVisible(UpdateState::UpdateAvailable));
    CHECK(updateNoticeVisible(UpdateState::Downloading));
    CHECK(updateNoticeVisible(UpdateState::ReadyToApply));
    CHECK(!updateNoticeVisible(UpdateState::Disabled));
    CHECK(!updateNoticeVisible(UpdateState::Idle));
    CHECK(!updateNoticeVisible(UpdateState::Checking));
    CHECK(!updateNoticeVisible(UpdateState::UpToDate));
    CHECK(!updateNoticeVisible(UpdateState::Applying));
    CHECK(!updateNoticeVisible(UpdateState::Error));
    // Pixels: notice changes the footer on every tab;
    // no notice = identical to before (latest version
    // alone draws nothing).
    {
        auto pixelsEqual = [](DashboardView a, DashboardView b) {
            DashboardPanel pa, pb;
            pa.render(a);
            pb.render(b);
            return std::memcmp(pa.data(), pb.data(),
                               (size_t)DashboardPanel::kWidth *
                                   DashboardPanel::kHeight * 4) ==
                   0;
        };
        for (SettingsTab t :
             {SettingsTab::Call, SettingsTab::DisplayInput,
              SettingsTab::ChatLog, SettingsTab::Browser,
              SettingsTab::Other}) {
            DashboardView v;
            v.language = Language::Japanese;
            v.tab = t;
            v.version = "b5";
            DashboardView w = v;
            w.updateLatestVersion = "b6";  // no notice flag
            CHECK(pixelsEqual(v, w));
            w.updateNotice = true;
            CHECK(!pixelsEqual(v, w));
        }
        // Display-time value changes pixels with the value.
        DashboardView v;
        v.language = Language::Japanese;
        v.tab = SettingsTab::ChatLog;
        v.chatLogEnabled = true;
        v.chatLogSeconds = 8;
        DashboardView w = v;
        w.chatLogSeconds = 15;
        CHECK(!pixelsEqual(v, w));
    }
}


// b13: sRGB -> linear conversion for Linux overlay uploads
// (standalone UI washed-out under both Auto and Gamma
// declarations; pixels are made actually linear instead).
static void testColorSpace() {
    // Endpoints exact.
    CHECK(srgbChannelToLinear(0) == 0);
    CHECK(srgbChannelToLinear(255) == 255);
    // Known sRGB EOTF values: mid grey 128 -> ~55 (0.2158),
    // dark navy background channels stay very dark, near-white
    // text barely moves.
    CHECK(srgbChannelToLinear(128) == 55);
    CHECK(srgbChannelToLinear(16) == 1);
    CHECK(srgbChannelToLinear(35) == 4);
    CHECK(srgbChannelToLinear(238) == 218);
    // Linear segment below the 0.04045 knee (v <= 10).
    CHECK(srgbChannelToLinear(10) == 1);
    // Monotonic non-decreasing, never brightens.
    for (int i = 1; i < 256; ++i) {
        CHECK(srgbToLinearLut()[(size_t)i] >=
              srgbToLinearLut()[(size_t)i - 1]);
        CHECK(srgbToLinearLut()[(size_t)i] <= i);
    }
    // LUT agrees with the function everywhere.
    for (int i = 0; i < 256; ++i)
        CHECK(srgbToLinearLut()[(size_t)i] ==
              srgbChannelToLinear((uint8_t)i));
    // Buffer conversion: RGB converted, alpha untouched,
    // in-place aliasing works.
    uint8_t px[8] = {16, 22, 35, 244, 255, 128, 0, 70};
    convertRgbaSrgbToLinear(px, px, 2);
    CHECK(px[0] == 1 && px[1] == 2 && px[2] == 4 && px[3] == 244);
    CHECK(px[4] == 255 && px[5] == 55 && px[6] == 0 && px[7] == 70);
    // Out-of-place leaves the source alone.
    const uint8_t src[4] = {128, 128, 128, 255};
    uint8_t dst[4] = {0, 0, 0, 0};
    convertRgbaSrgbToLinear(src, dst, 1);
    CHECK(src[0] == 128 && dst[0] == 55 && dst[3] == 255);
}

int main() {
    testStateMachine();
    testTalkToggleMode();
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
    testInputAndLaser();
    testBrowserAdapter();
    testLogFile();
    testBrowserLaunch();
    testEmbeddedAdapter();
    testUpdater();
    testNaming();
    testStandaloneUpdate();
    testBranding();
    testI18n();
    testAvatar();
    testChatLog();
    testA48();
    testA49();
    testB1();
    testB2();
    testB3();
    testB4();
    testB5();
    testSettingsRevision();
    testColorSpace();
    std::printf("[steamvr_voice_interface_for_muse_tests] %d checks, %d failures\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
