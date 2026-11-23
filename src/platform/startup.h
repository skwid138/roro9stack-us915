#pragma once

namespace roro {

// From setup(): the task watchdog also watches the main loop, which then resets it on every pass
// (Arduino's enableLoopWDT()). A loop stuck for its timeout panics and leaves a core dump.
void enableLoopWatchdog();

}  // namespace roro
