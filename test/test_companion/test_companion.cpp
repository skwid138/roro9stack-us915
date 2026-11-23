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

void keyOf(uint8_t key[32], uint8_t seed) {
    for (int i = 0; i < 32; ++i) key[i] = static_cast<uint8_t>(seed + i);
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
    bool contactByKey(const uint8_t key[32], Contact& out) override {
        for (auto& n : nodes)
            if (memcmp(n.key, key, 32) == 0) return out = n, true;
        return false;
    }
    Err setFavourite(const uint8_t key[32], bool on) override {
        for (auto& n : nodes)
            if (memcmp(n.key, key, 32) == 0) return n.flags = on ? 1 : 0, Err::None;
        return Err::NotFound;
    }
    std::vector<std::string> logins;  // the passwords given
    std::vector<std::vector<uint8_t>> in;  // rooms logged in to
    Err login(const uint8_t key[32], const std::string& password, Sending& out) override {
        for (auto& n : nodes)
            if (memcmp(n.key, key, 32) == 0) {
                logins.push_back(password);
                out.flood = true;
                out.timeoutMs = 9000;
                in.emplace_back(key, key + 32);
                return Err::None;
            }
        return Err::NotFound;
    }
    bool loggedIn(const uint8_t key[32]) override {
        for (auto& k : in)
            if (memcmp(k.data(), key, 32) == 0) return true;
        return false;
    }
    void logout(const uint8_t key[32]) override {
        for (auto it = in.begin(); it != in.end(); ++it)
            if (memcmp(it->data(), key, 32) == 0) return (void)in.erase(it);
    }
    std::vector<std::pair<Contact, AdvertPath>> advertPaths;  // by the node's key
    bool advertPath(const uint8_t prefix[7], AdvertPath& out) override {
        for (auto& p : advertPaths)
            if (memcmp(p.first.key, prefix, 7) == 0) return out = p.second, true;
        return false;
    }
    Err removeContact(const uint8_t key[32]) override {
        for (auto it = nodes.begin(); it != nodes.end(); ++it)
            if (memcmp(it->key, key, 32) == 0) return nodes.erase(it), Err::None;
        return Err::NotFound;
    }
    Err resetPath(const uint8_t key[32]) override {
        for (auto& n : nodes)
            if (memcmp(n.key, key, 32) == 0) return n.pathLen = kPathUnknown, Err::None;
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
            if (memcmp(n.key, prefix, 6) == 0) {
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
    uint16_t batteryMv() override { return 3987; }
    void storageKb(uint32_t& used, uint32_t& total) override {
        used = 1234;
        total = 30000000;
    }
};

struct Frames : Sink {
    std::vector<Bytes> out;
    void send(const uint8_t* f, size_t len) override { out.emplace_back(f, f + len); }
    Bytes last() const { return out.empty() ? Bytes{} : out.back(); }
};

struct Rig {
    FakeDevice dev;
    Frames sink;
    Companion c{dev, sink};
    Rig() { c.connected(true); }
    Bytes ask(const Bytes& f) {
        sink.out.clear();
        c.handle(f.data(), f.size());
        return sink.last();
    }
};

Contact alice() {
    // The reference's worked example: key abcdef0123456789 x4, chat, favourite, a 2-hop path 5a 7c.
    Contact c;
    Bytes k = hex("abcdef0123456789abcdef0123456789abcdef0123456789abcdef0123456789");
    memcpy(c.key, k.data(), 32);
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
    assertFrame(hex("01 01"), r.ask(hex("42")));  // RUN_CLI_COMMAND: not ours
    assertFrame(hex("01 01"), r.ask(hex("16")));  // DEVICE_QUERY needs its version byte
    assertFrame(hex("01 01"), r.ask(hex("01 00 00")));  // APP_START is 8 bytes at least
    assertFrame(hex("01 01"), r.ask(hex("06 00 00")));  // SET_DEVICE_TIME needs 4 bytes of time
    assertFrame(hex("01 01"), r.ask(hex("1f")));  // GET_CHANNEL needs an index
}

void test_the_key_and_the_radio_settings_are_refused() {
    Rig r;
    assertFrame(hex("01 01"), r.ask(hex("17")));  // EXPORT_PRIVATE_KEY (Q306)
    Bytes import(65, 0);
    import[0] = kImportPrivateKey;
    assertFrame(hex("01 01"), r.ask(import));
    assertFrame(hex("01 01"), r.ask(hex("0b 00 00 00 00 00 00 00 00 08 08")));  // SET_RADIO_PARAMS (Q323)
    assertFrame(hex("01 01"), r.ask(hex("08 6d 61 6c 6c 6f 72 79")));  // SET_ADVERT_NAME: Settings owns it
    assertFrame(hex("01 01"), r.ask(hex("0e 00 00 00 00 00 00 00 00")));  // SET_ADVERT_LATLON
    TEST_ASSERT_EQUAL_UINT8(0x0e, r.c.lastRefusal().command);  // for the device's log
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(Err::Unsupported), static_cast<uint8_t>(r.c.lastRefusal().err));
    TEST_ASSERT_EQUAL_UINT32(5, r.c.stats().refused);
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
    TEST_ASSERT_EQUAL_HEX8_ARRAY(r.dev.me.key, &s[4], 32);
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
    ask.insert(ask.end(), a.key, a.key + 32);
    Bytes got = r.ask(ask);
    TEST_ASSERT_EQUAL_UINT32(148, got.size());  // the same record GET_CONTACTS streams
    TEST_ASSERT_EQUAL_HEX8(kContact, got[0]);
    TEST_ASSERT_EQUAL_MEMORY(a.key, got.data() + 1, 32);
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
    rec.insert(rec.end(), a.key, a.key + 32);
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
    ask.insert(ask.end(), a.key, a.key + 32);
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
    old.key[0] = 1;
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
    b.key[0] = 0x55;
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
    Bytes key(a.key, a.key + 32);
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
    uint8_t key[32];
    keyOf(key, 0x40);
    const char* text = "hello mesh";
    uint8_t temp[5 + 16];
    uint32_t ts = 1763000200;
    memcpy(temp, &ts, 4);
    temp[4] = 2;
    memcpy(temp + 5, text, strlen(text));
    uint32_t expected;
    mesh::Utils::sha256(reinterpret_cast<uint8_t*>(&expected), 4, temp, 5 + strlen(text), key, 32);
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
    assertFrame(hex("01 01"), r.ask(hex("02 03 00 50 40 15 69 ab cd ef 01 23 45 68 69")));  // a CLI command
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
    ask.insert(ask.end(), room.key, room.key + 32);
    for (char ch : std::string("hunter2")) ask.push_back(static_cast<uint8_t>(ch));
    assertFrame(hex("06 01 ab cd ef 01 28 23 00 00"), r.ask(ask));  // SENT, flood, the key's 4 bytes, 9 s
    TEST_ASSERT_EQUAL_STRING("hunter2", r.dev.logins[0].c_str());
    Bytes has = {kHasConnection};
    has.insert(has.end(), room.key, room.key + 32);
    assertFrame(hex("00"), r.ask(has));
    r.c.loginResult(room.key, true, 1);
    assertFrame(hex("85 01 ab cd ef 01 23 45"), r.sink.last());
    r.c.loginResult(room.key, false, 1);
    assertFrame(hex("86 00 ab cd ef 01 23 45"), r.sink.last());
    Bytes out = {kLogout};
    out.insert(out.end(), room.key, room.key + 32);
    assertFrame(hex("00"), r.ask(out));
    assertFrame(hex("01 02"), r.ask(has));  // not logged in any more
    assertFrame(hex("01 01"), r.ask(hex("1a 00")));  // too short for a key

    r.ask(hex("16 03"));
    Received post;
    memcpy(post.senderPrefix, room.key, 6);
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
    uint8_t key[32];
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

int main(int, char**) {
    UNITY_BEGIN();
    RUN_TEST(test_unknown_and_short_frames_get_unsupported);
    RUN_TEST(test_the_key_and_the_radio_settings_are_refused);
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
    return UNITY_END();
}
