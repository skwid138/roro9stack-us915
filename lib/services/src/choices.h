#pragma once

namespace roro {

struct Choice {
    const char* label;
    const char* value;
};

// Timezones offered in Settings and the setup wizard (POSIX TZ strings).
inline const Choice kTimezones[] = {
    {"Brussels", "CET-1CEST,M3.5.0,M10.5.0/3"},  // also Paris, Amsterdam, Berlin...
    {"London", "GMT0BST,M3.5.0/1,M10.5.0"},
    {"Lisbon", "WET0WEST,M3.5.0/1,M10.5.0"},
    {"Helsinki", "EET-2EEST,M3.5.0/3,M10.5.0/4"},
    {"UTC", "UTC0"},
};

// Regions the radio may be used in (see Region in CONTEXT.md), in lora::regionAt()'s order (test_settings checks).
inline const Choice kRegions[] = {
    {"EU868 (Europe, 869.5 MHz)", "EU868"},
    {"US915 (USA, 910.5 MHz)", "US915"},
};

}  // namespace roro
