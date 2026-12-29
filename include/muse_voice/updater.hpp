#pragma once
#include <cstdint>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
#include "muse_voice/naming.hpp"  // defaultAssetPattern

namespace muse_voice {

// GitHub Releases based self-update (a15).
//
// Trust model: the release repository is PUBLIC, so the app needs
// no credentials at all -- it reads
//   GET https://api.github.com/repos/{owner}/{repo}/releases/latest
// anonymously and downloads this platform's package asset
// over HTTPS (Windows zip / Steam Frame standalone tar.gz). The user's
// GitHub account link is only needed on the publishing side (the
// assistant creating the repo / pushing code / publishing
// releases), never on the app user's side. A private repository
// would require embedding a token in the app, which is unsuitable
// for distribution, so it is deliberately not supported.
//
// Safety: since a16 the official public repo is the default;
// update_repo = off in the config file disables it completely.
// Downloading and applying are separate explicit button presses
// (auto-download is opt-in). The package is verified against
// the SHA-256 published with the release (GitHub asset digest,
// a .sha256 asset, or a hash in the release notes); a release
// with no published hash is refused, extracted with path-traversal checks into
// <install>/updates/<tag>/, and only applied (with .update-old
// backups of every replaced file, kept until the new version
// starts) when the user presses APPLY + RESTART. The config
// file is never overwritten, and neither is anything outside
// the install directory (the per-user config / browser
// profile live there and are untouched).

struct UpdateConfig {
    // "owner/repo" of the PUBLIC GitHub repository publishing
    // releases. Since a16 this defaults to the official public
    // repository so in-app updates work out of the box; set
    // update_repo to another owner/repo, or to "off"/empty in
    // config handling, to change/disable it.
    std::string repo = "Namekotuki/SteamVR_voice_interface_for_muse";
    // Check once at startup (only when repo is set). The result is
    // only shown in the settings UI; nothing downloads by itself
    // unless autoDownload is also on.
    bool checkOnStart = true;
    // Download + verify + stage automatically when a newer release
    // is found. Applying still needs the APPLY + RESTART button.
    bool autoDownload = false;
    // Asset name pattern ("*" wildcard) picking this
    // platform's package from the release assets: the
    // Windows zip or the standalone linux-arm64 tar.gz
    // (see docs/github-update.md). Either known default
    // pattern in a config file means "this platform's
    // package", so a config copied from the other
    // platform's example cannot pick the wrong package.
    std::string assetPattern = defaultAssetPattern();
};

// ---- version labels -------------------------------------------------
// Stage labels "a<number>" (alpha, through a49) and
// "b<number>" (beta, from b1), optionally "v"-prefixed as in
// a git tag, compare by stage then numerically: a49 < b1 <
// b2 < b10. Dotted numeric labels ("1.2.3") also parse and
// rank after beta. Anything else is unparseable as a label.
// Note: a49 binaries predate the b scheme and cannot parse
// b1, so a49 -> b1 needs one manual install; b1 onward
// updates in-app again.
//
// b2: the label comparison is only the fallback. The primary
// "is this newer" test is the release DATE (published_at):
// when the beta scheme ends and the label format changes to
// something this build cannot parse, a release published
// after the running build's own release still counts as an
// update (see isNewerRelease). The running build's release
// date is found by matching its tag in the release list, so
// no date has to be baked into the binary.
bool parseVersionLabel(const std::string& label, std::vector<int>& parts);
// -1 / 0 / 1, or 2 when either side is unparseable.
int compareVersionLabels(const std::string& a, const std::string& b);
bool isNewerVersion(const std::string& current, const std::string& latest);
// GitHub timestamps are ISO-8601 UTC ("2026-12-25T02:26:00Z").
// Returns epoch seconds, or 0 when unparseable/empty.
int64_t parseIso8601Utc(const std::string& text);

// "owner/repo" with GitHub-legal characters only. This is also the
// injection guard for building the API URL from config text.
bool validRepoSlug(const std::string& slug);
std::string githubLatestReleaseUrl(const std::string& repo);

// ---- release parsing ------------------------------------------------
struct ReleaseInfo {
    std::string tag;          // e.g. "a15"
    // b2: when the release was published (published_at, else
    // created_at), ISO-8601 as served + parsed epoch seconds
    // (0 = unknown). Primary key for "newest release" and
    // for the newer-than-running test, so a future label
    // scheme change does not break in-app updates.
    std::string publishedAt;
    int64_t publishedEpoch = 0;
    std::string name;         // release title
    std::string htmlUrl;      // release page
    bool draft = false;
    bool prerelease = false;
    std::string assetName;    // chosen package asset
    std::string assetUrl;     // browser_download_url (HTTPS)
    uint64_t assetSize = 0;
    // Expected SHA-256 of the package, lowercase hex, when the release
    // provides one (asset digest / notes). Empty = not published.
    std::string sha256;
    // Optional "<asset>.sha256" style checksum asset to fetch when
    // no digest/notes hash was found.
    std::string checksumAssetName;
    std::string checksumAssetUrl;
};

// Parses a GitHub "latest release" API response and picks the
// asset matching assetPattern ("*" wildcard, case-insensitive).
// Returns false with a short reason in `error` (no matching asset,
// draft, malformed JSON, non-HTTPS asset URL, ...).
bool parseGitHubReleaseJson(const std::string& jsonText,
                            const std::string& assetPattern,
                            ReleaseInfo& out, std::string& error);

// Parses a GitHub "list releases" response (JSON array) and picks
// the newest release that has a matching asset: latest
// published_at first (b2), version label as tie-break / when
// dates are missing. Needed because /releases/latest skips
// prereleases, and alpha/beta builds are naturally published
// as prereleases. A release whose tag this build cannot parse
// is still usable when it carries a date and a matching asset
// (future label scheme); without a date it is skipped.
// When currentTag is given, currentPublishedEpoch (when
// non-null) receives that tag's release date from the same
// list (0 when the running build is not in the list), for
// isNewerRelease.
bool parseGitHubReleaseListJson(const std::string& jsonText,
                                const std::string& assetPattern,
                                ReleaseInfo& out, std::string& error,
                                const std::string& currentTag = "",
                                int64_t* currentPublishedEpoch = nullptr);

// b2: is `candidate` newer than the running build? Date
// first: when both release dates are known, the later date
// wins whatever the labels look like (equal dates fall back
// to the label comparison, so a same-day re-publish of an
// older label is not an update). When the running build's
// date is unknown (not in the release list: dev build, or
// the list was truncated), the label comparison decides; a
// candidate whose label is unparseable AND whose date is
// unknown never counts, and neither does the running tag
// itself.
bool isNewerRelease(const std::string& currentTag,
                    int64_t currentPublishedEpoch,
                    const ReleaseInfo& candidate);

// Finds a SHA-256 hex digest in free text (release notes or a
// .sha256 file). Prefers a hash on a line mentioning assetName,
// then one labelled SHA256, then a lone 64-hex token.
std::string extractSha256FromText(const std::string& text,
                                  const std::string& assetName);
std::string sha256Hex(const uint8_t* data, size_t size);
bool sha256FileHex(const std::string& path, std::string& hexOut);

// ---- package staging / applying ------------------------------------
// An archive entry is safe when it is relative, has no ".."
// component, no drive/absolute prefix and no backslash
// trickery. (isSafeZipEntryPath is the original name, kept.)
bool isSafeArchiveEntryPath(const std::string& path);
bool isSafeZipEntryPath(const std::string& path);

// Version label embedded in a downloaded package name, e.g.
// "...-win64-b9.zip" / "...-linux-arm64-b9.tar.gz" -> "b9".
// "" when the name carries no trailing "-a<n>"/"-b<n>" label
// before a known package suffix. Pure; used by the leftover
// cleanup and exposed for tests.
std::string versionFromUpdateAssetName(const std::string& name);

// Extracts a zip (stored + deflate entries, CRC-32 verified) into
// destDir with traversal and size limits. When the zip contains a
// single top-level folder (our release zips do), rootDir is that
// folder; otherwise rootDir is destDir itself.
bool extractZipToStaging(const std::string& zipPath,
                         const std::string& destDir, std::string& rootDir,
                         std::string& error);

// Extracts a .tar.gz (the Steam Frame standalone package)
// into destDir, in-process: gzip via the same inflate the
// zip path uses, then ustar/GNU-longname/pax-path tar
// entries. Only regular files and directories are accepted
// (symlinks, hardlinks and device entries are rejected),
// with the same traversal and size limits as the zip path,
// plus gzip CRC-32/ISIZE verification. Executable bits are
// preserved (setuid/setgid/sticky are stripped). rootDir
// follows the same single-top-folder rule as the zip path.
bool extractTarGzToStaging(const std::string& tarGzPath,
                           const std::string& destDir,
                           std::string& rootDir, std::string& error);

// Dispatches on the package name: .tar.gz/.tgz to the tar
// extractor, anything else to the zip extractor.
bool extractPackageToStaging(const std::string& packagePath,
                             const std::string& destDir,
                             std::string& rootDir, std::string& error);

// Copies a staged release tree over the install directory.
// The config file (steamvr-voice-interface-for-muse.cfg, at
// any depth) and the updates/ staging area are never touched.
// Every replaced file is first renamed to
// "<name>.update-old" and the new file renamed in from a
// ".update-new" temp, so the running binary is never
// truncated in place (Linux) or overwritten while mapped
// (Windows), a backup of the previous version survives
// until the new one starts (a49: cleaned up then, see
// cleanupUpdateArtifacts), and on failure already replaced
// files are restored from their backups.
bool applyStagedUpdate(const std::string& installDir,
                       const std::string& stagedRoot, std::string& error);

#ifdef _WIN32
// Strict UTF-8 -> UTF-16 conversion for Win32 paths (exePath
// is UTF-8 throughout the app). False on invalid UTF-8.
bool utf8ToWideString(const std::string& utf8, std::wstring& wide);
#endif

// Launches the (new) executable detached, so this process can exit.
bool relaunchExecutable(const std::string& exePath, std::string& error);

// a49: delete update leftovers once an update has clearly
// completed, i.e. at startup of the (new) version. Before
// a49 nothing ever removed them: every in-app update left
// its downloaded zip and staged tree under updates/, plus
// a "<name>.update-old" rollback copy of every replaced
// in-use file, forever. Only artifacts this app itself
// creates, by known naming pattern, are touched:
//   - "<anything>.update-old" / ".update-old2"..".update-old9"
//     and "<anything>.update-new" regular files anywhere
//     under installDir (except inside updates/ itself);
//   - under updates/: downloaded packages and staged trees
//     whose version is <= currentVersion (already applied
//     or superseded), and the updates/ folder itself when
//     it ends up empty.
// A staged update NEWER than the running version is a
// pending apply, not a leftover, and is kept, as is
// anything whose name does not match a known pattern.
// Symlinks are never followed or deleted. Returns the
// number of paths removed; removedOut (when given) lists
// them relative to installDir, for the log.
int cleanupUpdateArtifacts(const std::string& installDir,
                           const std::string& currentVersion,
                           std::vector<std::string>* removedOut =
                               nullptr);

// ---- manager ---------------------------------------------------------
enum class UpdateState {
    Disabled,         // update_repo not set: updater does nothing
    Idle,             // configured, not checked yet
    Checking,
    UpToDate,
    UpdateAvailable,  // newer release found, not downloaded
    Downloading,      // download / verify / extract in progress
    ReadyToApply,     // staged + verified, waiting for the button
    Applying,
    Error
};

// Whether the settings footer shows the "update
// available" notice for this state: a newer release is
// known (found / downloading / staged). Checking, up to
// date, disabled and error show nothing, so a failed
// startup check never leaves a stale notice. Pure.
bool updateNoticeVisible(UpdateState state);

struct UpdateStatus {
    UpdateState state = UpdateState::Disabled;
    std::string currentVersion;
    std::string latestVersion;  // tag of the found release
    std::string message;        // short ASCII line for the UI/log
    uint64_t downloadedBytes = 0;
    uint64_t totalBytes = 0;
    bool shaVerified = false;
    std::string stagedRoot;  // when ReadyToApply
};

class UpdateManager {
public:
    UpdateManager() = default;
    ~UpdateManager();
    UpdateManager(const UpdateManager&) = delete;
    UpdateManager& operator=(const UpdateManager&) = delete;

    // installDir is the folder containing the executable (staging
    // goes to installDir/updates/<tag>/).
    void init(const UpdateConfig& cfg, const std::string& currentVersion,
              const std::string& installDir);
    bool enabled() const { return enabled_; }
    UpdateStatus status() const;
    // Short ASCII lines for the settings UI.
    std::string statusLine() const;
    std::string buttonLabel() const;

    // Async actions (no-ops in states where they make no sense).
    void checkAsync();
    void downloadAsync();
    // The one dashboard button: CHECK -> DOWNLOAD -> APPLY+RESTART
    // depending on state. Returns true when the caller should now
    // apply + relaunch + exit (state was ReadyToApply and applying
    // succeeded); the staged tree has then been copied over the
    // install directory already.
    bool pressButton(std::string& error);

    // Synchronous check for the --check-update CLI.
    UpdateStatus checkSync();

private:
    void setStatus(UpdateState state, const std::string& message);
    void workerCheck();
    void workerDownload();
    void joinWorker();

    UpdateConfig cfg_;
    std::string currentVersion_;
    std::string installDir_;
    bool enabled_ = false;
    mutable std::mutex mutex_;
    UpdateStatus status_;
    ReleaseInfo release_;
    bool haveRelease_ = false;
    std::thread worker_;
};

}  // namespace muse_voice
