#pragma once
#include <cstdint>
#include <deque>
#include <map>
#include <string>
#include <vector>
#include "muse_voice/avatar.hpp"
#include "muse_voice/i18n.hpp"
#include "muse_voice/panel.hpp"  // Panel::Rect (grab bar, a48)
#include "muse_voice/placement.hpp"  // Transform (b4 bottom anchor)

namespace muse_voice {

// a25: chat-log popups above the wrist panel.
//
// The web adapters report a snapshot of the chat messages they
// can see on the Muse web page (plus the live caption as a
// fallback). ChatLogPopups diffs successive snapshots so only
// genuinely new / still-streaming messages pop up: the first
// snapshot after startup (or after re-enabling) is a silent
// baseline, so old history never floods the wrist. Each popup
// stays for the configured number of seconds after its last
// update (streaming text keeps refreshing its own popup), then
// expires on its own. Pure logic with an injected clock, so it
// is unit-testable headlessly.

// One chat message as seen on the page. role is "user", "muse"
// or "" when the page gives no usable hint.
struct ChatMessage {
    std::string role;
    std::string text;
    bool operator==(const ChatMessage& o) const {
        return role == o.role && text == o.text;
    }
    bool operator!=(const ChatMessage& o) const { return !(*this == o); }
};

// Display-seconds bounds/step shared by the settings UI, the
// config clamp and the tests. The UI steps through presets;
// the config file may hold any value in [min, max].
constexpr int kChatLogSecondsMin = 3;
constexpr int kChatLogSecondsMax = 60;
constexpr int kChatLogSecondsDefault = 8;
int clampChatLogSeconds(int seconds);
// b2: drop a leading speaker label ("自分：", "あなた：",
// "You said:", ...) from message text. The page transcript
// prefixes the user's own turns with 自分：, which a49's
// label-row removal did not cover (the probe's strip list
// missed 自分), so own bubbles still showed it. Returns the
// text unchanged when no known label leads it; a genuine
// message merely starting with one of these words but no
// colon is kept. Exposed for tests.
std::string stripChatSpeakerPrefix(const std::string& text);
// True when the stripped label was a self label (自分 /
// あなた / ユーザー / you / user), for role inference.
bool chatSpeakerPrefixIsSelf(const std::string& text);
// Next preset above/below `seconds` (wraps at the ends is NOT
// done: the UI buttons just stop at min/max presets).
int chatLogSecondsStep(int seconds, int direction);  // +1 / -1

// a43: chat-log text size, three steps. Small is exactly the
// pre-a43 size (Canvas scale 2); Medium / Large step the
// bubble text up (scale 3 / 4) with matching line height and
// wrapping, so fewer characters fit per line but each glyph
// is bigger on the wrist. Stored as
// chat_log_font_size = small|medium|large.
enum class ChatLogFontSize { Small, Medium, Large };
ChatLogFontSize parseChatLogFontSize(const std::string& value);
const char* chatLogFontSizeCode(ChatLogFontSize size);

struct ChatFontMetrics {
    int textScale;    // Canvas text scale for bubble text
    int lineHeight;   // px per wrapped line
    int headerHeight; // role-label row height
};
ChatFontMetrics chatFontMetrics(ChatLogFontSize size);

// a44: chat-log popup size, three steps. This scales the
// popup overlay itself in VR (its width relative to the
// wrist panel); Medium is exactly the pre-a44 size (same
// width as the panel) and is the default. Stored as
// chat_log_popup_size = small|medium|large.
// a45: the popup size and the text size are fully
// independent. The rendered texture grows/shrinks with the
// popup size (chatPopupTextureWidth/Height below) at the
// same pixels-per-meter, so a bigger popup is a wider /
// taller bubble area with more room per line, while glyphs
// keep exactly the physical size the text-size setting
// chose. (In a44 the texture stayed 640px wide, so scaling
// the overlay scaled the glyphs too and the two settings
// appeared linked.)
enum class ChatLogPopupSize { Small, Medium, Large };
ChatLogPopupSize parseChatLogPopupSize(const std::string& value);

// Avatar beside the chat log (docked or separated): off, left or right
// of the bubbles. Stored as
// chat_log_avatar_position = off|left|right; the old
// chat_log_show_avatar boolean migrates (true -> left,
// false -> off) when the new key is absent.
enum class ChatLogAvatarPosition { Off, Left, Right };
ChatLogAvatarPosition parseChatLogAvatarPosition(
    const std::string& value);
const char* chatLogAvatarPositionCode(
    ChatLogAvatarPosition position);
// Settings button cycle: Off -> Left -> Right -> Off.
ChatLogAvatarPosition nextChatLogAvatarPosition(
    ChatLogAvatarPosition position);
// Avatar size percent (chat_log_avatar_size_percent):
// 50..200 in steps of 10 from the settings UI; 100 is the
// historical column/avatar size exactly.
constexpr int kChatLogAvatarSizeMin = 50;
constexpr int kChatLogAvatarSizeMax = 200;
constexpr int kChatLogAvatarSizeDefault = 100;
constexpr int kChatLogAvatarSizeStep = 10;
int clampChatLogAvatarSizePercent(int percent);
const char* chatLogPopupSizeCode(ChatLogPopupSize size);
float chatLogPopupScale(ChatLogPopupSize size);
float chatLogPopupWidthMeters(float panelWidthMeters,
                              ChatLogPopupSize size);
// a45: popup texture dimensions for a popup size. Medium is
// the historical 640x768; Small/Large scale both axes by
// chatLogPopupScale, matching the overlay's physical size
// so pixels-per-meter (and therefore glyph size) is
// constant across popup sizes.
int chatPopupTextureWidth(ChatLogPopupSize size);
int chatPopupTextureHeight(ChatLogPopupSize size);
// b3: texture height for a max-visible choice (3|5|8).
// More entries need a taller strip or the oldest bubbles
// fall off the top before the count is reached; the width
// (and therefore glyph physical size) is unchanged, the
// overlay simply grows taller. 3 keeps the historical
// height exactly.
int chatPopupTextureHeight(ChatLogPopupSize size, int maxVisible);
// b4: physical strip height in metres for a max-visible
// choice, and the separated-log offset that keeps the
// strip's BOTTOM edge fixed when that height changes:
// the centre moves along the strip's local up by half
// the height delta, so raising 3 -> 5 -> 8 grows the log
// upward from the same bottom instead of pushing the
// bottom down (the docked strip already anchors this
// way in the shell). `offset` is relative to the follow
// target; its rotation defines local up there.
float chatStripHeightMeters(float panelWidthMeters,
                            ChatLogPopupSize size,
                            int maxVisible);
Transform chatBottomAnchoredOffset(const Transform& offset,
                                   float oldHeightMeters,
                                   float newHeightMeters);

struct ChatPopupEntry {
    std::string role;  // "user" | "muse" | ""
    std::string text;
    double shownAt = 0;    // first appeared (seconds, monotonic)
    double updatedAt = 0;  // last text update (streaming)
    // a26: long entries collapse to 3 lines with an arrow at
    // the bottom of the bubble; expanded shows the full text.
    bool expanded = false;
};

class ChatLogPopups {
public:
    // b3: default / historical maximum; the settings UI
    // offers 3 / 5 / 8 (chat_log_max_visible).
    static constexpr size_t kMaxVisible = 3;

    void setEnabled(bool enabled) {
        if (enabled_ && !enabled) {
            entries_.clear();
            pendingUnknown_.clear();
        }
        if (!enabled_ && enabled) {
            baselinePending_ = true;
            baselineSettlePolls_ = 0;
        }
        enabled_ = enabled;
    }
    void setSeconds(int seconds) {
        seconds_ = clampChatLogSeconds(seconds);
    }
    // b3: maximum entries shown at once (3|5|8; other
    // values snap to the nearest offered choice at or
    // below, matching snapChatLogMaxVisible in config).
    // Lowering it trims immediately, except pinned
    // expanded entries, which keep the pre-b3 behaviour
    // of staying up past the count.
    void setMaxVisible(int count);
    int maxVisible() const { return maxVisible_; }
    // a26: while an entry is expanded (full text shown), keep
    // it from expiring. Default on; switchable in the
    // settings UI / config (chat_log_keep_expanded).
    void setKeepExpanded(bool keep) { keepExpanded_ = keep; }
    bool isPinned(const ChatPopupEntry& e) const {
        return keepExpanded_ && e.expanded;
    }
    // Flip one entry between collapsed (3 lines) and expanded
    // (full text). Collapsing restarts its display timer, so
    // a long read does not make it vanish the moment it folds
    // back up. Returns false for an out-of-range index.
    bool toggleExpanded(size_t index, double now) {
        if (index >= entries_.size()) return false;
        entries_[index].expanded = !entries_[index].expanded;
        if (!entries_[index].expanded)
            entries_[index].updatedAt = now;
        return true;
    }
    // a48: expand every currently visible collapsed entry
    // (controller-button full text, for HMD following where
    // the arrow cannot be clicked). Only entries that
    // actually wrap past the collapsed lines are touched,
    // so short entries are not pinned forever. b1: the
    // button toggles -- when nothing expandable is collapsed
    // (all already full text), pressing again folds them
    // all back and restarts their display timers. Defined
    // after ChatPopupView below; returns +n expanded or
    // -n collapsed (0 = nothing expandable visible).
    int toggleAllCollapsed(const struct ChatPopupView& view,
                           double now);

    // Feed the latest message snapshot. Returns true when the
    // visible popups changed (new/updated entry). While
    // disabled the snapshot is still tracked, so re-enabling
    // does not replay the backlog.
    bool update(const std::vector<ChatMessage>& messages, double now);
    // Drop expired entries. Returns true when any were removed.
    bool expire(double now);
    const std::vector<ChatPopupEntry>& entries() const {
        return entries_;
    }
    bool visible() const { return enabled_ && !entries_.empty(); }
    // Forget the visible popups and snapshot (adapter
    // switch / new connection): the next snapshot is a
    // fresh silent baseline. The session seen-text memory
    // deliberately survives: history that re-arrives in
    // stages after a reconnect must not pop as new just
    // because the baseline/settle window ended before the
    // page finished rendering it.
    void reset() {
        entries_.clear();
        pendingUnknown_.clear();
        lastSnapshot_.clear();
        baselinePending_ = true;
        baselineSettlePolls_ = 0;
        settleDone_ = false;
    }

private:
    bool enabled_ = true;
    int seconds_ = kChatLogSecondsDefault;
    int maxVisible_ = (int)kMaxVisible;  // b3
    bool keepExpanded_ = true;  // a26
    bool baselinePending_ = true;
    // b7: polls absorbed silently after the baseline while
    // role inference settles (see update()). b12: the
    // settle window lasts at least 3 changed snapshots and
    // continues while unknown roles remain (capped), since
    // on the standalone build role resolution was still
    // progressing 10+ changed reads / ~80 s after call
    // start, long past the old fixed window.
    int baselineSettlePolls_ = 0;
    double baselineAt_ = 0;
    // Set once the settle window has completed; unknown
    // roles reappearing later (layout flips) must not
    // re-arm it -- steady-state handling covers those.
    bool settleDone_ = false;
    // b12: a genuinely new tail message whose role is not
    // known yet is held here instead of popping with the
    // neutral unknown-speaker label. It pops once its role
    // resolves near the tail, or after a few seconds still
    // unknown at the tail. Unknown-role candidates in the
    // middle of the window are never held or popped: new
    // turns append at the tail, so a mid-window unknown is
    // old history whose reading changed (staged rendering,
    // layout shift, text gaining/losing page chrome).
    struct PendingUnknown {
        std::string text;
        double firstSeen = 0;
    };
    std::vector<PendingUnknown> pendingUnknown_;
    std::vector<ChatMessage> lastSnapshot_;
    std::vector<ChatPopupEntry> entries_;
    // Session memory of message texts already seen, as a
    // multiset: text -> largest number of copies present
    // in any one snapshot so far. A candidate popup whose
    // occurrence number within its snapshot does not
    // exceed that count is old history re-entering the
    // window (role flip, staged rendering after a
    // reconnect, virtual-list shift), not a new turn; a
    // genuinely repeated identical message raises the
    // simultaneous count and still pops. Role is not part
    // of the key: the probe's geometry-based role can flip
    // between user/muse for the same old message.
    // Bounded, oldest-inserted evicted first.
    static constexpr size_t kMaxSeenTexts = 256;
    std::map<std::string, int> seenTextCounts_;
    std::deque<std::string> seenTextOrder_;
};

// Word-wrap chat text for the popup bubble. Width is in
// popup pixels at the given font size (a43; Small = scale-2
// cells: ASCII advance 12px, Japanese 16px; a28: in Japanese
// mode ASCII uses the embedded face's proportional advances,
// matching Canvas); returns at most maxLines lines, the last
// one ellipsized when the text does not fit. Exposed for tests.
std::vector<std::string> wrapChatText(
    const std::string& text, int maxWidthPx, int maxLines,
    Language language = Language::English,
    ChatLogFontSize fontSize = ChatLogFontSize::Small);

struct ChatPopupView {
    std::vector<ChatPopupEntry> entries;  // oldest first
    double now = 0;
    int seconds = kChatLogSecondsDefault;
    Language language = Language::English;
    std::string museName;  // ASCII display name, may be empty
    bool keepExpanded = true;  // a26: expanded entries stay up
    int hoverEntry = -1;       // a26: entry whose arrow is aimed at
    ChatLogFontSize fontSize = ChatLogFontSize::Small;  // a43
    ChatLogPopupSize popupSize = ChatLogPopupSize::Medium;  // a44
    int maxVisible = 3;  // b3: strip height follows this
    // showGrabBar draws the drag bar under the bubbles
    // (separated + hand following); avatarPosition draws
    // the Muse avatar at the left or right of the bubbles
    // (docked or separated), scaled by avatarSizePercent
    // (100 = the historical size). The texture is a fixed
    // canvas with the maximum avatar column reserved on
    // both sides, so side/size/live changes never resize
    // the texture or move the log.
    // b2: the avatar is drawn only while at least one bubble
    // is showing -- an empty log shows no avatar either
    // (HMD following included; the positioning preview has
    // entries, so it still shows there).
    // b4: settings/positioning preview. Preview bubbles
    // never consume display time: no fade-out, the
    // remaining-time bar stays full, and they stay up
    // until the preview itself ends (tab left / dashboard
    // closed / adjustment finished), however long that is.
    bool preview = false;
    bool showGrabBar = false;
    bool grabbing = false;
    ChatLogAvatarPosition avatarPosition =
        ChatLogAvatarPosition::Off;
    int avatarSizePercent = kChatLogAvatarSizeDefault;
    AvatarImagePtr avatar;
    // b3: while a call is live, the avatar beside the log
    // is the call screen's large animated figure, drawn as
    // a tall rectangle (nearly full body) instead of the
    // round medallion. The column widens and the bubbles
    // narrow accordingly; only this overlay does this --
    // panel / settings / dashboard icons stay still.
    bool avatarLive = false;
};

// a26: bubble layout shared by rendering, arrow hit-testing
// and the shell's laser-aim check, so all three always agree
// on where a bubble (and its expand/collapse arrow) is.
// Collapsed long entries show exactly kCollapsedLines lines;
// the 4th line onward only appears when expanded.
constexpr int kChatCollapsedLines = 3;
constexpr int kChatMaxExpandedLines = 30;
struct ChatBubbleLayout {
    int entryIndex = -1;
    int x = 0, y = 0, w = 0, h = 0;          // bubble rect
    // a49: height above the first text line. Muse / unknown
    // bubbles carry a role-label row there; the user's own
    // bubbles have no label (the blue border already says
    // who spoke), so theirs is just top padding and the
    // bubble is that much shorter.
    int headerH = 0;
    int arrowX = 0, arrowY = 0, arrowW = 0, arrowH = 0;
    bool expandable = false;  // text wraps past 3 lines
    bool expanded = false;
    std::vector<std::string> lines;  // lines actually shown
    bool arrowContains(int px, int py) const {
        return expandable && px >= arrowX && px < arrowX + arrowW &&
               py >= arrowY && py < arrowY + arrowH;
    }
};
// Bubbles that fit, oldest first (older ones that would fall
// off the top are omitted, as before).
std::vector<ChatBubbleLayout> chatPopupLayout(
    const ChatPopupView& view);
// Avatar column width in texture px for this view (0 when
// the avatar is off), scaled by avatarSizePercent. The
// texture is a FIXED canvas: bubble area plus the maximum
// avatar column (live at 200%) reserved on both sides, so
// switching side/size or still/live never changes the
// texture size, overlay width or centre -- no resized or
// shifted frame can jitter the log. The avatar is anchored
// at its log-side bottom corner and grows upward/outward.
int chatAvatarColumnWidth(const ChatPopupView& view);
int chatLogTextureWidth(const ChatPopupView& view);
// Drawn avatar rect in texture px (empty when off); shared
// by rendering, laser aiming bounds and preview scaling.
Panel::Rect chatAvatarRect(const ChatPopupView& view);
// Settings-preview scale for a box: fixed at the 8-entry
// baseline whatever maxVisible is, avatar fully inside.
float chatLogPreviewScale(const ChatPopupView& view, int boxW,
                          int boxH);
// Overlay-centre shift from the log anchor (always 0 now:
// the bubble area is centred in the fixed canvas).
float chatLogAnchorShiftPx(const ChatPopupView& view);
// Physical overlay width / anchor shift for a panel width
// (pixels-per-metre matches the no-avatar strip).
float chatLogWidthMeters(float panelWidthMeters,
                         const ChatPopupView& view);
float chatLogAnchorShiftMeters(float panelWidthMeters,
                               const ChatPopupView& view);

// a49: the obvious test sentences the settings preview shows,
// shared verbatim with the in-VR preview (position adjustment
// and, since b1, the whole time the Chat Log settings tab is
// showing): the real strip shows these same entries, so
// placement and folding can be judged against the same
// bubbles the preview promised. The Muse entry is long
// enough to wrap past the collapsed lines (b1), so the
// fold / full-text arrow is visible in the preview. `now`
// is the caller's clock; entries are stamped a few seconds
// in the past so they are fully faded in and do not slide.
// b3: `count` (the max-visible choice, 3|5|8) preview
// entries, so the preview shows exactly how many bubbles
// the setting keeps: short alternating test turns with
// the long folding Muse reply last.
std::vector<ChatPopupEntry> chatLogPreviewEntries(Language language,
                                                  double now,
                                                  int count = 3);
// How long the adjustment preview stays up after the last
// adjustment input (it also stays for the whole grab drag).
constexpr double kChatPositionPreviewSeconds = 6.0;

// Software-rendered popup strip shown above the wrist panel as
// its own overlay. Transparent background: only the bubbles
// are opaque, newest at the bottom (closest to the panel).
// Same frame-gate contract as Panel: render() reports whether
// the pixels actually changed. a26: the strip is tall
// (768px at Medium, mostly transparent) so an expanded
// full-text bubble grows upward from the panel instead of
// covering it; the shell anchors the strip by its bottom
// edge and only makes it laser-interactive while aiming at
// an actual bubble.
// a45: the texture dimensions follow the view's popup size
// (see chatPopupTextureWidth/Height); width()/height()
// report the current frame's size and render() resizes the
// buffers when the size setting changes. kWidth/kHeight
// remain the Medium dimensions.
class ChatPopupPanel {
public:
    static constexpr int kWidth = 640;
    static constexpr int kHeight = 768;
    // Entry index whose expand/collapse arrow contains the
    // point (popup pixel coords, origin top-left), or -1.
    static int hitTestArrow(const ChatPopupView& view, int x, int y);
    // a48: separated-log grab bar rect (zero when hidden)
    // and its hit test, in popup pixel coordinates.
    static Panel::Rect grabBarRect(const ChatPopupView& view);
    static bool hitTestGrabBar(const ChatPopupView& view, int x,
                               int y);

    ChatPopupPanel()
        : pixels_(kWidth * kHeight * 4, 0),
          scratch_(kWidth * kHeight * 4, 0) {}
    bool render(const ChatPopupView& view);
    const uint8_t* data() const { return pixels_.data(); }
    int width() const { return width_; }
    int height() const { return height_; }
    // a46: true while a bubble is still sliding/fading, a
    // removed bubble is fading out, or a remaining-time bar
    // is moving -- i.e. the shell should keep rendering at
    // animation rate (~60 fps) instead of idling. False
    // when the strip is static (e.g. only a pinned expanded
    // entry), so no texture uploads happen then.
    bool animating() const { return animating_; }

private:
    // a46 animation state, keyed by entry identity
    // (role + shownAt + text head, so streaming text keeps
    // its bubble). Positions ease toward the layout target
    // every render; new bubbles slide in, bubbles pushed up
    // by a newer one glide instead of jumping, and removed
    // bubbles linger briefly as fading ghosts.
    struct AnimState {
        float x = 0, y = 0, alpha = 0;
    };
    struct Ghost {
        ChatPopupEntry entry;
        ChatBubbleLayout layout;
        float x = 0, y = 0, alpha = 0;
        double born = 0;
    };
    struct LastBubble {
        std::string key;
        ChatPopupEntry entry;
        ChatBubbleLayout layout;
        float x = 0, y = 0, alpha = 0;
    };
    std::vector<uint8_t> pixels_;
    std::vector<uint8_t> scratch_;
    int width_ = kWidth;
    int height_ = kHeight;
    bool hasFrame_ = false;
    bool animating_ = false;
    double lastRenderNow_ = -1;
    std::map<std::string, AnimState> anim_;
    std::vector<Ghost> ghosts_;
    std::vector<LastBubble> lastBubbles_;
    // Layout cache: wrapping every bubble on every 60 fps
    // frame is wasted work; the layout only depends on the
    // entries and size settings, not on the clock.
    std::string layoutKey_;
    std::vector<ChatBubbleLayout> layoutCache_;
    // Bubble-area left edge last render, so an avatar
    // side/size change (texture width change) can shift
    // animation state by the same delta instead of
    // clearing it (no slide/flicker in the log itself).
    int prevBubbleLeft_ = 16;
};

}  // namespace muse_voice
