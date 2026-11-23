#pragma once

#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "dialog_model.h"
#include "key_event.h"

namespace roro {

// A question on the screen and what it is about, held together (architecture review, finding #4): opened,
// answered and closed as one, so a "what was asked" can't outlive its dialog and change what the next
// question does. `What` says which question it is (an App's enum; the default for an App with one).
//
// The first button is the safe one: selected first, and what Back means too. An Answer tells them apart
// all the same (`cancelled`), for a question where backing out mustn't act like the first button.
enum class Asked { It };

template <typename What = Asked>
class Question {
   public:
    struct Answer {
        What what;
        int button;      // the button chosen; the first (0) when cancelled
        bool cancelled;  // Back
        bool chose(int b) const { return !cancelled && button == b; }
        bool confirmed() const { return chose(1); }  // the action, after the safe first button
    };

    void ask(What what, std::vector<std::string> buttons) {
        what_ = what;
        dialog_.emplace(std::move(buttons));
    }
    void close() { dialog_.reset(); }
    bool open() const { return dialog_.has_value(); }
    bool isAbout(What what) const { return open() && what_ == what; }
    What what() const { return what_; }
    const DialogModel& dialog() const { return *dialog_; }  // to draw it: only while open()

    // Every key goes to the open question. Its answer, once given, closes it: take it with answer().
    bool onKey(const KeyEvent& e) {
        if (!dialog_) return false;
        dialog_->onKey(e);
        int r = dialog_->result();
        if (r != DialogModel::kPending) {
            answer_ = Answer{what_, r == DialogModel::kCancelled ? 0 : r, r == DialogModel::kCancelled};
            dialog_.reset();
        }
        return true;
    }
    // The answer given since the last call, once.
    std::optional<Answer> answer() { return std::exchange(answer_, std::nullopt); }

   private:
    std::optional<DialogModel> dialog_;
    What what_{};
    std::optional<Answer> answer_;
};

}  // namespace roro
