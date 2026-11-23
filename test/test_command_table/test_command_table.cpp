#include <unity.h>

#include <cstring>
#include <set>
#include <string>

#include "command_table.h"

using namespace roro::debug;

void setUp() {}
void tearDown() {}

static void ok(const char* line, Cmd cmd, const char* args) {
    ParsedCommand p = parseCommand(line);
    TEST_ASSERT_EQUAL_MESSAGE((int)ParsedCommand::Result::Ok, (int)p.result, line);
    TEST_ASSERT_EQUAL_MESSAGE((int)cmd, (int)p.spec->cmd, line);
    TEST_ASSERT_EQUAL_STRING_MESSAGE(args, p.args.c_str(), line);
}

void test_names_are_unique() {
    std::set<std::string> seen;
    for (size_t i = 0; i < kCommandCount; i++) TEST_ASSERT_TRUE_MESSAGE(seen.insert(kCommands[i].name).second, kCommands[i].name);
}

void test_the_longest_name_that_suits_wins() {
    ok("mesh send on", Cmd::MeshSendMode, "");
    ok("mesh send 0 hello there", Cmd::MeshSend, "0 hello there");
    ok("mesh send on hello", Cmd::MeshSend, "on hello");  // `mesh send on` takes nothing after it
    ok("log level 3", Cmd::LogLevel, "3");
    ok("log a line for the test log", Cmd::Log, "a line for the test log");
    ok("wifi dns always on", Cmd::WifiDnsAlways, "");
    ok("wifi dns 1.1.1.1 9.9.9.9", Cmd::WifiServers, "1.1.1.1 9.9.9.9");
    ok("crash abort", Cmd::CrashAbort, "");
    ok("crash", Cmd::Crash, "");
    ok("mesh key import 00ff", Cmd::MeshKeyImport, "00ff");
    ok("lora sweep on 863 870 100", Cmd::LoraSweep, "863 870 100");
    ok("coredump get", Cmd::RdbgOnly, "");
}

void test_words_and_spaces() {
    ok("  info  ", Cmd::Info, "");
    ok("ls", Cmd::Ls, "");
    ok("ls  /notes ", Cmd::Ls, "/notes");
    ok("wifi add My Net\tsecret", Cmd::WifiAdd, "My Net\tsecret");
    TEST_ASSERT_EQUAL((int)ParsedCommand::Result::Unknown, (int)parseCommand("pingx 1.1.1.1").result);  // whole words only
    TEST_ASSERT_EQUAL((int)ParsedCommand::Result::Unknown, (int)parseCommand("").result);
}

void test_what_is_said_when_it_isnt_a_command() {
    ParsedCommand p = parseCommand("frobnicate now");
    TEST_ASSERT_EQUAL((int)ParsedCommand::Result::Unknown, (int)p.result);
    TEST_ASSERT_EQUAL_STRING("unknown command `frobnicate`: `help` lists them", commandProblem(p, "frobnicate now").c_str());
    p = parseCommand("mesh key please");
    TEST_ASSERT_EQUAL((int)ParsedCommand::Result::NoArgsWanted, (int)p.result);
    TEST_ASSERT_EQUAL_STRING("mesh key: nothing goes after it (`help` shows each command's form)", commandProblem(p, "mesh key please").c_str());
    p = parseCommand("scp");
    TEST_ASSERT_EQUAL((int)ParsedCommand::Result::ArgsNeeded, (int)p.result);
    TEST_ASSERT_EQUAL_STRING("scp: what? (`help` shows each command's form)", commandProblem(p, "scp").c_str());
    TEST_ASSERT_EQUAL_STRING("", commandProblem(parseCommand("info"), "info").c_str());
}

// What Safe Mode ran before the table (ADR 0005): the same, `uname -a` and the `crash` and `coredump` words.
void test_safe_mode_is_what_it_was() {
    std::set<std::string> safe;
    for (size_t i = 0; i < kCommandCount; i++)
        if (kCommands[i].safeMode) safe.insert(kCommands[i].name);
    std::set<std::string> expected = {"help", "uname", "info", "tasks", "net", "reboot", "boot other", "log level", "crash",
                                      "crash abort", "crash wdt", "coredump get", "coredump erase", "wifi status", "wifi add", "debug"};
    TEST_ASSERT_TRUE(safe == expected);
}

// `help` names every command: as it is ("mesh dms"), or as a pair ("mesh rx on|off", "gnss track start|stop").
void test_help_names_every_command() {
    std::string help = kCommandHelp;
    for (size_t i = 0; i < kCommandCount; i++) {
        std::string name = kCommands[i].name;
        size_t space = name.rfind(' ');
        std::string stem = space == std::string::npos ? "" : name.substr(0, space + 1), last = name.substr(space + 1);
        bool pair = (last == "on" || last == "off") ? help.find(stem + "on|off") != std::string::npos
                  : (last == "start" || last == "stop") ? help.find(stem + "start|stop") != std::string::npos
                  : false;
        bool found = help.find(name) != std::string::npos || (!stem.empty() && pair);
        TEST_ASSERT_TRUE_MESSAGE(found, name.c_str());
    }
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_names_are_unique);
    RUN_TEST(test_the_longest_name_that_suits_wins);
    RUN_TEST(test_words_and_spaces);
    RUN_TEST(test_what_is_said_when_it_isnt_a_command);
    RUN_TEST(test_safe_mode_is_what_it_was);
    RUN_TEST(test_help_names_every_command);
    return UNITY_END();
}
