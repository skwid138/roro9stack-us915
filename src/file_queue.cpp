#include "file_queue.h"

#include <algorithm>

#include "device.h"
#include "file_names.h"
#include "platform/card.h"
#include "platform/text.h"
#include "services/file_ops.h"
#include "services/storage_service.h"

namespace roro {

std::vector<std::string> FileQueue::expandGlob(const std::string& path, bool& more) {
    std::vector<std::string> out;
    std::string folder, pattern;
    more = false;
    if (!files::splitGlob(path, folder, pattern) || !d_.storageService->state().present) return out;
    d_.storageService->runAndWait([&]() {
        card::Walk w = card::forEachEntry(folder, 2000, [&](card::File& f) {
            if (files::globMatch(pattern, f.name())) out.push_back(files::joinPath(folder, f.name()));
            return out.size() <= kMaxGlob;
        });
        if (w.cut) more = true;
    });
    if (out.size() > kMaxGlob) more = true;
    std::sort(out.begin(), out.end());
    return out;
}

void FileQueue::queueStep() {
    if (queue_.empty() || consoleFileOp_) return;  // the one before is still running
    QueuedFileCommand next = std::move(queue_.front());
    queue_.pop_front();
    Console::As as(next.from);
    run(next.line.c_str());
}

void FileQueue::opsStep() {
    FileOps::Status s;
    if (!consoleFileOp_ || !d_.fileOps->finished(consoleFileTicket_, s)) return;
    consoleFileOp_ = false;
    Console::As as(fileOpFrom_);
    static const char* const kNames[] = {"", "ls", "du", "cp", "mv", "rm", "mkdir"};
    const char* name = kNames[static_cast<int>(s.op)];
    if (!s.error.empty()) console.printf("%s: error %s\n", name, s.error.c_str());
    else if (s.cancelled) console.printf("%s: cancelled\n", name);
    else if (s.op == FileOps::Op::Count) console.printf("du: %s, %u files, %u bytes\n", s.path.c_str(), (unsigned)s.files, (unsigned)s.bytes);
    else if (s.op == FileOps::Op::Copy) console.printf("cp: ok %u files, %u bytes in %.1f s\n", (unsigned)s.files, (unsigned)s.doneBytes, s.ms / 1000.0);
    else if (s.op == FileOps::Op::Delete) console.printf("rm: ok %u files in %.1f s\n", (unsigned)s.files, s.ms / 1000.0);
    else console.printf("%s: ok\n", name);
}

void FileQueue::run(const std::string& line) {
    int space = text::indexOf(line, ' ');
    std::string command = text::sub(line, 0, space).c_str(), rest = text::sub(line, space + 1).c_str();
    const std::string everything = rest;     // rm reads its own switches
    bool force = rest.rfind("-f ", 0) == 0;  // replace what's there
    if (force) rest = rest.substr(3);
    size_t split = rest.find('\t');  // two paths: a tab between them if either has a space
    if (split == std::string::npos) split = rest.find(' ');
    std::string a = rest.substr(0, split), b = split == std::string::npos ? "" : rest.substr(split + 1);
    std::string why;
    bool exists = false, folder = false;
    if (command == "cancel") {
        queue_.clear();  // and what a pattern had lined up
        return d_.fileOps->cancel();
    }
    // A pattern: the same command for each name it matches.
    files::RmArgs rmArgs = command == "rm" ? files::parseRm(everything) : files::RmArgs();
    const std::string globbed = command == "rm" ? rmArgs.path : command == "du" ? rest : command == "cp" || command == "mv" ? a : "";
    if (files::hasGlob(globbed) && d_.storageService->state().present) {
        bool more = false, intoExists = false;
        std::string folder, pattern;
        std::vector<std::string> paths = expandGlob(globbed, more);
        if (!files::splitGlob(globbed, folder, pattern)) why = "a pattern goes in the last part of a path: /notes/*.txt";
        else if (more) why = "more than 64 match: a narrower pattern, please";
        else if (paths.empty()) why = "nothing matches";
        else if ((command == "cp" || command == "mv") && (b.empty() || !d_.fileOps->isFolder(b, intoExists) || !intoExists)) why = "several files go into a folder that exists";
        if (!why.empty()) return (void)console.printf("%s: error %s\n", command.c_str(), why.c_str());
        console.printf("%s: %u match %s\n", command.c_str(), (unsigned)paths.size(), globbed.c_str());
        Console::Origin from = console.origin();
        for (auto& p : paths) {
            std::string one = command == "rm" ? std::string("rm ") + (rmArgs.recursive ? "-r " : "") + p
                              : command == "du" ? "du " + p
                              : command + (force ? " -f " : " ") + p + "\t" + b;  // a tab between two paths: either may hold a space
            queue_.push_back({one, from});
        }
        return;
    }
    if (!d_.storageService->state().present) why = "no SD card";
    else if (command == "du") why = d_.fileOps->count(rest);
    else if (command == "mkdir") why = d_.fileOps->makeFolder(rest);
    else if (command == "rm") {  // as Unix has it: a folder needs -r. The questions are the Shell's (-f is its)
        files::RmArgs args = files::parseRm(everything);
        folder = d_.fileOps->isFolder(args.path, exists);
        if (args.path.empty()) why = "rm [-r] [-f] <path>";
        else if (!exists) why = "It isn't there";
        else if (folder && !args.recursive) why = "It's a folder: rm -r removes it and what's in it";
        else why = d_.fileOps->remove(args.path, folder);
    } else if (b.empty()) why = "two paths, please";
    else {
        folder = d_.fileOps->isFolder(a, exists);
        bool intoExists = false;
        bool into = d_.fileOps->isFolder(b, intoExists);  // `cp a /folder` keeps the name
        if (!exists) why = "It isn't there";
        else if (command == "cp") why = into ? d_.fileOps->copy(a, folder, b, files::baseName(a), force) : d_.fileOps->copy(a, folder, files::parentOf(b), files::baseName(b), force);
        else why = d_.fileOps->move(a, folder, into ? files::joinPath(b, files::baseName(a)) : b, force);
    }
    if (!why.empty()) return (void)console.printf("%s: error %s\n", command.c_str(), why.c_str());
    consoleFileOp_ = true;
    consoleFileTicket_ = d_.fileOps->ticket();
    fileOpFrom_ = console.origin();
}

}  // namespace roro
