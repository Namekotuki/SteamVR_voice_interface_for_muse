#include "muse_voice/panel.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

#include "canvas.hpp"

namespace muse_voice {
bool Panel::Rect::contains(int px, int py) const {
    return px >= x && px < x + w && py >= y && py < y + h;
}
Panel::Rect Panel::talkRect() { return {172, 256, 296, 96}; }
Panel::Rect Panel::conversationRect() { return {32, 268, 124, 72}; }
Panel::Rect Panel::muteRect() { return {484, 268, 124, 72}; }
// Bottom strip, clear of the buttons above (which end at y=352).
Panel::Rect Panel::grabRect() { return {32, 358, 440, 34}; }
Panel::Rect Panel::resetRect() { return {484, 358, 124, 34}; }

PanelButton Panel::hitTest(int x, int y) {
    if (talkRect().contains(x, y)) return PanelButton::Talk;
    if (conversationRect().contains(x, y)) return PanelButton::ToggleConversation;
    if (muteRect().contains(x, y)) return PanelButton::ToggleMute;
    if (resetRect().contains(x, y)) return PanelButton::ResetPlacement;
    if (grabRect().contains(x, y)) return PanelButton::GrabBar;
    return PanelButton::None;
}

Panel::Rect Panel::rectFor(PanelButton b) {
    switch (b) {
        case PanelButton::Talk: return talkRect();
        case PanelButton::ToggleConversation: return conversationRect();
        case PanelButton::ToggleMute: return muteRect();
        case PanelButton::GrabBar: return grabRect();
        case PanelButton::ResetPlacement: return resetRect();
        case PanelButton::None: break;
    }
    return {0, 0, 0, 0};
}

bool HoverTracker::update(int x, int y) {
    x_ = x;
    y_ = y;
    PanelButton next = Panel::hitTest(x, y);
    if (next != button_ && button_ != PanelButton::None) {
        // Hysteresis: keep the current button while the laser is
        // still within a few px of its edge, so hand tremor on a
        // boundary does not toggle the highlight every frame.
        // (An exact hit on a different button still wins once the
        // pointer has clearly moved onto it.)
        Panel::Rect r = Panel::rectFor(button_);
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

bool Panel::render(const PanelView& v) {
    std::fill(scratch_.begin(), scratch_.end(), 0);
    Canvas c{scratch_.data(), kWidth, kHeight};

    // Background + border
    c.roundedRect(2, 2, kWidth - 4, kHeight - 4, 28, kBorder);
    c.roundedRect(6, 6, kWidth - 12, kHeight - 12, 24, kBg);

    // Avatar medallion: black panther head, amber eyes (no blue lines).
    c.circle(88, 88, 56, Color{19, 78, 74, 255});
    c.circle(88, 88, 52, Color{13, 60, 58, 255});
    c.triangle(52, 62, 44, 26, 76, 44, kBlack);    // left ear
    c.triangle(124, 62, 132, 26, 100, 44, kBlack);  // right ear
    c.triangle(56, 56, 52, 38, 68, 46, Color{90, 50, 60, 255});
    c.triangle(120, 56, 124, 38, 108, 46, Color{90, 50, 60, 255});
    c.ellipse(88, 92, 38, 42, kBlack);              // head
    c.ellipse(88, 112, 20, 15, Color{38, 38, 46, 255});  // muzzle
    c.ellipse(72, 84, 7, 9, kAccent);               // eyes
    c.ellipse(104, 84, 7, 9, kAccent);
    c.ellipse(72, 84, 3, 6, kBlack);
    c.ellipse(104, 84, 3, 6, kBlack);
    c.triangle(82, 104, 94, 104, 88, 112, Color{70, 40, 48, 255});  // nose

    // Title + status pill (a17): the connected Muse's name when
    // known, else the product name. Subtitle carries
    // the project name either way.
    std::string title = v.museName.empty() ? "MUSE" : v.museName;
    int titleScale = title.size() <= 8 ? 7
                     : title.size() <= 12 ? 5
                     : title.size() <= 18 ? 4 : 3;
    if (title.size() > 24) title = title.substr(0, 24);
    c.text(168, 44 + (7 - titleScale) * 4, title, titleScale, kText);
    c.text(170, 104,
           title == "MUSE" ? "STEAMVR VOICE INTERFACE"
                           : "STEAMVR VOICE FOR MUSE",
           2, kMutedText);
    std::string st = toString(v.status);
    int pillW = c.textWidth(st, 3) + 60;
    int pillX = kWidth - 32 - pillW;
    c.roundedRect(pillX, 48, pillW, 44, 22, statusColor(v.status));
    c.circle(pillX + 24, 70, 8, kBg);
    c.text(pillX + 40, 59, st, 3, kBg);
    // Release label in the top-right corner (a4), clear of the pill.
    if (!v.version.empty())
        c.text(kWidth - 20 - c.textWidth(v.version, 2), 16, v.version, 2,
               kMutedText);

    // Subtitle / status line box
    c.roundedRect(32, 164, kWidth - 64, 64, 16, Color{23, 32, 48, 255});
    c.textCentered(kWidth / 2, 186, v.subtitle, 3, kText);

    auto button = [&](PanelButton id, Color base, const std::string& label,
                      int scale, Color fg) {
        Rect r = rectFor(id);
        bool hover = (v.hover == id);
        c.roundedRect(r.x, r.y, r.w, r.h, 20, hover ? kButtonHover : base);
        c.textCentered(r.x + r.w / 2, r.y + r.h / 2 - 7 * scale / 2, label,
                       scale, fg);
    };

    // Side buttons
    button(PanelButton::ToggleConversation, kButton,
           v.conversationActive ? "END" : "START", 3, kText);
    button(PanelButton::ToggleMute, v.muted ? kDanger : kButton,
           v.muted ? "MUTED" : "MIC", 3, kText);

    // Big talk button
    Rect t = talkRect();
    Color talkBase = v.muted ? Color{71, 85, 105, 255}
                     : v.talkHeld ? kTalkActive : kTalk;
    bool hover = (v.hover == PanelButton::Talk);
    c.roundedRect(t.x, t.y, t.w, t.h, 24, hover && !v.talkHeld
                                               ? Color{34, 197, 94, 255}
                                               : talkBase);
    // mic glyph: capsule + stem
    int mx = t.x + 52, my = t.y + t.h / 2;
    c.roundedRect(mx - 11, my - 26, 22, 38, 11, kText);
    c.fillRect(mx - 3, my + 14, 6, 14, kText);
    c.fillRect(mx - 16, my + 26, 32, 6, kText);
    c.textCentered(t.x + t.w / 2 + 30, t.y + t.h / 2 - 14,
                   v.talkHeld ? "LISTENING" : "HOLD TALK", 4, kText);

    // Grip bar: drag handle for moving the panel. Highlights on hover
    // and while grabbing so it reads as grabbable.
    {
        Rect g = grabRect();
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
                       v.grabbing ? "MOVING... RELEASE TO SET"
                                  : "HOLD GRIP BAR TO MOVE PANEL",
                       2, v.grabbing ? kBg : kMutedText);
        // RESET button: wrist offset back to the default spot.
        Rect r = resetRect();
        bool rHover = (v.hover == PanelButton::ResetPlacement);
        c.roundedRect(r.x, r.y, r.w, r.h, 16,
                      rHover ? kButtonHover : kButton);
        c.textCentered(r.x + r.w / 2, r.y + r.h / 2 - 7, "RESET", 2,
                       v.offsetCustomized ? kAccent : kMutedText);
    }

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

    FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) return false;
    bool ok = std::fwrite(png.data(), 1, png.size(), f) == png.size();
    std::fclose(f);
    return ok;
}

}  // namespace muse_voice
