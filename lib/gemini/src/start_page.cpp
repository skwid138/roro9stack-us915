#include "start_page.h"

#include <algorithm>
#include <cstring>
#include <ctime>

namespace roro::gemini {

namespace {
const char* const kHeader = "# Gemini\nYour bookmarks and Saved Pages, then a few places to start.\n";
const char* const kDefaults =
    "## Start here\n"
    "=> gemini://geminiprotocol.net/ Project Gemini\n"
    "=> gemini://kennedy.gemi.dev/ Kennedy: search Geminispace\n"
    "=> gemini://skyjake.fi/~Cosmos/ Cosmos: what's new on Geminispace\n"
    "=> gemini://bbs.geminispace.org/ Bubble: a bulletin board\n";
constexpr size_t kMoreLine = 96;  // room kept for an "… and N more" line

std::string hostOf(const std::string& path) {
    std::string rel = path.substr(std::strlen(kSavedRoot) + 1);
    return rel.substr(0, rel.find('/'));
}

std::string linkTo(const SavedPage& p, const std::string& host) {
    std::string label = p.path.substr(std::strlen(kSavedRoot) + 1 + host.size() + 1);
    if (label.size() > 4 && label.compare(label.size() - 4, 4, ".gmi") == 0) label.resize(label.size() - 4);
    char day[24] = "";
    if (p.when > 1000000000) {
        time_t t = static_cast<time_t>(p.when);
        struct tm local;
        localtime_r(&t, &local);
        strftime(day, sizeof day, " (%d %b)", &local);
    }
    return "=> file://" + p.path + " " + label + day + "\n";
}
}  // namespace

std::string startPage(const std::string& bookmarks, bool card, std::vector<SavedPage>& saved, size_t unread, size_t room) {
    std::string doc = kHeader;
    size_t fixed = doc.size() + std::strlen(kDefaults) + 2 * kMoreLine;
    size_t limit = room > fixed ? room - std::strlen(kDefaults) - kMoreLine : doc.size() + kMoreLine;
    doc += "## Bookmarks\n";
    if (!card) {
        doc += "No SD card: bookmarks and Saved Pages live on it.\n";
    } else if (bookmarks.empty()) {
        doc += "None yet: b on a page adds it here.\n";
    } else {
        size_t left = 0;
        for (size_t at = 0; at < bookmarks.size();) {
            size_t end = bookmarks.find('\n', at);
            size_t next = end == std::string::npos ? bookmarks.size() : end + 1;
            if (!left && doc.size() + (next - at) + kMoreLine <= limit) doc.append(bookmarks, at, next - at);
            else left++;
            at = next;
        }
        if (left) doc += "… and " + std::to_string(left) + " more in /gemini/bookmarks.gmi\n";
    }
    if (!saved.empty() || unread) {
        // Capsules ordered by their newest Saved Page, pages newest first within each.
        std::stable_sort(saved.begin(), saved.end(), [](const SavedPage& a, const SavedPage& b) { return a.when > b.when; });
        doc += "## Saved pages\n";
        size_t shown = 0;
        bool full = false;  // once one doesn't fit, none after it: newest first stays true
        std::vector<std::string> hosts;
        for (const SavedPage& p : saved) {
            if (full) break;
            std::string host = hostOf(p.path);
            if (std::find(hosts.begin(), hosts.end(), host) != hosts.end()) continue;
            hosts.push_back(host);
            std::string part = "### " + host + "\n";
            size_t inHost = 0;
            for (const SavedPage& q : saved) {
                if (hostOf(q.path) != host) continue;
                std::string line = linkTo(q, host);
                if (doc.size() + part.size() + line.size() > limit) {
                    full = true;
                    break;
                }
                part += line;
                inHost++;
            }
            if (!inHost) break;  // full: the rest are counted below
            doc += part;
            shown += inHost;
        }
        size_t left = saved.size() - shown + unread;
        if (left) doc += "… and " + std::to_string(left) + " more: the Storage App shows " + kSavedRoot + "\n";
    }
    return doc + kDefaults;
}

}  // namespace roro::gemini
