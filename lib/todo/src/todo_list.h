#pragma once

#include <cstddef>
#include <string>
#include <vector>

namespace roro::todo {

// A ToDo list (CONTEXT.md): a Markdown task list in /todo, its first line the title, then an item a line.
//   # Groceries
//   - [ ] milk
//   - [x] bread
// Lines that aren't items (`## Fruit`, plain text) are kept and shown, with nothing to check.
enum class Kind { Item, Heading, Text };

struct Line {
    Kind kind = Kind::Text;
    bool checked = false;
    std::string text;  // an item's or a heading's words, without their marks
    size_t index = 0;  // its line in the file (the title is 0)
};

struct List {
    std::string title;
    std::vector<Line> lines;  // after the title, empty lines left out
    int done = 0, total = 0;
};

List parse(const std::string& file);

// The title alone, from the first line of a file: without its #s.
std::string titleOf(const std::string& firstLine);

// Checks or unchecks the item on that line of the file: only its box changes. False: not an item.
bool toggle(std::string& file, size_t lineIndex);

// Takes the checked items out of the file; how many went.
size_t removeChecked(std::string& file);

// The editor's list rule: what Enter does, given the text before the cursor on its line. After the title
// and after any line, a new item; on an item still empty, its mark goes instead (to end the list there).
struct Enter {
    int erase = 0;             // characters to delete before the cursor first
    std::string insert = "\n";
};
Enter onEnter(const std::string& beforeCursor, bool firstLine);

constexpr const char* kNewItem = "- [ ] ";

}  // namespace roro::todo
