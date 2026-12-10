// MeshCore's companion protocol (lib/companion, M6 step 2): frames as upstream's companion firmware
// makes and reads them at our pin (lib/companion/PROTOCOL.md), on the device's own node (Q320-Q327).
#include <unity.h>

#include <cstdint>

#include <Utils.h>

#include <algorithm>
#include <cstring>
#include <string>
#include <vector>

#include "companion.h"

using namespace roro::companion;

void setUp() {}
void tearDown() {}

namespace {

using Bytes = std::vector<uint8_t>;

Bytes hex(const char* s) {
    Bytes out;
    auto nib = [](char c) { return c <= '9' ? c - '0' : (c | 0x20) - 'a' + 10; };
    for (; *s; ++s) {
        if (*s == ' ' || *s == '\n') continue;
        out.push_back(static_cast<uint8_t>(nib(s[0]) << 4 | nib(s[1])));
        ++s;
    }
    return out;
}

void keyOf(PublicKey& key, uint8_t seed) {
    for (int i = 0; i < 32; ++i) key.bytes[i] = static_cast<uint8_t>(seed + i);
}

struct FakeDevice : Device {
    Self me;
    std::vector<Contact> nodes;
    ChannelSlot slots[kMaxChannels];
    uint32_t now = 1763000000;
    Err sendErr = Err::None, timeErr = Err::None, advertErr = Err::None;
    std::vector<std::string> directs, channelPosts;
    std::vector<uint32_t> times;
    std::vector<bool> adverts;
    uint32_t nextId = 7;

    FakeDevice() {
        me.name = "roro";
        keyOf(me.key, 0x40);
        me.freqKhz = 869618;
        me.bwHz = 62500;
        me.sf = 8;
        me.cr = 8;
        slots[0].name = "Public";
        memcpy(slots[0].secret, hex("8b3387e9c5cdea6ac9e5edbaa115cd72").data(), 16);
    }
    Self self() override { return me; }
    About about() override { return {"v0.28.0", "13 Nov 2026", "M5Stack Cardputer ADV"}; }
    // Its table: the nodes in order, with an empty place where `gap` says (as upstream's can have one).
    size_t gap = SIZE_MAX;
    size_t contactCount() override { return nodes.size(); }
    size_t contactSlots() override { return nodes.size() + (gap <= nodes.size() ? 1 : 0); }
    bool contactAt(size_t slot, Contact& out) override {
        if (slot == gap) return false;
        size_t i = gap < slot ? slot - 1 : slot;
        if (i >= nodes.size()) return false;
        out = nodes[i];
        return true;
    }
    bool contactByKey(const PublicKey& key, Contact& out) override {
        for (auto& n : nodes)
            if (n.key == key) return out = n, true;
        return false;
    }
    Err setFavourite(const PublicKey& key, bool on) override {
        for (auto& n : nodes)
            if (n.key == key) return n.flags = on ? 1 : 0, Err::None;
        return Err::NotFound;
    }
    std::vector<std::string> logins;  // the passwords given
    std::vector<PublicKey> in;  // nodes logged in to
    Err loginErr = Err::None;  // BadState: no real time yet (Q465)
    Err login(const PublicKey& key, const std::string& password, Sending& out) override {
        for (auto& n : nodes)
            if (n.key == key) {
                if (loginErr != Err::None) return loginErr;
                logins.push_back(password);
                out.flood = true;
                out.timeoutMs = 9000;
                in.push_back(key);
                return Err::None;
            }
        return Err::NotFound;
    }
    bool loggedIn(const PublicKey& key) override {
        for (auto& k : in)
            if (k == key) return true;
        return false;
    }
    void logout(const PublicKey& key) override {
        for (auto it = in.begin(); it != in.end(); ++it)
            if (*it == key) return (void)in.erase(it);
    }
    std::vector<std::pair<Contact, AdvertPath>> advertPaths;  // by the node's key
    bool advertPath(const uint8_t prefix[7], AdvertPath& out) override {
        for (auto& p : advertPaths)
            if (p.first.key.startsWith(prefix, 7)) return out = p.second, true;
        return false;
    }
    Err removeContact(const PublicKey& key) override {
        for (auto it = nodes.begin(); it != nodes.end(); ++it)
            if (it->key == key) return nodes.erase(it), Err::None;
        return Err::NotFound;
    }
    Err resetPath(const PublicKey& key) override {
        for (auto& n : nodes)
            if (n.key == key) return n.pathLen = kPathUnknown, Err::None;
        return Err::NotFound;
    }
    ChannelSlot channel(size_t i) override { return slots[i]; }
    Err setChannel(size_t i, const ChannelSlot& s) override {
        if (i == 0) return Err::IllegalArg;  // Public stays
        slots[i] = s;
        return Err::None;
    }
    Err sendDirect(const uint8_t prefix[6], uint32_t, const std::string& text, Sending& out) override {
        if (sendErr != Err::None) return sendErr;
        for (auto& n : nodes)
            if (n.key.startsWith(prefix, 6)) {
                directs.push_back(text);
                out.id = nextId++;
                out.flood = n.pathLen == kPathUnknown;
                out.timeoutMs = 4612;
                return Err::None;
            }
        return Err::NotFound;
    }
    Err sendChannel(size_t i, const std::string& text) override {
        if (sendErr != Err::None) return sendErr;
        if (slots[i].name.empty()) return Err::NotFound;
        channelPosts.push_back(text);
        return Err::None;
    }
    Err advertise(bool flood) override {
        if (advertErr != Err::None) return advertErr;
        adverts.push_back(flood);
        return Err::None;
    }
    uint32_t utc() override { return now; }
    Err setTime(uint32_t t) override {
        if (timeErr != Err::None) return timeErr;
        times.push_back(t);
        now = t;
        return Err::None;
    }
    uint16_t mv = 3987;
    uint16_t batteryMv() override { return mv; }
    void storageKb(uint32_t& used, uint32_t& total) override {
        used = 1234;
        total = 30000000;
    }
};

// A device that offers M7's calls too (Q420-Q441). FakeDevice alone is one that doesn't: the firmware
// before the wiring, which Device's defaults keep answering as it did.
struct M7Device : FakeDevice {
    Err setPermissions(const PublicKey& key, uint8_t flags) override {
        for (auto& n : nodes)
            if (n.key == key) return n.flags = flags, Err::None;
        return Err::NotFound;
    }
    struct Cli {
        uint8_t txtType;
        std::string text;
    };
    std::vector<Cli> clis;
    Err sendCli(const uint8_t prefix[6], uint8_t txtType, const std::string& text, Sending& out) override {
        if (sendErr != Err::None) return sendErr;
        for (auto& n : nodes)
            if (n.key.startsWith(prefix, 6)) {
                clis.push_back({txtType, text});
                out.id = nextId++;
                out.flood = n.pathLen == kPathUnknown;
                out.timeoutMs = 2804;
                return Err::None;
            }
        return Err::NotFound;
    }
    // Requests: the tag the next one gets, and what each carried.
    uint32_t tag = 0x69154100;
    std::vector<Bytes> requests;
    Err request(const PublicKey& key, const uint8_t* data, size_t len, Sending& out, bool anyNode) {
        if (sendErr != Err::None) return sendErr;
        bool known = false;
        for (auto& n : nodes) known |= n.key == key;
        if (!known && !anyNode) return Err::NotFound;
        requests.emplace_back(data, data + len);
        out.id = tag;
        out.flood = false;
        out.timeoutMs = anyNode && !known ? 500 : 2804;
        return Err::None;
    }
    Err requestTelemetry(const PublicKey& key, Sending& out) override { return request(key, nullptr, 0, out, false); }
    Err binaryRequest(const PublicKey& key, const uint8_t* data, size_t len, Sending& out) override {
        return request(key, data, len, out, false);
    }
    Err anonRequest(const PublicKey& key, const uint8_t* data, size_t len, Sending& out) override {
        return request(key, data, len, out, true);
    }
    Bytes lpp = hex("01 74 01 8b 01 67 01 9a");  // 3.95 V, 41 degrees: the reference's board with no sensors
    Err selfTelemetry(std::vector<uint8_t>& out) override {
        out = lpp;
        return Err::None;
    }
    struct ChannelData {
        size_t index;
        uint8_t pathLen;
        Bytes path;
        uint16_t type;
        Bytes data;
    };
    std::vector<ChannelData> channelData;
    Err sendChannelData(size_t index, uint8_t pathLen, const uint8_t* path, uint16_t type, const uint8_t* data,
                        size_t len) override {
        if (sendErr != Err::None) return sendErr;
        size_t pathBytes = pathLen == kPathUnknown ? 0 : (pathLen & 63) * ((pathLen >> 6) + 1);
        channelData.push_back({index, pathLen, Bytes(path, path + pathBytes), type, Bytes(data, data + len)});
        return Err::None;
    }
    std::vector<Bytes> controls;
    Err sendControl(const uint8_t* payload, size_t len) override {
        if (sendErr != Err::None) return sendErr;
        controls.emplace_back(payload, payload + len);
        return Err::None;
    }
    Statistics statsNow;
    Err statistics(Statistics& out) override {
        out = statsNow;
        return Err::None;
    }
    std::vector<std::string> names;
    Err nameErr = Err::None;
    Err setName(const std::string& name) override {
        names.push_back(name);
        return nameErr;
    }
    std::vector<std::string> commands;
    std::string cliReply = "v0.35.0 (Build: 25 Nov 2026)";
    Err runCli(const std::string& command, std::string& reply) override {
        commands.push_back(command);
        reply = cliReply;
        return Err::None;
    }
    FloodScope scope;
    FloodScope defaultScope() override { return scope; }
    Err setDefaultScope(const FloodScope& s) override {
        scope = s;
        return Err::None;
    }
    bool ready = true;
    bool contactsReady() override { return ready; }

    // M7 step 2 (Q478, Q479): the status request and path discovery to a node on the list, by the request's
    // tag; a trace with the app's own. Without real time each is BadState (Q465), as the device refuses it.
    bool realTime = true;
    std::vector<PublicKey> statuses, discoveries;
    Err statusRequest(const PublicKey& key, Sending& out) override {
        Err e = request(key, nullptr, 0, out, false);
        if (e == Err::None && !realTime) return Err::BadState;
        if (e == Err::None) statuses.push_back(key);
        return e;
    }
    Err discoverPath(const PublicKey& key, Sending& out) override {
        Err e = request(key, nullptr, 0, out, false);
        if (e == Err::None && !realTime) return Err::BadState;
        if (e == Err::None) discoveries.push_back(key);
        return e;
    }
    struct Trace {
        uint32_t tag, auth;
        uint8_t flags;
        Bytes hashes;
    };
    std::vector<Trace> traces;
    Err tracePath(uint32_t tag, uint32_t auth, uint8_t flags, const uint8_t* hashes, size_t len,
                  Sending& out) override {
        if (sendErr != Err::None) return sendErr;
        traces.push_back({tag, auth, flags, Bytes(hashes, hashes + len)});
        out.id = 0xdeadbeef;  // not the app's: SENT must give the app its own tag
        out.flood = true;  // nor this: a trace is direct
        out.timeoutMs = 3010;
        return Err::None;
    }
};

struct Frames : Sink {
    std::vector<Bytes> out;
    void send(const uint8_t* f, size_t len) override { out.emplace_back(f, f + len); }
    Bytes last() const { return out.empty() ? Bytes{} : out.back(); }
};

template <class D>
struct RigOf {
    D dev;
    Frames sink;
    Companion c{dev, sink};
    RigOf() { c.connected(true); }
    Bytes ask(const Bytes& f) {
        sink.out.clear();
        c.handle(f.data(), f.size());
        return sink.last();
    }
};
using Rig = RigOf<M7Device>;
using OldRig = RigOf<FakeDevice>;  // the firmware before M7's wiring

Contact alice() {
    // The reference's worked example: key abcdef0123456789 x4, chat, favourite, a 2-hop path 5a 7c.
    Contact c;
    Bytes k = hex("abcdef0123456789abcdef0123456789abcdef0123456789abcdef0123456789");
    c.key = PublicKey::fromBytes(k.data());
    c.type = 1;
    c.flags = 1;
    c.pathLen = 2;
    c.path[0] = 0x5a;
    c.path[1] = 0x7c;
    c.name = "Alice";
    c.advertTimestamp = 1763000000;
    c.lat = 12345678;
    c.lon = -7654321;
    c.lastmod = 1763000100;
    return c;
}

void assertFrame(const Bytes& expected, const Bytes& actual) {
    TEST_ASSERT_EQUAL_size_t(expected.size(), actual.size());
    TEST_ASSERT_EQUAL_HEX8_ARRAY(expected.data(), actual.data(), expected.size());
}

}  // namespace

void test_unknown_and_short_frames_get_unsupported() {
    Rig r;
    assertFrame(hex("01 01"), r.ask(hex("2c")));  // parked by upstream ("potentially for WiFi")
    assertFrame(hex("01 01"), r.ask(hex("35")));  // not defined
    assertFrame(hex("01 01"), r.ask(hex("42")));  // RUN_CLI_COMMAND needs 2 bytes of command
    assertFrame(hex("01 01"), r.ask(hex("16")));  // DEVICE_QUERY needs its version byte
    assertFrame(hex("01 01"), r.ask(hex("01 00 00")));  // APP_START is 8 bytes at least
    assertFrame(hex("01 01"), r.ask(hex("06 00 00")));  // SET_DEVICE_TIME needs 4 bytes of time
    assertFrame(hex("01 01"), r.ask(hex("1f")));  // GET_CHANNEL needs an index
}

// SET_ADVERT_NAME (Q443): the name as the console's `set name` takes it, cut as upstream keeps it.
void test_the_app_renames_the_device() {
    Rig r;
    assertFrame(hex("00"), r.ask(hex("08 6d 61 6c 6c 6f 72 79")));
    TEST_ASSERT_EQUAL_size_t(1, r.dev.names.size());
    TEST_ASSERT_EQUAL_STRING("mallory", r.dev.names[0].c_str());
    // 40 bytes: upstream keeps 31.
    Bytes longName(1, kSetAdvertName);
    for (int i = 0; i < 40; i++) longName.push_back('a' + i % 26);
    assertFrame(hex("00"), r.ask(longName));
    TEST_ASSERT_EQUAL_size_t(31, r.dev.names[1].size());
    // 30 bytes then a 2-byte character: cut before it, never inside.
    Bytes accented(1, kSetAdvertName);
    for (int i = 0; i < 30; i++) accented.push_back('x');
    accented.push_back(0xC3);
    accented.push_back(0xA9);  // é
    assertFrame(hex("00"), r.ask(accented));
    TEST_ASSERT_EQUAL_STRING(std::string(30, 'x').c_str(), r.dev.names[2].c_str());
    // A NUL ends it, as upstream's C string; nothing before it is no name.
    assertFrame(hex("00"), r.ask(hex("08 61 62 00 63")));
    TEST_ASSERT_EQUAL_STRING("ab", r.dev.names[3].c_str());
    assertFrame(hex("01 06"), r.ask(hex("08 00 61")));
    TEST_ASSERT_EQUAL_size_t(4, r.dev.names.size());
    // The device's rules refuse it: the app hears why in the error.
    r.dev.nameErr = Err::IllegalArg;
    assertFrame(hex("01 06"), r.ask(hex("08 62")));
    assertFrame(hex("01 01"), r.ask(hex("08")));  // too short, as upstream
}

void test_a_device_without_rename_refuses_it() {
    OldRig r;
    assertFrame(hex("01 01"), r.ask(hex("08 6d 61 6c 6c 6f 72 79")));  // as before M7's wiring
}

// The key moves only over USB (Q306): upstream's RESP_CODE_DISABLED, so the app says the feature is off (Q484).
// The PIN stays the device's random one (Q322, Q485).
void test_the_private_key_is_disabled_and_the_pin_refused() {
    Rig r;
    assertFrame(hex("0f"), r.ask(hex("17")));  // EXPORT_PRIVATE_KEY, no guard
    TEST_ASSERT_EQUAL_UINT8(kExportPrivateKey, r.c.lastRefusal().command);  // for the device's log
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(Err::None), static_cast<uint8_t>(r.c.lastRefusal().err));
    Bytes import(65, 0x11);
    import[0] = kImportPrivateKey;
    assertFrame(hex("0f"), r.ask(import));
    import.resize(64);  // upstream's guard comes first: too short is unsupported
    assertFrame(hex("01 01"), r.ask(import));
    assertFrame(hex("01 01"), r.ask(hex("25 40 e2 01 00")));  // SET_DEVICE_PIN 123456
    TEST_ASSERT_EQUAL_UINT8(kSetDevicePin, r.c.lastRefusal().command);
    TEST_ASSERT_EQUAL_UINT32(4, r.c.stats().refused);
}

void test_a_frame_over_176_bytes_is_dropped_unanswered() {
    Rig r;
    Bytes big(177, 0);
    big[0] = kGetDeviceTime;
    TEST_ASSERT_TRUE(r.ask(big).empty());
    TEST_ASSERT_EQUAL_UINT32(1, r.c.stats().dropped);
}

void test_device_query_answers_device_info() {
    Rig r;
    Bytes info = r.ask(hex("16 03"));
    TEST_ASSERT_EQUAL_size_t(82, info.size());
    TEST_ASSERT_EQUAL_HEX8(kDeviceInfo, info[0]);
    TEST_ASSERT_EQUAL_UINT8(kFirmwareVerCode, info[1]);
    TEST_ASSERT_EQUAL_UINT8(12, info[2]);  // 24 contacts, halved
    TEST_ASSERT_EQUAL_UINT8(8, info[3]);
    for (int i = 4; i < 8; ++i) TEST_ASSERT_EQUAL_UINT8(0, info[i]);  // no PIN from the app (Q322)
    TEST_ASSERT_EQUAL_STRING("13 Nov 2026", reinterpret_cast<const char*>(&info[8]));
    TEST_ASSERT_EQUAL_STRING("M5Stack Cardputer ADV", reinterpret_cast<const char*>(&info[20]));
    TEST_ASSERT_EQUAL_STRING("v0.28.0", reinterpret_cast<const char*>(&info[60]));
    TEST_ASSERT_EQUAL_UINT8(0, info[79]);  // padded
    TEST_ASSERT_EQUAL_UINT8(3, r.c.appVersion());
}

void test_app_start_answers_self_info() {
    Rig r;
    r.dev.me.sharesPosition = true;
    r.dev.me.lat = 48850000;
    r.dev.me.lon = -2350000;
    Bytes s = r.ask(hex("01 03 00 00 00 00 00 00 6d 63 61 70 70"));
    TEST_ASSERT_EQUAL_size_t(58 + 4, s.size());
    TEST_ASSERT_EQUAL_HEX8(kSelfInfo, s[0]);
    TEST_ASSERT_EQUAL_UINT8(1, s[1]);
    TEST_ASSERT_EQUAL_UINT8(22, s[2]);
    TEST_ASSERT_EQUAL_HEX8_ARRAY(r.dev.me.key.data(), &s[4], 32);
    assertFrame(hex("50 64 e9 02  50 24 dc ff"), Bytes(s.begin() + 36, s.begin() + 44));
    TEST_ASSERT_EQUAL_UINT8(1, s[45]);  // sharing its position
    TEST_ASSERT_EQUAL_UINT8(0, s[47]);  // every node heard is a contact (Q326)
    assertFrame(hex("f2 44 0d 00  24 f4 00 00  08 08"), Bytes(s.begin() + 48, s.begin() + 58));
    TEST_ASSERT_EQUAL_STRING_LEN("roro", reinterpret_cast<const char*>(&s[58]), 4);
}

void test_self_info_hides_a_position_not_shared() {
    Rig r;
    r.dev.me.lat = 48850000;
    r.dev.me.lon = 2350000;
    Bytes s = r.ask(hex("01 00 00 00 00 00 00 00"));
    for (int i = 36; i < 44; ++i) TEST_ASSERT_EQUAL_UINT8(0, s[i]);
    TEST_ASSERT_EQUAL_UINT8(0, s[45]);
}

void test_contacts_are_the_node_list_record_by_record() {
    Rig r;
    r.dev.nodes.push_back(alice());
    assertFrame(hex("02 01 00 00 00"), r.ask(hex("04")));
    TEST_ASSERT_TRUE(r.c.streaming());
    r.sink.out.clear();
    TEST_ASSERT_TRUE(r.c.poll());
    // The reference's worked example, byte for byte.
    assertFrame(hex("03 ab cd ef 01 23 45 67 89 ab cd ef 01 23 45 67"
                    "89 ab cd ef 01 23 45 67 89 ab cd ef 01 23 45 67"
                    "89 01 01 02 5a 7c 00 00 00 00 00 00 00 00 00 00"
                    "00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00"
                    "00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00"
                    "00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00"
                    "00 00 00 00 41 6c 69 63 65 00 00 00 00 00 00 00"
                    "00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00"
                    "00 00 00 00 c0 3e 15 69 4e 61 bc 00 4f 34 8b ff"
                    "24 3f 15 69"),
                 r.sink.last());
    TEST_ASSERT_TRUE(r.c.poll());
    assertFrame(hex("04 24 3f 15 69"), r.sink.last());  // the newest lastmod sent
    TEST_ASSERT_FALSE(r.c.poll());
    TEST_ASSERT_FALSE(r.c.streaming());
}

void test_get_contact_by_key_answers_one_contact_record() {
    Rig r;
    r.dev.nodes.push_back(alice());
    Contact a = alice();
    Bytes ask = {kGetContactByKey};
    ask.insert(ask.end(), a.key.data(), a.key.data() + 32);
    Bytes got = r.ask(ask);
    TEST_ASSERT_EQUAL_UINT32(148, got.size());  // the same record GET_CONTACTS streams
    TEST_ASSERT_EQUAL_HEX8(kContact, got[0]);
    TEST_ASSERT_EQUAL_MEMORY(a.key.data(), got.data() + 1, 32);
    TEST_ASSERT_EQUAL_STRING("Alice", reinterpret_cast<const char*>(got.data() + 100));
    TEST_ASSERT_FALSE(r.c.streaming());  // one reply, no list
    ask[5] ^= 1;
    assertFrame(hex("01 02"), r.ask(ask));  // not a node: ERR NOT_FOUND, as upstream
    assertFrame(hex("01 02"), r.ask(hex("1e 01 02")));
}

void test_add_update_contact_takes_only_the_favourite_flag() {  // Q336
    Rig r;
    Contact a = alice();
    a.flags = 0;
    r.dev.nodes.push_back(a);
    Bytes rec = {kAddUpdateContact};  // the app sends the contact record back, the flag changed
    rec.insert(rec.end(), a.key.data(), a.key.data() + 32);
    rec.push_back(a.type);
    rec.push_back(1);  // favourite
    rec.push_back(a.pathLen);
    rec.insert(rec.end(), a.path, a.path + 64);
    Bytes name(32, 0);
    memcpy(name.data(), "Alice", 5);
    rec.insert(rec.end(), name.begin(), name.end());
    rec.resize(148, 0);
    assertFrame(hex("00"), r.ask(rec));
    TEST_ASSERT_EQUAL_UINT8(1, r.dev.nodes[0].flags);
    assertFrame(hex("01 01"), r.ask(rec));  // the same flag: some other change, which the device keeps to itself
    rec[34] = 0;
    assertFrame(hex("00"), r.ask(rec));  // not a favourite any more
    TEST_ASSERT_EQUAL_UINT8(0, r.dev.nodes[0].flags);
    rec[1] ^= 1;
    rec[34] = 1;
    assertFrame(hex("01 01"), r.ask(rec));  // a new contact: not added (Q326)
    assertFrame(hex("01 01"), r.ask(hex("09 00 00")));  // under 36 bytes, as upstream
}

void test_get_advert_path_answers_when_and_the_path() {
    Rig r;
    AdvertPath p;
    p.heardUtc = 0x69153f24;
    p.pathLen = 0x42;  // 2 hashes of 2 bytes
    memcpy(p.path, hex("a1 a2 b1 b2").data(), 4);
    r.dev.advertPaths.push_back({alice(), p});
    Contact a = alice();
    Bytes ask = {kGetAdvertPath, 0};
    ask.insert(ask.end(), a.key.data(), a.key.data() + 32);
    assertFrame(hex("16 24 3f 15 69 42 a1 a2 b1 b2"), r.ask(ask));
    ask[2 + 6] ^= 1;  // the 7th byte: another node
    assertFrame(hex("01 02"), r.ask(ask));
    ask.resize(33);
    assertFrame(hex("01 01"), r.ask(ask));  // 34 bytes at least, else not a command we take
}

void test_contacts_since_sends_only_newer_ones_and_counts_all() {
    Rig r;
    Contact old = alice();
    old.lastmod = 100;
    old.key.bytes[0] = 1;
    r.dev.nodes.push_back(old);
    r.dev.nodes.push_back(alice());
    assertFrame(hex("02 02 00 00 00"), r.ask(hex("04 64 00 00 00")));  // since 100: strictly newer
    r.sink.out.clear();
    while (r.c.poll()) {
    }
    TEST_ASSERT_EQUAL_size_t(2, r.sink.out.size());
    TEST_ASSERT_EQUAL_HEX8(0xab, r.sink.out[0][1]);
    // Nothing newer: the end carries 0.
    r.ask(hex("04 24 3f 15 69"));
    r.sink.out.clear();
    TEST_ASSERT_TRUE(r.c.poll());
    assertFrame(hex("04 00 00 00 00"), r.sink.last());
}

// The list is read a place at a time (re-check of 2026-11-19, item 10), not copied: an empty place is passed
// over, and a node heard meanwhile in a place still ahead is sent, the end carrying the newest sent.
void test_contacts_are_read_a_place_at_a_time() {
    Rig r;
    Contact a = alice();
    a.lastmod = 200;
    r.dev.nodes.push_back(a);
    r.dev.gap = 0;  // an empty place first
    assertFrame(hex("02 01 00 00 00"), r.ask(hex("04")));
    r.sink.out.clear();
    TEST_ASSERT_TRUE(r.c.poll());
    TEST_ASSERT_EQUAL_HEX8(kContact, r.sink.last()[0]);
    Contact b = alice();
    b.key.bytes[0] = 0x55;
    b.lastmod = 300;
    r.dev.nodes.push_back(b);  // heard now, in a place not yet read
    TEST_ASSERT_TRUE(r.c.poll());
    TEST_ASSERT_EQUAL_HEX8(0x55, r.sink.last()[1]);
    TEST_ASSERT_TRUE(r.c.poll());
    assertFrame(hex("04 2c 01 00 00"), r.sink.last());  // 300
    TEST_ASSERT_FALSE(r.c.streaming());
    TEST_ASSERT_FALSE(r.c.poll());
}

void test_a_second_contact_list_waits_for_the_first_and_app_start_cancels() {
    Rig r;
    r.dev.nodes.push_back(alice());
    r.ask(hex("04"));
    assertFrame(hex("01 04"), r.ask(hex("04")));
    r.ask(hex("01 00 00 00 00 00 00 00"));
    TEST_ASSERT_FALSE(r.c.streaming());
    assertFrame(hex("02 01 00 00 00"), r.ask(hex("04")));
}

void test_a_disconnect_ends_the_list() {
    Rig r;
    r.dev.nodes.push_back(alice());
    r.ask(hex("04"));
    r.c.connected(false);
    TEST_ASSERT_FALSE(r.c.streaming());
}

void test_remove_contact_and_reset_path() {
    Rig r;
    r.dev.nodes.push_back(alice());
    Contact a = alice();
    Bytes key(a.key.data(), a.key.data() + 32);
    Bytes reset = hex("0d");
    reset.insert(reset.end(), key.begin(), key.end());
    assertFrame(hex("00"), r.ask(reset));
    TEST_ASSERT_EQUAL_HEX8(kPathUnknown, r.dev.nodes[0].pathLen);
    Bytes remove = hex("0f");
    remove.insert(remove.end(), key.begin(), key.end());
    assertFrame(hex("00"), r.ask(remove));
    TEST_ASSERT_TRUE(r.dev.nodes.empty());
    assertFrame(hex("01 02"), r.ask(remove));  // not found
    assertFrame(hex("01 06"), r.ask(hex("0f ab cd")));  // too short: ours refuses, upstream reads past it
}

void test_channels_are_read_and_written() {
    Rig r;
    Bytes pub = r.ask(hex("1f 00"));
    TEST_ASSERT_EQUAL_size_t(50, pub.size());
    TEST_ASSERT_EQUAL_HEX8(kChannelInfo, pub[0]);
    TEST_ASSERT_EQUAL_STRING("Public", reinterpret_cast<const char*>(&pub[2]));
    assertFrame(hex("8b3387e9c5cdea6ac9e5edbaa115cd72"), Bytes(pub.begin() + 34, pub.end()));
    Bytes empty = r.ask(hex("1f 03"));
    TEST_ASSERT_EQUAL_UINT8(0, empty[2]);
    for (int i = 34; i < 50; ++i) TEST_ASSERT_EQUAL_UINT8(0, empty[i]);
    assertFrame(hex("01 02"), r.ask(hex("1f 08")));

    Bytes set = hex("20 02");
    Bytes name(32, 0);
    memcpy(name.data(), "roro-private", 12);
    set.insert(set.end(), name.begin(), name.end());
    Bytes secret = hex("00112233445566778899aabbccddeeff");
    set.insert(set.end(), secret.begin(), secret.end());
    assertFrame(hex("00"), r.ask(set));
    TEST_ASSERT_EQUAL_STRING("roro-private", r.dev.slots[2].name.c_str());
    TEST_ASSERT_EQUAL_HEX8_ARRAY(secret.data(), r.dev.slots[2].secret, 16);

    set[1] = 0;  // Public: the device says no
    assertFrame(hex("01 06"), r.ask(set));
    Bytes wide = set;
    wide.resize(66, 0);  // a 256-bit secret: refused, as upstream
    assertFrame(hex("01 01"), r.ask(wide));
    set[1] = 8;
    assertFrame(hex("01 02"), r.ask(set));
}

void test_a_private_message_is_sent_and_confirmed() {
    Rig r;
    Contact a = alice();
    a.pathLen = kPathUnknown;
    r.dev.nodes.push_back(a);
    // The reference's example: "hi" to abcdef012345, plain, attempt 0, at 0x69154050.
    Bytes sent = r.ask(hex("02 00 00 50 40 15 69 ab cd ef 01 23 45 68 69"));
    TEST_ASSERT_EQUAL_size_t(10, sent.size());
    TEST_ASSERT_EQUAL_HEX8(kSent, sent[0]);
    TEST_ASSERT_EQUAL_UINT8(1, sent[1]);  // flood: no route
    uint32_t ack = Companion::ackCode(0x69154050, 0, "hi", r.dev.me.key);
    TEST_ASSERT_EQUAL_HEX8_ARRAY(&ack, &sent[2], 4);
    assertFrame(hex("04 12 00 00"), Bytes(sent.begin() + 6, sent.end()));
    TEST_ASSERT_EQUAL_size_t(1, r.dev.directs.size());

    r.sink.out.clear();
    r.c.delivered(7, 2380);
    Bytes confirmed = r.sink.last();
    TEST_ASSERT_EQUAL_size_t(9, confirmed.size());
    TEST_ASSERT_EQUAL_HEX8(kPushSendConfirmed, confirmed[0]);
    TEST_ASSERT_EQUAL_HEX8_ARRAY(&sent[2], &confirmed[1], 4);
    assertFrame(hex("4c 09 00 00"), Bytes(confirmed.begin() + 5, confirmed.end()));
    r.sink.out.clear();
    r.c.delivered(7, 2400);  // once only
    TEST_ASSERT_TRUE(r.sink.out.empty());
}

// A message that failed (or was still on its way when the mesh stopped) is let go: after a restart the
// node's ids start again, and a new message with the same id must have its own ACK code confirmed.
void test_a_failed_message_lets_its_id_go() {
    Rig r;
    r.dev.nodes.push_back(alice());
    Bytes first = r.ask(hex("02 00 00 50 40 15 69 ab cd ef 01 23 45 68 69"));  // "hi", id 7
    r.c.failed(7);
    r.dev.nextId = 7;  // the mesh started again
    Bytes second = r.ask(hex("02 00 00 60 40 15 69 ab cd ef 01 23 45 79 6f"));  // "yo", id 7 too
    TEST_ASSERT_EQUAL_size_t(2, r.dev.directs.size());
    TEST_ASSERT_FALSE(std::equal(first.begin() + 2, first.begin() + 6, second.begin() + 2));
    r.sink.out.clear();
    r.c.delivered(7, 1200);
    Bytes confirmed = r.sink.last();
    TEST_ASSERT_EQUAL_HEX8(kPushSendConfirmed, confirmed[0]);
    uint32_t ack = Companion::ackCode(0x69154060, 0, "yo", r.dev.me.key);
    TEST_ASSERT_EQUAL_HEX8_ARRAY(&ack, &confirmed[1], 4);

    // The app trying a failed one again: sent again, not answered as the first.
    r.c.failed(8);  // not one of the app's: nothing
    r.ask(hex("02 00 00 70 40 15 69 ab cd ef 01 23 45 68 69"));  // id 8
    r.c.failed(8);
    Bytes retry = r.ask(hex("02 00 01 70 40 15 69 ab cd ef 01 23 45 68 69"));
    TEST_ASSERT_EQUAL_size_t(4, r.dev.directs.size());
    TEST_ASSERT_EQUAL_HEX8(kSent, retry[0]);
}

void test_the_ack_code_is_upstreams() {
    PublicKey key;
    keyOf(key, 0x40);
    const char* text = "hello mesh";
    uint8_t temp[5 + 16];
    uint32_t ts = 1763000200;
    memcpy(temp, &ts, 4);
    temp[4] = 2;
    memcpy(temp + 5, text, strlen(text));
    uint32_t expected;
    mesh::Utils::sha256(reinterpret_cast<uint8_t*>(&expected), 4, temp, 5 + strlen(text), key.data(), 32);
    TEST_ASSERT_EQUAL_HEX32(expected, Companion::ackCode(ts, 2, text, key));
    TEST_ASSERT_EQUAL_HEX32(Companion::ackCode(ts, 2, text, key), Companion::ackCode(ts, 6, text, key));  // attempt & 3
}

void test_the_apps_retry_is_answered_as_the_first_send() {
    Rig r;
    r.dev.nodes.push_back(alice());
    Bytes first = r.ask(hex("02 00 00 50 40 15 69 ab cd ef 01 23 45 68 69"));
    Bytes retry = r.ask(hex("02 00 01 50 40 15 69 ab cd ef 01 23 45 68 69"));
    assertFrame(first, retry);
    TEST_ASSERT_EQUAL_size_t(1, r.dev.directs.size());  // our node retries by itself (Q311)
    TEST_ASSERT_EQUAL_UINT8(0, first[1]);  // direct: a route is known
}

void test_sending_refusals_are_the_devices() {
    Rig r;
    r.dev.nodes.push_back(alice());
    assertFrame(hex("01 02"), r.ask(hex("02 00 00 50 40 15 69 11 22 33 44 55 66 68 69")));  // no such contact
    assertFrame(hex("01 01"), r.ask(hex("02 02 00 50 40 15 69 ab cd ef 01 23 45 68 69")));  // signed: a room's
    r.dev.sendErr = Err::BadState;  // Mesh on Listening, no clock, over the airtime (Q323)
    assertFrame(hex("01 04"), r.ask(hex("02 00 00 51 40 15 69 ab cd ef 01 23 45 68 69")));
    assertFrame(hex("01 04"), r.ask(hex("03 00 00 50 40 15 69 68 69")));
    Bytes tooLong = hex("02 00 00 52 40 15 69 ab cd ef 01 23 45");
    tooLong.resize(13 + 161, 'x');
    r.dev.sendErr = Err::None;
    assertFrame(hex("01 03"), r.ask(tooLong));
}

void test_a_channel_message_is_sent() {
    Rig r;
    assertFrame(hex("00"), r.ask(hex("03 00 00 50 40 15 69 68 65 6c 6c 6f")));
    TEST_ASSERT_EQUAL_STRING("hello", r.dev.channelPosts.at(0).c_str());
    assertFrame(hex("01 01"), r.ask(hex("03 01 00 50 40 15 69 68 69")));  // not plain text
    assertFrame(hex("01 02"), r.ask(hex("03 00 08 50 40 15 69 68 69")));  // no channel 8
    assertFrame(hex("01 02"), r.ask(hex("03 00 05 50 40 15 69 68 69")));  // an empty slot: the device says
    assertFrame(hex("01 06"), r.ask(hex("03 00 00 50 40 15 69")));  // no text
}

void test_messages_wait_for_the_app_and_come_in_v3() {
    Rig r;
    r.ask(hex("16 03"));
    r.sink.out.clear();
    Received dm;
    memcpy(dm.senderPrefix, hex("abcdef012345").data(), 6);
    dm.pathLen = 2;
    dm.timestamp = 1763000200;
    dm.snr = 7.25f;
    dm.text = "hi there";
    r.c.received(dm);
    assertFrame(hex("83"), r.sink.last());  // MSG_WAITING
    Received ch;
    ch.channel = true;
    ch.channelIndex = 0;
    ch.pathLen = 1;
    ch.timestamp = 0x69153fec;
    ch.snr = -5.5f;
    ch.text = "Bob: hello all";
    r.c.received(ch);
    TEST_ASSERT_EQUAL_size_t(2, r.c.waiting());
    // The reference's worked examples.
    assertFrame(hex("10 1d 00 00 ab cd ef 01 23 45 02 00 88 3f 15 69 68 69 20 74 68 65 72 65"), r.ask(hex("0a")));
    assertFrame(hex("11 ea 00 00 00 01 00 ec 3f 15 69 42 6f 62 3a 20 68 65 6c 6c 6f 20 61 6c 6c"), r.ask(hex("0a")));
    assertFrame(hex("0a"), r.ask(hex("0a")));
}

void test_rooms_login_and_posts() {  // M6, Q339
    Rig r;
    Contact room = alice();
    room.type = 3;
    r.dev.nodes.push_back(room);
    Bytes ask = {kSendLogin};
    ask.insert(ask.end(), room.key.data(), room.key.data() + 32);
    for (char ch : std::string("hunter2")) ask.push_back(static_cast<uint8_t>(ch));
    assertFrame(hex("06 01 ab cd ef 01 28 23 00 00"), r.ask(ask));  // SENT, flood, the key's 4 bytes, 9 s
    TEST_ASSERT_EQUAL_STRING("hunter2", r.dev.logins[0].c_str());
    Bytes has = {kHasConnection};
    has.insert(has.end(), room.key.data(), room.key.data() + 32);
    assertFrame(hex("00"), r.ask(has));
    // M6's call, upstream's 14-byte answer from M7 step 2 (Q464): an admin, nothing else known.
    r.c.loginResult(room.key, true, 3);
    assertFrame(hex("85 01 ab cd ef 01 23 45 00 00 00 00 03 00"), r.sink.last());
    r.c.loginResult(room.key, true, 1);  // read-only
    assertFrame(hex("85 00 ab cd ef 01 23 45 00 00 00 00 01 00"), r.sink.last());
    r.c.loginResult(room.key, false, 1);
    assertFrame(hex("86 00 ab cd ef 01 23 45"), r.sink.last());
    Bytes out = {kLogout};
    out.insert(out.end(), room.key.data(), room.key.data() + 32);
    assertFrame(hex("00"), r.ask(out));
    assertFrame(hex("01 02"), r.ask(has));  // not logged in any more
    assertFrame(hex("01 01"), r.ask(hex("1a 00")));  // too short for a key

    r.ask(hex("16 03"));
    Received post;
    memcpy(post.senderPrefix, room.key.data(), 6);
    post.pathLen = 0xff;
    post.timestamp = 1763000200;
    post.roomPost = true;
    memcpy(post.author, hex("cafebabe").data(), 4);
    post.text = "hi room";
    r.c.received(post);
    // CONTACT_MSG_RECV_V3, txt_type 2 (signed), the author's 4 bytes before the text.
    assertFrame(hex("10 00 00 00 ab cd ef 01 23 45 ff 02 88 3f 15 69 ca fe ba be 68 69 20 72 6f 6f 6d"), r.ask(hex("0a")));
}

void test_an_older_app_reads_the_legacy_frames() {
    Rig r;
    Received dm;
    memcpy(dm.senderPrefix, hex("abcdef012345").data(), 6);
    dm.timestamp = 1763000200;
    dm.text = "hi there";
    r.c.received(dm);
    assertFrame(hex("07 ab cd ef 01 23 45 ff 00 88 3f 15 69 68 69 20 74 68 65 72 65"), r.ask(hex("0a")));
}

void test_the_queue_keeps_the_last_16_and_fills_while_away() {
    Rig r;
    r.c.connected(false);
    r.sink.out.clear();
    for (int i = 0; i < 20; ++i) {
        Received m;
        m.channel = true;
        m.timestamp = static_cast<uint32_t>(i);
        m.text = "m" + std::to_string(i);
        r.c.received(m);
    }
    TEST_ASSERT_TRUE(r.sink.out.empty());  // no MSG_WAITING with nobody there
    TEST_ASSERT_EQUAL_size_t(kQueue, r.c.waiting());
    TEST_ASSERT_EQUAL_UINT32(4, r.c.stats().dropped);
    r.c.connected(true);
    Bytes first = r.ask(hex("0a"));
    TEST_ASSERT_EQUAL_UINT8(4, first[4]);  // the oldest four went (Q327)
}

void test_a_long_text_is_cut_to_the_frame() {
    Rig r;
    Received ch;
    ch.channel = true;
    ch.text = std::string(200, 'y');
    r.c.received(ch);
    TEST_ASSERT_EQUAL_size_t(kMaxFrame, r.ask(hex("0a")).size());
}

void test_time_battery_and_adverts() {
    Rig r;
    assertFrame(hex("09 c0 3e 15 69"), r.ask(hex("05")));
    assertFrame(hex("00"), r.ask(hex("06 00 3f 15 69")));
    TEST_ASSERT_EQUAL_HEX32(0x69153f00, r.dev.times.at(0));
    r.dev.timeErr = Err::IllegalArg;
    assertFrame(hex("01 06"), r.ask(hex("06 00 00 00 00")));
    assertFrame(hex("0c 93 0f d2 04 00 00 80 c3 c9 01"), r.ask(hex("14")));
    assertFrame(hex("00"), r.ask(hex("07")));
    assertFrame(hex("00"), r.ask(hex("07 01")));
    TEST_ASSERT_FALSE(r.dev.adverts.at(0));
    TEST_ASSERT_TRUE(r.dev.adverts.at(1));
    r.dev.advertErr = Err::BadState;
    assertFrame(hex("01 04"), r.ask(hex("07 01")));
}

void test_pushes_go_only_to_a_connected_app() {
    Rig r;
    PublicKey key;
    keyOf(key, 9);
    r.sink.out.clear();
    r.c.advertHeard(key);
    TEST_ASSERT_EQUAL_size_t(33, r.sink.last().size());
    TEST_ASSERT_EQUAL_HEX8(kPushAdvert, r.sink.last()[0]);
    r.c.pathUpdated(key);
    TEST_ASSERT_EQUAL_HEX8(kPushPathUpdated, r.sink.last()[0]);
    r.c.connected(false);
    r.sink.out.clear();
    r.c.advertHeard(key);
    r.c.pathUpdated(key);
    TEST_ASSERT_TRUE(r.sink.out.empty());
}

// ---- M7 step 1: protocol v14, CLI and telemetry (Q420-Q441) ----

namespace {

Bytes withKey(uint8_t code, const PublicKey& key, const Bytes& tail = {}) {
    Bytes f = {code};
    f.insert(f.end(), key.data(), key.data() + 32);
    f.insert(f.end(), tail.begin(), tail.end());
    return f;
}

// The app's ADD_UPDATE_CONTACT: the node's record sent back, `flags` at offset 34.
Bytes contactUpdate(const Contact& a, uint8_t flags) {
    Bytes rec = withKey(kAddUpdateContact, a.key);
    rec.push_back(a.type);
    rec.push_back(flags);
    rec.push_back(a.pathLen);
    rec.insert(rec.end(), a.path, a.path + 64);
    Bytes name(32, 0);
    memcpy(name.data(), a.name.data(), a.name.size());
    rec.insert(rec.end(), name.begin(), name.end());
    rec.resize(148, 0);
    return rec;
}

}  // namespace

void test_device_info_says_protocol_14() {  // Q421
    Rig r;
    Bytes info = r.ask(hex("16 03"));
    TEST_ASSERT_EQUAL_UINT8(14, info[1]);
    TEST_ASSERT_EQUAL_size_t(82, info.size());  // no field added since v10
    TEST_ASSERT_EQUAL_UINT8(0, info[80]);  // no client repeat (Q438)
    TEST_ASSERT_EQUAL_UINT8(0, info[81]);  // 1-byte path hashes (Q440)
}

void test_self_info_tells_the_telemetry_modes() {  // Q423
    Rig r;
    Bytes s = r.ask(hex("01 03 00 00 00 00 00 00"));
    TEST_ASSERT_EQUAL_UINT8(0, s[44]);  // no multi-acks
    TEST_ASSERT_EQUAL_UINT8(0, s[45]);  // position not shared
    TEST_ASSERT_EQUAL_HEX8(0x05, s[46]);  // base and location by each node's flags, environment never
    TEST_ASSERT_EQUAL_UINT8(0, s[47]);  // every node heard is added
}

void test_add_update_contact_takes_the_permissions() {  // Q422
    Rig r;
    r.dev.nodes.push_back(alice());  // a favourite
    Contact a = alice();
    assertFrame(hex("00"), r.ask(contactUpdate(a, 0x11)));  // the app's "remote admin" toggle
    TEST_ASSERT_EQUAL_HEX8(0x11, r.dev.nodes[0].flags);
    assertFrame(hex("00"), r.ask(contactUpdate(a, 0x17)));  // telemetry base and location too
    TEST_ASSERT_EQUAL_HEX8(0x17, r.dev.nodes[0].flags);
    // The contact record carries them back at offset 34.
    TEST_ASSERT_EQUAL_HEX8(0x17, r.ask(withKey(kGetContactByKey, a.key))[34]);
    assertFrame(hex("01 01"), r.ask(contactUpdate(a, 0xf7)));  // bits 5-7 aren't taken: nothing changed
    TEST_ASSERT_EQUAL_HEX8(0x17, r.dev.nodes[0].flags);
    assertFrame(hex("00"), r.ask(contactUpdate(a, 0x00)));
    TEST_ASSERT_EQUAL_HEX8(0x00, r.dev.nodes[0].flags);
    Contact stranger = a;
    stranger.key.bytes[0] ^= 1;
    assertFrame(hex("01 01"), r.ask(contactUpdate(stranger, 0x02)));  // not on the node list (Q326)
}

// Until the wiring, a device without permissions takes the favourite as it did (Q336), and refuses the rest.
void test_a_device_without_permissions_keeps_the_favourite_only() {
    OldRig r;
    Contact a = alice();
    a.flags = 0;
    r.dev.nodes.push_back(a);
    assertFrame(hex("01 01"), r.ask(contactUpdate(a, 0x11)));
    TEST_ASSERT_EQUAL_HEX8(0x00, r.dev.nodes[0].flags);
    assertFrame(hex("00"), r.ask(contactUpdate(a, 0x01)));
    TEST_ASSERT_EQUAL_HEX8(0x01, r.dev.nodes[0].flags);
}

void test_a_cli_command_is_sent_without_an_ack() {  // Q427
    Rig r;
    r.dev.nodes.push_back(alice());  // a path known: direct
    // The reference's worked example: "ver" to abcdef012345, CLI command; the app's timestamp is not used.
    assertFrame(hex("06 00 00 00 00 00 f4 0a 00 00"), r.ask(hex("02 03 00 88 3f 15 69 ab cd ef 01 23 45 76 65 72")));
    TEST_ASSERT_EQUAL_size_t(1, r.dev.clis.size());
    TEST_ASSERT_EQUAL_UINT8(kTxtCliCommand, r.dev.clis[0].txtType);
    TEST_ASSERT_EQUAL_STRING("ver", r.dev.clis[0].text.c_str());
    TEST_ASSERT_TRUE(r.dev.directs.empty());
    // No SEND_CONFIRMED ever: nothing waits for an ACK.
    r.sink.out.clear();
    r.c.delivered(7, 1000);
    TEST_ASSERT_TRUE(r.sink.out.empty());
    // The same frame again is another command, not a retry: each goes with the radio's own timestamp.
    r.ask(hex("02 03 00 88 3f 15 69 ab cd ef 01 23 45 76 65 72"));
    TEST_ASSERT_EQUAL_size_t(2, r.dev.clis.size());
    // CLI data (txt_type 1), as the app sends a repeater's commands; flood when no path is known.
    r.dev.nodes[0].pathLen = kPathUnknown;
    assertFrame(hex("06 01 00 00 00 00 f4 0a 00 00"), r.ask(hex("02 01 00 88 3f 15 69 ab cd ef 01 23 45 76 65 72")));
    TEST_ASSERT_EQUAL_UINT8(kTxtCliData, r.dev.clis[2].txtType);
}

void test_cli_sends_follow_upstreams_limits() {
    Rig r;
    r.dev.nodes.push_back(alice());
    Bytes f = hex("02 03 05 88 3f 15 69 ab cd ef 01 23 45");
    f.resize(13 + 160, 'x');
    TEST_ASSERT_EQUAL_HEX8(kSent, r.ask(f)[0]);  // 160 whatever the attempt: nothing is appended for CLI
    f.push_back('x');
    assertFrame(hex("01 03"), r.ask(f));  // 161: too long
    assertFrame(hex("01 02"), r.ask(hex("02 03 00 88 3f 15 69 11 22 33 44 55 66 76 65 72")));  // no such node
    assertFrame(hex("01 01"), r.ask(hex("02 04 00 88 3f 15 69 ab cd ef 01 23 45 76 65 72")));  // no txt_type 4
    r.dev.sendErr = Err::BadState;  // Mesh on Listening
    assertFrame(hex("01 04"), r.ask(hex("02 03 00 88 3f 15 69 ab cd ef 01 23 45 76 65 72")));
    TEST_ASSERT_EQUAL_UINT8(kSendTxtMsg, r.c.lastRefusal().command);
}

void test_a_device_without_cli_refuses_it_as_before() {
    OldRig r;
    r.dev.nodes.push_back(alice());
    assertFrame(hex("01 01"), r.ask(hex("02 03 00 88 3f 15 69 ab cd ef 01 23 45 76 65 72")));
    assertFrame(hex("01 01"), r.ask(hex("42 76 65 72")));
    TEST_ASSERT_TRUE(r.dev.directs.empty());
}

void test_a_cli_reply_and_a_command_not_allowed_reach_the_app() {  // Q427, Q428
    Rig r;
    r.ask(hex("16 03"));
    Received reply;
    memcpy(reply.senderPrefix, hex("abcdef012345").data(), 6);
    reply.timestamp = 0x69154102;
    reply.snr = 7.25f;
    reply.txtType = kTxtCliData;
    reply.text = "v1.18.0 (Build: 15 Oct 2026)";
    r.c.received(reply);
    // The reference's worked example: CONTACT_MSG_RECV_V3, direct, txt_type 1.
    assertFrame(hex("10 1d 00 00 ab cd ef 01 23 45 ff 01 02 41 15 69 76 31 2e 31 38 2e 30 20 28 42 75 69 6c 64 3a"
                    "20 31 35 20 4f 63 74 20 32 30 32 36 29"),
                r.ask(hex("0a")));
    Received command;
    memcpy(command.senderPrefix, hex("404142434445").data(), 6);
    command.pathLen = 1;
    command.timestamp = 0x69154101;
    command.txtType = kTxtCliCommand;
    command.text = "ver";
    r.c.received(command);
    assertFrame(hex("10 00 00 00 40 41 42 43 44 45 01 03 01 41 15 69 76 65 72"), r.ask(hex("0a")));
    r.ask(hex("16 02"));  // an older app: the legacy frame, txt_type at 8
    r.c.received(command);
    assertFrame(hex("07 40 41 42 43 44 45 01 03 01 41 15 69 76 65 72"), r.ask(hex("0a")));
}

void test_run_cli_command_answers_cli_reply() {  // Q431
    Rig r;
    r.dev.cliReply = "a1|> Alice";
    // The reference's example with a prefix: the device's CLI keeps it.
    assertFrame(hex("1d 61 31 7c 3e 20 41 6c 69 63 65"), r.ask(hex("42 61 31 7c 67 65 74 20 6e 61 6d 65")));
    TEST_ASSERT_EQUAL_STRING("a1|get name", r.dev.commands.at(0).c_str());
    r.dev.cliReply = std::string(200, 'z');
    Bytes longOne = r.ask(hex("42 76 65 72"));
    TEST_ASSERT_EQUAL_size_t(1 + 165, longOne.size());  // upstream's reply buffer
    TEST_ASSERT_EQUAL_HEX8(kCliReply, longOne[0]);
    assertFrame(hex("01 01"), r.ask(hex("42 76")));  // 2 bytes of command at least
}

void test_a_telemetry_request_is_sent_with_its_tag() {  // Q426
    Rig r;
    r.dev.nodes.push_back(alice());
    Contact a = alice();
    // The reference's worked example: SENT, direct, the tag 0x69154100, 2804 ms.
    Bytes ask = withKey(kSendTelemetryReq, a.key);
    ask.insert(ask.begin() + 1, 3, 0);  // 3 reserved bytes before the key
    TEST_ASSERT_EQUAL_size_t(36, ask.size());
    assertFrame(hex("06 00 00 41 15 69 f4 0a 00 00"), r.ask(ask));
    TEST_ASSERT_EQUAL_size_t(1, r.dev.requests.size());
    // The answer: its LPP, after the node's prefix.
    r.sink.out.clear();
    Bytes lpp = hex("01 74 01 8b 01 88 01 e2 40 fe d5 01 00 27 10 01 67 01 9a");
    r.c.telemetryResponse(a.key, lpp.data(), lpp.size());
    assertFrame(hex("8b 00 ab cd ef 01 23 45 01 74 01 8b 01 88 01 e2 40 fe d5 01 00 27 10 01 67 01 9a"), r.sink.last());

    ask[5] ^= 1;
    assertFrame(hex("01 02"), r.ask(ask));  // not a node
    ask.resize(35);
    assertFrame(hex("01 01"), r.ask(ask));  // between the two forms
    assertFrame(hex("01 01"), r.ask(hex("27 00 00 00 00")));
}

void test_the_apps_own_telemetry_is_pushed_at_once() {  // Q425
    Rig r;
    // The reference's board with no sensors; the prefix is the device's own.
    assertFrame(hex("8b 00 40 41 42 43 44 45 01 74 01 8b 01 67 01 9a"), r.ask(hex("27 00 00 00")));
    TEST_ASSERT_EQUAL_size_t(1, r.sink.out.size());  // no SENT
    OldRig old;
    assertFrame(hex("01 01"), old.ask(hex("27 00 00 00")));
}

void test_a_binary_request_is_sent_and_its_answer_pushed() {  // Q426
    Rig r;
    r.dev.nodes.push_back(alice());
    Contact a = alice();
    r.dev.tag = 0x44332211;
    assertFrame(hex("06 00 11 22 33 44 f4 0a 00 00"), r.ask(withKey(kSendBinaryReq, a.key, hex("01"))));  // a status
    assertFrame(hex("01"), r.dev.requests.at(0));
    r.sink.out.clear();
    Bytes status = hex("aa bb cc");
    r.c.binaryResponse(0x44332211, status.data(), status.size());
    assertFrame(hex("8c 00 11 22 33 44 aa bb cc"), r.sink.last());
    // One that matched no request: the whole response, its own tag first (v1.18.0).
    Bytes stray = hex("55 66 77 88 01 02");
    r.c.strayResponse(stray.data(), stray.size());
    assertFrame(hex("8c 00 55 66 77 88 01 02"), r.sink.last());

    assertFrame(hex("01 01"), r.ask(withKey(kSendBinaryReq, a.key)));  // no request data
    Contact b = a;
    b.key.bytes[0] ^= 1;
    assertFrame(hex("01 02"), r.ask(withKey(kSendBinaryReq, b.key, hex("01"))));
    OldRig old;
    old.dev.nodes.push_back(alice());
    assertFrame(hex("01 01"), old.ask(withKey(kSendBinaryReq, a.key, hex("01"))));
}

void test_an_anonymous_request_goes_to_any_node() {  // Q434
    Rig r;
    Contact repeater = alice();  // not on the node list
    r.dev.tag = 0x69154105;
    // The reference's worked example: the basic request, zero hop, 500 ms.
    assertFrame(hex("06 00 05 41 15 69 f4 01 00 00"), r.ask(withKey(kSendAnonReq, repeater.key, hex("03 00"))));
    assertFrame(hex("03 00"), r.dev.requests.at(0));
    r.sink.out.clear();
    Bytes answer = hex("10 41 15 69 00");
    r.c.binaryResponse(0x69154105, answer.data(), answer.size());
    assertFrame(hex("8c 00 05 41 15 69 10 41 15 69 00"), r.sink.last());
    assertFrame(hex("01 01"), r.ask(withKey(kSendAnonReq, repeater.key)));  // no data
    r.dev.sendErr = Err::TableFull;  // no transient slot
    assertFrame(hex("01 03"), r.ask(withKey(kSendAnonReq, repeater.key, hex("03 00"))));
}

void test_responses_are_pushed_only_to_a_connected_app() {
    Rig r;
    r.c.connected(false);
    r.sink.out.clear();
    Bytes b = hex("01 02 03 04 05");
    r.c.telemetryResponse(alice().key, b.data(), b.size());
    r.c.binaryResponse(1, b.data(), b.size());
    r.c.strayResponse(b.data(), b.size());
    r.c.controlHeard(1.0f, -80, 0, b.data(), b.size());
    TEST_ASSERT_TRUE(r.sink.out.empty());
    TEST_ASSERT_EQUAL_size_t(0, r.c.waiting());  // and not queued
}

void test_channel_data_is_sent_flood_or_by_a_path() {  // Q433
    Rig r;
    // The reference's worked examples: channel 1, DATA_TYPE_DEV, "hi".
    assertFrame(hex("00"), r.ask(hex("3e 01 ff ff ff 68 69")));
    TEST_ASSERT_EQUAL_size_t(1, r.dev.channelData.at(0).index);
    TEST_ASSERT_EQUAL_HEX8(kPathUnknown, r.dev.channelData[0].pathLen);
    TEST_ASSERT_EQUAL_HEX16(0xffff, r.dev.channelData[0].type);
    assertFrame(hex("68 69"), r.dev.channelData[0].data);
    assertFrame(hex("00"), r.ask(hex("3e 01 02 5a 7c ff ff 68 69")));
    TEST_ASSERT_EQUAL_HEX8(2, r.dev.channelData[1].pathLen);
    assertFrame(hex("5a 7c"), r.dev.channelData[1].path);
    assertFrame(hex("68 69"), r.dev.channelData[1].data);
    OldRig old;
    assertFrame(hex("01 01"), old.ask(hex("3e 01 ff ff ff 68 69")));
}

void test_channel_data_checks_in_upstreams_order() {
    Rig r;
    assertFrame(hex("01 06"), r.ask(hex("3e 01 ff")));  // 1. under 4 bytes
    assertFrame(hex("01 06"), r.ask(hex("3e 09 c1 00 ff ff 68")));  // 2. hash size 4, before the channel
    assertFrame(hex("01 06"), r.ask(hex("3e 01 7f ff ff 68")));  // 2. 63 hashes of 2 bytes: over 64
    assertFrame(hex("01 06"), r.ask(hex("3e 01 02 5a")));  // ours: the frame doesn't hold its path and type
    assertFrame(hex("01 02"), r.ask(hex("3e 08 ff 00 00 68")));  // 3. no channel 8, before the type
    assertFrame(hex("01 06"), r.ask(hex("3e 01 ff 00 00 68 69")));  // 4. type 0 is reserved
    Bytes big = hex("3e 01 ff ff ff");
    big.resize(5 + 165, 'd');
    assertFrame(hex("00"), r.ask(big));
    big.push_back('d');
    assertFrame(hex("01 06"), r.ask(big));  // 5. over 165 bytes
    r.dev.sendErr = Err::TableFull;
    assertFrame(hex("01 03"), r.ask(hex("3e 01 ff ff ff 68 69")));  // 6. the device's
    TEST_ASSERT_EQUAL_size_t(1, r.dev.channelData.size());
}

void test_channel_data_heard_waits_for_the_app() {  // Q433, within the 16 (Q327)
    Rig r;
    r.sink.out.clear();
    Bytes data = hex("68 69");
    r.c.channelDataHeard(1, 2, 7.25f, 0xffff, data.data(), data.size());
    assertFrame(hex("83"), r.sink.last());
    TEST_ASSERT_EQUAL_size_t(1, r.c.waiting());
    // The reference's worked example, as SYNC_NEXT_MESSAGE gives it.
    assertFrame(hex("1b 1d 00 00 01 02 ff ff 02 68 69"), r.ask(hex("0a")));
    assertFrame(hex("0a"), r.ask(hex("0a")));
    for (int i = 0; i < 20; ++i) r.c.channelDataHeard(0, kPathUnknown, 0, 1, data.data(), data.size());
    TEST_ASSERT_EQUAL_size_t(kQueue, r.c.waiting());
    Bytes tooBig(168, 0);  // upstream's MAX_CHANNEL_DATA_LENGTH is 167: the frame would overflow
    r.c.channelDataHeard(0, kPathUnknown, 0, 1, tooBig.data(), tooBig.size());
    TEST_ASSERT_EQUAL_UINT32(4, r.c.stats().dropped);  // only the 4 the queue let go
}

void test_control_data_is_sent_and_pushed() {  // Q435
    Rig r;
    // The reference's example: discover repeaters, tag 0x44332211.
    assertFrame(hex("00"), r.ask(hex("37 80 04 11 22 33 44")));
    assertFrame(hex("80 04 11 22 33 44"), r.dev.controls.at(0));
    assertFrame(hex("01 01"), r.ask(hex("37 00 04")));  // bit 7 of the payload's first byte
    assertFrame(hex("01 01"), r.ask(hex("37")));
    r.dev.sendErr = Err::TableFull;
    assertFrame(hex("01 03"), r.ask(hex("37 80 04 11 22 33 44")));
    r.sink.out.clear();
    Bytes heard = hex("92 28 11 22 33 44");
    PublicKey k;
    keyOf(k, 0x60);
    heard.insert(heard.end(), k.data(), k.data() + 32);
    r.c.controlHeard(7.25f, -75, 0, heard.data(), heard.size());
    Bytes want = hex("8e 1d b5 00");
    want.insert(want.end(), heard.begin(), heard.end());
    assertFrame(want, r.sink.last());
    TEST_ASSERT_EQUAL_size_t(0, r.c.waiting());  // never queued
}

void test_get_stats_answers_each_kind() {  // Q436
    Rig r;
    r.dev.mv = 3950;
    r.dev.statsNow.uptimeS = 3600;
    r.dev.statsNow.noiseFloor = -116;
    r.dev.statsNow.lastRssi = -75;
    r.dev.statsNow.lastSnr = 7.25f;
    r.dev.statsNow.txAirS = 300;
    r.dev.statsNow.rxAirS = 3600;
    r.dev.statsNow.recv = 1;
    r.dev.statsNow.sent = 2;
    r.dev.statsNow.sentFlood = 3;
    r.dev.statsNow.sentDirect = 4;
    r.dev.statsNow.recvFlood = 5;
    r.dev.statsNow.recvDirect = 6;
    r.dev.statsNow.recvErrors = 0x01020304;
    // The reference's examples.
    assertFrame(hex("18 00 6e 0f 10 0e 00 00 00 00 00"), r.ask(hex("38 00")));
    assertFrame(hex("18 01 8c ff b5 1d 2c 01 00 00 10 0e 00 00"), r.ask(hex("38 01")));
    assertFrame(hex("18 02 01 00 00 00 02 00 00 00 03 00 00 00 04 00 00 00 05 00 00 00 06 00 00 00 04 03 02 01"),
                r.ask(hex("38 02")));
    r.dev.statsNow.errFlags = 0x0102;
    r.dev.statsNow.queued = 3;
    assertFrame(hex("18 00 6e 0f 10 0e 00 00 02 01 03"), r.ask(hex("38 00")));
    assertFrame(hex("01 06"), r.ask(hex("38 03")));
    assertFrame(hex("01 01"), r.ask(hex("38")));
    OldRig old;
    assertFrame(hex("01 01"), old.ask(hex("38 00")));
}

void test_auto_add_is_what_the_device_does() {  // Q437
    Rig r;
    assertFrame(hex("19 1f 00"), r.ask(hex("3b")));
    assertFrame(hex("00"), r.ask(hex("3a 1f")));
    assertFrame(hex("00"), r.ask(hex("3a 1f 00")));
    assertFrame(hex("01 01"), r.ask(hex("3a 1e")));  // a kind not added: the device adds every node heard (Q326)
    assertFrame(hex("01 01"), r.ask(hex("3a 1f 02")));  // a hop limit
    assertFrame(hex("01 01"), r.ask(hex("3a")));  // upstream reads byte 1 anyway
}

void test_repeat_frequencies_are_upstreams() {  // Q438
    Rig r;
    assertFrame(hex("1a 68 9b 06 00 68 9b 06 00 77 44 0d 00 77 44 0d 00 f0 01 0e 00 f0 01 0e 00"), r.ask(hex("3c")));
}

void test_the_flood_scope_key_is_kept_until_the_next_start() {  // Q439
    Rig r;
    Bytes key = hex("9c d8 fc f2 2a 47 33 3b 59 1d 96 a2 b8 48 b7 3f");
    Bytes set = hex("36 00");
    set.insert(set.end(), key.begin(), key.end());
    assertFrame(hex("00"), r.ask(set));
    TEST_ASSERT_EQUAL_HEX8_ARRAY(key.data(), r.c.floodScope().key, 16);
    TEST_ASSERT_FALSE(r.c.floodScope().unscoped);
    assertFrame(hex("00"), r.ask(hex("36 01")));  // the v12 form: send unscoped
    TEST_ASSERT_TRUE(r.c.floodScope().unscoped);
    assertFrame(hex("00"), r.ask(hex("36 00")));  // cleared, and scoped again
    TEST_ASSERT_FALSE(r.c.floodScope().unscoped);
    for (int i = 0; i < 16; ++i) TEST_ASSERT_EQUAL_UINT8(0, r.c.floodScope().key[i]);
    assertFrame(hex("01 01"), r.ask(hex("36")));
    assertFrame(hex("01 01"), r.ask(hex("36 02")));
}

void test_the_default_flood_scope_is_the_devices() {  // Q439
    Rig r;
    assertFrame(hex("1c"), r.ask(hex("40")));  // none
    // The reference's worked example: scope "test", its key SHA256("#test")[0..15].
    Bytes key = hex("9c d8 fc f2 2a 47 33 3b 59 1d 96 a2 b8 48 b7 3f");
    Bytes set = hex("3f 74 65 73 74");
    set.resize(32, 0);
    set.insert(set.end(), key.begin(), key.end());
    TEST_ASSERT_EQUAL_size_t(48, set.size());
    assertFrame(hex("00"), r.ask(set));
    TEST_ASSERT_EQUAL_STRING("test", r.dev.scope.name.c_str());
    TEST_ASSERT_EQUAL_HEX8_ARRAY(key.data(), r.dev.scope.key, 16);
    Bytes want = set;
    want[0] = kDefaultFloodScope;
    assertFrame(want, r.ask(hex("40")));
    assertFrame(hex("00"), r.ask(hex("3f")));  // clears it
    TEST_ASSERT_TRUE(r.dev.scope.name.empty());
    assertFrame(hex("1c"), r.ask(hex("40")));

    Bytes empty = set;
    empty[1] = 0;
    assertFrame(hex("01 06"), r.ask(empty));  // no name
    Bytes noNul = set;
    std::fill(noNul.begin() + 1, noNul.begin() + 32, 'n');
    assertFrame(hex("01 06"), r.ask(noNul));  // no NUL within its 31 bytes: upstream's strlen runs on
    Bytes thirty = noNul;
    thirty[31] = 0;
    assertFrame(hex("00"), r.ask(thirty));  // 30 bytes and its NUL: the longest
    TEST_ASSERT_EQUAL_size_t(30, r.dev.scope.name.size());
    OldRig old;
    assertFrame(hex("1c"), old.ask(hex("40")));
    assertFrame(hex("01 01"), old.ask(set));
}

void test_other_params_are_accepted_only_as_the_device_does() {  // Q423
    Rig r;
    assertFrame(hex("00"), r.ask(hex("26 00")));
    assertFrame(hex("00"), r.ask(hex("26 00 05")));
    assertFrame(hex("00"), r.ask(hex("26 00 05 00 00")));
    assertFrame(hex("01 01"), r.ask(hex("26 01 05 00 00")));  // manual add
    assertFrame(hex("01 01"), r.ask(hex("26 00 06 00 00")));  // base telemetry to all
    assertFrame(hex("01 01"), r.ask(hex("26 00 05 01 00")));  // sharing a position the device doesn't
    assertFrame(hex("01 01"), r.ask(hex("26 00 05 00 01")));  // multi-acks
    assertFrame(hex("01 01"), r.ask(hex("26")));  // upstream reads byte 1 anyway
    r.dev.me.sharesPosition = true;
    assertFrame(hex("00"), r.ask(hex("26 00 05 01 00")));
    assertFrame(hex("01 01"), r.ask(hex("26 00 05 00 00")));
}

// After a start, the node list is read back from the card: a command that names or lists nodes waits for it,
// so the app doesn't hear "not found" for a node the card holds (Q441).
void test_node_list_commands_wait_for_the_card() {
    Rig r;
    r.dev.ready = false;
    Contact a = alice();
    TEST_ASSERT_EQUAL_HEX8(kDeviceInfo, r.ask(hex("16 03"))[0]);  // not about nodes: answered at once
    TEST_ASSERT_TRUE(r.ask(withKey(kGetContactByKey, a.key)).empty());  // held
    TEST_ASSERT_TRUE(r.ask(hex("05")).empty());  // behind it: the app's order is kept
    r.dev.nodes.push_back(a);  // the card is read
    r.dev.ready = true;
    r.sink.out.clear();
    r.c.contactsReadyNow();
    TEST_ASSERT_EQUAL_size_t(2, r.sink.out.size());
    TEST_ASSERT_EQUAL_HEX8(kContact, r.sink.out[0][0]);
    TEST_ASSERT_EQUAL_HEX8(kCurrTime, r.sink.out[1][0]);
    r.sink.out.clear();
    r.c.contactsReadyNow();  // nothing left
    TEST_ASSERT_TRUE(r.sink.out.empty());

    // The list read meanwhile and the wiring not told yet: the next frame answers the held ones first.
    r.dev.ready = false;
    r.ask(hex("04"));
    r.dev.ready = true;
    r.ask(hex("05"));
    TEST_ASSERT_EQUAL_size_t(2, r.sink.out.size());
    assertFrame(hex("02 01 00 00 00"), r.sink.out[0]);
    TEST_ASSERT_EQUAL_HEX8(kCurrTime, r.sink.out[1][0]);
}

void test_at_most_four_commands_wait_for_the_card() {
    Rig r;
    r.dev.ready = false;
    Contact a = alice();
    TEST_ASSERT_TRUE(r.ask(hex("04")).empty());
    TEST_ASSERT_TRUE(r.ask(withKey(kGetContactByKey, a.key)).empty());
    Bytes path = withKey(kGetAdvertPath, a.key);
    path.insert(path.begin() + 1, 0);
    TEST_ASSERT_TRUE(r.ask(path).empty());
    TEST_ASSERT_TRUE(r.ask(withKey(kResetPath, a.key)).empty());
    assertFrame(hex("01 04"), r.ask(withKey(kRemoveContact, a.key)));  // a fifth: the app shouldn't send it
    TEST_ASSERT_EQUAL_UINT8(kRemoveContact, r.c.lastRefusal().command);
    // A phone that goes away takes its commands with it.
    r.c.connected(false);
    r.c.connected(true);
    r.dev.ready = true;
    r.sink.out.clear();
    r.c.contactsReadyNow();
    TEST_ASSERT_TRUE(r.sink.out.empty());
}

// ---- M7 step 2: administering a repeater (Q460-Q480) ----

namespace {

Bytes repeat(uint8_t byte, size_t n) { return Bytes(n, byte); }

Bytes cat(Bytes a, const Bytes& b) {
    a.insert(a.end(), b.begin(), b.end());
    return a;
}

}  // namespace

void test_a_login_goes_to_any_node() {  // Q462, Q465
    Rig r;
    Contact repeater = alice();
    repeater.type = 2;
    Contact sensor = alice();
    sensor.type = 4;
    sensor.key.bytes[0] = 0x5a;
    r.dev.nodes = {repeater, sensor};
    assertFrame(hex("06 01 ab cd ef 01 28 23 00 00"), r.ask(withKey(kSendLogin, repeater.key, hex("70 77"))));
    assertFrame(hex("06 01 5a cd ef 01 28 23 00 00"), r.ask(withKey(kSendLogin, sensor.key)));  // no password
    TEST_ASSERT_EQUAL_size_t(2, r.dev.logins.size());
    TEST_ASSERT_EQUAL_STRING("pw", r.dev.logins[0].c_str());
    TEST_ASSERT_EQUAL_STRING("", r.dev.logins[1].c_str());
    // Without real time the device refuses it: the repeater would drop it as a replay (Q465).
    r.dev.loginErr = Err::BadState;
    assertFrame(hex("01 04"), r.ask(withKey(kSendLogin, repeater.key, hex("70 77"))));
    TEST_ASSERT_EQUAL_UINT8(kSendLogin, r.c.lastRefusal().command);
    Contact stranger = alice();
    stranger.key.bytes[0] = 0x11;
    assertFrame(hex("01 02"), r.ask(withKey(kSendLogin, stranger.key)));
}

void test_the_login_answer_is_upstreams_14_bytes() {  // Q464
    Rig r;
    LoginAnswer a;
    a.key = alice().key;
    a.ok = true;
    a.admin = true;
    a.permissions = 3;
    a.serverClock = 0x69154110;
    a.firmwareLevel = 2;
    r.sink.out.clear();
    r.c.loginAnswer(a);  // the reference's worked example, with Alice's key
    assertFrame(hex("85 01 ab cd ef 01 23 45 10 41 15 69 03 02"), r.sink.last());
    a.admin = false;  // a guest
    a.permissions = 0;
    r.c.loginAnswer(a);
    assertFrame(hex("85 00 ab cd ef 01 23 45 10 41 15 69 00 02"), r.sink.last());
    a.ok = false;  // a refusal by answer: 86, never with the admin byte
    a.admin = true;
    r.c.loginAnswer(a);
    assertFrame(hex("86 00 ab cd ef 01 23 45"), r.sink.last());
    TEST_ASSERT_EQUAL_size_t(3, r.sink.out.size());
    r.c.connected(false);
    r.sink.out.clear();
    a.ok = true;
    r.c.loginAnswer(a);
    r.c.loginResult(a.key, true, 3);
    TEST_ASSERT_TRUE(r.sink.out.empty());
    TEST_ASSERT_EQUAL_size_t(0, r.c.waiting());  // not queued
}

void test_a_status_request_is_sent_and_its_answer_pushed() {  // Q478
    Rig r;
    Contact a = alice();
    r.dev.nodes.push_back(a);
    r.dev.tag = 0x69154107;
    // The reference's example: direct, the request's tag, 2804 ms.
    assertFrame(hex("06 00 07 41 15 69 f4 0a 00 00"), r.ask(withKey(kSendStatusReq, a.key)));
    TEST_ASSERT_EQUAL_size_t(1, r.dev.statuses.size());
    TEST_ASSERT_TRUE(r.dev.statuses[0] == a.key);
    r.sink.out.clear();
    Bytes stats = hex("6e 0f 00 00 8c ff b5 ff");
    r.c.statusResponse(a.key, stats.data(), stats.size());
    assertFrame(hex("87 00 ab cd ef 01 23 45 6e 0f 00 00 8c ff b5 ff"), r.sink.last());
    Bytes repeaterStats = repeat(0x42, 56);  // a repeater's whole struct: 64 bytes in all
    r.c.statusResponse(a.key, repeaterStats.data(), repeaterStats.size());
    assertFrame(cat(hex("87 00 ab cd ef 01 23 45"), repeaterStats), r.sink.last());

    Bytes shortKey = withKey(kSendStatusReq, a.key);
    shortKey.pop_back();
    assertFrame(hex("01 01"), r.ask(shortKey));
    Contact b = a;
    b.key.bytes[0] ^= 1;
    assertFrame(hex("01 02"), r.ask(withKey(kSendStatusReq, b.key)));
    r.dev.realTime = false;
    assertFrame(hex("01 04"), r.ask(withKey(kSendStatusReq, a.key)));
    TEST_ASSERT_EQUAL_UINT8(kSendStatusReq, r.c.lastRefusal().command);
    OldRig old;
    old.dev.nodes.push_back(a);
    assertFrame(hex("01 01"), old.ask(withKey(kSendStatusReq, a.key)));

    r.c.connected(false);
    r.sink.out.clear();
    r.c.statusResponse(a.key, stats.data(), stats.size());
    TEST_ASSERT_TRUE(r.sink.out.empty());
}

void test_a_trace_is_sent_with_the_apps_tag() {  // Q479
    Rig r;
    // The reference's example: one repeater 5a, out and back.
    assertFrame(hex("06 00 04 03 02 01 c2 0b 00 00"), r.ask(hex("24 04 03 02 01 00 00 00 00 00 5a 5a")));
    TEST_ASSERT_EQUAL_size_t(1, r.dev.traces.size());
    TEST_ASSERT_EQUAL_HEX32(0x01020304, r.dev.traces[0].tag);
    TEST_ASSERT_EQUAL_HEX32(0, r.dev.traces[0].auth);
    TEST_ASSERT_EQUAL_HEX8(0, r.dev.traces[0].flags);
    assertFrame(hex("5a 5a"), r.dev.traces[0].hashes);
    // 2-byte hashes and an auth code.
    assertFrame(hex("06 00 04 03 02 01 c2 0b 00 00"), r.ask(hex("24 04 03 02 01 aa bb cc dd 01 5a 11 7c 22")));
    TEST_ASSERT_EQUAL_HEX32(0xddccbbaa, r.dev.traces[1].auth);
    TEST_ASSERT_EQUAL_HEX8(1, r.dev.traces[1].flags);
    assertFrame(hex("5a 11 7c 22"), r.dev.traces[1].hashes);
    // 64 hashes are taken, 1 or 2 bytes each.
    Bytes head = hex("24 04 03 02 01 00 00 00 00");
    TEST_ASSERT_EQUAL_HEX8(kSent, r.ask(cat(cat(head, hex("00")), repeat(0x5a, 64)))[0]);
    TEST_ASSERT_EQUAL_HEX8(kSent, r.ask(cat(cat(head, hex("01")), repeat(0x5a, 128)))[0]);
    TEST_ASSERT_EQUAL_size_t(4, r.dev.traces.size());
}

void test_a_traces_guards_are_upstreams() {  // Q479
    Rig r;
    Bytes head = hex("24 04 03 02 01 00 00 00 00");
    assertFrame(hex("01 01"), r.ask(cat(head, hex("00"))));  // no hash
    assertFrame(hex("01 01"), r.ask(hex("24 04 03 02 01")));
    assertFrame(hex("01 06"), r.ask(cat(head, hex("01 5a 11 7c"))));  // not whole 2-byte hashes
    assertFrame(hex("01 06"), r.ask(cat(head, hex("02 5a 11 7c 22 33 44"))));  // nor 4-byte ones
    assertFrame(hex("01 06"), r.ask(cat(cat(head, hex("00")), repeat(0x5a, 65))));  // 65 hashes
    assertFrame(hex("01 06"), r.ask(cat(cat(head, hex("01")), repeat(0x5a, 130))));
    TEST_ASSERT_EQUAL_UINT8(kSendTracePath, r.c.lastRefusal().command);
    TEST_ASSERT_TRUE(r.dev.traces.empty());
    r.dev.sendErr = Err::TableFull;  // no packet to be had
    assertFrame(hex("01 03"), r.ask(cat(head, hex("00 5a 5a"))));
    OldRig old;
    assertFrame(hex("01 01"), old.ask(cat(head, hex("00 5a 5a"))));
}

void test_trace_data_is_pushed_as_upstream() {  // Q479
    Rig r;
    TraceData t;
    t.tag = 0x01020304;
    t.hashLen = 2;
    t.hashes[0] = t.hashes[1] = 0x5a;
    t.snrCount = 2;
    t.snrs[0] = 28;
    t.snrs[1] = 24;
    t.lastSnr = 7.5f;
    r.sink.out.clear();
    r.c.traceData(t);  // the reference's example: SNR 7, 6, then 7.5 dB here
    assertFrame(hex("89 00 02 00 04 03 02 01 00 00 00 00 5a 5a 1c 18 1e"), r.sink.last());
    // 2-byte hashes: a hop, so an SNR, per hash.
    TraceData u;
    u.tag = 0x01020304;
    u.authCode = 0xddccbbaa;
    u.flags = 1;
    u.hashLen = 4;
    memcpy(u.hashes, hex("5a 11 7c 22").data(), 4);
    u.snrCount = 2;
    u.snrs[0] = -40;
    u.snrs[1] = 12;
    u.lastSnr = -2.25f;
    r.c.traceData(u);
    assertFrame(hex("89 00 04 01 04 03 02 01 aa bb cc dd 5a 11 7c 22 d8 0c f7"), r.sink.last());
    // 64 one-byte hashes: 141 bytes, which a frame holds.
    TraceData full;
    full.hashLen = 64;
    full.snrCount = 64;
    r.c.traceData(full);
    TEST_ASSERT_EQUAL_size_t(141, r.sink.last().size());
    TEST_ASSERT_EQUAL_size_t(3, r.sink.out.size());
    full.hashLen = 65;  // more than the device keeps: not pushed
    r.c.traceData(full);
    TEST_ASSERT_EQUAL_size_t(3, r.sink.out.size());
    r.c.connected(false);
    r.c.traceData(t);
    TEST_ASSERT_EQUAL_size_t(3, r.sink.out.size());
    TEST_ASSERT_EQUAL_size_t(0, r.c.waiting());
}

void test_a_path_discovery_is_sent_by_flood_and_its_answer_pushed() {  // Q479
    Rig r;
    Contact a = alice();  // a path known: discovery goes by flood all the same
    r.dev.nodes.push_back(a);
    r.dev.tag = 0x69154108;
    Bytes ask = withKey(kSendPathDiscoveryReq, a.key);
    ask.insert(ask.begin() + 1, 0);
    assertFrame(hex("06 01 08 41 15 69 f4 0a 00 00"), r.ask(ask));
    TEST_ASSERT_EQUAL_size_t(1, r.dev.discoveries.size());
    TEST_ASSERT_TRUE(r.dev.discoveries[0] == a.key);

    r.sink.out.clear();
    Bytes out = hex("5a 7c"), in = hex("5a 11");
    r.c.pathDiscovered(a.key, 2, out.data(), 0x41, in.data());  // out 2 hops, back 1 hop of 2 bytes
    assertFrame(hex("8d 00 ab cd ef 01 23 45 02 5a 7c 41 5a 11"), r.sink.last());
    r.c.pathDiscovered(a.key, 0, nullptr, 0, nullptr);  // a neighbour, both ways
    assertFrame(hex("8d 00 ab cd ef 01 23 45 00 00"), r.sink.last());
    Bytes longest = repeat(0x33, 64);
    r.c.pathDiscovered(a.key, 0x60, longest.data(), 0x3f, longest.data());  // 32 hops of 2 bytes, 63 of 1
    Bytes back(longest.begin(), longest.end() - 1);
    assertFrame(cat(cat(cat(hex("8d 00 ab cd ef 01 23 45 60"), longest), hex("3f")), back), r.sink.last());
    TEST_ASSERT_EQUAL_size_t(3, r.sink.out.size());
    // A length that isn't valid drops it, as upstream: a 4-byte hash, or more than 64 bytes.
    r.c.pathDiscovered(a.key, 0xc1, longest.data(), 0, nullptr);
    r.c.pathDiscovered(a.key, 0, nullptr, kPathUnknown, longest.data());
    r.c.pathDiscovered(a.key, 0x61, longest.data(), 0, nullptr);
    TEST_ASSERT_EQUAL_size_t(3, r.sink.out.size());
    r.c.connected(false);
    r.c.pathDiscovered(a.key, 2, out.data(), 0x41, in.data());
    TEST_ASSERT_EQUAL_size_t(3, r.sink.out.size());
    r.c.connected(true);

    Bytes reserved = ask;
    reserved[1] = 1;
    assertFrame(hex("01 01"), r.ask(reserved));
    Bytes shortKey = ask;
    shortKey.pop_back();
    assertFrame(hex("01 01"), r.ask(shortKey));
    Bytes unknown = ask;
    unknown[2] ^= 1;
    assertFrame(hex("01 02"), r.ask(unknown));
    r.dev.realTime = false;
    assertFrame(hex("01 04"), r.ask(ask));
    TEST_ASSERT_EQUAL_UINT8(kSendPathDiscoveryReq, r.c.lastRefusal().command);
    OldRig old;
    old.dev.nodes.push_back(a);
    assertFrame(hex("01 01"), old.ask(ask));
}

void test_the_rx_log_goes_only_to_a_connected_app() {  // Q480
    Rig r;
    Bytes raw = hex("11 00 de ad be ef");
    r.sink.out.clear();
    r.c.rxLog(7.25f, -75, raw.data(), raw.size());
    assertFrame(hex("88 1d b5 11 00 de ad be ef"), r.sink.last());
    Bytes most = repeat(0x77, 173);  // a whole frame
    r.c.rxLog(-3.5f, -120, most.data(), most.size());
    assertFrame(cat(hex("88 f2 88"), most), r.sink.last());
    Bytes over = repeat(0x77, 174);  // not cut: not pushed
    r.c.rxLog(-3.5f, -120, over.data(), over.size());
    TEST_ASSERT_EQUAL_size_t(2, r.sink.out.size());
    r.c.connected(false);
    r.c.rxLog(7.25f, -75, raw.data(), raw.size());
    TEST_ASSERT_EQUAL_size_t(2, r.sink.out.size());
    TEST_ASSERT_EQUAL_size_t(0, r.c.waiting());  // never queued
}

// The status request and path discovery name a node, so they wait for the node list as 50 does (Q441); a
// trace names none, but behind a held command it waits too.
void test_status_and_discovery_wait_for_the_card() {
    Rig r;
    r.dev.ready = false;
    Contact a = alice();
    Bytes discover = withKey(kSendPathDiscoveryReq, a.key);
    discover.insert(discover.begin() + 1, 0);
    TEST_ASSERT_TRUE(r.ask(withKey(kSendStatusReq, a.key)).empty());
    TEST_ASSERT_TRUE(r.ask(discover).empty());
    TEST_ASSERT_TRUE(r.ask(hex("24 04 03 02 01 00 00 00 00 00 5a 5a")).empty());
    r.dev.nodes.push_back(a);
    r.dev.ready = true;
    r.sink.out.clear();
    r.c.contactsReadyNow();
    TEST_ASSERT_EQUAL_size_t(3, r.sink.out.size());
    assertFrame(hex("06 00 00 41 15 69 f4 0a 00 00"), r.sink.out[0]);
    assertFrame(hex("06 01 00 41 15 69 f4 0a 00 00"), r.sink.out[1]);
    assertFrame(hex("06 00 04 03 02 01 c2 0b 00 00"), r.sink.out[2]);
    TEST_ASSERT_EQUAL_size_t(1, r.dev.statuses.size());
    TEST_ASSERT_EQUAL_size_t(1, r.dev.discoveries.size());

    Rig t;  // nothing held: a trace is sent at once
    t.dev.ready = false;
    TEST_ASSERT_EQUAL_HEX8(kSent, t.ask(hex("24 04 03 02 01 00 00 00 00 00 5a 5a"))[0]);
}

// ---- M7 step 3: every other command (Q481-Q490) ----

namespace {

// A device that offers step 3's calls too. Its own export is answered before exportContact() returns, as the
// device's is (a fresh advert); a node's export and a share are answered later, by the test, as the card is read.
struct S3Device : M7Device {
    Companion* companion = nullptr;
    Bytes ownAdvert = hex("11 00 40 41 42 43");  // what the device's own export gives: its raw advert
    std::vector<bool> exportsOfSelf;  // each export asked: the device's own, or a node's
    std::vector<PublicKey> shares;
    bool known(const PublicKey& key) {
        for (auto& n : nodes)
            if (n.key == key) return true;
        return false;
    }
    Err exportContact(const PublicKey* key) override {
        if (key && !known(*key)) return Err::NotFound;
        exportsOfSelf.push_back(key == nullptr);
        if (!key && companion) companion->contactExported(Err::None, ownAdvert.data(), ownAdvert.size());
        return Err::None;
    }
    Err shareContact(const PublicKey& key) override {
        if (!known(key)) return Err::NotFound;
        shares.push_back(key);
        return Err::None;
    }
    std::vector<Bytes> imports;
    Err importErr = Err::None;
    Err importContact(const uint8_t* raw, size_t len) override {
        if (importErr != Err::None) return importErr;
        imports.emplace_back(raw, raw + len);
        return Err::None;
    }
    struct Radio {
        uint32_t freqKhz, bwHz;
        uint8_t sf, cr;
    };
    std::vector<Radio> radios;
    std::vector<int8_t> powers;
    Err radioErr = Err::None;
    Err setRadio(uint32_t freqKhz, uint32_t bwHz, uint8_t sf, uint8_t cr) override {
        if (radioErr != Err::None) return radioErr;
        radios.push_back({freqKhz, bwHz, sf, cr});
        return Err::None;
    }
    Err setTxPower(int8_t dbm) override {
        if (radioErr != Err::None) return radioErr;
        powers.push_back(dbm);
        return Err::None;
    }
    void tuning(uint32_t& rx, uint32_t& af) override {
        rx = 0;  // nothing relayed: no delay
        af = 9000;  // the 10% airtime cap
    }
    std::vector<std::pair<int32_t, int32_t>> positions;
    Err positionErr = Err::None;
    Err setPosition(int32_t lat, int32_t lon) override {
        if (positionErr != Err::None) return positionErr;
        positions.emplace_back(lat, lon);
        return Err::None;
    }
    int reboots = 0, resets = 0;
    Err resetErr = Err::None;
    Err reboot() override {
        ++reboots;
        return Err::None;
    }
    Err factoryReset() override {
        if (resetErr != Err::None) return resetErr;
        ++resets;
        return Err::None;
    }
    Bytes signedData;
    Err signErr = Err::None;
    Err sign(const uint8_t* data, size_t len, uint8_t signature[64]) override {
        if (signErr != Err::None) return signErr;
        signedData.assign(data, data + len);
        for (int i = 0; i < 64; ++i) signature[i] = static_cast<uint8_t>(0xA0 + i);
        return Err::None;
    }
    bool gnss = true;
    std::string customVars() override { return gnss ? "gps:1" : "gps:0"; }
    Err setCustomVar(const std::string& name, const std::string& value) override {
        if (name != "gps" || (value != "0" && value != "1")) return Err::IllegalArg;
        gnss = value == "1";
        return Err::None;
    }
    struct RawData {
        uint8_t pathLen;
        Bytes path, payload;
    };
    std::vector<RawData> rawData;
    std::vector<Bytes> rawPackets;
    Err rawErr = Err::None;
    Err sendRawData(uint8_t pathLen, const uint8_t* path, const uint8_t* payload, size_t len) override {
        if (rawErr != Err::None) return rawErr;
        size_t bytes = (pathLen & 63) * ((pathLen >> 6) + 1);
        rawData.push_back({pathLen, Bytes(path, path + bytes), Bytes(payload, payload + len)});
        return Err::None;
    }
    Err sendRawPacket(const uint8_t* raw, size_t len) override {
        if (rawErr != Err::None) return rawErr;
        rawPackets.emplace_back(raw, raw + len);
        return Err::None;
    }
    uint8_t hashMode = 0;
    Err setPathHashMode(uint8_t mode) override {
        hashMode = mode;
        return Err::None;
    }
    uint8_t pathHashMode() override { return hashMode; }
};

struct S3Rig : RigOf<S3Device> {
    S3Rig() { dev.companion = &c; }
};

Bytes ascii(uint8_t code, const char* text) {
    Bytes f = {code};
    for (const char* p = text; *p; ++p) f.push_back(static_cast<uint8_t>(*p));
    return f;
}

}  // namespace

// A device without step 3's calls answers each as before, once upstream's own checks pass.
void test_a_device_without_step_3_refuses_as_before() {
    OldRig r;
    Contact a = alice();
    r.dev.nodes.push_back(a);
    assertFrame(hex("01 01"), r.ask(withKey(kShareContact, a.key)));
    assertFrame(hex("01 01"), r.ask(hex("11")));
    assertFrame(hex("01 01"), r.ask(withKey(kExportContact, a.key)));
    assertFrame(hex("01 01"), r.ask(cat(hex("12"), repeat(0x11, 98))));
    assertFrame(hex("01 01"), r.ask(hex("0b f2 44 0d 00 24 f4 00 00 08 08")));
    assertFrame(hex("01 01"), r.ask(hex("0c 16")));
    assertFrame(hex("01 01"), r.ask(hex("0e 00 00 00 00 00 00 00 00")));
    assertFrame(hex("01 01"), r.ask(ascii(kReboot, "reboot")));
    assertFrame(hex("01 01"), r.ask(ascii(kFactoryReset, "reset")));
    assertFrame(hex("13 00 00 08 00 00"), r.ask(hex("21")));  // signing starts: the device is asked at the end
    assertFrame(hex("01 01"), r.ask(hex("23")));
    assertFrame(hex("15"), r.ask(hex("28")));  // as upstream on a board without sensor settings
    assertFrame(hex("01 01"), r.ask(ascii(kSetCustomVar, "gps:1")));
    assertFrame(hex("01 01"), r.ask(hex("19 00 de ad be ef")));
    assertFrame(hex("01 01"), r.ask(hex("41 00 3e 00 de ad be ef")));
    assertFrame(hex("01 01"), r.ask(hex("3d 00 01")));
    assertFrame(hex("17 00 00 00 00 e8 03 00 00"), r.ask(hex("2b")));  // the reference's example: af 1.0
}

// EXPORT_CONTACT for the device itself (Q481): `11` alone, or anything shorter than a key, is its own advert, which
// the device makes at once.
void test_the_devices_own_export_is_answered_at_once() {
    S3Rig r;
    assertFrame(cat(hex("0b"), r.dev.ownAdvert), r.ask(hex("11")));
    assertFrame(cat(hex("0b"), r.dev.ownAdvert), r.ask(hex("11 ab cd")));
    TEST_ASSERT_EQUAL_size_t(2, r.dev.exportsOfSelf.size());
    TEST_ASSERT_TRUE(r.dev.exportsOfSelf[0] && r.dev.exportsOfSelf[1]);
    TEST_ASSERT_FALSE(r.c.answerOnItsWay());
    assertFrame(hex("09 c0 3e 15 69"), r.ask(hex("05")));  // nothing held behind it
}

// A node's export is its last advert, read back from the card: the answer comes later. Meanwhile the app gets
// nothing, and what it sends waits behind it, in order.
void test_a_nodes_export_is_answered_when_the_card_is_read() {
    S3Rig r;
    Contact a = alice();
    r.dev.nodes.push_back(a);
    TEST_ASSERT_TRUE(r.ask(withKey(kExportContact, a.key)).empty());
    TEST_ASSERT_TRUE(r.c.answerOnItsWay());
    TEST_ASSERT_FALSE(r.dev.exportsOfSelf[0]);
    TEST_ASSERT_TRUE(r.ask(hex("05")).empty());  // held behind it
    Bytes advert = hex("12 02 5a 7c ab cd ef 01");  // as received, by two hops
    r.sink.out.clear();
    r.c.contactExported(Err::None, advert.data(), advert.size());
    TEST_ASSERT_EQUAL_size_t(2, r.sink.out.size());
    assertFrame(cat(hex("0b"), advert), r.sink.out[0]);
    TEST_ASSERT_EQUAL_HEX8(kCurrTime, r.sink.out[1][0]);
    // Nothing kept on the card: upstream's "not found".
    TEST_ASSERT_TRUE(r.ask(withKey(kExportContact, a.key)).empty());
    r.c.contactExported(Err::NotFound, nullptr, 0);
    assertFrame(hex("01 02"), r.sink.last());
    TEST_ASSERT_EQUAL_UINT8(kExportContact, r.c.lastRefusal().command);
    // Not on the list: at once.
    PublicKey other;
    keyOf(other, 0x90);
    assertFrame(hex("01 02"), r.ask(withKey(kExportContact, other)));
    // A second answer, or one nobody asked for: nothing.
    r.sink.out.clear();
    r.c.contactExported(Err::None, advert.data(), advert.size());
    TEST_ASSERT_TRUE(r.sink.out.empty());
}

// 175 bytes of advert fill a frame; longer (one that came over many hops keeps its path) can't go: upstream's
// writeFrame drops it and the app waits for nothing, here it hears `01 03`.
void test_an_export_longer_than_a_frame_is_refused() {
    S3Rig r;
    Contact a = alice();
    r.dev.nodes.push_back(a);
    Bytes most = repeat(0x5a, 175), over = repeat(0x5a, 176);
    r.ask(withKey(kExportContact, a.key));
    r.c.contactExported(Err::None, most.data(), most.size());
    assertFrame(cat(hex("0b"), most), r.sink.last());
    r.ask(withKey(kExportContact, a.key));
    r.c.contactExported(Err::None, over.data(), over.size());
    assertFrame(hex("01 03"), r.sink.last());
}

// The phone going away drops the answer on its way, and the commands behind it; a late answer reaches nobody, and
// the next connection is answered at once.
void test_a_pending_export_goes_with_the_phone() {
    S3Rig r;
    Contact a = alice();
    r.dev.nodes.push_back(a);
    r.ask(withKey(kExportContact, a.key));
    r.ask(hex("05"));
    r.c.connected(false);
    r.c.connected(true);
    TEST_ASSERT_FALSE(r.c.answerOnItsWay());
    r.sink.out.clear();
    Bytes advert = hex("12 00 ab cd");
    r.c.contactExported(Err::None, advert.data(), advert.size());
    TEST_ASSERT_TRUE(r.sink.out.empty());
    assertFrame(hex("09 c0 3e 15 69"), r.ask(hex("05")));
}

// A second export, or anything else, while one is on its way: held, at most four, as behind the node list (Q441).
void test_commands_wait_behind_an_answer_on_its_way() {
    S3Rig r;
    Contact a = alice();
    r.dev.nodes.push_back(a);
    r.ask(withKey(kExportContact, a.key));
    TEST_ASSERT_TRUE(r.ask(withKey(kExportContact, a.key)).empty());
    TEST_ASSERT_TRUE(r.ask(hex("05")).empty());
    TEST_ASSERT_TRUE(r.ask(hex("05")).empty());
    TEST_ASSERT_TRUE(r.ask(hex("05")).empty());
    assertFrame(hex("01 04"), r.ask(hex("05")));  // a fifth
    Bytes first = hex("12 00 01"), second = hex("12 00 02");
    r.sink.out.clear();
    r.c.contactExported(Err::None, first.data(), first.size());
    TEST_ASSERT_EQUAL_size_t(1, r.sink.out.size());  // the second export is on its way now: the rest wait for it
    assertFrame(hex("0b 12 00 01"), r.sink.out[0]);
    r.c.contactExported(Err::None, second.data(), second.size());
    TEST_ASSERT_EQUAL_size_t(5, r.sink.out.size());
    assertFrame(hex("0b 12 00 02"), r.sink.out[1]);
    for (size_t i = 2; i < 5; ++i) TEST_ASSERT_EQUAL_HEX8(kCurrTime, r.sink.out[i][0]);
}

// SHARE_CONTACT (Q481): the node's last advert sent again once read from the card; `00`, or why not.
void test_a_contact_is_shared_once_its_advert_is_read() {
    S3Rig r;
    Contact a = alice();
    r.dev.nodes.push_back(a);
    TEST_ASSERT_TRUE(r.ask(withKey(kShareContact, a.key)).empty());
    TEST_ASSERT_EQUAL_size_t(1, r.dev.shares.size());
    TEST_ASSERT_TRUE(r.dev.shares[0] == a.key);
    r.c.contactShared(Err::None);
    assertFrame(hex("00"), r.sink.last());
    r.ask(withKey(kShareContact, a.key));
    r.c.contactShared(Err::TableFull);  // no advert kept, or no packet
    assertFrame(hex("01 03"), r.sink.last());
    TEST_ASSERT_EQUAL_UINT8(kShareContact, r.c.lastRefusal().command);
    r.c.contactExported(Err::None, nullptr, 0);  // not the answer on its way: ignored
    PublicKey other;
    keyOf(other, 0x90);
    assertFrame(hex("01 02"), r.ask(withKey(kShareContact, other)));
    assertFrame(hex("01 02"), r.ask(hex("10 ab cd ef")));  // upstream reads the key past the frame: nothing found
}

// IMPORT_CONTACT (Q481): longer than 98 bytes, as upstream; `00` once the device takes it.
void test_a_contact_is_imported() {
    S3Rig r;
    Bytes advert = repeat(0x11, 99);
    advert[0] = 0x11;  // FLOOD ADVERT
    assertFrame(hex("00"), r.ask(cat(hex("12"), advert)));
    TEST_ASSERT_EQUAL_size_t(1, r.dev.imports.size());
    assertFrame(advert, r.dev.imports[0]);
    assertFrame(hex("01 01"), r.ask(cat(hex("12"), repeat(0x11, 97))));  // 98 bytes in all: upstream's guard
    r.dev.importErr = Err::IllegalArg;  // not an advert
    assertFrame(hex("01 06"), r.ask(cat(hex("12"), advert)));
}

// Share, export and import name nodes: after a start they wait for the node list (Q441).
void test_export_share_and_import_wait_for_the_card() {
    S3Rig r;
    r.dev.ready = false;
    Contact a = alice();
    TEST_ASSERT_TRUE(r.ask(withKey(kShareContact, a.key)).empty());
    TEST_ASSERT_TRUE(r.ask(hex("11")).empty());
    r.dev.nodes.push_back(a);
    r.dev.ready = true;
    r.sink.out.clear();
    r.c.contactsReadyNow();
    TEST_ASSERT_TRUE(r.sink.out.empty());  // the share is on its way, the export behind it
    r.c.contactShared(Err::None);
    TEST_ASSERT_EQUAL_size_t(2, r.sink.out.size());
    assertFrame(hex("00"), r.sink.out[0]);
    assertFrame(cat(hex("0b"), r.dev.ownAdvert), r.sink.out[1]);
}

// SET_RADIO_PARAMS (Q482): upstream's ranges, then the device's own rules. The optional client-repeat byte only
// as 0: the device doesn't repeat (Q438).
void test_radio_params_are_checked_then_the_devices() {
    S3Rig r;
    assertFrame(hex("00"), r.ask(hex("0b f2 44 0d 00 24 f4 00 00 08 08")));  // 869.618 MHz, 62.5 kHz, SF8, CR8
    TEST_ASSERT_EQUAL_size_t(1, r.dev.radios.size());
    TEST_ASSERT_EQUAL_UINT32(869618, r.dev.radios[0].freqKhz);
    TEST_ASSERT_EQUAL_UINT32(62500, r.dev.radios[0].bwHz);
    TEST_ASSERT_EQUAL_UINT8(8, r.dev.radios[0].sf);
    TEST_ASSERT_EQUAL_UINT8(8, r.dev.radios[0].cr);
    assertFrame(hex("00"), r.ask(hex("0b f2 44 0d 00 24 f4 00 00 08 08 00")));
    assertFrame(hex("01 06"), r.ask(hex("0b f2 44 0d 00 24 f4 00 00 08 08 01")));  // client repeat
    assertFrame(hex("01 06"), r.ask(hex("0b ef 49 02 00 24 f4 00 00 08 08")));  // 149.999 MHz
    assertFrame(hex("01 06"), r.ask(hex("0b f2 44 0d 00 57 1b 00 00 08 08")));  // 6.999 kHz
    assertFrame(hex("01 06"), r.ask(hex("0b f2 44 0d 00 24 f4 00 00 0d 08")));  // SF13
    assertFrame(hex("01 06"), r.ask(hex("0b f2 44 0d 00 24 f4 00 00 08 04")));  // CR 4/4
    assertFrame(hex("01 06"), r.ask(hex("0b f2 44 0d 00 24 f4 00 00 08")));  // upstream reads CR past the frame
    TEST_ASSERT_EQUAL_size_t(2, r.dev.radios.size());
    r.dev.radioErr = Err::IllegalArg;  // outside Settings' rules
    assertFrame(hex("01 06"), r.ask(hex("0b f2 44 0d 00 24 f4 00 00 0b 08")));
    TEST_ASSERT_EQUAL_UINT8(kSetRadioParams, r.c.lastRefusal().command);
}

// SET_RADIO_TX_POWER (Q482): -9 to the device's most (SELF_INFO's), then the device's rules.
void test_tx_power_is_checked_then_the_devices() {
    S3Rig r;
    assertFrame(hex("00"), r.ask(hex("0c 16")));  // +22 dBm
    assertFrame(hex("00"), r.ask(hex("0c f7")));  // -9 dBm
    TEST_ASSERT_EQUAL_size_t(2, r.dev.powers.size());
    TEST_ASSERT_EQUAL_INT8(22, r.dev.powers[0]);
    TEST_ASSERT_EQUAL_INT8(-9, r.dev.powers[1]);
    assertFrame(hex("01 06"), r.ask(hex("0c 17")));  // over the most
    assertFrame(hex("01 06"), r.ask(hex("0c f6")));  // -10
    assertFrame(hex("01 06"), r.ask(hex("0c")));  // upstream reads byte 1 past the frame
    TEST_ASSERT_EQUAL_size_t(2, r.dev.powers.size());
    r.dev.radioErr = Err::IllegalArg;
    assertFrame(hex("01 06"), r.ask(hex("0c 0e")));
}

// GET_TUNING_PARAMS answers what the device uses; SET is refused, its airtime factor could lift the cap (Q482).
void test_tuning_is_read_never_set() {
    S3Rig r;
    assertFrame(hex("17 00 00 00 00 28 23 00 00"), r.ask(hex("2b")));  // rx delay 0, af 9.0
    assertFrame(hex("01 01"), r.ask(hex("15 00 00 00 00 e8 03 00 00")));
    TEST_ASSERT_EQUAL_UINT8(kSetTuningParams, r.c.lastRefusal().command);
    assertFrame(hex("01 01"), r.ask(hex("15")));
}

// SET_ADVERT_LATLON (Q483): within +-90 and +-180 degrees, then the device's; the altitude is ignored.
void test_the_position_is_checked_then_the_devices() {
    S3Rig r;
    assertFrame(hex("00"), r.ask(hex("0e d0 e8 07 03 d0 9f bd ff")));  // 50.85, -4.35
    assertFrame(hex("00"), r.ask(hex("0e d0 e8 07 03 d0 9f bd ff 64 00 00 00")));  // and 100 m
    TEST_ASSERT_EQUAL_size_t(2, r.dev.positions.size());
    TEST_ASSERT_EQUAL_INT32(50850000, r.dev.positions[0].first);
    TEST_ASSERT_EQUAL_INT32(-4350000, r.dev.positions[0].second);
    assertFrame(hex("01 06"), r.ask(hex("0e 81 4a 5d 05 00 00 00 00")));  // 90.000001
    assertFrame(hex("01 06"), r.ask(hex("0e 00 00 00 00 ff 6a 45 f5")));  // -180.000001
    assertFrame(hex("01 01"), r.ask(hex("0e d0 e8 07 03 d0 9f bd")));  // upstream's guard: 9 bytes
    r.dev.positionErr = Err::IllegalArg;
    assertFrame(hex("01 06"), r.ask(hex("0e 00 00 00 00 00 00 00 00")));
    TEST_ASSERT_EQUAL_size_t(2, r.dev.positions.size());
}

// REBOOT (Q486): "reboot", matched on its 6 bytes, and no reply.
void test_reboot_restarts_without_a_reply() {
    S3Rig r;
    TEST_ASSERT_TRUE(r.ask(ascii(kReboot, "reboot")).empty());
    TEST_ASSERT_EQUAL_INT(1, r.dev.reboots);
    TEST_ASSERT_TRUE(r.ask(ascii(kReboot, "reboot now")).empty());  // as upstream: the first 6 bytes
    TEST_ASSERT_EQUAL_INT(2, r.dev.reboots);
    assertFrame(hex("01 01"), r.ask(ascii(kReboot, "reboo")));  // upstream compares past the frame
    assertFrame(hex("01 01"), r.ask(ascii(kReboot, "rebook")));
    assertFrame(hex("01 01"), r.ask(hex("13")));
    TEST_ASSERT_EQUAL_INT(2, r.dev.reboots);
}

// FACTORY_RESET (Q487): asked on the device's screen; the app's answer is the owner's: `00` for a yes, `01 01` for
// Cancel or no answer. Meanwhile what the app sends waits.
void test_a_factory_reset_waits_for_the_owner() {
    S3Rig r;
    TEST_ASSERT_TRUE(r.ask(ascii(kFactoryReset, "reset")).empty());
    TEST_ASSERT_EQUAL_INT(1, r.dev.resets);
    TEST_ASSERT_TRUE(r.ask(hex("05")).empty());
    r.sink.out.clear();
    r.c.factoryResetAnswered(false);
    TEST_ASSERT_EQUAL_size_t(2, r.sink.out.size());
    assertFrame(hex("01 01"), r.sink.out[0]);
    TEST_ASSERT_EQUAL_HEX8(kCurrTime, r.sink.out[1][0]);
    TEST_ASSERT_EQUAL_UINT8(kFactoryReset, r.c.lastRefusal().command);
    r.ask(ascii(kFactoryReset, "reset"));
    r.c.factoryResetAnswered(true);
    assertFrame(hex("00"), r.sink.last());
    // Asked again while the question is open: the device says it is busy, at once.
    r.dev.resetErr = Err::BadState;
    assertFrame(hex("01 04"), r.ask(ascii(kFactoryReset, "reset")));
    TEST_ASSERT_FALSE(r.c.answerOnItsWay());
    assertFrame(hex("01 01"), r.ask(ascii(kFactoryReset, "rese")));
    // The phone gone: its answer goes nowhere.
    r.dev.resetErr = Err::None;
    r.ask(ascii(kFactoryReset, "reset"));
    r.c.connected(false);
    r.c.connected(true);
    r.sink.out.clear();
    r.c.factoryResetAnswered(true);
    TEST_ASSERT_TRUE(r.sink.out.empty());
}

// Signing (Q488): START tells the most, 2 KB; DATA adds to it, FINISH signs all of it. The buffer is held only
// between START and FINISH.
void test_signing_holds_2_kb_until_finish() {
    S3Rig r;
    assertFrame(hex("13 00 00 08 00 00"), r.ask(hex("21")));
    TEST_ASSERT_TRUE(r.c.signing());
    Bytes all;
    for (size_t sent = 0; sent < kMaxSignData;) {
        size_t n = std::min<size_t>(170, kMaxSignData - sent);
        Bytes chunk(n, 0);
        for (size_t i = 0; i < n; ++i) chunk[i] = static_cast<uint8_t>(sent + i);
        all.insert(all.end(), chunk.begin(), chunk.end());
        assertFrame(hex("00"), r.ask(cat(hex("22"), chunk)));
        sent += n;
    }
    assertFrame(hex("01 03"), r.ask(hex("22 ff")));  // 2 KB + 1
    Bytes sig = r.ask(hex("23"));
    TEST_ASSERT_EQUAL_size_t(65, sig.size());
    TEST_ASSERT_EQUAL_HEX8(kSignature, sig[0]);
    TEST_ASSERT_EQUAL_HEX8(0xA0, sig[1]);
    TEST_ASSERT_EQUAL_HEX8(0xDF, sig[64]);
    assertFrame(all, r.dev.signedData);  // what came before the refusal is kept
    TEST_ASSERT_FALSE(r.c.signing());
    assertFrame(hex("01 04"), r.ask(hex("23")));  // no START
    assertFrame(hex("01 04"), r.ask(hex("22 ab")));
    assertFrame(hex("01 01"), r.ask(hex("22")));  // upstream's guard: a byte at least
}

void test_a_new_start_or_the_phone_leaving_ends_signing() {
    S3Rig r;
    r.ask(hex("21"));
    r.ask(hex("22 ab cd"));
    r.ask(hex("21"));  // anew: what came before is gone
    TEST_ASSERT_EQUAL_HEX8(kSignature, r.ask(hex("23"))[0]);
    TEST_ASSERT_EQUAL_size_t(0, r.dev.signedData.size());
    r.ask(hex("21"));
    r.c.connected(false);
    TEST_ASSERT_FALSE(r.c.signing());
    r.c.connected(true);
    assertFrame(hex("01 04"), r.ask(hex("22 ab")));
    r.ask(hex("21"));  // a device that won't sign: its error, and the buffer freed all the same
    r.dev.signErr = Err::Unsupported;
    assertFrame(hex("01 01"), r.ask(hex("23")));
    TEST_ASSERT_FALSE(r.c.signing());
}

// Custom vars (Q489): `gps` only, read and set.
void test_custom_vars_are_gps_only() {
    S3Rig r;
    assertFrame(ascii(kCustomVars, "gps:1"), r.ask(hex("28")));
    assertFrame(hex("00"), r.ask(ascii(kSetCustomVar, "gps:0")));
    assertFrame(ascii(kCustomVars, "gps:0"), r.ask(hex("28")));
    assertFrame(hex("01 06"), r.ask(ascii(kSetCustomVar, "gps")));  // no ':'
    assertFrame(hex("01 06"), r.ask(ascii(kSetCustomVar, "gps:2")));
    assertFrame(hex("01 06"), r.ask(ascii(kSetCustomVar, "gps_interval:60")));
    assertFrame(hex("01 01"), r.ask(ascii(kSetCustomVar, "g:")));  // upstream's guard: 4 bytes
    assertFrame(hex("00"), r.ask(cat(ascii(kSetCustomVar, "gps:1"), hex("00 7a"))));  // read up to a NUL
    TEST_ASSERT_TRUE(r.dev.gnss);
}

// SEND_RAW_DATA (Q490): direct by the path given, a payload of 4 bytes at least.
void test_raw_data_is_sent_direct() {
    S3Rig r;
    assertFrame(hex("00"), r.ask(hex("19 02 5a 7c de ad be ef")));
    TEST_ASSERT_EQUAL_size_t(1, r.dev.rawData.size());
    TEST_ASSERT_EQUAL_UINT8(2, r.dev.rawData[0].pathLen);
    assertFrame(hex("5a 7c"), r.dev.rawData[0].path);
    assertFrame(hex("de ad be ef"), r.dev.rawData[0].payload);
    assertFrame(hex("00"), r.ask(hex("19 41 5a 7c de ad be ef")));  // one 2-byte hash
    assertFrame(hex("5a 7c"), r.dev.rawData[1].path);
    assertFrame(hex("00"), r.ask(hex("19 00 de ad be ef")));  // zero hop
    assertFrame(hex("01 01"), r.ask(hex("19 ff de ad be ef")));  // flood: "not supported (yet)"
    assertFrame(hex("01 01"), r.ask(hex("19 c1 de ad be ef")));  // 4-byte hashes: reserved
    assertFrame(hex("01 01"), r.ask(hex("19 00 de ad be")));  // upstream's guard: 6 bytes
    assertFrame(hex("01 06"), r.ask(hex("19 02 5a 7c de ad be")));  // a 3-byte payload
    assertFrame(hex("01 06"), r.ask(hex("19 05 5a 7c de ad")));  // the path runs past the frame
    TEST_ASSERT_EQUAL_size_t(3, r.dev.rawData.size());
    r.dev.rawErr = Err::TableFull;  // not sent
    assertFrame(hex("01 03"), r.ask(hex("19 00 de ad be ef")));
}

void test_raw_data_heard_is_pushed_to_a_connected_app() {
    S3Rig r;
    Bytes payload = hex("de ad be ef");
    r.sink.out.clear();
    r.c.rawData(7.25f, -75, payload.data(), payload.size());
    assertFrame(hex("84 1d b5 ff de ad be ef"), r.sink.last());
    Bytes most = repeat(0x77, 172), over = repeat(0x77, 173);
    r.c.rawData(-3.5f, -120, most.data(), most.size());
    assertFrame(cat(hex("84 f2 88 ff"), most), r.sink.last());
    r.c.rawData(-3.5f, -120, over.data(), over.size());  // not cut: not pushed
    TEST_ASSERT_EQUAL_size_t(2, r.sink.out.size());
    r.c.connected(false);
    r.c.rawData(7.25f, -75, payload.data(), payload.size());
    TEST_ASSERT_EQUAL_size_t(2, r.sink.out.size());
    TEST_ASSERT_EQUAL_size_t(0, r.c.waiting());  // never queued
}

// SEND_RAW_PACKET (Q490): a packet that parses as upstream's tryParsePacket, sent as it is.
void test_a_raw_packet_must_parse() {
    S3Rig r;
    assertFrame(hex("00"), r.ask(hex("41 00 3e 00 de ad be ef")));  // the reference's zero-hop RAW_CUSTOM
    TEST_ASSERT_EQUAL_size_t(1, r.dev.rawPackets.size());
    assertFrame(hex("3e 00 de ad be ef"), r.dev.rawPackets[0]);
    assertFrame(hex("00"), r.ask(hex("41 01 3c 01 02 03 04 00 de ad")));  // transport flood: its 4 codes
    assertFrame(hex("00"), r.ask(hex("41 00 3e 00")));  // no payload: upstream parses it
    assertFrame(hex("01 06"), r.ask(hex("41 00 7e 00 de ad be ef")));  // payload version 2
    assertFrame(hex("01 06"), r.ask(hex("41 00 3e c0 de ad be ef")));  // path mode 3
    assertFrame(hex("01 06"), r.ask(hex("41 00 3e 05 5a 7c")));  // the path past the packet
    assertFrame(hex("01 06"), r.ask(hex("41 00 3c 01 02 03")));  // the transport codes past it
    assertFrame(hex("01 01"), r.ask(hex("41 00 3e")));  // upstream's guard: 4 bytes
    TEST_ASSERT_EQUAL_size_t(3, r.dev.rawPackets.size());
    r.dev.rawErr = Err::TableFull;
    assertFrame(hex("01 03"), r.ask(hex("41 00 3e 00 de ad be ef")));
}

// SET_PATH_HASH_MODE (Q490): 0 to 2, and DEVICE_INFO says it.
void test_the_path_hash_mode_is_set_and_reported() {
    S3Rig r;
    TEST_ASSERT_EQUAL_UINT8(0, r.ask(hex("16 03"))[81]);
    assertFrame(hex("00"), r.ask(hex("3d 00 01")));  // the reference's example: 2-byte hashes
    TEST_ASSERT_EQUAL_UINT8(1, r.dev.hashMode);
    TEST_ASSERT_EQUAL_UINT8(1, r.ask(hex("16 03"))[81]);
    assertFrame(hex("01 06"), r.ask(hex("3d 00 03")));
    assertFrame(hex("01 01"), r.ask(hex("3d 01 01")));  // upstream's guard: byte 1 is 0
    assertFrame(hex("01 01"), r.ask(hex("3d 00")));
    TEST_ASSERT_EQUAL_UINT8(1, r.dev.hashMode);
}

int main(int, char**) {
    UNITY_BEGIN();
    RUN_TEST(test_unknown_and_short_frames_get_unsupported);
    RUN_TEST(test_the_private_key_is_disabled_and_the_pin_refused);
    RUN_TEST(test_the_app_renames_the_device);
    RUN_TEST(test_a_device_without_rename_refuses_it);
    RUN_TEST(test_a_frame_over_176_bytes_is_dropped_unanswered);
    RUN_TEST(test_device_query_answers_device_info);
    RUN_TEST(test_app_start_answers_self_info);
    RUN_TEST(test_self_info_hides_a_position_not_shared);
    RUN_TEST(test_contacts_are_the_node_list_record_by_record);
    RUN_TEST(test_contacts_since_sends_only_newer_ones_and_counts_all);
    RUN_TEST(test_contacts_are_read_a_place_at_a_time);
    RUN_TEST(test_a_second_contact_list_waits_for_the_first_and_app_start_cancels);
    RUN_TEST(test_a_disconnect_ends_the_list);
    RUN_TEST(test_remove_contact_and_reset_path);
    RUN_TEST(test_get_contact_by_key_answers_one_contact_record);
    RUN_TEST(test_get_advert_path_answers_when_and_the_path);
    RUN_TEST(test_add_update_contact_takes_only_the_favourite_flag);
    RUN_TEST(test_channels_are_read_and_written);
    RUN_TEST(test_a_private_message_is_sent_and_confirmed);
    RUN_TEST(test_a_failed_message_lets_its_id_go);
    RUN_TEST(test_the_ack_code_is_upstreams);
    RUN_TEST(test_the_apps_retry_is_answered_as_the_first_send);
    RUN_TEST(test_sending_refusals_are_the_devices);
    RUN_TEST(test_a_channel_message_is_sent);
    RUN_TEST(test_messages_wait_for_the_app_and_come_in_v3);
    RUN_TEST(test_an_older_app_reads_the_legacy_frames);
    RUN_TEST(test_rooms_login_and_posts);
    RUN_TEST(test_the_queue_keeps_the_last_16_and_fills_while_away);
    RUN_TEST(test_a_long_text_is_cut_to_the_frame);
    RUN_TEST(test_time_battery_and_adverts);
    RUN_TEST(test_pushes_go_only_to_a_connected_app);
    RUN_TEST(test_device_info_says_protocol_14);
    RUN_TEST(test_self_info_tells_the_telemetry_modes);
    RUN_TEST(test_add_update_contact_takes_the_permissions);
    RUN_TEST(test_a_device_without_permissions_keeps_the_favourite_only);
    RUN_TEST(test_a_cli_command_is_sent_without_an_ack);
    RUN_TEST(test_cli_sends_follow_upstreams_limits);
    RUN_TEST(test_a_device_without_cli_refuses_it_as_before);
    RUN_TEST(test_a_cli_reply_and_a_command_not_allowed_reach_the_app);
    RUN_TEST(test_run_cli_command_answers_cli_reply);
    RUN_TEST(test_a_telemetry_request_is_sent_with_its_tag);
    RUN_TEST(test_the_apps_own_telemetry_is_pushed_at_once);
    RUN_TEST(test_a_binary_request_is_sent_and_its_answer_pushed);
    RUN_TEST(test_an_anonymous_request_goes_to_any_node);
    RUN_TEST(test_responses_are_pushed_only_to_a_connected_app);
    RUN_TEST(test_channel_data_is_sent_flood_or_by_a_path);
    RUN_TEST(test_channel_data_checks_in_upstreams_order);
    RUN_TEST(test_channel_data_heard_waits_for_the_app);
    RUN_TEST(test_control_data_is_sent_and_pushed);
    RUN_TEST(test_get_stats_answers_each_kind);
    RUN_TEST(test_auto_add_is_what_the_device_does);
    RUN_TEST(test_repeat_frequencies_are_upstreams);
    RUN_TEST(test_the_flood_scope_key_is_kept_until_the_next_start);
    RUN_TEST(test_the_default_flood_scope_is_the_devices);
    RUN_TEST(test_other_params_are_accepted_only_as_the_device_does);
    RUN_TEST(test_node_list_commands_wait_for_the_card);
    RUN_TEST(test_at_most_four_commands_wait_for_the_card);
    RUN_TEST(test_a_login_goes_to_any_node);
    RUN_TEST(test_the_login_answer_is_upstreams_14_bytes);
    RUN_TEST(test_a_status_request_is_sent_and_its_answer_pushed);
    RUN_TEST(test_a_trace_is_sent_with_the_apps_tag);
    RUN_TEST(test_a_traces_guards_are_upstreams);
    RUN_TEST(test_trace_data_is_pushed_as_upstream);
    RUN_TEST(test_a_path_discovery_is_sent_by_flood_and_its_answer_pushed);
    RUN_TEST(test_the_rx_log_goes_only_to_a_connected_app);
    RUN_TEST(test_status_and_discovery_wait_for_the_card);
    RUN_TEST(test_a_device_without_step_3_refuses_as_before);
    RUN_TEST(test_the_devices_own_export_is_answered_at_once);
    RUN_TEST(test_a_nodes_export_is_answered_when_the_card_is_read);
    RUN_TEST(test_an_export_longer_than_a_frame_is_refused);
    RUN_TEST(test_a_pending_export_goes_with_the_phone);
    RUN_TEST(test_commands_wait_behind_an_answer_on_its_way);
    RUN_TEST(test_a_contact_is_shared_once_its_advert_is_read);
    RUN_TEST(test_a_contact_is_imported);
    RUN_TEST(test_export_share_and_import_wait_for_the_card);
    RUN_TEST(test_radio_params_are_checked_then_the_devices);
    RUN_TEST(test_tx_power_is_checked_then_the_devices);
    RUN_TEST(test_tuning_is_read_never_set);
    RUN_TEST(test_the_position_is_checked_then_the_devices);
    RUN_TEST(test_reboot_restarts_without_a_reply);
    RUN_TEST(test_a_factory_reset_waits_for_the_owner);
    RUN_TEST(test_signing_holds_2_kb_until_finish);
    RUN_TEST(test_a_new_start_or_the_phone_leaving_ends_signing);
    RUN_TEST(test_custom_vars_are_gps_only);
    RUN_TEST(test_raw_data_is_sent_direct);
    RUN_TEST(test_raw_data_heard_is_pushed_to_a_connected_app);
    RUN_TEST(test_a_raw_packet_must_parse);
    RUN_TEST(test_the_path_hash_mode_is_set_and_reported);
    return UNITY_END();
}
