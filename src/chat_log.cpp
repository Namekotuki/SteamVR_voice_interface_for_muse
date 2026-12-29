#include "muse_voice/chat_log.hpp"
#include <algorithm>
#include <cmath>
#include <cstring>

#include "canvas.hpp"

namespace muse_voice {

int clampChatLogSeconds(int seconds) {
    return std::clamp(seconds, kChatLogSecondsMin, kChatLogSecondsMax);
}

ChatLogFontSize parseChatLogFontSize(const std::string& value) {
    if (value == "medium" || value == "m" || value == "2")
        return ChatLogFontSize::Medium;
    if (value == "large" || value == "l" || value == "3")
        return ChatLogFontSize::Large;
    return ChatLogFontSize::Small;  // small / s / 1 / anything else
}

const char* chatLogFontSizeCode(ChatLogFontSize size) {
    switch (size) {
        case ChatLogFontSize::Medium: return "medium";
        case ChatLogFontSize::Large: return "large";
        case ChatLogFontSize::Small: break;
    }
    return "small";
}

ChatLogPopupSize parseChatLogPopupSize(const std::string& value) {
    if (value == "small" || value == "s" || value == "1")
        return ChatLogPopupSize::Small;
    if (value == "large" || value == "l" || value == "3")
        return ChatLogPopupSize::Large;
    return ChatLogPopupSize::Medium;  // medium / m / 2 / default
}

ChatLogAvatarPosition parseChatLogAvatarPosition(
    const std::string& value) {
    if (value == "left") return ChatLogAvatarPosition::Left;
    if (value == "right") return ChatLogAvatarPosition::Right;
    return ChatLogAvatarPosition::Off;  // off / anything else
}

const char* chatLogAvatarPositionCode(
    ChatLogAvatarPosition position) {
    switch (position) {
        case ChatLogAvatarPosition::Left: return "left";
        case ChatLogAvatarPosition::Right: return "right";
        case ChatLogAvatarPosition::Off: break;
    }
    return "off";
}

ChatLogAvatarPosition nextChatLogAvatarPosition(
    ChatLogAvatarPosition position) {
    switch (position) {
        case ChatLogAvatarPosition::Off:
            return ChatLogAvatarPosition::Left;
        case ChatLogAvatarPosition::Left:
            return ChatLogAvatarPosition::Right;
        case ChatLogAvatarPosition::Right: break;
    }
    return ChatLogAvatarPosition::Off;
}

int clampChatLogAvatarSizePercent(int percent) {
    return std::clamp(percent, kChatLogAvatarSizeMin,
                      kChatLogAvatarSizeMax);
}

const char* chatLogPopupSizeCode(ChatLogPopupSize size) {
    switch (size) {
        case ChatLogPopupSize::Small: return "small";
        case ChatLogPopupSize::Large: return "large";
        case ChatLogPopupSize::Medium: break;
    }
    return "medium";
}

float chatLogPopupScale(ChatLogPopupSize size) {
    switch (size) {
        case ChatLogPopupSize::Small: return 0.80f;
        case ChatLogPopupSize::Large: return 1.25f;
        case ChatLogPopupSize::Medium: break;
    }
    return 1.0f;  // pre-a44 size
}

float chatLogPopupWidthMeters(float panelWidthMeters,
                              ChatLogPopupSize size) {
    return panelWidthMeters * chatLogPopupScale(size);
}

int chatPopupTextureWidth(ChatLogPopupSize size) {
    return (int)std::lround(ChatPopupPanel::kWidth *
                            chatLogPopupScale(size));
}
int chatPopupTextureHeight(ChatLogPopupSize size) {
    return chatPopupTextureHeight(size, 3);
}
int chatPopupTextureHeight(ChatLogPopupSize size, int maxVisible) {
    // b3: base heights per max-visible choice. 5 / 8 get a
    // taller strip so that many ordinary bubbles actually
    // fit; expanded / large-font bubbles can still push
    // the oldest off the top (layout drops them), which is
    // the pre-existing behaviour at every count.
    int base = ChatPopupPanel::kHeight;       // 3: 768
    if (maxVisible >= 8) base = 1408;
    else if (maxVisible >= 5) base = 1024;
    return (int)std::lround(base * chatLogPopupScale(size));
}

float chatStripHeightMeters(float panelWidthMeters,
                            ChatLogPopupSize size,
                            int maxVisible) {
    float width = chatLogPopupWidthMeters(panelWidthMeters, size);
    return width *
           (float)chatPopupTextureHeight(size, maxVisible) /
           (float)chatPopupTextureWidth(size);
}

Transform chatBottomAnchoredOffset(const Transform& offset,
                                   float oldHeightMeters,
                                   float newHeightMeters) {
    Transform out = offset;
    Vec3 up = offset.rotation.rotate({0, 1, 0}).normalized();
    out.position =
        offset.position + up * ((newHeightMeters - oldHeightMeters) *
                                0.5f);
    return out;
}

ChatFontMetrics chatFontMetrics(ChatLogFontSize size) {
    // Small is the pre-a43 geometry exactly. Line height
    // keeps ~1.35x the glyph cell (8*scale) at every step.
    switch (size) {
        case ChatLogFontSize::Medium: return {3, 32, 40};
        case ChatLogFontSize::Large: return {4, 42, 48};
        case ChatLogFontSize::Small: break;
    }
    return {2, 22, 34};
}

int chatLogSecondsStep(int seconds, int direction) {
    static const int kPresets[] = {3, 5, 8, 10, 15, 20, 30, 45, 60};
    seconds = clampChatLogSeconds(seconds);
    if (direction > 0) {
        for (int p : kPresets)
            if (p > seconds) return p;
        return kChatLogSecondsMax;
    }
    for (int i = (int)(sizeof(kPresets) / sizeof(kPresets[0])) - 1;
         i >= 0; --i)
        if (kPresets[i] < seconds) return kPresets[i];
    return kChatLogSecondsMin;
}

namespace {

// Whitespace-collapsed, length-capped copy for display/diffing.
// Page text arrives with layout whitespace and sometimes whole
// markdown documents; a popup only ever shows the head of it.
std::string normalizeText(const std::string& in) {
    std::string out;
    bool pendingSpace = false;
    for (char ch : in) {
        unsigned char c = (unsigned char)ch;
        if (c == ' ' || c == '\t' || c == '\n' || c == '\r') {
            pendingSpace = !out.empty();
            continue;
        }
        if (pendingSpace) {
            out += ' ';
            pendingSpace = false;
        }
        out += ch;
        // a26: cap raised from 600 so an expanded bubble can
        // show the full text of a typical reply (the page
        // probe caps at 1500 chars; see browser_adapter.cpp).
        if (out.size() >= 4500) break;
    }
    // Do not split a UTF-8 sequence at the cap: drop only
    // an incomplete trailing sequence, never a complete
    // final character. (b2: the old code removed the last
    // multibyte character of every message.)
    {
        size_t i = out.size();
        size_t cont = 0;
        while (i > 0 &&
               ((unsigned char)out[i - 1] & 0xC0) == 0x80) {
            --i;
            ++cont;
        }
        if (i > 0 && (unsigned char)out[i - 1] >= 0xC0) {
            unsigned char lead = (unsigned char)out[i - 1];
            size_t want = lead >= 0xF0 ? 3 : lead >= 0xE0 ? 2 : 1;
            if (cont < want) out.resize(i - 1);
        } else if (cont > 0) {
            out.resize(i);  // stray continuation bytes
        }
    }
    return out;
}

// b2: speaker labels the page may prefix to a transcript
// turn. Self labels first (they also infer the user role).
const char* kSelfPrefixes[] = {"自分", "あなた", "ユーザー",
                               "you", "user"};
const char* kOtherPrefixes[] = {"muse", "assistant", "ai"};
bool startsWithNoCase(const std::string& s, const char* prefix) {
    size_t n = std::strlen(prefix);
    if (s.size() < n) return false;
    for (size_t i = 0; i < n; ++i) {
        char a = s[i], b = prefix[i];
        if (a >= 'A' && a <= 'Z') a = (char)(a - 'A' + 'a');
        if (a != b) return false;
    }
    return true;
}
// Length of "<label>[:：] " at the head of text, or 0. The
// label may carry a said/の発言 tail ("You said:").
size_t speakerPrefixLength(const std::string& text,
                           const char* const* labels, size_t count) {
    for (size_t i = 0; i < count; ++i) {
        if (!startsWithNoCase(text, labels[i])) continue;
        size_t pos = std::strlen(labels[i]);
        auto skipSpaces = [&]() {
            while (pos < text.size() && text[pos] == ' ') ++pos;
        };
        skipSpaces();
        if (startsWithNoCase(text.substr(pos), "said"))
            pos += 4;
        else if (text.compare(pos, 9, "の発言") == 0)
            pos += 9;
        skipSpaces();
        if (pos < text.size() && text[pos] == ':') {
            ++pos;
        } else if (text.compare(pos, 3, "：") == 0) {
            pos += 3;
        } else {
            continue;  // word without a colon: real text
        }
        skipSpaces();
        return pos;
    }
    return 0;
}
}  // namespace

std::string stripChatSpeakerPrefix(const std::string& text) {
    size_t n = speakerPrefixLength(
        text, kSelfPrefixes,
        sizeof(kSelfPrefixes) / sizeof(kSelfPrefixes[0]));
    if (!n)
        n = speakerPrefixLength(
            text, kOtherPrefixes,
            sizeof(kOtherPrefixes) / sizeof(kOtherPrefixes[0]));
    return n ? text.substr(n) : text;
}

bool chatSpeakerPrefixIsSelf(const std::string& text) {
    return speakerPrefixLength(
               text, kSelfPrefixes,
               sizeof(kSelfPrefixes) / sizeof(kSelfPrefixes[0])) > 0;
}

std::vector<ChatMessage> normalizeAll(
    const std::vector<ChatMessage>& in) {
    std::vector<ChatMessage> out;
    for (const ChatMessage& m : in) {
        std::string raw = normalizeText(m.text);
        // b2: strip the page's speaker label (自分： etc.)
        // here too, not only in the probe, so no path
        // (caption fallback included) can show it. A self
        // label also settles an unknown role as the user.
        std::string role = m.role;
        if (role.empty() && chatSpeakerPrefixIsSelf(raw))
            role = "user";
        std::string t = stripChatSpeakerPrefix(raw);
        if (t.empty()) continue;
        // b5: exact repeats are kept. The same short reply
        // twice in a row is two messages; dropping the
        // neighbour duplicate made real turns vanish, and
        // the sequence alignment in update() can tell the
        // copies apart by count.
        out.push_back({role, t});
    }
    // Only the tail matters for popups; capping also keeps the
    // diff cheap when a long history is on the page.
    if (out.size() > 16)
        out.erase(out.begin(), out.end() - 16);
    return out;
}

// a46: roles are compatible when equal or when either side
// is still unknown. The probe's role inference can resolve
// a message a poll or two after it first appears (geometry
// settles, a neighbour becomes known); treating that as a
// brand-new message would pop a duplicate bubble.
bool roleCompatible(const std::string& a, const std::string& b) {
    return a == b || a.empty() || b.empty();
}
// Message identity for snapshot alignment is the text
// alone, never the role. The probe's geometry-based role
// inference does not merely resolve unknown -> known: on
// the standalone build it flips known roles back and
// forth (user <-> muse) for the same old message as the
// call UI re-lays out, long after the b7 settle window.
// Requiring role agreement made such a flip unmatched in
// the alignment, so old history popped again as new --
// with the (now correct) speaker, which is exactly how it
// was reported. Identical texts from both speakers are
// still told apart by count and position in the LCS.
bool sameMessage(const ChatMessage& a, const ChatMessage& b) {
    return a.text == b.text;
}

// True when `next` reads as the same message still streaming:
// one text is a prefix of the other (the page grows the
// caption/message in place). Role-blind for the same
// reason as sameMessage.
bool sameStreamingMessage(const ChatMessage& a, const ChatMessage& b) {
    const std::string& s = a.text.size() <= b.text.size() ? a.text : b.text;
    const std::string& l = a.text.size() <= b.text.size() ? b.text : a.text;
    return l.compare(0, s.size(), s) == 0;
}

// b12: the same message read with page chrome attached or
// detached (hover action labels, timestamps, a speaker row
// the probe sometimes includes): one text contains the
// other whole, not merely as a prefix. Only for texts long
// enough that containment cannot be coincidence; short
// replies keep exact/prefix identity so distinct turns
// that happen to share a word are never merged.
bool sameContainedMessage(const ChatMessage& a, const ChatMessage& b) {
    const std::string& s = a.text.size() <= b.text.size() ? a.text : b.text;
    const std::string& l = a.text.size() <= b.text.size() ? b.text : a.text;
    return s.size() >= 30 && l.find(s) != std::string::npos;
}
bool sameAnyMessage(const ChatMessage& a, const ChatMessage& b) {
    return sameMessage(a, b) || sameStreamingMessage(a, b) ||
           sameContainedMessage(a, b);
}


void ChatLogPopups::setMaxVisible(int count) {
    // b3: snap like the config loader (3|5|8).
    maxVisible_ = count >= 8 ? 8 : count >= 5 ? 5 : 3;
    // Trim right away when lowered, pinned expanded
    // entries excepted (same rule as update()).
    while (entries_.size() > (size_t)maxVisible_) {
        auto it = std::find_if(
            entries_.begin(), entries_.end(),
            [&](const ChatPopupEntry& e) { return !isPinned(e); });
        if (it == entries_.end()) break;
        entries_.erase(it);
    }
}

bool ChatLogPopups::update(const std::vector<ChatMessage>& messages,
                           double now) {
    std::vector<ChatMessage> snap = normalizeAll(messages);
    // b5: an empty snapshot is "no reading" (call not up
    // yet, page between states, probe found nothing this
    // poll), never "history cleared". It must not consume
    // the silent baseline -- before, the empty polls while
    // no call was up ate the baseline, so the whole old
    // transcript popped at once when the call started --
    // and it must not erase the last snapshot, or the
    // returning transcript re-popped as all-new.
    if (snap.empty()) return false;
    // Session seen-text multiset (see chat_log.hpp).
    // Candidates below are judged against what was seen
    // in *previous* snapshots; the current snapshot is
    // recorded only once its candidates are decided, so
    // a text cannot suppress itself. Recording happens
    // on every path (baseline, settle, disabled), so
    // history absorbed silently is still remembered when
    // it re-enters the window later.
    std::vector<int> occurrence(snap.size(), 0);
    {
        std::map<std::string, int> counts;
        for (size_t j = 0; j < snap.size(); ++j)
            occurrence[j] = ++counts[snap[j].text];
    }
    auto alreadySeen = [&](const std::string& text, int occ) {
        auto it = seenTextCounts_.find(text);
        return it != seenTextCounts_.end() && occ <= it->second;
    };
    auto recordSeen = [&]() {
        std::map<std::string, int> counts;
        for (const ChatMessage& msg : snap)
            ++counts[msg.text];
        for (const auto& kv : counts) {
            auto it = seenTextCounts_.find(kv.first);
            if (it == seenTextCounts_.end()) {
                seenTextCounts_.emplace(kv.first, kv.second);
                seenTextOrder_.push_back(kv.first);
            } else if (kv.second > it->second) {
                it->second = kv.second;
            }
        }
        while (seenTextCounts_.size() > kMaxSeenTexts &&
               !seenTextOrder_.empty()) {
            seenTextCounts_.erase(seenTextOrder_.front());
            seenTextOrder_.pop_front();
        }
    };
    auto trimEntries = [&]() {
        while (entries_.size() > (size_t)maxVisible_) {
            auto it = std::find_if(
                entries_.begin(), entries_.end(),
                [&](const ChatPopupEntry& e) { return !isPinned(e); });
            if (it == entries_.end()) break;
            entries_.erase(it);
        }
    };
    // Refresh live entries from this snapshot (role
    // resolution, streaming growth) without popping
    // anything new. Used on the settle path, where the
    // full alignment below does not run.
    auto refreshEntries = [&]() {
        bool any = false;
        for (ChatPopupEntry& e : entries_) {
            for (const ChatMessage& msg : snap) {
                ChatMessage cur{e.role, e.text};
                if (!sameAnyMessage(cur, msg)) continue;
                if (!msg.role.empty()) e.role = msg.role;
                if (e.text != msg.text) {
                    e.text = msg.text;
                    e.updatedAt = now;
                    any = true;
                }
                break;
            }
        }
        return any;
    };
    auto entryShown = [&](const std::string& text) {
        for (const ChatPopupEntry& e : entries_)
            if (e.text == text) return true;
        return false;
    };
    auto holdPending = [&](const std::string& text) {
        if (entryShown(text)) return;
        for (const PendingUnknown& q : pendingUnknown_)
            if (q.text == text) return;
        pendingUnknown_.push_back({text, now});
    };
    // b12: resolve held unknown-role tail candidates
    // against this snapshot. A held message pops when its
    // role becomes known while it is still near the tail,
    // or after a few seconds still unknown at the very
    // tail (a genuinely new turn the probe cannot
    // attribute). One that resolves deep in the window is
    // old history and is dropped silently, as is one that
    // never reappears.
    auto processPending = [&]() {
        bool any = false;
        std::vector<PendingUnknown> keep;
        for (const PendingUnknown& q : pendingUnknown_) {
            long found = -1;
            for (size_t j = 0; j < snap.size(); ++j)
                if (snap[j].text == q.text) found = (long)j;
            double age = now - q.firstSeen;
            if (found >= 0 && enabled_ && !entryShown(q.text)) {
                const ChatMessage& msg = snap[(size_t)found];
                bool nearTail =
                    found >= (long)snap.size() - 4;
                if (!msg.role.empty() && nearTail) {
                    entries_.push_back(
                        {msg.role, msg.text, now, now});
                    any = true;
                    continue;
                }
                if (msg.role.empty() &&
                    found == (long)snap.size() - 1 &&
                    age >= 5.0) {
                    entries_.push_back(
                        {msg.role, msg.text, now, now});
                    any = true;
                    continue;
                }
                if (!msg.role.empty()) continue;  // old, drop
            }
            if (age <= 30.0) keep.push_back(q);
        }
        pendingUnknown_ = keep;
        if (any) trimEntries();
        return any;
    };
    if (baselinePending_) {
        baselinePending_ = false;
        baselineSettlePolls_ = 0;
        settleDone_ = false;
        baselineAt_ = now;
        lastSnapshot_ = snap;
        recordSeen();
        return false;
    }
    // b7/b12: settle window after the baseline. At call
    // start the probe's role inference is unstable: the
    // first reading can carry many unknown roles that
    // resolve over the next polls, and the window itself
    // shifts as the call UI lays out. b11 device log: role
    // counts kept resolving for 10+ changed reads over
    // ~80 s (unknowns 8 -> 0), far past the old fixed
    // 3-poll window, and old messages popped with the
    // unknown-speaker label once that window ended --
    // their readings were still changing (text/window
    // churn defeats text identity and the seen multiset,
    // which only remember texts already read verbatim).
    // So the settle now lasts at least 3 changed snapshots
    // and continues while unknown roles remain, capped at
    // 30 changed snapshots / 120 s so a page that never
    // attributes roles cannot absorb forever.
    //
    // One exception, for the call-start greeting that the
    // old window swallowed: while role resolution is
    // still in progress (unknown roles remain), a
    // known-role message appended at the very tail
    // (unseen text, with overlap against the previous
    // snapshot) pops even during settle. When no unknowns
    // remain the plain 3-poll window absorbs everything,
    // as before. Only
    // the final message qualifies, so staged history
    // entering mid-window or as a block stays absorbed,
    // and an unknown-role tail append is still absorbed
    // (indistinguishable from staged old history; the
    // no-old-popups side wins that trade).
    bool hasUnknown = false;
    for (const ChatMessage& msg : snap)
        if (msg.role.empty()) hasUnknown = true;
    if (baselineSettlePolls_ >= 3 && !hasUnknown)
        settleDone_ = true;
    bool settling = !settleDone_ &&
                    (baselineSettlePolls_ < 3 ||
                     (hasUnknown && baselineSettlePolls_ < 30 &&
                      now - baselineAt_ < 120.0));
    if (settling) {
        if (snap == lastSnapshot_) {
            recordSeen();
            return false;
        }
        ++baselineSettlePolls_;
        if (baselineSettlePolls_ >= 3 && !hasUnknown)
            settleDone_ = true;
        bool changed = refreshEntries();
        if (enabled_ && hasUnknown && !snap.empty() &&
            !snap.back().role.empty() &&
            !alreadySeen(snap.back().text, occurrence.back()) &&
            !entryShown(snap.back().text)) {
            bool overlaps = false, tailKnown = false;
            for (const ChatMessage& old : lastSnapshot_) {
                for (const ChatMessage& msg : snap)
                    if (sameAnyMessage(old, msg)) overlaps = true;
                if (sameAnyMessage(old, snap.back()))
                    tailKnown = true;
            }
            if (overlaps && !tailKnown) {
                entries_.push_back({snap.back().role,
                                    snap.back().text, now, now});
                trimEntries();
                changed = true;
            }
        }
        lastSnapshot_ = snap;
        recordSeen();
        return changed;
    }
    // Steady state. Held unknown-tail candidates resolve
    // even on an otherwise identical snapshot (ageing).
    bool pendingChanged = processPending();
    if (snap == lastSnapshot_) {
        recordSeen();
        return pendingChanged;
    }

    // b5: sequence alignment (LCS) between the previous
    // snapshot and this one, instead of a common-prefix
    // diff. The probe reports only the transcript tail
    // (a sliding window), so once the window is full
    // every new message shifts it by one and the common
    // prefix collapses to zero: the old code then
    // re-popped the whole window as new. Alignment also
    // handles a message the probe missed one poll and
    // found the next (inserted mid-sequence: only it
    // pops), older history prepended when the window
    // grows upward (never pops), and exact repeats
    // (matched by count).
    const size_t n = lastSnapshot_.size(), m = snap.size();
    auto matchable = [&](size_t i, size_t j) {
        return sameAnyMessage(lastSnapshot_[i], snap[j]);
    };
    // dp[i][j] = LCS length of last[i..] and snap[j..].
    std::vector<std::vector<short>> dp(
        n + 1, std::vector<short>(m + 1, 0));
    for (size_t i = n; i-- > 0;)
        for (size_t j = m; j-- > 0;)
            dp[i][j] = matchable(i, j)
                           ? (short)(dp[i + 1][j + 1] + 1)
                           : std::max(dp[i + 1][j], dp[i][j + 1]);
    std::vector<int> snapMatch(m, -1);  // snap j -> last i
    {
        size_t i = 0, j = 0;
        while (i < n && j < m) {
            if (matchable(i, j) &&
                dp[i][j] == dp[i + 1][j + 1] + 1) {
                snapMatch[j] = (int)i;
                ++i;
                ++j;
            } else if (dp[i + 1][j] >= dp[i][j + 1]) {
                ++i;  // old message left the window
            } else {
                ++j;  // unmatched new-side message
            }
        }
    }
    size_t matched = 0;
    long firstMatch = -1;
    for (size_t j = 0; j < m; ++j)
        if (snapMatch[j] >= 0) {
            ++matched;
            if (firstMatch < 0) firstMatch = (long)j;
        }

    bool changed = pendingChanged;
    if (enabled_) {
        if (matched == 0) {
            // No overlap at all: a replaced transcript
            // (new chat, page reload, caption-only reading
            // after a transcript reading). Pop only the
            // newest message, and only when it is not
            // already on screen, instead of bursting the
            // whole window.
            const ChatMessage& newest = snap.back();
            // Old history returning after a caption-only or
            // reconnect reading is not new just because the
            // alignment found no overlap this poll.
            bool alreadyShown =
                alreadySeen(newest.text, occurrence.back());
            for (const ChatPopupEntry& e : entries_)
                if (e.text == newest.text &&
                    roleCompatible(e.role, newest.role))
                    alreadyShown = true;
            if (!alreadyShown && newest.role.empty()) {
                holdPending(newest.text);
            } else if (!alreadyShown) {
                entries_.push_back(
                    {newest.role, newest.text, now, now});
                changed = true;
            }
        } else {
            for (size_t j = 0; j < m; ++j) {
                if (snapMatch[j] >= 0) {
                    // Matched: adopt a resolved role, and
                    // refresh a still-streaming text in
                    // place instead of stacking a bubble
                    // per caption tick.
                    const ChatMessage& old =
                        lastSnapshot_[(size_t)snapMatch[j]];
                    // Prefer an entry whose role agrees, but
                    // accept a role-flipped entry too: the
                    // alignment is role-blind, and adopting
                    // the resolved role is the point.
                    ChatPopupEntry* hit = nullptr;
                    for (ChatPopupEntry& e : entries_) {
                        if (e.text != old.text) continue;
                        if (roleCompatible(e.role, snap[j].role)) {
                            hit = &e;
                            break;
                        }
                        if (!hit) hit = &e;
                    }
                    if (hit) {
                        if (!snap[j].role.empty())
                            hit->role = snap[j].role;
                        if (hit->text != snap[j].text) {
                            hit->text = snap[j].text;
                            hit->updatedAt = now;
                            changed = true;
                        }
                    }
                } else if ((long)j > firstMatch &&
                           !alreadySeen(snap[j].text,
                                        occurrence[j]) &&
                           snap[j].role.empty() &&
                           j + 1 == m) {
                    // b12: new tail turn, role not known
                    // yet: hold it (see processPending)
                    // instead of popping it with the
                    // unknown-speaker label.
                    holdPending(snap[j].text);
                } else if ((long)j > firstMatch &&
                           !alreadySeen(snap[j].text,
                                        occurrence[j]) &&
                           !snap[j].role.empty()) {
                    // Genuinely new (appended, or inserted
                    // after known history). Unmatched items
                    // before the first match are older
                    // history entering the window from
                    // above: never pop those. Neither pop a
                    // text already seen this session at this
                    // simultaneous count: that is old
                    // history re-entering (staged rendering,
                    // window shift, reconnect), however it
                    // failed to align this poll. Unknown-role
                    // candidates before the tail never reach
                    // here: new turns append at the tail, so
                    // a mid-window unknown is old history
                    // whose reading changed, and it is
                    // suppressed outright (b12).
                    entries_.push_back(
                        {snap[j].role, snap[j].text, now, now});
                    changed = true;
                }
            }
        }
        // Oldest fall off past maxVisible_ (b3: 3|5|8),
        // except a pinned (expanded + keep-expanded)
        // entry the user is still reading.
        while (entries_.size() > (size_t)maxVisible_) {
            auto it = std::find_if(
                entries_.begin(), entries_.end(),
                [&](const ChatPopupEntry& e) { return !isPinned(e); });
            if (it == entries_.end()) break;
            entries_.erase(it);
        }
    }
    recordSeen();
    lastSnapshot_ = snap;
    return changed;
}

bool ChatLogPopups::expire(double now) {
    size_t before = entries_.size();
    entries_.erase(
        std::remove_if(entries_.begin(), entries_.end(),
                       [&](const ChatPopupEntry& e) {
                           // a26: expanded entries do not expire
                           // while keep-expanded is on.
                           if (isPinned(e)) return false;
                           return now - e.updatedAt >= seconds_;
                       }),
        entries_.end());
    return entries_.size() != before;
}

namespace {

// Decode one UTF-8 codepoint; invalid bytes consume one byte.
uint32_t decodeCp(const std::string& s, size_t& i) {
    unsigned char b0 = (unsigned char)s[i];
    if (b0 < 0x80) {
        ++i;
        return b0;
    }
    int len = (b0 & 0xE0) == 0xC0 ? 2
              : (b0 & 0xF0) == 0xE0 ? 3
              : (b0 & 0xF8) == 0xF0 ? 4 : 0;
    if (len == 0 || i + (size_t)len > s.size()) {
        ++i;
        return '?';
    }
    uint32_t cp = b0 & (0x7F >> len);
    for (int k = 1; k < len; ++k) {
        unsigned char bk = (unsigned char)s[i + k];
        if ((bk & 0xC0) != 0x80) {
            ++i;
            return '?';
        }
        cp = (cp << 6) | (bk & 0x3F);
    }
    i += (size_t)len;
    return cp;
}

// Popup text metrics at the font size's Canvas scale
// (matches Canvas advances): ASCII always uses the embedded
// Noto Sans face's proportional advances, in both languages.
int cpWidth(uint32_t cp, Language, int scale) {
    if (cp >= 0x80) return 8 * scale;
    int adv = jpLatinAdvancePx(cp, scale);
    if (adv > 0) return adv;
    return 6 * scale;
}

bool isBreakable(uint32_t cp) {
    // Spaces and Japanese punctuation allow a line break after
    // them; other Japanese text may break anywhere (no spaces).
    return cp == ' ' || cp >= 0x2E80;
}

// Kinsoku (a27): characters that must not start a line
// (closing punctuation, small kana, prolonged-sound and
// iteration marks, middle dot / ellipsis) and opening
// brackets that must not end a line. Without this a wrap
// could put 。 or 、 at the head of the next line.
bool isLineHeadProhibited(uint32_t cp) {
    switch (cp) {
        case 0x3001: case 0x3002:  // 、。
        case 0xFF0C: case 0xFF0E:  // ，．
        case 0x30FB: case 0x30FC:  // ・ー
        case 0x3005: case 0x3031: case 0x3032:  // 々〱〲
        case 0x3033: case 0x3034: case 0x3035:  // 〳〴〵
        case 0x309D: case 0x309E: case 0x30FD: case 0x30FE:  // ゝゞヽヾ
        case 0xFF01: case 0xFF1F:  // ！？
        case 0xFF1A: case 0xFF1B:  // ：；
        case 0xFF09: case 0x3015:  // ）〕
        case 0xFF3D: case 0xFF5D:  // ］｝
        case 0x3009: case 0x300B:  // 〉》
        case 0x300D: case 0x300F:  // 」』
        case 0x3011: case 0x3017: case 0x3019: case 0x301B:  // 【〗〙〛
        case 0x2026: case 0x2025:  // …‥
        // Small kana (hiragana / katakana / halfwidth).
        case 0x3041: case 0x3043: case 0x3045: case 0x3047:
        case 0x3049: case 0x3063: case 0x3083: case 0x3085:
        case 0x3087: case 0x308E: case 0x3095: case 0x3096:
        case 0x30A1: case 0x30A3: case 0x30A5: case 0x30A7:
        case 0x30A9: case 0x30C3: case 0x30E3: case 0x30E5:
        case 0x30E7: case 0x30EE: case 0x30F5: case 0x30F6:
            return true;
        default:
            return false;
    }
}

bool isLineEndProhibited(uint32_t cp) {
    switch (cp) {
        case 0xFF08: case 0x3014:  // （〔
        case 0xFF3B: case 0xFF5B:  // ［｛
        case 0x3008: case 0x300A:  // 〈《
        case 0x300C: case 0x300E:  // 「『
        case 0x3010: case 0x3016: case 0x3018: case 0x301A:  // 【〖〘〚
            return true;
        default:
            return false;
    }
}

// Last codepoint of `s` and its byte offset (s non-empty).
uint32_t lastCp(const std::string& s, size_t& bytePos) {
    bytePos = s.size() - 1;
    while (bytePos > 0 &&
           ((unsigned char)s[bytePos] & 0xC0) == 0x80)
        --bytePos;
    size_t i = bytePos;
    return decodeCp(s, i);
}

}  // namespace

std::vector<std::string> wrapChatText(const std::string& text,
                                      int maxWidthPx, int maxLines,
                                      Language language,
                                      ChatLogFontSize fontSize) {
    const int scale = chatFontMetrics(fontSize).textScale;
    std::vector<std::string> lines;
    std::string line;
    int lineW = 0;
    size_t i = 0;
    size_t lastBreakByte = std::string::npos;  // in `line`
    auto flush = [&](const std::string& s) {
        // Trim trailing spaces.
        size_t b = s.find_last_not_of(' ');
        lines.push_back(b == std::string::npos ? "" : s.substr(0, b + 1));
    };
    while (i < text.size()) {
        size_t start = i;
        uint32_t cp = decodeCp(text, i);
        int w = cpWidth(cp, language, scale);
        // Kinsoku: a line-head-prohibited character (、。 etc.)
        // is squeezed onto the current line (overflowing by one
        // cell into the bubble padding) instead of starting
        // the next line.
        if (lineW + w > maxWidthPx && !line.empty() &&
            !isLineHeadProhibited(cp)) {
            size_t lastByte = 0;
            uint32_t last = lastCp(line, lastByte);
            if (isLineEndProhibited(last) && lastByte > 0) {
                // Kinsoku: an opening bracket must not end a
                // line; carry it to the next line.
                std::string carry = line.substr(lastByte);
                flush(line.substr(0, lastByte));
                line = carry;
                lineW = cpWidth(last, language, scale);
            } else if (lastBreakByte != std::string::npos &&
                lastBreakByte > 0 && cp < 0x80 && cp != ' ') {
                // Break at the last space/punctuation; carry
                // the remainder to the next line.
                std::string rest = line.substr(lastBreakByte);
                size_t rb = rest.find_first_not_of(' ');
                rest = rb == std::string::npos ? "" : rest.substr(rb);
                flush(line.substr(0, lastBreakByte));
                line = rest;
                lineW = 0;
                size_t j = 0;
                while (j < line.size()) lineW += cpWidth(decodeCp(line, j), language, scale);
            } else {
                flush(line);
                line.clear();
                lineW = 0;
            }
            lastBreakByte = std::string::npos;
            if (cp == ' ') continue;  // no leading space
            if ((int)lines.size() >= maxLines) {
                // Out of lines: ellipsize the last one.
                std::string& last = lines.back();
                while (!last.empty() &&
                       (int)last.size() > 0) {
                    int lw = 0;
                    size_t j = 0;
                    while (j < last.size())
                        lw += cpWidth(decodeCp(last, j), language, scale);
                    if (lw + 8 * scale <= maxWidthPx) break;
                    // Drop the last codepoint.
                    size_t k = last.size() - 1;
                    while (k > 0 &&
                           ((unsigned char)last[k] & 0xC0) == 0x80)
                        --k;
                    last.erase(k);
                }
                last += "…";
                return lines;
            }
        }
        if (cp == ' ' && line.empty()) continue;
        line.append(text, start, i - start);
        lineW += w;
        if (isBreakable(cp)) lastBreakByte = line.size();
    }
    if (!line.empty() || lines.empty()) flush(line);
    if ((int)lines.size() > maxLines) lines.resize(maxLines);
    return lines;
}

namespace {

// Bubble geometry shared by layout/render/hit-test.
// Header / line heights come from chatFontMetrics (a43);
// the arrow row stays one size at every font step.
// a45: the bubble spans the popup texture width for the
// view's popup size (minus margins), so a larger popup
// fits more characters per line at the same glyph size;
// margins/padding stay fixed pixels, i.e. fixed physical
// size, at every popup size.
constexpr int kMargin = 16;
constexpr int kArrowRowH = 36;  // expand/collapse arrow row
constexpr int kBottomPad = 10;  // below text (no arrow)
// a48: separated log extras. Avatar column beside the
// bubbles (left or right); grab bar reserved under them.
constexpr int kAvatarColW = 112;
// b3: live call-screen avatar column (tall rectangle).
constexpr int kLiveAvatarColW = 184;
bool avatarShown(const ChatPopupView& v) {
    return v.avatarPosition != ChatLogAvatarPosition::Off;
}
constexpr int kGrabBarReserveH = 44;  // 34 bar + 10 gap
// Fixed-canvas reserve: the widest possible avatar column
// (live figure at 200%) is reserved on BOTH sides at all
// times, whatever the position/size/live state. The texture
// size, overlay width and overlay centre therefore never
// change when the avatar switches side or size, so the
// compositor cannot show a resized/shifted frame (the
// residual jitter seen when width+centre compensated).
constexpr int kAvatarReserveW = kLiveAvatarColW * 2;  // 368
int bubbleLeft(const ChatPopupView&) {
    return kAvatarReserveW + kMargin;
}
int bubbleWidth(const ChatPopupView& v) {
    // Fixed whatever the avatar does: the column lives
    // outside this width (see chatLogTextureWidth).
    return chatPopupTextureWidth(v.popupSize) - 2 * kMargin;
}

}  // namespace

int chatAvatarColumnWidth(const ChatPopupView& v) {
    if (!avatarShown(v)) return 0;
    int base = v.avatarLive ? kLiveAvatarColW : kAvatarColW;
    int scaled = (int)std::lround(
        base * clampChatLogAvatarSizePercent(
                   v.avatarSizePercent) /
        100.0);
    return scaled;
}

int chatLogTextureWidth(const ChatPopupView& v) {
    // Fixed canvas: bubble area plus the maximum avatar
    // reserve on both sides (see kAvatarReserveW).
    return chatPopupTextureWidth(v.popupSize) +
           2 * kAvatarReserveW;
}

float chatLogAnchorShiftPx(const ChatPopupView&) {
    // The bubble area is centred in the fixed canvas, so
    // no centre compensation is ever needed.
    return 0.0f;
}

Panel::Rect chatAvatarRect(const ChatPopupView& v) {
    if (!avatarShown(v)) return {0, 0, 0, 0};
    int colW = chatAvatarColumnWidth(v);
    int texH = chatPopupTextureHeight(v.popupSize, v.maxVisible);
    int bottom = texH - 8 - (v.showGrabBar ? kGrabBarReserveH : 0);
    int colX = v.avatarPosition == ChatLogAvatarPosition::Right
                   ? bubbleLeft(v) + bubbleWidth(v)
                   : bubbleLeft(v) - colW;
    if (v.avatarLive) {
        int aw = std::max(16, colW - 16);
        int ah = std::min(aw * 4 / 3, bottom - 8);
        return {colX + 8, bottom - ah, aw, ah};
    }
    int r = std::max(8, colW / 2 - 8);
    return {colX + colW / 2 - r, bottom - 2 * r, 2 * r, 2 * r};
}

float chatLogPreviewScale(const ChatPopupView& v, int boxW,
                          int boxH) {
    // Fixed baseline: always the scale the 8-entry preview
    // would use, so 3/5/8 render at identical display size
    // (previously 3/5 were larger and the avatar clipped).
    ChatPopupView ref = v;
    ref.maxVisible = 8;
    ref.entries = chatLogPreviewEntries(v.language, 100.0, 8);
    auto layout = chatPopupLayout(ref);
    int texH = chatPopupTextureHeight(ref.popupSize, 8);
    int bottom = texH - 8 - (ref.showGrabBar ? kGrabBarReserveH : 0);
    int top = bottom;
    for (const auto& b : layout) top = std::min(top, b.y);
    Panel::Rect ar = chatAvatarRect(ref);
    if (ar.h > 0) top = std::min(top, ar.y);
    int refH = std::max(1, bottom - top);
    int baseW = chatPopupTextureWidth(v.popupSize);
    float scale = std::min(420.0f / baseW, (float)boxH / refH) *
                  0.80f * chatLogPopupScale(v.popupSize);
    if (ar.w > 0) {
        // Keep the whole avatar inside the preview box:
        // outer extent from the bubble centre.
        float extent = baseW / 2.0f + chatAvatarColumnWidth(v);
        scale = std::min(scale, (boxW / 2.0f) / extent);
    }
    return scale;
}

float chatLogWidthMeters(float panelWidthMeters,
                         const ChatPopupView& v) {
    float baseMeters =
        chatLogPopupWidthMeters(panelWidthMeters, v.popupSize);
    return baseMeters * (float)chatLogTextureWidth(v) /
           (float)chatPopupTextureWidth(v.popupSize);
}

float chatLogAnchorShiftMeters(float panelWidthMeters,
                               const ChatPopupView& v) {
    float baseMeters =
        chatLogPopupWidthMeters(panelWidthMeters, v.popupSize);
    return chatLogAnchorShiftPx(v) * baseMeters /
           (float)chatPopupTextureWidth(v.popupSize);
}

std::vector<ChatBubbleLayout> chatPopupLayout(
    const ChatPopupView& v) {
    std::vector<ChatBubbleLayout> out;
    // Bubbles stack from the bottom (newest closest to the
    // wrist panel below). A collapsed long entry shows
    // exactly kChatCollapsedLines lines (ellipsized); lines
    // 4+ exist only in the expanded form.
    const ChatFontMetrics fm = chatFontMetrics(v.fontSize);
    const int texH = chatPopupTextureHeight(v.popupSize, v.maxVisible);
    const int bubbleW = bubbleWidth(v);
    const int textW = bubbleW - 40;
    // a43: at Medium/Large an expanded bubble holds fewer
    // lines before it would grow past the top of the strip
    // (and be dropped entirely); cap it to what fits, so the
    // newest expanded entry always stays visible. a45: the
    // strip height follows the popup size, so a larger popup
    // also holds more expanded lines.
    const int maxExpandedLines = std::min(
        kChatMaxExpandedLines,
        std::max(kChatCollapsedLines + 1,
                 (texH - 12 - fm.headerHeight - kArrowRowH) /
                     fm.lineHeight));
    int bottom = texH - 8 - (v.showGrabBar ? kGrabBarReserveH : 0);
    for (int idx = (int)v.entries.size() - 1; idx >= 0; --idx) {
        const ChatPopupEntry& e = v.entries[idx];
        std::vector<std::string> full =
            wrapChatText(e.text, textW, maxExpandedLines,
                         v.language, v.fontSize);
        ChatBubbleLayout b;
        b.entryIndex = idx;
        b.expandable = (int)full.size() > kChatCollapsedLines;
        b.expanded = b.expandable && e.expanded;
        if (b.expanded) {
            b.lines = full;
        } else if (b.expandable) {
            b.lines = wrapChatText(e.text, textW,
                                   kChatCollapsedLines, v.language,
                                   v.fontSize);
        } else {
            b.lines = full;
        }
        b.x = bubbleLeft(v);
        b.w = bubbleW;
        // a49: no role label on the user's own bubbles, so no
        // header row either -- just top padding (see
        // ChatBubbleLayout::headerH).
        b.headerH = e.role == "user" ? 6 * fm.textScale
                                     : fm.headerHeight;
        b.h = b.headerH + (int)b.lines.size() * fm.lineHeight +
              (b.expandable ? kArrowRowH : kBottomPad);
        b.y = bottom - b.h;
        if (b.y < 4) break;  // older bubbles fall off the top
        bottom = b.y - 10;
        if (b.expandable) {
            // Arrow pill centered along the bubble's bottom.
            b.arrowW = 168;
            b.arrowH = 28;
            b.arrowX = b.x + (b.w - b.arrowW) / 2;
            b.arrowY = b.y + b.h - b.arrowH - 6;
        }
        out.push_back(std::move(b));
    }
    std::reverse(out.begin(), out.end());  // oldest first
    return out;
}

std::vector<ChatPopupEntry> chatLogPreviewEntries(Language language,
                                                  double now,
                                                  int count) {
    // a47 test sentences, a49 shared: settings preview and
    // the in-VR position-adjustment preview must show the
    // exact same bubbles, so the text lives in one place.
    // b3: `count` entries (the max-visible choice), so the
    // preview proves how many bubbles the setting keeps:
    // short alternating test turns, the long folding Muse
    // reply last. Stamps step back so every bubble is
    // fully faded in.
    count = count >= 8 ? 8 : count >= 5 ? 5 : 3;
    bool ja = language == Language::Japanese;
    const char* userShort = ja
        ? "これはプレビュー用のテスト発言です。"
        : "This is a test message for the preview.";
    const char* museShort = ja
        ? "テスト返答です。表示を確認しています。"
        : "Test reply. Checking how this looks.";
    const char* museLong = ja
        ? "プレビュー表示を確認するための、少し長めの"
          "テスト返答です。文字サイズや吹き出しの"
          "大きさに加えて、三行を超えた文章が折り"
          "たたまれて、下側の矢印で全文表示に切り"
          "替わる様子も確認できます。全文表示中は"
          "このように最後まで読めます。"
        : "This is a somewhat longer test reply for "
          "checking the preview. Besides the text size "
          "and the bubble size, you can see how text "
          "past three lines folds away and how the "
          "arrow underneath switches it to full text, "
          "so the whole message can be read like this.";
    std::vector<ChatPopupEntry> out;
    for (int i = 0; i < count; ++i) {
        double t = now - 5.0 - (count - 1 - i) * 5.0;
        if (i == count - 1)
            out.push_back({"muse", museLong, t, t});
        else if (i % 2 == 0)
            out.push_back({"user", userShort, t, t});
        else
            out.push_back({"muse", museShort, t, t});
    }
    return out;
}

int ChatPopupPanel::hitTestArrow(const ChatPopupView& view, int x,
                                 int y) {
    for (const ChatBubbleLayout& b : chatPopupLayout(view))
        if (b.arrowContains(x, y)) return b.entryIndex;
    return -1;
}

Panel::Rect ChatPopupPanel::grabBarRect(const ChatPopupView& view) {
    if (!view.showGrabBar) return {0, 0, 0, 0};
    int texH = chatPopupTextureHeight(view.popupSize,
                                      view.maxVisible);
    int left = bubbleLeft(view);
    return {left, texH - 42, bubbleWidth(view), 34};
}

bool ChatPopupPanel::hitTestGrabBar(const ChatPopupView& view,
                                    int x, int y) {
    return grabBarRect(view).contains(x, y);
}

int ChatLogPopups::toggleAllCollapsed(const ChatPopupView& view,
                                      double now) {
    // Layout decides which visible entries are actually
    // expandable (wrap past 3 lines); touch exactly those.
    // b1 toggle: any collapsed -> expand them all; none
    // collapsed but some expanded -> fold them all back
    // (restarting display timers, like the arrow does).
    ChatPopupView v = view;
    v.entries = entries_;
    std::vector<int> collapsed, expandedIdx;
    for (const ChatBubbleLayout& b : chatPopupLayout(v)) {
        if (!b.expandable || b.entryIndex < 0 ||
            b.entryIndex >= (int)entries_.size())
            continue;
        (b.expanded ? expandedIdx : collapsed)
            .push_back(b.entryIndex);
    }
    if (!collapsed.empty()) {
        for (int i : collapsed) entries_[i].expanded = true;
        return (int)collapsed.size();
    }
    for (int i : expandedIdx) {
        entries_[i].expanded = false;
        entries_[i].updatedAt = now;
    }
    return -(int)expandedIdx.size();
}

bool ChatPopupPanel::render(const ChatPopupView& v) {
    // a45: texture size follows the popup-size setting, so
    // glyphs keep their physical size (see chat_log.hpp).
    int w = chatLogTextureWidth(v);
    int h = chatPopupTextureHeight(v.popupSize, v.maxVisible);
    if (w != width_ || h != height_) {
        // Width-only change (avatar side/size/live): keep
        // animation state, shifted by the bubble-area
        // delta, so bubbles do not slide or flicker in
        // world space (the overlay centre compensates).
        bool widthOnly = h == height_;
        int dx = bubbleLeft(v) - prevBubbleLeft_;
        width_ = w;
        height_ = h;
        pixels_.assign((size_t)w * h * 4, 0);
        scratch_.assign((size_t)w * h * 4, 0);
        hasFrame_ = false;  // force present at the new size
        if (widthOnly) {
            for (auto& [k, st] : anim_) st.x += dx;
            for (auto& g : ghosts_) {
                g.x += dx;
                g.layout.x += dx;
            }
            for (auto& lb : lastBubbles_) {
                lb.x += dx;
                lb.layout.x += dx;
            }
        } else {
            anim_.clear();
            ghosts_.clear();
            lastBubbles_.clear();
        }
        layoutKey_.clear();
    }
    prevBubbleLeft_ = bubbleLeft(v);
    // a46: animation clock. A non-advancing clock is a
    // static preview (dashboard sample bubbles at a fixed
    // "now"): snap everything, drop ghosts, so the preview
    // is exact and repeat renders stay free via the frame
    // gate. A long gap (panel hidden, adapter switch) also
    // snaps instead of sliding across the strip.
    double dt = lastRenderNow_ < 0 ? 0 : v.now - lastRenderNow_;
    bool snap = dt <= 0 || dt > 0.5;
    if (snap) {
        ghosts_.clear();
        dt = 0;
    }
    lastRenderNow_ = v.now;

    // Layout (cached: wrapping is clock-independent).
    std::string key;
    key.reserve(256);
    key += std::to_string((int)v.fontSize) + "/" +
           std::to_string((int)v.popupSize) + "/" +
           std::to_string((int)v.language) + "/" +
           (v.showGrabBar ? "G" : "-") +
           chatLogAvatarPositionCode(v.avatarPosition) +
           std::to_string(clampChatLogAvatarSizePercent(
               v.avatarSizePercent)) +
           (v.avatarLive ? "L" : "-") + "/" +
           std::to_string(v.maxVisible) + ";";
    for (const ChatPopupEntry& e : v.entries) {
        key += e.role;
        key += e.expanded ? 'E' : 'C';
        key += e.text;
        key += '\x1f';
    }
    if (key != layoutKey_) {
        layoutKey_ = key;
        layoutCache_ = chatPopupLayout(v);
    }
    const std::vector<ChatBubbleLayout>& layouts = layoutCache_;

    auto entryKey = [](const ChatPopupEntry& e) {
        // shownAt + text head: streaming growth keeps the
        // head, and two entries in one snapshot differ in
        // text. Role is deliberately excluded so a role
        // resolving late (a46) does not restart the slide.
        return std::to_string((long long)(e.shownAt * 1000)) +
               "|" + e.text.substr(0, 48);
    };

    // Ghosts: bubbles present last frame, gone now (expired
    // early, pushed out by newer entries, log disabled).
    // They fade and drift up briefly instead of vanishing
    // in one frame. Expiry normally fades alpha to ~0
    // first, so those ghosts are skipped as invisible.
    if (!snap) {
        std::vector<std::string> current;
        for (const ChatBubbleLayout& b : layouts)
            current.push_back(entryKey(v.entries[b.entryIndex]));
        for (const LastBubble& lb : lastBubbles_) {
            if (std::find(current.begin(), current.end(),
                          lb.key) != current.end())
                continue;
            if (lb.alpha < 0.03f) continue;
            bool already = false;
            for (const Ghost& g : ghosts_)
                if (entryKey(g.entry) == lb.key) already = true;
            if (!already)
                ghosts_.push_back(
                    {lb.entry, lb.layout, lb.x, lb.y, lb.alpha,
                     v.now});
        }
    }

    std::fill(scratch_.begin(), scratch_.end(), 0);
    Canvas c{scratch_.data(), width_, height_};
    c.japaneseLatin = v.language == Language::Japanese;  // a28
    const UiStrings& ui = uiStrings(v.language);
    const ChatFontMetrics fm = chatFontMetrics(v.fontSize);  // a43

    // Ease factor for this frame (frame-rate independent):
    // ~0.2 per 60 fps frame, settling in about 0.3 s.
    const float ease =
        snap ? 1.0f : (float)(1.0 - std::exp(-dt * 13.0));
    const float fadeEase =
        snap ? 1.0f : (float)(1.0 - std::exp(-dt * 10.0));

    bool moving = !ghosts_.empty();
    std::vector<LastBubble> newLast;

    auto drawBubble = [&](const ChatPopupEntry& e,
                          const ChatBubbleLayout& b, float ax,
                          float ay, float alpha, bool ghost) {
        auto fade = [&](Color col) {
            col.a = (uint8_t)(col.a * std::clamp(alpha, 0.0f, 1.0f));
            return col;
        };
        int ox = (int)std::lround(ax) - b.x;
        int oy = (int)std::lround(ay) - b.y;
        // a46: unknown role renders neutrally (grey border,
        // "CHAT" label) instead of as Muse. User is blue,
        // matching the settings preview.
        bool isUser = e.role == "user";
        bool isMuse = e.role == "muse";
        Color border = isUser ? Color{96, 165, 250, 255}
                       : isMuse ? kBorder
                                : Color{148, 163, 184, 255};
        c.roundedRect(b.x + ox, b.y + oy, b.w, b.h, 18,
                      fade(border));
        c.roundedRect(b.x + 3 + ox, b.y + 3 + oy, b.w - 6,
                      b.h - 6, 15, fade(Color{16, 22, 35, 238}));
        // a49: the user's own bubbles carry no role label at
        // all (no header row in the layout either); Muse /
        // unknown bubbles keep theirs. Role label grows with
        // the text (a43), capped at scale 3 so a long Muse
        // name still fits the bubble.
        if (!isUser) {
            std::string who = isMuse
                                  ? (!v.museName.empty()
                                         ? v.museName
                                         : ui.chatMuse)
                                  : ui.chatUnknown;
            c.text(b.x + 20 + ox,
                   b.y + oy +
                       (fm.headerHeight - 7 * fm.textScale) / 2,
                   who, std::min(fm.textScale, 3),
                   fade(isMuse ? kAccent
                               : Color{203, 213, 225, 255}));
        }
        int ty = b.y + oy + b.headerH;
        for (const std::string& line : b.lines) {
            c.text(b.x + 20 + ox, ty, line, fm.textScale,
                   fade(kText));
            ty += fm.lineHeight;
        }
        if (b.expandable && !ghost) {
            // Expand/collapse arrow pill at the bubble bottom:
            // chevron down + "full text" while collapsed,
            // chevron up + "collapse" while expanded.
            bool hover = (v.hoverEntry == b.entryIndex);
            c.roundedRect(b.arrowX + ox, b.arrowY + oy, b.arrowW,
                          b.arrowH, 14,
                          fade(hover ? kButtonHover : kButton));
            if (hover)
                c.roundedRect(b.arrowX + ox,
                              b.arrowY + oy + b.arrowH - 5,
                              b.arrowW, 5, 2, fade(kAccent));
            int cx = b.arrowX + ox + 26;
            int cy = b.arrowY + oy + b.arrowH / 2;
            Color chev = fade(kAccent);
            if (b.expanded) {  // chevron up: fold back
                c.line(cx - 9, cy + 5, cx, cy - 6, 5, chev);
                c.line(cx, cy - 6, cx + 9, cy + 5, 5, chev);
            } else {  // chevron down: show lines 4+
                c.line(cx - 9, cy - 5, cx, cy + 6, 5, chev);
                c.line(cx, cy + 6, cx + 9, cy - 5, 5, chev);
            }
            c.text(b.arrowX + ox + 46, b.arrowY + oy + 7,
                   b.expanded ? ui.chatCollapse : ui.chatExpand, 2,
                   fade(kText));
        }
        // Remaining-time bar along the bubble bottom (full and
        // amber while pinned, so it reads as "not expiring").
        bool pinned =
            (v.preview || (v.keepExpanded && e.expanded)) &&
            !ghost;
        double remain = v.seconds - (v.now - e.updatedAt);
        float frac = pinned ? 1.0f
                     : v.seconds > 0
                         ? std::clamp((float)(remain / v.seconds),
                                      0.0f, 1.0f)
                         : 0.0f;
        int barW = (int)((b.w - 40) * frac);
        if (barW > 0)
            c.roundedRect(b.x + 20 + ox, b.y + oy + b.h - 5, barW,
                          3, 1, fade(pinned ? kAccent : border));
    };

    // Ghosts first (behind live bubbles), fading out.
    if (!snap) {
        ghosts_.erase(
            std::remove_if(
                ghosts_.begin(), ghosts_.end(),
                [&](Ghost& g) {
                    g.alpha *= (float)std::exp(-dt * 9.0);
                    g.y -= (float)(18.0 * dt);
                    return g.alpha < 0.02f ||
                           v.now - g.born > 0.45;
                }),
            ghosts_.end());
    }
    for (const Ghost& g : ghosts_)
        drawBubble(g.entry, g.layout, g.x, g.y, g.alpha, true);
    if (!ghosts_.empty()) moving = true;

    for (const ChatBubbleLayout& b : layouts) {
        const ChatPopupEntry& e = v.entries[b.entryIndex];
        // Fade in quickly, fade out over the last half second.
        // A pinned (expanded + keep-expanded) entry never
        // fades out: it stays until collapsed.
        bool pinned =
            v.preview || (v.keepExpanded && e.expanded);
        double age = v.now - e.shownAt;
        double remain = v.seconds - (v.now - e.updatedAt);
        float targetAlpha = 1.0f;
        if (age < 0.25)
            targetAlpha =
                std::min(targetAlpha, (float)(age / 0.25));
        if (!pinned && remain < 0.5)
            targetAlpha = std::min(
                targetAlpha, (float)std::max(0.0, remain / 0.5));

        std::string k = entryKey(e);
        auto it = anim_.find(k);
        if (it == anim_.end()) {
            // New bubble: slide in from below and from its
            // speaker's side (user right, Muse left), unless
            // it is already old (preview / first frame after
            // a gap), in which case it starts in place.
            AnimState st;
            if (snap || age > 0.35) {
                st = {(float)b.x, (float)b.y, targetAlpha};
            } else {
                float side = e.role == "user" ? 26.0f
                             : e.role == "muse" ? -26.0f
                                                : 0.0f;
                st = {(float)b.x + side, (float)b.y + 30.0f, 0.0f};
            }
            it = anim_.emplace(k, st).first;
        }
        AnimState& st = it->second;
        st.x += ((float)b.x - st.x) * ease;
        st.y += ((float)b.y - st.y) * ease;
        st.alpha += (targetAlpha - st.alpha) * fadeEase;
        if (std::abs(st.x - b.x) > 0.5f ||
            std::abs(st.y - b.y) > 0.5f ||
            std::abs(st.alpha - targetAlpha) > 0.02f)
            moving = true;
        // The remaining-time bar and the fades move every
        // frame while an unpinned entry is up.
        if (!pinned && remain > 0) moving = true;

        drawBubble(e, b, st.x, st.y, st.alpha, false);
        newLast.push_back({k, e, b, st.x, st.y, st.alpha});
    }
    // Forget animation state for entries that are gone and
    // whose ghost has finished, so the map stays small.
    if (anim_.size() > 16) {
        std::vector<std::string> keep;
        for (const LastBubble& lb : newLast) keep.push_back(lb.key);
        for (const Ghost& g : ghosts_)
            keep.push_back(entryKey(g.entry));
        for (auto it = anim_.begin(); it != anim_.end();) {
            if (std::find(keep.begin(), keep.end(), it->first) ==
                keep.end())
                it = anim_.erase(it);
            else
                ++it;
        }
    }
    lastBubbles_ = std::move(newLast);
    animating_ = moving && !snap;

    // Avatar beside the bubbles (docked or separated, left
    // or right), aligned with the newest bubble. Generic
    // mark until fetched. b2: only while a bubble is
    // actually showing -- with an empty log the avatar
    // hides too (the a48 always-on positioning placeholder
    // is gone; the position-adjustment / settings-tab
    // preview carries entries, so placement can still be
    // judged there). Size percent scales the column and
    // the figure inside it together, anchored at the
    // log-side bottom corner: the inner edge keeps its
    // 8px gap to the bubbles and the bottom stays on the
    // strip bottom, so growth goes upward and outward.
    if (avatarShown(v) && !layouts.empty()) {
        Panel::Rect ar = chatAvatarRect(v);
        if (v.avatarLive) {
            drawAvatarRect(c, ar.x, ar.y, ar.w, ar.h, v.avatar);
        } else {
            int r = ar.w / 2;
            drawMuseIcon(c, ar.x + r, ar.y + r, r, v.avatar);
        }
    }
    // a48: separated-log grab bar (hand following only).
    if (v.showGrabBar) {
        Panel::Rect g = grabBarRect(v);
        c.roundedRect(g.x, g.y, g.w, g.h, 16,
                      v.grabbing ? kAccent : Color{23, 32, 48, 238});
        Color dot = v.grabbing ? kBg : kMutedText;
        for (int row = 0; row < 2; ++row)
            for (int col = 0; col < 3; ++col)
                c.circle(g.x + 24 + col * 14, g.y + 12 + row * 11,
                         3, dot);
        c.textCentered(g.x + g.w / 2 + 24, g.y + g.h / 2 - 7,
                       v.grabbing ? ui.grabMoving : ui.grabHint, 2,
                       v.grabbing ? kBg : kMutedText);
    }

    if (hasFrame_ &&
        std::memcmp(scratch_.data(), pixels_.data(), pixels_.size()) == 0)
        return false;
    pixels_.swap(scratch_);
    hasFrame_ = true;
    return true;
}

}  // namespace muse_voice
