#include "todo_list.h"

namespace roro::todo {

namespace {

std::vector<std::string> splitLines(const std::string& file) {
    std::vector<std::string> out;
    size_t at = 0;
    while (at <= file.size()) {
        size_t end = file.find('\n', at);
        if (end == std::string::npos) end = file.size();
        std::string line = file.substr(at, end - at);
        if (!line.empty() && line.back() == '\r') line.pop_back();
        out.push_back(line);
        if (end == file.size()) break;
        at = end + 1;
    }
    if (!out.empty() && out.back().empty() && !file.empty() && file.back() == '\n') out.pop_back();
    return out;
}

// An item: spaces, -, * or +, a space, [ ], [x] or [X], then its words. `box`: where the space or x is.
bool isItem(const std::string& line, size_t& box, size_t& words) {
    size_t i = line.find_first_not_of(' ');
    if (i == std::string::npos || i + 5 > line.size()) return false;
    if (line[i] != '-' && line[i] != '*' && line[i] != '+') return false;
    if (line[i + 1] != ' ' || line[i + 2] != '[' || line[i + 4] != ']') return false;
    char c = line[i + 3];
    if (c != ' ' && c != 'x' && c != 'X') return false;
    box = i + 3;
    words = i + 5;
    while (words < line.size() && line[words] == ' ') words++;
    return true;
}

std::string trimmed(const std::string& s) {
    size_t a = s.find_first_not_of(" \t"), b = s.find_last_not_of(" \t");
    return a == std::string::npos ? "" : s.substr(a, b - a + 1);
}

// Where line `index` starts and ends in the file (its newline not included).
bool lineSpan(const std::string& file, size_t index, size_t& start, size_t& end) {
    start = 0;
    for (size_t n = 0; n < index; n++) {
        size_t nl = file.find('\n', start);
        if (nl == std::string::npos) return false;
        start = nl + 1;
    }
    if (start > file.size()) return false;
    end = file.find('\n', start);
    if (end == std::string::npos) end = file.size();
    return true;
}

}  // namespace

std::string titleOf(const std::string& firstLine) {
    size_t at = 0;
    while (at < firstLine.size() && firstLine[at] == '#') at++;
    std::string t = trimmed(firstLine.substr(at));
    if (!t.empty() && t.back() == '\r') t.pop_back();
    return t;
}

List parse(const std::string& file) {
    List list;
    std::vector<std::string> lines = splitLines(file);
    if (lines.empty()) return list;
    list.title = titleOf(lines[0]);
    for (size_t i = 1; i < lines.size(); i++) {
        const std::string& l = lines[i];
        if (trimmed(l).empty()) continue;
        Line line;
        line.index = i;
        size_t box = 0, words = 0;
        if (isItem(l, box, words)) {
            line.kind = Kind::Item;
            line.checked = l[box] != ' ';
            line.text = l.substr(words);
            list.total++;
            if (line.checked) list.done++;
        } else if (l[0] == '#') {
            line.kind = Kind::Heading;
            line.text = titleOf(l);
        } else {
            line.text = l;
        }
        list.lines.push_back(line);
    }
    return list;
}

bool toggle(std::string& file, size_t index) {
    size_t start = 0, end = 0;
    if (index == 0 || !lineSpan(file, index, start, end)) return false;
    std::string line = file.substr(start, end - start);
    size_t box = 0, words = 0;
    if (!isItem(line, box, words)) return false;
    file[start + box] = line[box] == ' ' ? 'x' : ' ';
    return true;
}

size_t removeChecked(std::string& file) {
    std::string out;
    size_t removed = 0, at = 0, n = 0;
    while (at < file.size()) {
        size_t end = file.find('\n', at);
        size_t next = end == std::string::npos ? file.size() : end + 1;
        std::string line = file.substr(at, (end == std::string::npos ? file.size() : end) - at);
        if (!line.empty() && line.back() == '\r') line.pop_back();
        size_t box = 0, words = 0;
        if (n > 0 && isItem(line, box, words) && line[box] != ' ') removed++;
        else out.append(file, at, next - at);
        at = next;
        n++;
    }
    file = out;
    return removed;
}

Enter onEnter(const std::string& before, bool firstLine) {
    Enter e;
    size_t box = 0, words = 0;
    if (!firstLine && isItem(before, box, words) && words >= before.size()) {
        e.erase = static_cast<int>(before.size());  // an empty item: its mark goes, the line stays
        e.insert.clear();
        return e;
    }
    e.insert = std::string("\n") + kNewItem;
    return e;
}

}  // namespace roro::todo
