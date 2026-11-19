#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace roro {

struct StoredFile {
    std::string path;
    uint64_t bytes;
};

// What Storage Clean-up offers (see CONTEXT.md). Notes are deliberately absent.
struct CleanupCategory {
    const char* label;
    const char* folder;
};
inline const CleanupCategory kCleanupCategories[] = {
    {"IRC logs", "/irc"},
    {"Wi-Fi scan logs", "/wifi/scans"},
    {"Wi-Fi captures", "/captures/wifi"},
    {"LoRa captures", "/captures/lora"},
    {"GNSS tracks", "/gnss/tracks"},
};

enum class CleanupAge { OneMonth, ThreeMonths, SixMonths, OneYear, Everything };
inline const char* const kCleanupAgeLabels[] = {"Older than 1 month", "Older than 3 months", "Older than 6 months",
                                                "Older than 1 year", "Everything"};

// The files a clean-up would delete, and how much space that frees. Dates come from file names;
// undated files are only removed by Everything. `live`, when given, says which files are being
// written right now: those are left alone even if the age selects them, and counted (Q130).
struct CleanupPlan {
    using Live = std::function<bool(const std::string& path)>;

    std::vector<std::string> paths;
    uint64_t bytes = 0;
    size_t inUse = 0;  // selected by the age but being written right now: kept

    static CleanupPlan make(const std::vector<StoredFile>& files, CleanupAge age, int todayDay,
                            const Live& live = nullptr);

    // At Delete: `paths`, as the question named them, less those `live` says are being written
    // now. Never more than was confirmed.
    std::vector<std::string> stillFree(const Live& live) const;
};

std::string formatBytes(uint64_t bytes);

}  // namespace roro
