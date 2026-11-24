#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "app.h"
#include "line_editor.h"
#include "list_model.h"
#include "notice.h"
#include "question.h"
#include "reminder_book.h"
#include "services/reminder_service.h"

namespace roro {

class StorageService;

// Reminders (CONTEXT.md): the list, upcoming soonest first and then the past ones, and a form for one: a
// name, a description, when (a picker: ; . change the value, , / move between day, month, year, hour and
// minute) and a repeat. The Reminder Service fires them, as Notifications.
class RemindersApp : public App {
   public:
    RemindersApp(ReminderService& reminders, StorageService& storage) : reminders_(reminders), storage_(storage) {}
    void onEnter() override;
    bool onKey(const KeyEvent& e) override;
    bool textEntryActive() const override { return view_ == View::Form && (field_ == Field::Name || field_ == Field::Description); }
    void update(uint32_t nowMs) override;
    void draw(Canvas& c) override;
    void help(std::vector<KeyHelp>& out) const override;
    const char* helpTitle() const override { return view_ == View::Form ? "Reminders: a reminder" : nullptr; }
    bool badge() const override { return reminders_.unseen(); }

   private:
    enum class View { List, Form };
    enum class Field { Name, Description, When, Repeat };
    enum class Part { Day, Month, Year, Hour, Minute };
    enum class Ask { Delete, ClearDone };
    static constexpr int kRows = 7;

    void refresh();
    bool onListKey(const KeyEvent& e);
    bool onFormKey(const KeyEvent& e);
    void openForm(const reminders::Reminder* r);
    void change(int step);
    void say(const std::string& text);
    void drawList(Canvas& c);
    void drawForm(Canvas& c);
    const reminders::Reminder* selected() const;

    ReminderService& reminders_;
    StorageService& storage_;
    View view_ = View::List;
    std::vector<uint32_t> order_;  // ids, as listed
    ListModel rows_{kRows};
    uint32_t revision_ = 0, lastDrawMs_ = 0;

    reminders::Reminder editing_;
    bool isNew_ = false;
    Field field_ = Field::Name;
    Part part_ = Part::Day;
    LineEditor name_{40}, description_{80};

    Question<Ask> ask_;
    Notice notice_;
};

}  // namespace roro
