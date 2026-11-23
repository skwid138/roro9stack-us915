#pragma once

#include <cstdint>
#include <functional>
#include <mutex>
#include <string>
#include <vector>

namespace roro::files {

// The files being written right now, which can't be deleted, renamed or replaced (Q130), from every writer
// (architecture review, finding #8). A writer holds its file while writing; one whose files come and go by
// themselves (IRC's Log of the day) gives a rule. It used to be a list in main.cpp that each new writer had
// to be added to, and the Debug Console's `put`, Web Share's upload, scp and the note editor never were.
class InUse {
   public:
    // Held for as long as the file is written; released when it goes.
    class Hold {
       public:
        Hold() = default;
        Hold(Hold&& o) noexcept : owner_(o.owner_), id_(o.id_) { o.owner_ = nullptr; }
        Hold& operator=(Hold&& o) noexcept;
        Hold(const Hold&) = delete;
        Hold& operator=(const Hold&) = delete;
        ~Hold() { release(); }
        void release();
        explicit operator bool() const { return owner_ != nullptr; }

       private:
        friend class InUse;
        Hold(InUse* owner, uint32_t id) : owner_(owner), id_(id) {}
        InUse* owner_ = nullptr;
        uint32_t id_ = 0;
    };
    // The files in use that matter for `path`: it, or (a folder) those inside it.
    using Rule = std::function<std::vector<std::string>(const std::string& path, bool folder)>;

    Hold hold(const std::string& path);
    void addRule(Rule rule);
    std::vector<std::string> under(const std::string& path, bool folder) const;

   private:
    void drop(uint32_t id);
    struct Held {
        uint32_t id;
        std::string path;
    };
    mutable std::mutex lock_;  // writers on several tasks (storage, scp, the web server)
    std::vector<Held> held_;
    std::vector<Rule> rules_;
    uint32_t next_ = 1;
};

InUse& inUse();  // the card's

}  // namespace roro::files
