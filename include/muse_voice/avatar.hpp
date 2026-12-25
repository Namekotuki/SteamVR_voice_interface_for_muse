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
//      in the real avatar yet) -- accepted after repeated
//      identical verifies.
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

// Abstract placeholder used ONLY by --preview-avatar so the
// circular avatar rendering can be checked headlessly. It is a
// plain gradient with soft circles -- deliberately not any
// character design, and never shown for a real connection.
AvatarImagePtr makePreviewAvatarImage();

}  // namespace muse_voice
