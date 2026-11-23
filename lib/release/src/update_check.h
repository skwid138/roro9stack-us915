#pragma once

#include <cstdint>
#include <string>

#include "release_info.h"
#include "version_compare.h"

namespace roro::release {

// Where the project's releases are (Q164). A fork changes these, and its own signing key.
constexpr const char* kGiteaHost = "git.twis.la";
constexpr const char* kGiteaRepo = "twisla/roro9stack";

inline bool versionNewer(const std::string& a, const std::string& b) { return versionOlder(b, a); }

// Is `tag` the version running? Exactly: a build after a release (v0.30.0-12-gabc1234) isn't that release,
// and going back to it from one is an install like any other (architecture review #3: the Firmware page
// had two answers).
inline bool isRunning(const std::string& tag, const std::string& running) { return tag == running; }

// Is `release` a newer one than what runs?
inline bool isNewer(const Release& release, const std::string& running) {
    return release.usable() && versionNewer(release.tag, running);
}

// Should the background check say so (Q166, Q168)? Not for a version that failed on this device
// before (it rolled back), and not twice for the same one.
inline bool shouldAnnounce(const Release& latest, const std::string& running, const std::string& failed, const std::string& announced) {
    return isNewer(latest, running) && latest.tag != failed && latest.tag != announced;
}

// Should the background check offer to install it by itself (issue #52)? Any newer release, each
// day it is still the newest; never a version that rolled back on this device.
inline bool shouldInstall(const Release& latest, const std::string& running, const std::string& failed) {
    return isNewer(latest, running) && latest.tag != failed;
}

// Should the daily check run (Q165)? Once a calendar day (`today`, `lastDay`: days since 1970). And once
// more after a restart, while what the last one found (`found`) is still newer than what runs and didn't
// roll back here: its notice, or its offer to install by itself, was in memory only, and a restart the
// same day lost it (the owner, 2026-11-23). `checkedThisBoot`: that once is done.
inline bool dailyCheckDue(int32_t today, int32_t lastDay, const std::string& found, const std::string& running,
                          const std::string& failed, bool checkedThisBoot) {
    if (today != lastDay) return true;
    return !checkedThisBoot && !found.empty() && versionNewer(found, running) && found != failed;
}

// Is `url` a download this device takes from the project's server, for this repository? Whatever
// the API says, the device only fetches from where it asked (a redirected or rewritten answer
// can't send it elsewhere).
bool trustedAssetUrl(const std::string& url, const std::string& host = kGiteaHost, const std::string& repo = kGiteaRepo);

}  // namespace roro::release
