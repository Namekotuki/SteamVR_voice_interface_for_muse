#pragma once
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace muse_voice {

// a24: avatar image of the connected Muse, fetched dynamically
// from the Muse web page at runtime. Every user's Muse has a
// different avatar design, so nothing about a specific design is
// assumed or bundled: the page itself renders the image to raw
// RGBA pixels (canvas in the probe/fetch script), which means
// the app needs no PNG/JPEG/WebP decoder and the picture shown
// is exactly whatever that Muse's avatar looks like. When no
// avatar can be fetched (not connected yet, login wait, page
// redesign, CORS-tainted canvas, ...) the UI keeps showing the
// generic Muse mark (drawMuseMark in src/canvas.hpp).
struct AvatarImage {
    int width = 0;
    int height = 0;
    std::vector<uint8_t> rgba;  // width*height*4, row-major
    bool valid() const {
        return width > 0 && height > 0 &&
               rgba.size() == (size_t)width * (size_t)height * 4;
    }
};

// Shared so status/view copies stay cheap; a new fetch replaces
// the pointer, which is also how the shell notices the change.
using AvatarImagePtr = std::shared_ptr<const AvatarImage>;

// Parses the JSON string the avatar-fetch script returns:
// {"ok":true,"w":128,"h":128,"rgba":"<base64>"} on success,
// {"ok":false,"error":"..."} on failure. On failure returns
// false and (when errorOut is given) a short ASCII reason for
// the log / diagnostics line. Sizes are capped so a hostile or
// broken page cannot hand the app a huge buffer.
bool parseAvatarFetchResult(const std::string& json,
                            AvatarImage& out,
                            std::string* errorOut = nullptr);

// Base64 decode (standard alphabet, padding optional).
// Returns false on any invalid character/length.
bool decodeBase64(const std::string& text,
                  std::vector<uint8_t>& out);

// a49: persistent avatar cache. The avatar element often
// exists only on the page's first screen, so a fetch that
// succeeds once should not have to succeed again on every
// start: the fetched pixels are saved under the per-user
// data folder (appDataBaseDir(), e.g.
// %LOCALAPPDATA%\SteamVRVoiceInterfaceForMuse\) and shown
// immediately on the next start, until a fresh fetch
// replaces them. Format is a tiny header + raw RGBA (no
// image codec needed either way); a missing, truncated or
// otherwise broken cache loads as nullptr and never blocks
// startup. Still a still image: no realtime updates.
std::string avatarCachePath(const std::string& appDataDir);
bool saveAvatarCache(const std::string& path,
                     const AvatarImage& img);
AvatarImagePtr loadAvatarCache(const std::string& path);

// b3: default-avatar suspicion. On device the fetched
// avatar reverted to the page's default picture and then
// stayed fixed (candidate URL unchanged, cache written).
// No specific design is assumed; three design-agnostic
// signals mark a fetch as suspect, and suspect fetches
// are re-fetched periodically instead of being fixed /
// cached (see the adapters):
//   1. the probe saw default/placeholder-style hints in
//      the element's class/alt/URL (source carries
//      "+default-hint");
//   2. the pixels look like a flat generic placeholder
//      (very few colours, one dominant flat fill);
//   3. named-stage pixels are identical to the pre-name
//      first-screen fetch (the page may not have swapped
//      in the real avatar yet). b4: repeated identical
//      verifies no longer clear this -- on device the
//      third identical verify accepted (and cached) the
//      default picture. It stays suspect until the pixels
//      actually change; the live call frame can meanwhile
//      supply a trusted icon (avatarIconFromLiveFrame).
// A real but very flat avatar can trip (2): it is still
// shown, just re-verified and not cached. That is the
// safe direction; the opposite error fixed the wrong
// picture on screen.
uint64_t avatarFingerprint(const AvatarImage& img);
bool avatarLooksGeneric(const AvatarImage& img,
                        int* distinctColorsOut = nullptr);
bool avatarSourceSuspectDefault(const std::string& source,
                                const std::string& diag);
// "source" field of a fetch/live JSON result ("" if none),
// for transition logging.
std::string avatarFetchSource(const std::string& json);
// b4: pure same-as-early verdict (unit-tested). True while
// a named-stage fetch is pixel-identical to the early
// first-screen fetch, however many times it repeats.
bool avatarSameAsEarly(bool nameKnown, uint64_t fingerprint,
                       uint64_t earlyFingerprint);

// Suspect verdict with bounded acceptance. Colour count is
// never a sole criterion: a picture from an avatar-tagged
// element (or the talk button / a user-configured selector)
// is accepted however few colours it has, so a low-colour
// real avatar is not re-fetched forever. Only a generic
// <img> candidate with few colours is suspect on colour
// grounds (on device a 40x40 generic image with 35 colours
// scored 85 on shape/position alone and was fixed as the
// avatar; real avatars measured 112-257 colours, the
// default picture 34-35). A suspect picture that keeps
// coming back identical is accepted after a bounded number
// of re-checks, so a Muse genuinely using the default
// picture settles instead of looping; the acceptance is
// persisted (fingerprint + name + source) and stops
// applying when the name or source changes. While suspect,
// the short verify cadence and the live-frame icon
// recovery both stay armed.
struct AvatarSuspectVerdict {
    bool suspect = false;
    std::string reason;  // default-hint / flat-generic /
                         // generic-low-color / same-as-early
    // True when this fetch is only trusted because the
    // bounded acceptance settled it: a differing cached
    // avatar (e.g. recovered from a live frame) must keep
    // winning over it on screen and in the cache.
    bool acceptedSuspect = false;
    bool newlyAccepted = false;  // bound reached on this fetch
};
class AvatarAcceptanceTracker {
public:
    // Suspect re-checks of the identical picture before it
    // is accepted as this Muse's avatar (10 s cadence, so
    // ~2 minutes -- long enough for a call to start and the
    // live frame to supply the real icon first).
    static constexpr int kSuspectAcceptAfter = 12;
    // Few-colour line for generic candidates only; well
    // under every measured real avatar, above the default.
    static constexpr int kLowColorMax = 64;

    void setAccepted(uint64_t fingerprint,
                     const std::string& name,
                     const std::string& source);
    uint64_t acceptedFingerprint() const {
        return acceptedFingerprint_;
    }
    const std::string& acceptedName() const {
        return acceptedName_;
    }
    const std::string& acceptedSource() const {
        return acceptedSource_;
    }
    AvatarSuspectVerdict evaluate(bool nameKnown,
                                  const std::string& name,
                                  const std::string& source,
                                  bool hinted, bool flatGeneric,
                                  int colors, bool sameEarly,
                                  uint64_t fingerprint);

private:
    uint64_t acceptedFingerprint_ = 0;
    std::string acceptedName_;
    std::string acceptedSource_;
    uint64_t streakFingerprint_ = 0;
    std::string streakName_;
    std::string streakSource_;
    int streak_ = 0;
};
// True when the candidate came from an avatar-tagged
// element, the talk button, or a user-configured selector
// (source strings from the probe script).
bool avatarSourceTrusted(const std::string& source);
// b4: derive a square still icon (128x128, top-centre crop:
// head/upper body) from a live call-screen frame. Used to
// recover the panel/settings/tab icon when the still fetch
// is suspect-default / provisional / missing: the large
// call figure is the real avatar even when the small
// candidate element still shows the default picture.
// Returns nullptr for an invalid frame.
AvatarImagePtr avatarIconFromLiveFrame(const AvatarImage& frame);
// b4: a derived live icon is only trusted when it is
// neither a flat generic placeholder nor pixel-identical
// to the suspect still fetch; otherwise the shell keeps
// trying later live frames instead of fixing the same
// default picture through the recovery path.
bool avatarLiveIconUsable(const AvatarImage& icon,
                          uint64_t suspectFingerprint);

// Abstract placeholder used ONLY by --preview-avatar so the
// circular avatar rendering can be checked headlessly. It is a
// plain gradient with soft circles -- deliberately not any
// character design, and never shown for a real connection.
AvatarImagePtr makePreviewAvatarImage();

}  // namespace muse_voice
