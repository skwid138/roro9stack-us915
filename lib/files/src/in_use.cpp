#include "in_use.h"

#include "file_names.h"

namespace roro::files {

InUse::Hold& InUse::Hold::operator=(Hold&& o) noexcept {
    if (this != &o) {
        release();
        owner_ = o.owner_;
        id_ = o.id_;
        o.owner_ = nullptr;
    }
    return *this;
}

void InUse::Hold::release() {
    if (owner_) owner_->drop(id_);
    owner_ = nullptr;
}

InUse::Hold InUse::hold(const std::string& path) {
    std::lock_guard<std::mutex> g(lock_);
    uint32_t id = next_++;
    held_.push_back({id, path});
    return Hold(this, id);
}

void InUse::drop(uint32_t id) {
    std::lock_guard<std::mutex> g(lock_);
    for (auto i = held_.begin(); i != held_.end(); ++i)
        if (i->id == id) {
            held_.erase(i);
            return;
        }
}

void InUse::addRule(Rule rule) {
    std::lock_guard<std::mutex> g(lock_);
    rules_.push_back(std::move(rule));
}

std::vector<std::string> InUse::under(const std::string& path, bool folder) const {
    std::vector<std::string> out;
    std::vector<Rule> rules;
    {
        std::lock_guard<std::mutex> g(lock_);
        for (const Held& h : held_)
            if (h.path == path || (folder && isInside(h.path, path))) out.push_back(h.path);
        rules = rules_;
    }
    for (const Rule& r : rules)  // outside the lock: a rule may ask a Service
        for (std::string& p : r(path, folder)) out.push_back(std::move(p));
    return out;
}

InUse& inUse() {
    static InUse registry;
    return registry;
}

}  // namespace roro::files
