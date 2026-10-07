#pragma once

namespace roro {

constexpr const char* kProductName = "roro9stack";

// "v0.1.0", from `git describe` (scripts/version.py): used on the boot screen and in About.
// A function in one file, not a macro on every compiler command line: a new commit then recompiles
// that one file, and everything else comes from the build cache (issue #74).
const char* versionString();

}  // namespace roro
