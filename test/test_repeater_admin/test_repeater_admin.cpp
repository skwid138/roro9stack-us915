#include <unity.h>

#include <cstring>
#include <string>

#include "repeater_admin_menu.h"
#include "repeater_answers.h"
#include "repeater_catalog.h"

using namespace roro;
using namespace roro::rpt;
using State = RepeaterAdminMenu::State;
using Request = RepeaterAdminMenu::Request;

namespace {

// This device's public key: 00 01 02 … 1f.
struct OwnKey {
    uint8_t bytes[32];
    OwnKey() {
        for (int i = 0; i < 32; i++) bytes[i] = static_cast<uint8_t>(i);
    }
    std::string hex() const { return toHex(bytes, 32); }
};
const OwnKey kOwn;
const std::string kOther(64, 'a');

// The catalogue entry whose set (or get) is exactly `text`.
const Command& entry(const char* text) {
    for (const Command& c : catalog())
        if ((c.set && std::string(c.set) == text) || (c.get && std::string(c.get) == text)) return c;
    TEST_FAIL_MESSAGE(text);
    return catalog()[0];
}

bool ok(const char* set, const std::string& value) { return check(entry(set), value, kOwn.hex()).empty(); }

int groupIndex(Group g) { return static_cast<int>(g); }

// Row i of the open group whose label is `label`.
int rowOf(const RepeaterAdminMenu& m, const char* label) {
    for (int i = 0; i < m.count(); i++)
        if (m.label(i) == label) return i;
    TEST_FAIL_MESSAGE(label);
    return -1;
}

// Answers every queued read with "> <value>", as a repeater would, prefix reflected.
void answerAll(RepeaterAdminMenu& m, const char* value = "1") {
    while (auto s = m.next()) {
        if (s->request != Request::None) {
            m.timeout();
            continue;
        }
        if (!s->expectsReply) continue;
        m.reply(s->text.substr(0, 3) + "> " + value);
    }
}

}  // namespace

void setUp() {}
void tearDown() {}

// The catalogue

void test_every_default_and_preset_passes_its_own_check() {
    for (const Command& c : catalog()) {
        if (c.def) {
            TEST_ASSERT_EQUAL_STRING_MESSAGE("", check(c, c.def).c_str(), c.label);
            TEST_ASSERT_TRUE_MESSAGE(build(c, c.def).size() <= kMaxCommand, c.label);
        }
        for (int i = 0; i < presetCount(c); i++)
            TEST_ASSERT_EQUAL_STRING_MESSAGE("", check(c, std::string(preset(c, i))).c_str(), c.label);
    }
}

void test_every_entry_is_complete() {
    int consoleOnly = 0;
    for (const Command& c : catalog()) {
        TEST_ASSERT_NOT_NULL(c.label);
        TEST_ASSERT_NOT_NULL_MESSAGE(c.help, c.label);
        TEST_ASSERT_TRUE_MESSAGE(c.get || c.set || c.kind == Kind::Line, c.label);
        TEST_ASSERT_TRUE_MESSAGE(c.group < Group::Count, c.label);
        if (c.danger == Danger::Confirm || c.danger == Danger::ConsoleOnly) TEST_ASSERT_NOT_NULL_MESSAGE(c.consequence, c.label);
        if (c.danger == Danger::ConsoleOnly) consoleOnly++;
        if (c.autoRead) TEST_ASSERT_NOT_NULL_MESSAGE(c.get, c.label);
        // A setting's value has a kind to check it by; an action has none.
        bool takes = c.set && std::string(c.set).find("{}") != std::string::npos;
        TEST_ASSERT_EQUAL_MESSAGE(takes, c.kind != Kind::None && c.kind != Kind::Line, c.label);
    }
    TEST_ASSERT_EQUAL(2, consoleOnly);  // start ota and region load (Q472)
}

void test_the_entries_per_group() {
    int n[static_cast<int>(Group::Count)] = {};
    for (const Command& c : catalog())
        if (c.danger != Danger::ConsoleOnly) n[static_cast<int>(c.group)]++;
    const int expected[] = {4, 3, 1, 1, 3, 8, 12, 5, 6, 4, 14, 11, 9, 1};
    TEST_ASSERT_EQUAL_INT_ARRAY(expected, n, static_cast<int>(Group::Count));
    TEST_ASSERT_EQUAL(84, static_cast<int>(catalog().size()));
}

void test_serial_and_board_commands_are_not_entries() {
    // Q476: these are sent from the Console only, as typed: no row runs them, none is checked or asked.
    const Command& console = catalog()[catalog().size() - 3];
    for (const char* typed : {"erase", "stats-core", "get acl", "log", "get prv.key", "get bridge.type", "get extra.sf",
                              "get pwrmgt.support", "get bootloader.ver", "gps guard on", "gps fence 500", "gps ref",
                              "set freq 869", "get radio.fem.rxgain", "set radio.fem.rxgain 1"}) {
        bool set = false;
        match(typed, nullptr, &set);
        TEST_ASSERT_FALSE_MESSAGE(set, typed);
        TEST_ASSERT_EQUAL_STRING_MESSAGE("", check(console, typed).c_str(), typed);
        TEST_ASSERT_EQUAL_STRING_MESSAGE("", danger(console, typed).c_str(), typed);
    }
}

void test_floats_as_the_repeater_parses_them() {
    TEST_ASSERT_TRUE(ok("set af {}", "0"));
    TEST_ASSERT_TRUE(ok("set af {}", "9"));
    TEST_ASSERT_TRUE(ok("set af {}", "1.5"));
    TEST_ASSERT_FALSE(ok("set af {}", "9.1"));
    TEST_ASSERT_FALSE(ok("set af {}", "-1"));
    TEST_ASSERT_FALSE(ok("set af {}", "1e1"));  // not a plain number: looksLikeANumber refuses it
    TEST_ASSERT_FALSE(ok("set af {}", "x"));
    TEST_ASSERT_FALSE(ok("set af {}", ""));
    TEST_ASSERT_FALSE(ok("set af {}", "1.2.3"));
    TEST_ASSERT_EQUAL_STRING("From 0 to 9", check(entry("set af {}"), "10").c_str());
    TEST_ASSERT_TRUE(ok("set dutycycle {}", "1"));
    TEST_ASSERT_FALSE(ok("set dutycycle {}", "0.5"));
    TEST_ASSERT_TRUE(ok("set txdelay {}", "2"));
    TEST_ASSERT_FALSE(ok("set txdelay {}", "2.01"));
    TEST_ASSERT_TRUE(ok("set rxdelay {}", "20"));
    TEST_ASSERT_FALSE(ok("set rxdelay {}", "21"));
    TEST_ASSERT_TRUE(ok("set lat {}", "-90"));
    TEST_ASSERT_FALSE(ok("set lon {}", "180.5"));
}

void test_whole_numbers_and_their_off() {
    TEST_ASSERT_TRUE(ok("set flood.advert.interval {}", "0"));  // off
    TEST_ASSERT_FALSE(ok("set flood.advert.interval {}", "2"));
    TEST_ASSERT_TRUE(ok("set flood.advert.interval {}", "3"));
    TEST_ASSERT_TRUE(ok("set flood.advert.interval {}", "168"));
    TEST_ASSERT_FALSE(ok("set flood.advert.interval {}", "169"));
    TEST_ASSERT_EQUAL_STRING("From 0, or 3 to 168 hours", check(entry("set flood.advert.interval {}"), "2").c_str());
    TEST_ASSERT_TRUE(ok("set advert.interval {}", "0"));
    TEST_ASSERT_FALSE(ok("set advert.interval {}", "59"));
    TEST_ASSERT_TRUE(ok("set advert.interval {}", "60"));
    TEST_ASSERT_FALSE(ok("set advert.interval {}", "241"));
    TEST_ASSERT_TRUE(ok("set flood.max.advert {}", "0"));
    TEST_ASSERT_TRUE(ok("set flood.max.advert {}", "64"));
    TEST_ASSERT_FALSE(ok("set flood.max.advert {}", "65"));
    TEST_ASSERT_FALSE(ok("set flood.max.advert {}", "300"));  // atoi into 8 bits would take it as 44
    TEST_ASSERT_TRUE(ok("set tx {}", "-9"));
    TEST_ASSERT_TRUE(ok("set tx {}", "30"));
    TEST_ASSERT_FALSE(ok("set tx {}", "31"));
    TEST_ASSERT_FALSE(ok("set tx {}", "20.5"));
    TEST_ASSERT_TRUE(ok("set tx {}", " 22 "));  // spaces around a number are dropped
    TEST_ASSERT_EQUAL_STRING("set tx 22", build(entry("set tx {}"), " 22 ").c_str());
    TEST_ASSERT_TRUE(ok("set path.hash.mode {}", "2"));
    TEST_ASSERT_FALSE(ok("set path.hash.mode {}", "3"));
    TEST_ASSERT_TRUE(ok("set agc.reset.interval {}", "1020"));
    TEST_ASSERT_FALSE(ok("set agc.reset.interval {}", "1021"));
}

void test_words() {
    TEST_ASSERT_TRUE(ok("set loop.detect {}", "strict"));
    TEST_ASSERT_EQUAL_STRING("One of: off, minimal, moderate, strict", check(entry("set loop.detect {}"), "loose").c_str());
    TEST_ASSERT_TRUE(ok("set repeat {}", "off"));
    TEST_ASSERT_EQUAL_STRING("on or off", check(entry("set repeat {}"), "maybe").c_str());
    TEST_ASSERT_TRUE(ok("set advert.loc {}", "share"));
    TEST_ASSERT_TRUE(ok("region list {}", "denied"));
    TEST_ASSERT_FALSE(ok("region list {}", "all"));
}

void test_text() {
    TEST_ASSERT_TRUE(ok("set name {}", "Hill top 2"));
    TEST_ASSERT_EQUAL_STRING("None of []\\:,?*", check(entry("set name {}"), "hill:top").c_str());
    TEST_ASSERT_FALSE(ok("set name {}", "a,b"));
    TEST_ASSERT_FALSE(ok("set name {}", ""));
    TEST_ASSERT_TRUE(ok("set name {}", std::string(31, 'n')));
    TEST_ASSERT_FALSE(ok("set name {}", std::string(32, 'n')));
    TEST_ASSERT_TRUE(ok("set name {}", "Éole"));  // UTF-8 is text
    TEST_ASSERT_FALSE(ok("set name {}", "bad\xff"));
    TEST_ASSERT_TRUE(ok("set owner.info {}", "Call|555 123"));
    TEST_ASSERT_TRUE(ok("set owner.info {}", ""));
    TEST_ASSERT_TRUE(ok("set owner.info {}", std::string(119, 'o')));
    TEST_ASSERT_FALSE(ok("set owner.info {}", std::string(120, 'o')));
    TEST_ASSERT_FALSE(ok("set owner.info {}", "two\nlines"));  // control characters: the repeater drops it
    TEST_ASSERT_TRUE(ok("password {}", std::string(15, 'p')));
    TEST_ASSERT_FALSE(ok("password {}", std::string(16, 'p')));
    TEST_ASSERT_FALSE(ok("password {}", ""));  // an empty admin password
    TEST_ASSERT_TRUE(ok("set guest.password {}", ""));
    TEST_ASSERT_TRUE(ok("sensor get {}", "temp"));
    TEST_ASSERT_EQUAL_STRING("No spaces", check(entry("sensor get {}"), "a b").c_str());
}

void test_durations() {
    for (const char* good : {"0", "300", "300s", "5m", "1h", "2d"}) TEST_ASSERT_TRUE_MESSAGE(ok("gps period {}", good), good);
    for (const char* bad : {"", "m", "5x", "-5", "5 m", "1.5h"}) TEST_ASSERT_FALSE_MESSAGE(ok("gps period {}", bad), bad);
    TEST_ASSERT_TRUE(ok("gps firstfix {}", "86400"));
    TEST_ASSERT_TRUE(ok("gps firstfix {}", "1d"));
    TEST_ASSERT_FALSE(ok("gps firstfix {}", "86401"));
    TEST_ASSERT_EQUAL_STRING("At most 1d", check(entry("gps firstfix {}"), "25h").c_str());
}

void test_radio_settings() {
    TEST_ASSERT_TRUE(ok("set radio {}", "869.618,62.5,8,8"));
    TEST_ASSERT_TRUE(ok("set radio {}", "150,7,5,5"));
    TEST_ASSERT_TRUE(ok("set radio {}", "2500,500,12,8"));
    TEST_ASSERT_EQUAL_STRING("Frequency: 150 to 2500 MHz", check(entry("set radio {}"), "100,62.5,8,8").c_str());
    TEST_ASSERT_EQUAL_STRING("Bandwidth: 7 to 500 kHz", check(entry("set radio {}"), "869,6.9,8,8").c_str());
    TEST_ASSERT_EQUAL_STRING("Spreading factor: 5 to 12", check(entry("set radio {}"), "869,62.5,13,8").c_str());
    TEST_ASSERT_EQUAL_STRING("Coding rate: 5 to 8", check(entry("set radio {}"), "869,62.5,8,4").c_str());
    TEST_ASSERT_FALSE(ok("set radio {}", "869.618,62.5,8"));
    TEST_ASSERT_FALSE(ok("set radio {}", "869.618,62.5,8,8,5"));
    TEST_ASSERT_TRUE(ok("tempradio {}", "869.618,62.5,8,8,15"));
    TEST_ASSERT_FALSE(ok("tempradio {}", "869.618,62.5,8,8,0"));
    TEST_ASSERT_FALSE(ok("tempradio {}", "869.618,62.5,8,8"));
}

void test_keys_and_hex() {
    TEST_ASSERT_TRUE(ok("neighbor.remove {}", "abcd1234"));
    TEST_ASSERT_FALSE(ok("neighbor.remove {}", "abc"));  // odd: fromHex refuses it
    TEST_ASSERT_FALSE(ok("neighbor.remove {}", "xyz0"));
    TEST_ASSERT_FALSE(ok("neighbor.remove {}", std::string(66, 'a')));
    TEST_ASSERT_TRUE(ok("set prv.key {}", std::string(128, 'f')));
    TEST_ASSERT_EQUAL_STRING("128 hex digits", check(entry("set prv.key {}"), std::string(126, 'f')).c_str());
    TEST_ASSERT_TRUE(ok("time {}", "1765280000"));
    TEST_ASSERT_FALSE(ok("time {}", "-1"));
    TEST_ASSERT_FALSE(ok("time {}", "4294967296"));
}

void test_region_names() {
    TEST_ASSERT_TRUE(ok("region put {}", "eu-west"));
    TEST_ASSERT_TRUE(ok("region put {}", "lyon eu-west"));  // a name, then its parent
    TEST_ASSERT_FALSE(ok("region put {}", "a b c"));
    TEST_ASSERT_FALSE(ok("region remove {}", "a b"));
    TEST_ASSERT_FALSE(ok("region put {}", "bad.name"));  // '.' isn't a name character
    TEST_ASSERT_TRUE(ok("region home {}", "*"));
    TEST_ASSERT_TRUE(ok("region default {}", "<null>"));
    TEST_ASSERT_FALSE(ok("region home {}", "<null>"));
    TEST_ASSERT_TRUE(ok("region allowf {}", "#paris"));
}

void test_setperm_and_the_own_key() {
    const std::string own = kOwn.hex();
    TEST_ASSERT_TRUE(ok("setperm {}", kOther + " 3"));
    TEST_ASSERT_TRUE(ok("setperm {}", kOther + " 1"));
    TEST_ASSERT_TRUE(ok("setperm {}", kOther + " 0"));
    TEST_ASSERT_TRUE(ok("setperm {}", "aaaaaaaaaaaa 0"));  // a prefix removes
    TEST_ASSERT_EQUAL_STRING("Giving rights needs the full key, 64 hex digits",
                             check(entry("setperm {}"), "aaaaaaaaaaaa 3").c_str());
    TEST_ASSERT_FALSE(ok("setperm {}", kOther));
    TEST_ASSERT_FALSE(ok("setperm {}", kOther + " 256"));
    // Q472: never this device's own key removed, nor made less than admin.
    TEST_ASSERT_EQUAL_STRING("Refused: this device would lock itself out", check(entry("setperm {}"), own + " 0", own).c_str());
    TEST_ASSERT_FALSE(ok("setperm {}", own.substr(0, 12) + " 0"));
    TEST_ASSERT_FALSE(ok("setperm {}", "000102030405 0"));
    TEST_ASSERT_FALSE(ok("setperm {}", "000102030405" + std::string(" 4")));  // role 0 too
    TEST_ASSERT_FALSE(ok("setperm {}", own + " 1"));
    TEST_ASSERT_TRUE(ok("setperm {}", own + " 3"));
    std::string upper = own;
    for (char& ch : upper) ch = static_cast<char>(toupper(ch));
    TEST_ASSERT_FALSE(ok("setperm {}", upper + " 0"));
}

void test_the_text_sent() {
    TEST_ASSERT_EQUAL_STRING("set flood.max.advert 8", build(entry("set flood.max.advert {}"), "8").c_str());
    TEST_ASSERT_EQUAL_STRING("advert", build(entry("advert"), "").c_str());
    TEST_ASSERT_EQUAL_STRING("ver", build(entry("ver"), "").c_str());
    TEST_ASSERT_EQUAL_STRING("set guest.password ", build(entry("set guest.password {}"), "").c_str());
    TEST_ASSERT_EQUAL_STRING(("setperm " + kOther + " 3").c_str(), build(entry("setperm {}"), kOther + " 3").c_str());
    const Command& console = catalog()[catalog().size() - 3];
    TEST_ASSERT_TRUE(console.kind == Kind::Line);
    TEST_ASSERT_EQUAL_STRING("get name", build(console, "  get name").c_str());  // spaces after the prefix aren't skipped
    TEST_ASSERT_EQUAL_STRING("Too short", check(console, "a").c_str());  // "xx|a" has no prefix to the repeater
    TEST_ASSERT_EQUAL_STRING("", check(console, "ver").c_str());
    TEST_ASSERT_EQUAL_STRING("", check(console, "something new").c_str());  // an older or newer command: sent
    TEST_ASSERT_EQUAL_STRING("From 0 to 9", check(console, "set af 10").c_str());  // a catalogue one is checked
    TEST_ASSERT_FALSE(check(console, std::string(158, 'v')).empty());
}

void test_replies() {
    Reply r = parseReply("> 1.0");
    TEST_ASSERT_TRUE(r.kind == Reply::Kind::Value);
    TEST_ASSERT_EQUAL_STRING("1.0", r.text.c_str());
    r = parseReply("> ");
    TEST_ASSERT_TRUE(r.kind == Reply::Kind::Value);
    TEST_ASSERT_EQUAL_STRING("", r.text.c_str());
    TEST_ASSERT_TRUE(parseReply("OK").kind == Reply::Kind::Done);
    TEST_ASSERT_TRUE(parseReply("OK - repeat is now OFF").kind == Reply::Kind::Done);
    r = parseReply("   logging on");
    TEST_ASSERT_TRUE(r.kind == Reply::Kind::Done);
    TEST_ASSERT_EQUAL_STRING("logging on", r.text.c_str());
    for (const char* e : {"Error, max 64", "ERROR: af must be 0-9", "Err - unknown region", "ERR: bad pubkey",
                          "(ERR: clock cannot go backwards)", "unknown config: foo 1", "??: foo", "Unknown command",
                          "Error: unsupported"})
        TEST_ASSERT_TRUE_MESSAGE(parseReply(e).kind == Reply::Kind::Error, e);
    std::string_view prefix, rest;
    TEST_ASSERT_TRUE(splitPrefix("a7|> 64", prefix, rest));
    TEST_ASSERT_EQUAL_STRING("a7", std::string(prefix).c_str());
    TEST_ASSERT_EQUAL_STRING("> 64", std::string(rest).c_str());
    TEST_ASSERT_TRUE(splitPrefix("a7|", prefix, rest));  // `region load`'s empty reply
    TEST_ASSERT_TRUE(rest.empty());
    TEST_ASSERT_FALSE(splitPrefix("OK - loaded 2 regions", prefix, rest));
}

void test_matching_a_typed_command() {
    std::string_view v;
    TEST_ASSERT_EQUAL_PTR(&entry("set flood.max.advert {}"), match("set flood.max.advert 8", &v));
    TEST_ASSERT_EQUAL_STRING("8", std::string(v).c_str());
    TEST_ASSERT_EQUAL_PTR(&entry("set flood.max {}"), match("set flood.max 8", &v));
    TEST_ASSERT_EQUAL_PTR(&entry("gps once"), match("gps once", &v));
    TEST_ASSERT_EQUAL_PTR(&entry("gps once -s"), match("gps once -s", &v));
    TEST_ASSERT_EQUAL_PTR(&entry("gps on"), match("gps on", &v));
    TEST_ASSERT_EQUAL_PTR(&entry("gps period {}"), match("gps period 5m", &v));
    TEST_ASSERT_EQUAL_STRING("5m", std::string(v).c_str());
    bool set = true;
    TEST_ASSERT_EQUAL_PTR(&entry("gps period {}"), match("gps period", &v, &set));
    TEST_ASSERT_FALSE(set);  // its read
    TEST_ASSERT_EQUAL_PTR(&entry("advert"), match("advertise", &v));  // the repeater matches by prefix
    TEST_ASSERT_EQUAL_PTR(&entry("advert.zerohop"), match("advert.zerohop", &v));
    TEST_ASSERT_EQUAL_PTR(&entry("poweroff"), match("shutdown", &v));
    TEST_ASSERT_EQUAL_PTR(&entry("set advert.loc {}"), match("gps advert share", &v));
    TEST_ASSERT_EQUAL_STRING("share", std::string(v).c_str());
    TEST_ASSERT_EQUAL_PTR(&entry("password {}"), match("  password s3cret", &v));
    TEST_ASSERT_EQUAL_STRING("s3cret", std::string(v).c_str());
    TEST_ASSERT_EQUAL_PTR(&entry("region load"), match("region load", &v));
    TEST_ASSERT_EQUAL_PTR(&entry("get guest.password"), match("get guest.password", &v));
    TEST_ASSERT_TRUE(v.empty());
    TEST_ASSERT_EQUAL_PTR(&entry("set radio.rxgain {}"), match("set radio.rxgain on", &v));
    TEST_ASSERT_EQUAL_PTR(&entry("set tx {}"), match("set tx 5", &v));
    TEST_ASSERT_EQUAL_PTR(&entry("set txdelay {}"), match("set txdelay 1", &v));
    TEST_ASSERT_NULL(match("hello"));
}

void test_danger() {
    TEST_ASSERT_EQUAL_STRING("The repeater stops forwarding every packet: it only listens.",
                             danger(entry("set repeat {}"), "off").c_str());
    TEST_ASSERT_EQUAL_STRING("", danger(entry("set repeat {}"), "on").c_str());
    TEST_ASSERT_FALSE(danger(entry("set tx {}"), "20").empty());
    TEST_ASSERT_FALSE(danger(entry("set radio {}"), "869.618,62.5,8,8").empty());
    TEST_ASSERT_FALSE(danger(entry("poweroff"), "").empty());
    TEST_ASSERT_FALSE(danger(entry("clkreboot"), "").empty());
    TEST_ASSERT_FALSE(danger(entry("password {}"), "x").empty());
    TEST_ASSERT_FALSE(danger(entry("set guest.password {}"), "").empty());
    TEST_ASSERT_FALSE(danger(entry("setperm {}"), kOther + " 3").empty());
    TEST_ASSERT_FALSE(danger(entry("set prv.key {}"), std::string(128, 'f')).empty());
    TEST_ASSERT_FALSE(danger(entry("tempradio {}"), "869.618,62.5,8,8,5").empty());
    TEST_ASSERT_EQUAL_STRING("", danger(entry("reboot"), "").c_str());
    TEST_ASSERT_EQUAL_STRING("", danger(entry("set advert.loc {}"), "share").c_str());  // privacy: said, not asked
    const Command& console = catalog()[catalog().size() - 3];
    TEST_ASSERT_FALSE(danger(console, "start ota").empty());
    TEST_ASSERT_FALSE(danger(console, "region load").empty());
    TEST_ASSERT_FALSE(danger(console, "set repeat off").empty());
    TEST_ASSERT_FALSE(danger(console, "shutdown").empty());
    TEST_ASSERT_EQUAL_STRING("", danger(console, "ver").c_str());
}

void test_masking() {
    TEST_ASSERT_EQUAL_STRING("password ****", maskCommand("password s3cret").c_str());
    TEST_ASSERT_EQUAL_STRING("ab|set guest.password ****", maskCommand("ab|set guest.password gpw").c_str());
    TEST_ASSERT_EQUAL_STRING("set ro.password ****", maskCommand("set ro.password ro").c_str());
    TEST_ASSERT_EQUAL_STRING("set prv.key ****", maskCommand("set prv.key " + std::string(128, 'f')).c_str());
    TEST_ASSERT_EQUAL_STRING("set ro.password", maskCommand("set ro.password").c_str());  // clears it: nothing secret
    TEST_ASSERT_EQUAL_STRING("set name Hill", maskCommand("set name Hill").c_str());
    TEST_ASSERT_EQUAL_STRING("ab|password now: ****", maskReply("password s3cret", "ab|password now: s3cret").c_str());
    TEST_ASSERT_EQUAL_STRING("password now: ****", maskReply({}, "password now: s3cret").c_str());  // a stray one too
    TEST_ASSERT_EQUAL_STRING("> ****", maskReply("get guest.password", "> gpw").c_str());
    TEST_ASSERT_EQUAL_STRING("c3|> ****", maskReply("c3|get ro.password", "c3|> ro").c_str());
    TEST_ASSERT_EQUAL_STRING("> ", maskReply("get guest.password", "> ").c_str());  // empty: it says so
    TEST_ASSERT_EQUAL_STRING("> Hill", maskReply("get name", "> Hill").c_str());
    TEST_ASSERT_EQUAL_STRING("Error, must differ from guest and ro passwords",
                             maskReply("password g", "Error, must differ from guest and ro passwords").c_str());
}

void test_help() {
    std::string h = help(entry("set flood.max.advert {}"));
    TEST_ASSERT_EQUAL_STRING(
        "set flood.max.advert <0..64>\nHop limit for the adverts it forwards.\nFrom 0 to 64 hops. Default: 8.\nSaved; applies at once.",
        h.c_str());
    h = help(entry("set repeat {}"));
    TEST_ASSERT_NOT_EQUAL(std::string::npos, h.find("set repeat on|off"));
    TEST_ASSERT_NOT_EQUAL(std::string::npos, h.find("Danger, asks first: The repeater stops forwarding"));
    TEST_ASSERT_NOT_EQUAL(std::string::npos, help(entry("set advert.loc {}")).find("Privacy"));
    TEST_ASSERT_NOT_EQUAL(std::string::npos, help(entry("set tx {}")).find("Default: set by its build."));
    TEST_ASSERT_NOT_EQUAL(std::string::npos, help(entry("set guest.password {}")).find("Default: empty."));
    TEST_ASSERT_NOT_EQUAL(std::string::npos, help(entry("reboot")).find("No reply comes back."));
    TEST_ASSERT_NOT_EQUAL(std::string::npos, help(entry("start ota")).find("only from the Console"));
    TEST_ASSERT_NOT_EQUAL(std::string::npos, help(entry("gps firstfix {}")).find("at most 1d"));
    for (const Command& c : catalog()) TEST_ASSERT_TRUE_MESSAGE(help(c).size() < 400, c.label);  // a popup, not a page
}

// The menu

void test_the_groups_are_listed_first() {
    RepeaterAdminMenu m(kOwn.bytes);
    TEST_ASSERT_FALSE(m.inGroup());
    TEST_ASSERT_EQUAL(14, m.count());
    TEST_ASSERT_EQUAL_STRING("Status", m.label(0).c_str());
    TEST_ASSERT_EQUAL_STRING("Name and passwords", m.label(8).c_str());
    TEST_ASSERT_EQUAL_STRING("Console", m.label(13).c_str());
    TEST_ASSERT_NULL(m.command(0));
    TEST_ASSERT_FALSE(m.next().has_value());  // nothing is read before a group opens
    TEST_ASSERT_TRUE(m.open(groupIndex(Group::Console)));
    TEST_ASSERT_EQUAL(1, m.count());  // start ota and region load aren't rows (Q472)
    TEST_ASSERT_EQUAL_STRING("Command", m.label(0).c_str());
    TEST_ASSERT_FALSE(m.open(0));
    TEST_ASSERT_TRUE(m.close());
    TEST_ASSERT_EQUAL(13, m.groupIndex());
    TEST_ASSERT_FALSE(m.close());
}

void test_a_group_reads_its_values_one_at_a_time() {
    RepeaterAdminMenu m(kOwn.bytes);
    TEST_ASSERT_TRUE(m.open(groupIndex(Group::Forwarding)));
    TEST_ASSERT_EQUAL_STRING("Forwarding", m.title().c_str());
    TEST_ASSERT_EQUAL(12, m.count());
    TEST_ASSERT_TRUE(m.state(0) == State::Reading);
    auto s = m.next();
    TEST_ASSERT_TRUE(s.has_value());
    TEST_ASSERT_TRUE(s->request == Request::None);
    TEST_ASSERT_EQUAL_STRING("00|get repeat", s->text.c_str());
    TEST_ASSERT_EQUAL_STRING("get repeat", s->shown.c_str());
    TEST_ASSERT_TRUE(m.busy());
    TEST_ASSERT_FALSE(m.next().has_value());  // Q470: one outstanding
    auto r = m.reply("00|> on");
    TEST_ASSERT_TRUE(r.matched);
    TEST_ASSERT_EQUAL_STRING("> on", r.text.c_str());
    TEST_ASSERT_EQUAL_STRING("on", m.value(0).c_str());
    TEST_ASSERT_TRUE(m.state(0) == State::Value);
    TEST_ASSERT_EQUAL(0, m.currentChoice(0));  // "Default: on"
    s = m.next();
    TEST_ASSERT_EQUAL_STRING("01|get flood.max", s->text.c_str());
    TEST_ASSERT_EQUAL_STRING("Flood hops", m.label(1).c_str());
    m.reply("01|> 32");
    TEST_ASSERT_EQUAL_STRING("32", m.value(1).c_str());
    TEST_ASSERT_EQUAL_STRING("32", m.choices(1)[static_cast<size_t>(m.currentChoice(1))].c_str());
    answerAll(m);
    // Kept for the session: opening again reads nothing; reread asks.
    m.close();
    m.open(groupIndex(Group::Forwarding));
    TEST_ASSERT_FALSE(m.next().has_value());
    m.reread();
    TEST_ASSERT_EQUAL_STRING("0c|get repeat", m.next()->text.c_str());
}

void test_prefixes_are_allocated_and_wrap() {
    RepeaterAdminMenu m(kOwn.bytes, 36 * 36 - 1);
    m.open(groupIndex(Group::Clock));
    auto s = m.next();
    TEST_ASSERT_EQUAL_STRING("zz|clock", s->text.c_str());
    m.reply("zz|12:00 - 9/12/2026 UTC");
    TEST_ASSERT_EQUAL_STRING("12:00 - 9/12/2026 UTC", m.value(0).c_str());  // a read without "> "
    m.close();
    m.open(groupIndex(Group::Status));
    m.next();  // the status request: no prefix
    m.timeout();
    TEST_ASSERT_EQUAL_STRING("00|ver", m.next()->text.c_str());
}

void test_a_stray_reply_changes_nothing() {
    RepeaterAdminMenu m(kOwn.bytes);
    m.open(groupIndex(Group::Forwarding));
    m.next();
    auto r = m.reply("q7|> 64");
    TEST_ASSERT_FALSE(r.matched);
    TEST_ASSERT_EQUAL_STRING("q7|> 64", r.text.c_str());
    r = m.reply("a message, no prefix");
    TEST_ASSERT_FALSE(r.matched);
    TEST_ASSERT_TRUE(m.busy());
    TEST_ASSERT_TRUE(m.state(0) == State::Reading);
    TEST_ASSERT_TRUE(m.reply("00|> on").matched);
}

void test_a_timeout_says_no_answer_and_a_late_reply_still_fills() {
    RepeaterAdminMenu m(kOwn.bytes);
    m.open(groupIndex(Group::Forwarding));
    m.next();
    m.timeout();
    TEST_ASSERT_TRUE(m.state(0) == State::NoAnswer);
    TEST_ASSERT_FALSE(m.busy());
    auto s = m.next();  // Q475: the next one, not the same again
    TEST_ASSERT_EQUAL_STRING("01|get flood.max", s->text.c_str());
    auto r = m.reply("00|> off");
    TEST_ASSERT_TRUE(r.matched);
    TEST_ASSERT_TRUE(r.late);
    TEST_ASSERT_EQUAL_STRING("off", m.value(0).c_str());
    TEST_ASSERT_TRUE(m.busy());  // flood.max is still out
    TEST_ASSERT_TRUE(m.state(1) == State::Reading);
    // Enter reads it again, with a new prefix.
    m.reply("01|> 64");
    m.timeout();  // nothing out: nothing happens
    TEST_ASSERT_EQUAL_STRING("", m.read(1).c_str());
    answerAll(m);
}

void test_choosing_a_preset_the_default_or_a_typed_value() {
    RepeaterAdminMenu m(kOwn.bytes);
    m.open(groupIndex(Group::Forwarding));
    answerAll(m, "8");
    int hops = rowOf(m, "Advert hops");
    std::vector<std::string> c = m.choices(hops);
    TEST_ASSERT_EQUAL(4, static_cast<int>(c.size()));
    TEST_ASSERT_EQUAL_STRING("Default: 8", c[0].c_str());
    TEST_ASSERT_EQUAL_STRING("4", c[1].c_str());
    TEST_ASSERT_EQUAL_STRING("16", c[2].c_str());
    TEST_ASSERT_EQUAL_STRING("Other...", c[3].c_str());
    TEST_ASSERT_EQUAL(0, m.currentChoice(hops));
    TEST_ASSERT_TRUE(m.isOther(hops, 3));
    auto o = m.choose(hops, 1);
    TEST_ASSERT_EQUAL_STRING("", o.why.c_str());
    TEST_ASSERT_EQUAL_STRING("set flood.max.advert 4", o.command.c_str());
    TEST_ASSERT_TRUE(m.state(hops) == State::Sending);
    auto s = m.next();
    TEST_ASSERT_TRUE(s->text.ends_with("|set flood.max.advert 4"));
    m.reply(s->text.substr(0, 3) + "OK");
    TEST_ASSERT_EQUAL_STRING("4", m.value(hops).c_str());
    TEST_ASSERT_EQUAL(1, m.currentChoice(hops));
    o = m.choose(hops, 0);
    TEST_ASSERT_EQUAL_STRING("set flood.max.advert 8", o.command.c_str());
    answerAll(m, "OK");
    TEST_ASSERT_EQUAL_STRING("8", m.value(hops).c_str());
    o = m.choose(hops, 3);
    TEST_ASSERT_TRUE(o.typeIn);
    TEST_ASSERT_TRUE(o.command.empty());
    TEST_ASSERT_FALSE(m.next().has_value());
    // Q469: a typed value out of range is refused on the device, never sent.
    o = m.setText(hops, "65");
    TEST_ASSERT_EQUAL_STRING("From 0 to 64 hops", o.why.c_str());
    TEST_ASSERT_FALSE(m.next().has_value());
    TEST_ASSERT_EQUAL_STRING("8", m.value(hops).c_str());
    o = m.setText(hops, "12");
    TEST_ASSERT_EQUAL_STRING("set flood.max.advert 12", o.command.c_str());
    s = m.next();
    m.reply(s->text.substr(0, 3) + "Error, max 64");
    TEST_ASSERT_TRUE(m.state(hops) == State::Error);
    TEST_ASSERT_EQUAL_STRING("Error, max 64", m.error(hops).c_str());
    TEST_ASSERT_EQUAL_STRING("8", m.value(hops).c_str());  // what it had stays
}

void test_a_change_goes_before_the_reads_waiting() {
    RepeaterAdminMenu m(kOwn.bytes);
    m.open(groupIndex(Group::Forwarding));
    m.next();  // get repeat out
    m.choose(rowOf(m, "Listen first (CAD)"), 1);
    m.reply("00|> on");
    TEST_ASSERT_EQUAL_STRING("01|set cad on", m.next()->text.c_str());
}

void test_actions() {
    RepeaterAdminMenu m(kOwn.bytes);
    m.open(groupIndex(Group::Adverts));
    answerAll(m);
    int now = rowOf(m, "Advert now");
    TEST_ASSERT_TRUE(m.choices(now).empty());
    auto o = m.run(now);
    TEST_ASSERT_EQUAL_STRING("advert", o.command.c_str());
    auto s = m.next();
    m.reply(s->text.substr(0, 3) + "OK - Advert sent");
    TEST_ASSERT_EQUAL_STRING("OK - Advert sent", m.value(now).c_str());
    // A restart: no reply to wait for.
    m.close();
    m.open(groupIndex(Group::Power));
    answerAll(m);
    s.reset();
    o = m.run(rowOf(m, "Restart"));
    TEST_ASSERT_EQUAL_STRING("reboot", o.command.c_str());
    s = m.next();
    TEST_ASSERT_TRUE(s->text.ends_with("|reboot"));
    TEST_ASSERT_FALSE(s->expectsReply);
    TEST_ASSERT_FALSE(m.busy());
    TEST_ASSERT_TRUE(m.state(rowOf(m, "Restart")) == State::Sent);
}

void test_danger_asks_first() {
    RepeaterAdminMenu m(kOwn.bytes);
    m.open(groupIndex(Group::Forwarding));
    answerAll(m, "on");
    int repeat = rowOf(m, "Repeat");
    std::vector<std::string> c = m.choices(repeat);
    TEST_ASSERT_EQUAL(2, static_cast<int>(c.size()));  // on is the default; on or off is the whole list
    TEST_ASSERT_EQUAL_STRING("off", c[1].c_str());
    TEST_ASSERT_EQUAL_STRING("The repeater stops forwarding every packet: it only listens.", m.danger(repeat, "off").c_str());
    auto o = m.choose(repeat, 1);
    TEST_ASSERT_EQUAL_STRING("The repeater stops forwarding every packet: it only listens.", o.confirm.c_str());
    TEST_ASSERT_TRUE(o.command.empty());
    TEST_ASSERT_FALSE(m.next().has_value());
    o = m.choose(repeat, 1, true);
    TEST_ASSERT_EQUAL_STRING("set repeat off", o.command.c_str());
    TEST_ASSERT_TRUE(m.next().has_value());
    m.timeout();
    o = m.choose(repeat, 0);  // on: nothing to ask
    TEST_ASSERT_EQUAL_STRING("set repeat on", o.command.c_str());
    // Poweroff, an action, asks too.
    m.close();
    m.open(groupIndex(Group::Power));
    TEST_ASSERT_FALSE(m.run(rowOf(m, "Switch off")).confirm.empty());
    TEST_ASSERT_EQUAL_STRING("poweroff", m.run(rowOf(m, "Switch off"), true).command.c_str());
}

void test_the_console() {
    RepeaterAdminMenu m(kOwn.bytes);
    m.open(groupIndex(Group::Console));
    TEST_ASSERT_TRUE(m.choices(0).empty());
    auto o = m.run(0);
    TEST_ASSERT_TRUE(o.typeIn);
    o = m.setText(0, "start ota");  // Q472: only here, and asked
    TEST_ASSERT_EQUAL_STRING(
        "It opens a Wi-Fi access point with no password: anyone in range can flash the repeater until it restarts.",
        o.confirm.c_str());
    TEST_ASSERT_FALSE(m.next().has_value());
    o = m.setText(0, "setperm " + kOwn.hex() + " 0", true);
    TEST_ASSERT_EQUAL_STRING("Refused: this device would lock itself out", o.why.c_str());
    o = m.setText(0, "set af 10");
    TEST_ASSERT_EQUAL_STRING("From 0 to 9", o.why.c_str());
    o = m.setText(0, "get af");
    TEST_ASSERT_EQUAL_STRING("get af", o.command.c_str());
    auto s = m.next();
    TEST_ASSERT_EQUAL_STRING("00|get af", s->text.c_str());
    auto r = m.reply("00|> 1.0");
    TEST_ASSERT_EQUAL(-1, r.entry);
    TEST_ASSERT_EQUAL_STRING("> 1.0", m.value(0).c_str());
    // The read typed fills its row too.
    m.close();
    m.open(groupIndex(Group::Forwarding));
    TEST_ASSERT_EQUAL_STRING("1.0", m.value(rowOf(m, "Airtime factor")).c_str());
    TEST_ASSERT_EQUAL(0, m.currentChoice(rowOf(m, "Airtime factor")));  // 1.0 is the default, 1
    answerAll(m);
    m.close();
    m.open(groupIndex(Group::Console));
    m.setText(0, "an older repeater's command");
    s = m.next();
    r = m.reply(s->text.substr(0, 3) + "Unknown command");  // Q476: shown as it comes
    TEST_ASSERT_TRUE(r.error);
    TEST_ASSERT_EQUAL_STRING("Unknown command", r.text.c_str());
    TEST_ASSERT_TRUE(m.state(0) == State::Error);
    // A password read in the Console is masked there and in its row (Q473).
    m.setText(0, "get guest.password");
    s = m.next();
    r = m.reply(s->text.substr(0, 3) + "> gpw");
    TEST_ASSERT_EQUAL_STRING("> ****", r.text.c_str());
    TEST_ASSERT_EQUAL_STRING("> ****", m.value(0).c_str());
    m.close();
    m.open(groupIndex(Group::Names));
    TEST_ASSERT_EQUAL_STRING("****", m.value(rowOf(m, "Guest password")).c_str());
}

void test_passwords_are_masked_and_the_new_one_kept() {
    RepeaterAdminMenu m(kOwn.bytes);
    m.open(groupIndex(Group::Names));
    auto s = m.next();
    TEST_ASSERT_EQUAL_STRING("00|get name", s->text.c_str());
    m.reply("00|> Hill");
    s = m.next();
    TEST_ASSERT_EQUAL_STRING("01|get guest.password", s->text.c_str());
    auto r = m.reply("01|> gpw");
    TEST_ASSERT_EQUAL_STRING("> ****", r.text.c_str());
    int guest = rowOf(m, "Guest password");
    TEST_ASSERT_EQUAL_STRING("****", m.value(guest).c_str());
    s = m.next();
    TEST_ASSERT_EQUAL_STRING("02|get ro.password", s->text.c_str());
    m.reply("02|> ");
    TEST_ASSERT_EQUAL_STRING("(empty)", m.value(rowOf(m, "Read-only password")).c_str());
    answerAll(m, "off");
    int admin = rowOf(m, "Admin password");
    auto o = m.setText(admin, "n3w");
    TEST_ASSERT_FALSE(o.confirm.empty());
    o = m.setText(admin, "n3w", true);
    TEST_ASSERT_EQUAL_STRING("password n3w", o.command.c_str());
    s = m.next();
    TEST_ASSERT_TRUE(s->text.ends_with("|password n3w"));  // sent as typed
    TEST_ASSERT_EQUAL_STRING("password ****", s->shown.c_str());  // written masked (Q473)
    TEST_ASSERT_FALSE(m.takeNewPassword().has_value());
    r = m.reply(s->text.substr(0, 3) + "password now: n3w");
    TEST_ASSERT_EQUAL_STRING("password now: ****", r.text.c_str());
    TEST_ASSERT_EQUAL_STRING("password now: ****", m.value(admin).c_str());
    auto pw = m.takeNewPassword();
    TEST_ASSERT_TRUE(pw.has_value());
    TEST_ASSERT_EQUAL_STRING("n3w", pw->c_str());
    TEST_ASSERT_FALSE(m.takeNewPassword().has_value());  // given once
    // Refused: no new password.
    m.setText(admin, "gpw", true);
    s = m.next();
    m.reply(s->text.substr(0, 3) + "Error, must differ from guest and ro passwords");
    TEST_ASSERT_FALSE(m.takeNewPassword().has_value());
    // A guest password changed: kept as ****, never as typed.
    m.setText(guest, "other", true);
    s = m.next();
    TEST_ASSERT_EQUAL_STRING("set guest.password ****", s->shown.c_str());
    m.reply(s->text.substr(0, 3) + "OK");
    TEST_ASSERT_EQUAL_STRING("****", m.value(guest).c_str());
    TEST_ASSERT_EQUAL(-1, m.currentChoice(guest));
}

void test_setperm_from_the_access_list() {
    RepeaterAdminMenu m(kOwn.bytes);
    m.open(groupIndex(Group::AccessList));
    TEST_ASSERT_TRUE(m.request() == Request::AccessList);
    TEST_ASSERT_TRUE(m.requestState() == State::Reading);
    auto s = m.next();
    TEST_ASSERT_TRUE(s->request == Request::AccessList);
    const uint8_t want[] = {0x05, 0x00, 0x00};
    TEST_ASSERT_EQUAL(3, static_cast<int>(s->bytes.size()));
    TEST_ASSERT_EQUAL_UINT8_ARRAY(want, s->bytes.data(), 3);
    TEST_ASSERT_FALSE(m.reply("00|OK").matched);  // a request isn't matched by text
    const uint8_t answer[] = {0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x03, 0xaa, 0xbb, 0xcc, 0xdd, 0xee, 0xff, 0x01,
                              0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
    TEST_ASSERT_TRUE(m.answer(answer, sizeof answer));
    TEST_ASSERT_TRUE(m.requestState() == State::Value);
    TEST_ASSERT_EQUAL(2, static_cast<int>(m.accessList()->size()));
    int perm = rowOf(m, "Set permissions");
    auto o = m.setText(perm, (*m.accessList())[0].key() + " 0", true);  // this device, by its prefix
    TEST_ASSERT_EQUAL_STRING("Refused: this device would lock itself out", o.why.c_str());
    o = m.setText(perm, (*m.accessList())[1].key() + " 0");
    TEST_ASSERT_FALSE(o.confirm.empty());
    o = m.setText(perm, (*m.accessList())[1].key() + " 0", true);
    TEST_ASSERT_EQUAL_STRING("setperm aabbccddeeff 0", o.command.c_str());
}

void test_the_status_page() {
    RepeaterAdminMenu m(kOwn.bytes);
    m.open(groupIndex(Group::Status));
    auto s = m.next();
    TEST_ASSERT_TRUE(s->request == Request::Status);
    TEST_ASSERT_TRUE(s->bytes.empty());  // MeshNode::requestStatus sends it
    TEST_ASSERT_FALSE(m.next().has_value());
    uint8_t stats[60] = {0x6e, 0x0f, 0x00, 0x00, 0x8c, 0xff, 0xb5, 0xff};
    TEST_ASSERT_TRUE(m.answer(stats, sizeof stats));
    TEST_ASSERT_EQUAL_STRING("3.95 V", m.stats()->battery().c_str());
    TEST_ASSERT_EQUAL_STRING("00|ver", m.next()->text.c_str());
    // A request with no answer.
    m.timeout();
    m.close();
    m.open(groupIndex(Group::Owner));
    s = m.next();
    TEST_ASSERT_TRUE(s->request == Request::Owner);
    m.timeout();
    TEST_ASSERT_TRUE(m.requestState() == State::NoAnswer);
    TEST_ASSERT_EQUAL_STRING("01|get owner.info", m.next()->text.c_str());
    m.refused("No real time yet");  // Q465: the mesh's reason
    TEST_ASSERT_TRUE(m.state(0) == State::Error);
    TEST_ASSERT_EQUAL_STRING("No real time yet", m.error(0).c_str());
    m.reread();
    TEST_ASSERT_TRUE(m.next()->request == Request::Owner);
    m.refused("No real time yet");
    TEST_ASSERT_TRUE(m.requestState() == State::Error);
    TEST_ASSERT_EQUAL_STRING("No real time yet", m.requestError().c_str());
}

void test_the_neighbours_page_and_its_next_page() {
    RepeaterAdminMenu m(kOwn.bytes);
    m.open(groupIndex(Group::Neighbours));
    auto s = m.next(0x04030201);
    TEST_ASSERT_TRUE(s->request == Request::Neighbours);
    const uint8_t want[] = {0x06, 0x00, 10, 0x00, 0x00, 0x00, 8, 0x01, 0x02, 0x03, 0x04};
    TEST_ASSERT_EQUAL(11, static_cast<int>(s->bytes.size()));
    TEST_ASSERT_EQUAL_UINT8_ARRAY(want, s->bytes.data(), 11);
    uint8_t a[4 + 13] = {12, 0, 1, 0, 0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77, 0x88, 0x3c, 0, 0, 0, 0xe4};
    TEST_ASSERT_TRUE(m.answer(a, sizeof a));
    TEST_ASSERT_EQUAL(12, m.neighbours()->total);
    TEST_ASSERT_EQUAL(1, static_cast<int>(m.neighbours()->list.size()));
    TEST_ASSERT_FALSE(m.next().has_value());  // the neighbour list isn't read by itself
    m.moreNeighbours();
    s = m.next(0);
    TEST_ASSERT_EQUAL(1, s->bytes[3]);  // from the second
    TEST_ASSERT_TRUE(m.answer(a, sizeof a));
    TEST_ASSERT_EQUAL(2, static_cast<int>(m.neighbours()->list.size()));
}

void test_region_load_sends_bare_lines_until_a_blank_one() {
    RepeaterAdminMenu m(kOwn.bytes);
    m.open(groupIndex(Group::Console));
    auto o = m.setText(0, "region load");
    TEST_ASSERT_FALSE(o.confirm.empty());
    m.setText(0, "region load", true);
    auto s = m.next();
    TEST_ASSERT_EQUAL_STRING("00|region load", s->text.c_str());
    TEST_ASSERT_TRUE(m.loadingRegions());
    TEST_ASSERT_TRUE(m.reply("00|").matched);
    // Nothing else goes meanwhile: it would be read as a region.
    m.close();
    m.open(groupIndex(Group::Forwarding));
    TEST_ASSERT_FALSE(m.next().has_value());
    TEST_ASSERT_FALSE(m.choose(rowOf(m, "Repeat"), 0).why.empty());
    m.close();
    m.open(groupIndex(Group::Console));
    m.setText(0, " eu F");
    s = m.next();
    TEST_ASSERT_EQUAL_STRING(" eu F", s->text.c_str());  // no prefix: the repeater would take it as a name
    TEST_ASSERT_FALSE(s->expectsReply);
    TEST_ASSERT_FALSE(m.busy());
    m.setText(0, "");
    s = m.next();
    TEST_ASSERT_EQUAL_STRING(" ", s->text.c_str());
    TEST_ASSERT_TRUE(s->expectsReply);
    TEST_ASSERT_FALSE(m.loadingRegions());
    auto r = m.reply("OK - loaded 1 regions");
    TEST_ASSERT_TRUE(r.matched);
    TEST_ASSERT_EQUAL_STRING("OK - loaded 1 regions", m.value(0).c_str());
    // The reads held back go now.
    m.close();
    m.open(groupIndex(Group::Forwarding));
    TEST_ASSERT_EQUAL_STRING("01|get repeat", m.next()->text.c_str());
}

void test_closing_drops_the_reads_waiting() {
    RepeaterAdminMenu m(kOwn.bytes);
    m.open(groupIndex(Group::Forwarding));
    m.next();
    m.choose(rowOf(m, "Listen first (CAD)"), 0);
    m.close();
    TEST_ASSERT_FALSE(m.next().has_value());  // get repeat still out
    m.reply("00|> on");
    TEST_ASSERT_EQUAL_STRING("01|set cad off", m.next()->text.c_str());  // the change still goes
    m.reply("01|OK");
    TEST_ASSERT_FALSE(m.next().has_value());
    m.open(groupIndex(Group::Forwarding));
    TEST_ASSERT_TRUE(m.state(0) == State::Value);
    TEST_ASSERT_TRUE(m.state(1) == State::Reading);  // read again, never having been
}

// Binary answers, byte by byte

void test_status_parsing() {
    uint8_t d[64] = {};
    const uint8_t head[] = {
        0x6e, 0x0f,              // 3950 mV
        0x02, 0x00,              // 2 queued
        0x8c, 0xff,              // -116 dBm
        0xb5, 0xff,              // -75 dBm
        0x10, 0x27, 0x00, 0x00,  // 10000 received
        0xe8, 0x03, 0x00, 0x00,  // 1000 sent
        0x58, 0x02, 0x00, 0x00,  // 600 s on air
        0x8d, 0x61, 0x01, 0x00,  // 90509 s up
        0x01, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00, 0x03, 0x00, 0x00, 0x00, 0x04, 0x00, 0x00, 0x00,
        0x03, 0x01,              // queue full, CAD timeout, a bad CLI text
        0xe3, 0xff,              // SNR -29/4
        0x05, 0x00, 0x06, 0x00,  // duplicates
        0x2c, 0x01, 0x00, 0x00,  // 300 s receiving
        0x07, 0x00, 0x00, 0x00,  // 7 receive errors
    };
    std::memcpy(d, head, sizeof head);
    Stats s;
    TEST_ASSERT_TRUE(parseStats(d, 60, s));  // 56 and the cipher's padding
    TEST_ASSERT_EQUAL(3950, s.battMilliVolts);
    TEST_ASSERT_EQUAL(2, s.txQueue);
    TEST_ASSERT_EQUAL(-116, s.noiseFloor);
    TEST_ASSERT_EQUAL(-75, s.lastRssi);
    TEST_ASSERT_EQUAL(10000, s.packetsRecv);
    TEST_ASSERT_EQUAL(1000, s.packetsSent);
    TEST_ASSERT_EQUAL(600, s.airTimeSecs);
    TEST_ASSERT_EQUAL(90509, s.upTimeSecs);
    TEST_ASSERT_EQUAL(1, s.sentFlood);
    TEST_ASSERT_EQUAL(2, s.sentDirect);
    TEST_ASSERT_EQUAL(3, s.recvFlood);
    TEST_ASSERT_EQUAL(4, s.recvDirect);
    TEST_ASSERT_EQUAL_HEX16(0x0103, s.errEvents);
    TEST_ASSERT_EQUAL(-29, s.lastSnrX4);
    TEST_ASSERT_EQUAL(5, s.directDups);
    TEST_ASSERT_EQUAL(6, s.floodDups);
    TEST_ASSERT_TRUE(s.hasRx);
    TEST_ASSERT_EQUAL(300, s.rxAirTimeSecs);
    TEST_ASSERT_EQUAL(7, s.recvErrors);
    TEST_ASSERT_EQUAL_STRING("3.95 V", s.battery().c_str());
    TEST_ASSERT_EQUAL_STRING("1d 01h", s.uptime().c_str());
    TEST_ASSERT_EQUAL_STRING("10m 00s (0.7%)", s.airtime().c_str());
    TEST_ASSERT_EQUAL_STRING("5m 00s", s.rxAirtime().c_str());
    TEST_ASSERT_EQUAL_STRING("-116 dBm", s.noise().c_str());
    TEST_ASSERT_EQUAL_STRING("-75 dBm", s.rssi().c_str());
    TEST_ASSERT_EQUAL_STRING("-7.25 dB", s.snr().c_str());
    TEST_ASSERT_EQUAL_STRING("queue full, CAD timeout, bad command text", s.errors().c_str());
    auto lines = s.lines();
    TEST_ASSERT_EQUAL(15, static_cast<int>(lines.size()));
    TEST_ASSERT_EQUAL_STRING("Battery", lines[0].first.c_str());
    TEST_ASSERT_EQUAL_STRING("Receive errors", lines[14].first.c_str());
    // An older repeater's 48 bytes: the last two fields aren't there.
    TEST_ASSERT_TRUE(parseStats(d, kOldStatsSize, s));
    TEST_ASSERT_FALSE(s.hasRx);
    TEST_ASSERT_EQUAL_STRING("", s.rxAirtime().c_str());
    TEST_ASSERT_EQUAL(13, static_cast<int>(s.lines().size()));
    TEST_ASSERT_FALSE(parseStats(d, kOldStatsSize - 1, s));
    // A room server's 52: its posts from offset 48.
    TEST_ASSERT_TRUE(parseStats(d, kRoomStatsSize, s, true));
    TEST_ASSERT_EQUAL(300, s.posted);
    TEST_ASSERT_EQUAL(0, s.postPushes);
    TEST_ASSERT_FALSE(s.hasRx);
    TEST_ASSERT_FALSE(parseStats(d, 50, s, true));
}

void test_neighbours_request_and_answer() {
    std::vector<uint8_t> q = neighboursRequest({.count = 14, .offset = 0x0102, .order = NeighbourOrder::Strongest,
                                                .prefixLength = 4},
                                               0xddccbbaa);
    const uint8_t want[] = {0x06, 0x00, 14, 0x02, 0x01, 2, 4, 0xaa, 0xbb, 0xcc, 0xdd};
    TEST_ASSERT_EQUAL(11, static_cast<int>(q.size()));
    TEST_ASSERT_EQUAL_UINT8_ARRAY(want, q.data(), 11);
    const uint8_t a[] = {
        0x03, 0x00,              // 3 known
        0x02, 0x00,              // 2 returned
        0xde, 0xad, 0xbe, 0xef,  // a prefix of 4
        0x2c, 0x01, 0x00, 0x00,  // heard 300 s ago
        0x28,                    // SNR 40/4
        0x01, 0x02, 0x03, 0x04,
        0x10, 0x0e, 0x00, 0x00,  // 3600 s
        0xf6,                    // SNR -10/4
        0, 0, 0, 0, 0, 0,        // the cipher's padding
    };
    Neighbours n;
    TEST_ASSERT_TRUE(parseNeighbours(a, sizeof a, 4, n));
    TEST_ASSERT_EQUAL(3, n.total);
    TEST_ASSERT_EQUAL(2, static_cast<int>(n.list.size()));
    TEST_ASSERT_EQUAL_STRING("deadbeef", n.list[0].key().c_str());
    TEST_ASSERT_EQUAL(300, n.list[0].heardSecsAgo);
    TEST_ASSERT_EQUAL_STRING("5m 00s ago", n.list[0].heard().c_str());
    TEST_ASSERT_EQUAL_STRING("10.00 dB", n.list[0].snr().c_str());
    TEST_ASSERT_EQUAL_STRING("01020304", n.list[1].key().c_str());
    TEST_ASSERT_EQUAL_STRING("1h 00m ago", n.list[1].heard().c_str());
    TEST_ASSERT_EQUAL_STRING("-2.50 dB", n.list[1].snr().c_str());
    TEST_ASSERT_FALSE(parseNeighbours(a, 21, 4, n));  // says 2, holds less
    TEST_ASSERT_FALSE(parseNeighbours(a, 3, 4, n));
    const uint8_t none[] = {0, 0, 0, 0};
    TEST_ASSERT_TRUE(parseNeighbours(none, 4, 8, n));
    TEST_ASSERT_TRUE(n.list.empty());
}

void test_access_list_request_and_answer() {
    std::vector<uint8_t> q = accessListRequest();
    const uint8_t want[] = {0x05, 0x00, 0x00};
    TEST_ASSERT_EQUAL_UINT8_ARRAY(want, q.data(), 3);
    const uint8_t a[] = {0x5a, 0x11, 0x22, 0x33, 0x44, 0x55, 0x03, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x01,
                         0x0a, 0x0b, 0x0c, 0x0d, 0x0e, 0x0f, 0x06, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
    std::vector<AccessEntry> acl;
    TEST_ASSERT_TRUE(parseAccessList(a, sizeof a, acl));
    TEST_ASSERT_EQUAL(3, static_cast<int>(acl.size()));
    TEST_ASSERT_EQUAL_STRING("5a1122334455", acl[0].key().c_str());
    TEST_ASSERT_EQUAL(3, acl[0].role());
    TEST_ASSERT_EQUAL_STRING("admin", acl[0].roleName());
    TEST_ASSERT_EQUAL_STRING("read-only", acl[1].roleName());
    TEST_ASSERT_EQUAL_STRING("read-write", acl[2].roleName());  // 0x06: the role is the low 2 bits
    TEST_ASSERT_TRUE(parseAccessList(a, 0, acl));
    TEST_ASSERT_TRUE(acl.empty());
}

void test_owner_request_and_answer() {
    TEST_ASSERT_EQUAL(1, static_cast<int>(ownerRequest().size()));
    TEST_ASSERT_EQUAL_HEX8(0x07, ownerRequest()[0]);
    const char text[] = "v1.19.0\nHill top\nAlice\n06 12 34 56 78\0\0\0\0";
    OwnerInfo o;
    TEST_ASSERT_TRUE(parseOwner(reinterpret_cast<const uint8_t*>(text), sizeof text - 1, o));
    TEST_ASSERT_EQUAL_STRING("v1.19.0", o.firmware.c_str());
    TEST_ASSERT_EQUAL_STRING("Hill top", o.name.c_str());
    TEST_ASSERT_EQUAL_STRING("Alice\n06 12 34 56 78", o.owner.c_str());  // its own lines kept
    const char empty[] = "v1.19.0\nHill top\n";
    TEST_ASSERT_TRUE(parseOwner(reinterpret_cast<const uint8_t*>(empty), sizeof empty - 1, o));
    TEST_ASSERT_EQUAL_STRING("", o.owner.c_str());
    const char bad[] = "garbage";
    TEST_ASSERT_FALSE(parseOwner(reinterpret_cast<const uint8_t*>(bad), sizeof bad - 1, o));
}

void test_display_helpers() {
    TEST_ASSERT_EQUAL_STRING("45s", formatDuration(45).c_str());
    TEST_ASSERT_EQUAL_STRING("12m 05s", formatDuration(725).c_str());
    TEST_ASSERT_EQUAL_STRING("5h 02m", formatDuration(18120).c_str());
    TEST_ASSERT_EQUAL_STRING("2d 03h", formatDuration(2 * 86400 + 3 * 3600 + 59).c_str());
    TEST_ASSERT_EQUAL_STRING("6.25 dB", formatSnr(25).c_str());
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_every_default_and_preset_passes_its_own_check);
    RUN_TEST(test_every_entry_is_complete);
    RUN_TEST(test_the_entries_per_group);
    RUN_TEST(test_serial_and_board_commands_are_not_entries);
    RUN_TEST(test_floats_as_the_repeater_parses_them);
    RUN_TEST(test_whole_numbers_and_their_off);
    RUN_TEST(test_words);
    RUN_TEST(test_text);
    RUN_TEST(test_durations);
    RUN_TEST(test_radio_settings);
    RUN_TEST(test_keys_and_hex);
    RUN_TEST(test_region_names);
    RUN_TEST(test_setperm_and_the_own_key);
    RUN_TEST(test_the_text_sent);
    RUN_TEST(test_replies);
    RUN_TEST(test_matching_a_typed_command);
    RUN_TEST(test_danger);
    RUN_TEST(test_masking);
    RUN_TEST(test_help);
    RUN_TEST(test_the_groups_are_listed_first);
    RUN_TEST(test_a_group_reads_its_values_one_at_a_time);
    RUN_TEST(test_prefixes_are_allocated_and_wrap);
    RUN_TEST(test_a_stray_reply_changes_nothing);
    RUN_TEST(test_a_timeout_says_no_answer_and_a_late_reply_still_fills);
    RUN_TEST(test_choosing_a_preset_the_default_or_a_typed_value);
    RUN_TEST(test_a_change_goes_before_the_reads_waiting);
    RUN_TEST(test_actions);
    RUN_TEST(test_danger_asks_first);
    RUN_TEST(test_the_console);
    RUN_TEST(test_passwords_are_masked_and_the_new_one_kept);
    RUN_TEST(test_setperm_from_the_access_list);
    RUN_TEST(test_the_status_page);
    RUN_TEST(test_the_neighbours_page_and_its_next_page);
    RUN_TEST(test_region_load_sends_bare_lines_until_a_blank_one);
    RUN_TEST(test_closing_drops_the_reads_waiting);
    RUN_TEST(test_status_parsing);
    RUN_TEST(test_neighbours_request_and_answer);
    RUN_TEST(test_access_list_request_and_answer);
    RUN_TEST(test_owner_request_and_answer);
    RUN_TEST(test_display_helpers);
    return UNITY_END();
}
