#include "mesh_passwords.h"

#include <vector>

namespace roro::mesh {

namespace {

std::vector<std::string> lines(const std::string& text) {
    std::vector<std::string> out;
    size_t start = 0;
    while (start < text.size()) {
        size_t end = text.find('\n', start);
        if (end == std::string::npos) end = text.size();
        if (end > start) out.push_back(text.substr(start, end - start));
        start = end + 1;
    }
    return out;
}

std::string join(const std::vector<std::string>& all) {
    std::string out;
    for (const std::string& l : all) out += l + "\n";
    return out;
}

}  // namespace

NodePasswords::NodePasswords(const std::string& text) {
    std::vector<std::string> kept;
    for (const std::string& l : lines(text))
        if (l.size() > 17 && l[16] == '\t' && l.size() - 17 <= kMaxPassword) kept.push_back(l);  // others dropped
    text_ = join(kept);
}

std::string NodePasswords::prefix(const PublicKey& key) { return key.hex(8); }

bool NodePasswords::find(const PublicKey& key, std::string& password) const {
    std::string p = prefix(key);
    for (const std::string& l : lines(text_))
        if (l.compare(0, 16, p) == 0) {
            password = l.substr(17);
            return true;
        }
    return false;
}

bool NodePasswords::has(const PublicKey& key) const {
    std::string unused;
    return find(key, unused);
}

bool NodePasswords::set(const PublicKey& key, const std::string& password) {
    if (password.empty() || password.size() > kMaxPassword || password.find('\n') != std::string::npos) return false;
    std::string p = prefix(key);
    std::vector<std::string> all;
    for (const std::string& l : lines(text_))
        if (l.compare(0, 16, p) != 0) all.push_back(l);
    if (all.size() >= kMaxNodes) return false;
    all.push_back(p + "\t" + password);
    text_ = join(all);
    return true;
}

void NodePasswords::forget(const PublicKey& key) {
    std::string p = prefix(key);
    std::vector<std::string> all;
    for (const std::string& l : lines(text_))
        if (l.compare(0, 16, p) != 0) all.push_back(l);
    text_ = join(all);
}

}  // namespace roro::mesh
