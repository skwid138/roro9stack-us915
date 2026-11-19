#include "cleanup_plan.h"

#include <cstdio>

#include "storage_paths.h"

namespace roro {

namespace {
int maxAgeDays(CleanupAge age) {
    switch (age) {
        case CleanupAge::OneMonth: return 30;
        case CleanupAge::ThreeMonths: return 91;
        case CleanupAge::SixMonths: return 182;
        case CleanupAge::OneYear: return 365;
        default: return -1;
    }
}
}  // namespace

CleanupPlan CleanupPlan::make(const std::vector<StoredFile>& files, CleanupAge age, int todayDay, const Live& live) {
    CleanupPlan plan;
    for (auto& f : files) {
        if (f.path.rfind("/notes", 0) == 0) continue;  // Notes are never cleaned up
        bool selected = age == CleanupAge::Everything;
        if (!selected) {
            size_t slash = f.path.find_last_of('/');
            int day = storage::fileDay(slash == std::string::npos ? f.path : f.path.substr(slash + 1));
            selected = day >= 0 && todayDay - day > maxAgeDays(age);
        }
        if (selected && live && live(f.path)) {
            plan.inUse++;  // a Track or Capture being recorded, today's IRC Log
        } else if (selected) {
            plan.paths.push_back(f.path);
            plan.bytes += f.bytes;
        }
    }
    return plan;
}

std::vector<std::string> CleanupPlan::stillFree(const Live& live) const {
    std::vector<std::string> out;
    for (auto& path : paths)
        if (!live || !live(path)) out.push_back(path);
    return out;
}

std::string formatBytes(uint64_t bytes) {
    const char* units[] = {"B", "KB", "MB", "GB"};
    double v = static_cast<double>(bytes);
    int u = 0;
    while (v >= 1024 && u < 3) {
        v /= 1024;
        u++;
    }
    char buf[16];
    if (u == 0 || v >= 10) std::snprintf(buf, sizeof(buf), "%.0f %s", v, units[u]);
    else std::snprintf(buf, sizeof(buf), "%.1f %s", v, units[u]);
    return buf;
}

}  // namespace roro
