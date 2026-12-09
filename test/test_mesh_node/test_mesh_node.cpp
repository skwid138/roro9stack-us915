// The receive-only MeshCore chat node (lib/mesh, M4 step 4): adverts checked and kept, replays and
// forgeries dropped, channels read, the node table bounded, the card's formats (Q296-Q300).
#include <sodium.h>
#include <unity.h>

#include <helpers/AdvertDataHelpers.h>

#include <algorithm>
#include <cstring>
#include <string>
#include <vector>

#include "mesh_channels.h"
#include "mesh_log.h"
#include "mesh_node.h"
#include "mesh_passwords.h"

using namespace roro::mesh;

void setUp() {}
void tearDown() {}

namespace {

PublicKey keyOf(const ::mesh::Identity& id) { return PublicKey::fromBytes(id.pub_key); }

struct FakeHost : Host {
    uint32_t ms = 1000, now = 1791575000;
    uint32_t millis() override { return ms; }
    uint32_t utc() override { return now; }
    void random(uint8_t* out, size_t len) override { randombytes_buf(out, len); }
};

struct Recorder : Listener {
    std::vector<std::pair<NodeRecord, bool>> nodes;
    std::vector<ChannelMessage> messages;
    void onNode(const NodeRecord& n, bool isNew) override { nodes.push_back({n, isNew}); }
    void onChannelMessage(const ChannelMessage& m) override { messages.push_back(m); }
    std::vector<std::string> passwords;  // the keys of the rooms with one kept
    bool keepsPassword(const PublicKey& key) override {
        return std::find(passwords.begin(), passwords.end(), key.hex()) != passwords.end();
    }
};

struct SodiumRng : ::mesh::RNG {
    void random(uint8_t* d, size_t n) override { randombytes_buf(d, n); }
};

std::vector<uint8_t> path(uint8_t hops) {
    std::vector<uint8_t> p;
    for (uint8_t i = 0; i < hops; ++i) p.push_back(static_cast<uint8_t>(0xa0 + i));
    return p;
}

// An advert as a node sends it and repeaters pass it on: flood, `hops` 1-byte hashes in its path.
std::vector<uint8_t> advert(const ::mesh::LocalIdentity& id, uint32_t timestamp, const char* name, uint8_t type = ADV_TYPE_CHAT,
                            uint8_t hops = 0, bool location = false) {
    uint8_t app[MAX_ADVERT_DATA_SIZE];
    AdvertDataBuilder b = location ? AdvertDataBuilder(type, name, 50.8466, 4.3528) : AdvertDataBuilder(type, name);
    uint8_t appLen = b.encodeTo(app);
    std::vector<uint8_t> signed_(id.pub_key, id.pub_key + 32);
    signed_.insert(signed_.end(), reinterpret_cast<uint8_t*>(&timestamp), reinterpret_cast<uint8_t*>(&timestamp) + 4);
    signed_.insert(signed_.end(), app, app + appLen);
    uint8_t sig[64];
    id.sign(sig, signed_.data(), static_cast<int>(signed_.size()));

    std::vector<uint8_t> raw = {static_cast<uint8_t>(PAYLOAD_TYPE_ADVERT << PH_TYPE_SHIFT | ROUTE_TYPE_FLOOD), hops};
    auto p = path(hops);
    raw.insert(raw.end(), p.begin(), p.end());
    raw.insert(raw.end(), id.pub_key, id.pub_key + 32);
    raw.insert(raw.end(), reinterpret_cast<uint8_t*>(&timestamp), reinterpret_cast<uint8_t*>(&timestamp) + 4);
    raw.insert(raw.end(), sig, sig + 64);
    raw.insert(raw.end(), app, app + appLen);
    return raw;
}

std::vector<uint8_t> channelText(const ChannelSpec& ch, uint32_t timestamp, const std::string& text, uint8_t hops = 0) {
    std::vector<uint8_t> plain(reinterpret_cast<uint8_t*>(&timestamp), reinterpret_cast<uint8_t*>(&timestamp) + 4);
    plain.push_back(0);  // plain text, first attempt
    plain.insert(plain.end(), text.begin(), text.end());
    uint8_t secret[32] = {};
    std::memcpy(secret, ch.secret, 16);
    uint8_t enc[MAX_PACKET_PAYLOAD];
    int encLen = ::mesh::Utils::encryptThenMAC(secret, enc, plain.data(), static_cast<int>(plain.size()));
    std::vector<uint8_t> raw = {static_cast<uint8_t>(PAYLOAD_TYPE_GRP_TXT << PH_TYPE_SHIFT | ROUTE_TYPE_FLOOD), hops};
    auto p = path(hops);
    raw.insert(raw.end(), p.begin(), p.end());
    raw.push_back(channelHash(ch.secret));
    raw.insert(raw.end(), enc, enc + encLen);
    return raw;
}

struct Fixture {
    FakeHost host;
    Recorder events;
    MeshNode node{host, events};
    SodiumRng rng;
    Fixture() { node.begin(); }
    void hear(const std::vector<uint8_t>& raw, float rssi = -90, float snr = 5.5f) {
        TEST_ASSERT_TRUE(node.receive(raw.data(), raw.size(), rssi, snr));
        node.loop();
        host.ms += 100;
    }
};

}  // namespace

void test_channels() {
    ChannelSpec pub = publicChannel();
    TEST_ASSERT_EQUAL_HEX8(0x11, channelHash(pub.secret));
    ChannelSpec tag;
    TEST_ASSERT_TRUE(hashtagChannel("#test", tag));  // upstream's own example (companion_protocol.md)
    const uint8_t want[16] = {0x9c, 0xd8, 0xfc, 0xf2, 0x2a, 0x47, 0x33, 0x3b, 0x59, 0x1d, 0x96, 0xa2, 0xb8, 0x48, 0xb7, 0x3f};
    TEST_ASSERT_EQUAL_HEX8_ARRAY(want, tag.secret, 16);
    std::string why;
    TEST_ASSERT_FALSE(hashtagChannel("test", tag, &why));
    TEST_ASSERT_FALSE(privateChannel("Friends", "0011", tag, &why));
    TEST_ASSERT_EQUAL_STRING("a private channel's secret is 32 hex digits (16 bytes)", why.c_str());
    TEST_ASSERT_FALSE(privateChannel("#x", "00112233445566778899aabbccddeeff", tag, &why));

    std::vector<ChannelSpec> list;
    TEST_ASSERT_TRUE(parseChannelList("#brussels\nFriends\t00112233445566778899AABBCCDDEEFF\n", list, &why));
    TEST_ASSERT_EQUAL_size_t(3, list.size());
    TEST_ASSERT_EQUAL_STRING("Public", list[0].name.c_str());
    TEST_ASSERT_EQUAL_STRING("#brussels", list[1].name.c_str());
    TEST_ASSERT_EQUAL_HEX8(0xff, list[2].secret[15]);
    TEST_ASSERT_EQUAL_STRING("#brussels\nFriends\t00112233445566778899aabbccddeeff", formatChannelList(list).c_str());
    TEST_ASSERT_FALSE(parseChannelList("#a\n#a", list, &why));
    TEST_ASSERT_FALSE(parseChannelList("#1\n#2\n#3\n#4\n#5\n#6\n#7\n#8", list, &why));  // 9 with Public
    TEST_ASSERT_TRUE(parseChannelList("", list));
    TEST_ASSERT_EQUAL_size_t(1, list.size());

    TEST_ASSERT_EQUAL_STRING("public-11.log", channelFileName(pub).c_str());
    hashtagChannel("#test", tag);
    char want2[32];
    std::snprintf(want2, sizeof want2, "test-%02x.log", channelHash(tag.secret));
    TEST_ASSERT_EQUAL_STRING(want2, channelFileName(tag).c_str());
}

void test_log_lines() {
    NodeRecord n;
    for (int i = 0; i < 32; ++i) n.key.bytes[i] = static_cast<uint8_t>(i * 7);
    n.name = "Brussels\tR1";
    n.type = 2;
    n.hasLocation = true;
    n.lat = 50846600;
    n.lon = -4352800;
    n.advertTimestamp = 1791575000;
    n.heardUtc = 1791575100;
    n.rssi = -97;
    n.snr = -3.25f;
    n.hops = 2;
    NodeRecord back;
    TEST_ASSERT_TRUE(parseNodeLine(formatNodeLine(n), back));
    TEST_ASSERT_TRUE(n.key == back.key);
    TEST_ASSERT_EQUAL_STRING("Brussels R1", back.name.c_str());
    TEST_ASSERT_EQUAL_INT32(-4352800, back.lon);
    TEST_ASSERT_TRUE(back.hasLocation);
    TEST_ASSERT_EQUAL_INT16(-97, back.rssi);
    TEST_ASSERT_FLOAT_WITHIN(0.06f, -3.25f, back.snr);
    TEST_ASSERT_EQUAL_UINT8(2, back.hops);
    TEST_ASSERT_FALSE(back.favourite);
    TEST_ASSERT_TRUE(formatNodeLine(n).find("\tL\t") != std::string::npos);  // as before Q336: an older firmware reads it
    n.favourite = true;
    n.hasLocation = false;
    TEST_ASSERT_TRUE(formatNodeLine(n).find("\t-F\t") != std::string::npos);
    TEST_ASSERT_TRUE(parseNodeLine(formatNodeLine(n), back));
    TEST_ASSERT_TRUE(back.favourite);
    TEST_ASSERT_FALSE(back.hasLocation);
    std::string odd = formatNodeLine(n);
    odd.replace(odd.find("\t-F\t"), 4, "\t-X\t");
    TEST_ASSERT_FALSE(parseNodeLine(odd, back));
    TEST_ASSERT_FALSE(parseNodeLine("garbage", back));
    n.syncSince = 1794310000;  // a room's (Q342)
    TEST_ASSERT_TRUE(parseNodeLine(formatNodeLine(n), back));
    TEST_ASSERT_EQUAL_UINT32(1794310000, back.syncSince);
    TEST_ASSERT_EQUAL_STRING("Brussels R1", back.name.c_str());
    // A line from before Q342: 11 fields, no "since".
    std::string older = formatNodeLine(n);
    size_t at = older.rfind('\t', older.rfind('\t') - 1);
    older.erase(at, older.rfind('\t') - at);
    TEST_ASSERT_TRUE(parseNodeLine(older, back));
    TEST_ASSERT_EQUAL_UINT32(0, back.syncSince);
    TEST_ASSERT_EQUAL_STRING("Brussels R1", back.name.c_str());

    ChannelMessage m;
    m.senderTimestamp = 1791575000;
    m.heardUtc = 1791575002;
    m.rssi = -101;
    m.snr = 7.5f;
    m.hops = 3;
    m.text = "Alice: two\nlines";
    ChannelMessage mb;
    TEST_ASSERT_TRUE(parseMessageLine(formatMessageLine(m), 4, mb));
    TEST_ASSERT_EQUAL_UINT8(4, mb.channel);
    TEST_ASSERT_EQUAL_STRING("Alice: two lines", mb.text.c_str());
    TEST_ASSERT_EQUAL_UINT32(1791575000, mb.senderTimestamp);
}

void test_own_messages_on_the_card() {  // M5, and their state since Q338
    ChannelMessage m;
    m.own = true;
    m.state = MessageState::Sending;
    m.heardUtc = m.senderTimestamp = 1794320000;
    m.text = "roro9stack: hello";
    std::string line = formatMessageLine(m);
    TEST_ASSERT_TRUE(line.find("\tme:sending\t") != std::string::npos);
    ChannelMessage back;
    TEST_ASSERT_TRUE(parseMessageLine(line, 2, back));
    TEST_ASSERT_TRUE(back.own);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(MessageState::Sending), static_cast<int>(back.state));
    TEST_ASSERT_EQUAL_STRING("roro9stack: hello", back.text.c_str());
    // A line from before Q338: a bare "me", read as sent.
    TEST_ASSERT_TRUE(parseMessageLine("1794320000\t1794320000\t0\t0.0\tme\tolder", 2, back));
    TEST_ASSERT_EQUAL_INT(static_cast<int>(MessageState::Sent), static_cast<int>(back.state));
    TEST_ASSERT_FALSE(parseMessageLine("1794320000\t1794320000\t0\t0.0\tme:lost\tx", 2, back));
    // A later state: a status line, the message's timestamp and no text; not a message.
    m.state = MessageState::Delivered;
    std::string status = formatStatusLine(m, 1794320030);
    uint32_t ts = 0;
    MessageState st = MessageState::Received;
    TEST_ASSERT_TRUE(parseStatusLine(status, ts, st));
    TEST_ASSERT_EQUAL_UINT32(1794320000, ts);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(MessageState::Delivered), static_cast<int>(st));
    TEST_ASSERT_FALSE(parseMessageLine(status, 2, back));
    TEST_ASSERT_FALSE(parseStatusLine(line, ts, st));
    PublicKey node{{0x30, 0x62, 0xd5, 0xca}};
    TEST_ASSERT_EQUAL_STRING("dm-3062d5ca.log", directFileName(node).c_str());
    TEST_ASSERT_EQUAL_STRING("heard repeated", messageStateText(MessageState::Repeated));
}

void test_history_read_back() {  // Q337: the newest messages, own ones in their last state
    HistoryReader r(3, 2);
    ChannelMessage heard;
    heard.heardUtc = heard.senderTimestamp = 100;
    heard.text = "Bob: first";
    r.line(formatMessageLine(heard));
    ChannelMessage mine;
    mine.own = true;
    mine.state = MessageState::Sending;
    mine.heardUtc = mine.senderTimestamp = 200;
    mine.text = "hello";
    r.line(formatMessageLine(mine));
    mine.state = MessageState::Sent;
    r.line(formatStatusLine(mine, 201));
    heard.heardUtc = heard.senderTimestamp = 250;
    heard.text = "Bob: hi";
    r.line(formatMessageLine(heard));
    mine.state = MessageState::Delivered;
    r.line(formatStatusLine(mine, 260));
    r.line("a cut line, garbage");
    ChannelMessage other = mine;
    other.senderTimestamp = 999;  // a status for a message no longer kept: nothing happens
    other.state = MessageState::Failed;
    r.line(formatStatusLine(other, 270));
    std::deque<ChannelMessage>& got = r.messages();
    TEST_ASSERT_EQUAL_size_t(2, got.size());  // the newest 2: "Bob: first" went
    TEST_ASSERT_EQUAL_STRING("hello", got[0].text.c_str());
    TEST_ASSERT_EQUAL_INT(static_cast<int>(MessageState::Delivered), static_cast<int>(got[0].state));
    TEST_ASSERT_EQUAL_UINT8(3, got[0].channel);
    TEST_ASSERT_EQUAL_STRING("Bob: hi", got[1].text.c_str());
    TEST_ASSERT_FALSE(got[1].own);
}

// An own message whose last line says "sending": the device stopped before anything came of it. It can't
// be on its way any more, so it comes back failed (ctrl+r offers it), not "sending" for good.
void test_history_read_back_closes_what_was_sending() {
    HistoryReader r(0, 10);
    ChannelMessage mine;
    mine.own = true;
    mine.state = MessageState::Sending;
    mine.heardUtc = mine.senderTimestamp = 300;
    mine.text = "lost in the stop";
    r.line(formatMessageLine(mine));
    ChannelMessage sent = mine;
    sent.heardUtc = sent.senderTimestamp = 310;
    sent.text = "on the air";
    r.line(formatMessageLine(sent));
    sent.state = MessageState::Sent;
    r.line(formatStatusLine(sent, 311));
    ChannelMessage done = mine;
    done.heardUtc = done.senderTimestamp = 320;
    done.text = "delivered";
    r.line(formatMessageLine(done));
    done.state = MessageState::Delivered;
    r.line(formatStatusLine(done, 321));
    std::deque<ChannelMessage>& got = r.messages();
    TEST_ASSERT_EQUAL_size_t(3, got.size());
    TEST_ASSERT_EQUAL_INT(static_cast<int>(MessageState::Failed), static_cast<int>(got[0].state));
    TEST_ASSERT_EQUAL_INT(static_cast<int>(MessageState::Sent), static_cast<int>(got[1].state));  // its last word
    TEST_ASSERT_EQUAL_INT(static_cast<int>(MessageState::Delivered), static_cast<int>(got[2].state));
}

// After a restart the node's ids start at 1 again: an update goes to the message still on its way with
// that id, the newest, never to an older one already settled.
void test_direct_history_updates_only_what_is_on_its_way() {
    DirectHistory h(10, 1000);
    PublicKey bob{{1}};
    auto own = [](const char* t, uint32_t id, MessageState s) {
        ChannelMessage m;
        m.own = true;
        m.text = t;
        m.id = id;
        m.state = s;
        return m;
    };
    h.add(bob, "Bob", own("before the stop", 1, MessageState::Failed), false);
    h.add(bob, "Bob", own("after it", 1, MessageState::Sending), false);
    const ChannelMessage* found = nullptr;
    TEST_ASSERT_TRUE(h.update(1, MessageState::Sent, &found));
    TEST_ASSERT_EQUAL_STRING("after it", found->text.c_str());
    TEST_ASSERT_TRUE(h.update(1, MessageState::Delivered, &found));
    TEST_ASSERT_EQUAL_STRING("after it", found->text.c_str());
    TEST_ASSERT_TRUE(h.find(bob)->messages.front().state == MessageState::Failed);
    TEST_ASSERT_FALSE(h.update(1, MessageState::Failed));  // both settled: nothing on its way has id 1
    TEST_ASSERT_TRUE(h.find(bob)->messages.back().state == MessageState::Delivered);

    // Two on their way with one id, should it ever happen: the newest takes it.
    h.add(bob, "Bob", own("older", 2, MessageState::Sent), false);
    h.add(bob, "Bob", own("newer", 2, MessageState::Sending), false);
    TEST_ASSERT_TRUE(h.update(2, MessageState::Delivered, &found));
    TEST_ASSERT_EQUAL_STRING("newer", found->text.c_str());
}

void test_direct_history() {
    DirectHistory h(3, 1000);
    PublicKey bob{{1}}, carol{{2}};
    auto msg = [](const char* t, bool own = false, uint32_t id = 0) {
        ChannelMessage m;
        m.text = t;
        m.own = own;
        m.id = id;
        if (own) m.state = MessageState::Sending;
        return m;
    };
    h.add(bob, "Bob", msg("hi"), true);
    h.add(carol, "Carol", msg("yo"), true);
    h.add(bob, "", msg("me too", true, 7), false);  // a reply: Bob's thread first again, his name kept
    TEST_ASSERT_EQUAL_size_t(2, h.threads().size());
    TEST_ASSERT_EQUAL_STRING("Bob", h.threads()[0].name.c_str());
    TEST_ASSERT_EQUAL_INT(2, h.totalUnread());
    TEST_ASSERT_TRUE(h.update(7, MessageState::Delivered));
    TEST_ASSERT_TRUE(h.find(bob)->messages.back().state == MessageState::Delivered);
    TEST_ASSERT_FALSE(h.update(99, MessageState::Failed));
    h.markRead(bob);
    TEST_ASSERT_EQUAL_INT(1, h.totalUnread());
    for (int i = 0; i < 5; ++i) h.add(bob, "Bob", msg("more"), false);
    TEST_ASSERT_EQUAL_size_t(3, h.find(bob)->messages.size());  // the newest 3
    for (uint8_t k = 3; k < 3 + DirectHistory::kThreads; ++k) {
        PublicKey key{{k}};
        h.add(key, "n", msg("x"), false);
    }
    TEST_ASSERT_EQUAL_size_t(DirectHistory::kThreads, h.threads().size());
    TEST_ASSERT_NULL(h.find(carol));  // the least recent conversation went
}

namespace {

ChannelMessage cardMessage(const std::string& text, uint32_t heard, bool own = false, uint8_t channel = 0) {
    ChannelMessage m;
    m.channel = channel;
    m.text = text;
    m.heardUtc = m.senderTimestamp = heard;
    m.own = own;
    if (own) m.state = MessageState::Sent;
    return m;
}

// The card's messages of the private conversations, oldest first, as the Mesh Service reads them.
struct DirectCard {
    struct Line {
        PublicKey node;
        std::string name;
        ChannelMessage message;
    };
    std::vector<Line> lines;
    void add(const PublicKey& node, const char* name, const ChannelMessage& m) { lines.push_back({node, name, m}); }
    size_t into(DirectHistory& h) {
        return h.restore([&](auto put) {
            for (Line& l : lines) put(l.node, l.name, l.message);
        });
    }
};

size_t restoreChannels(MessageHistory& h, std::vector<ChannelMessage> card) {
    return h.restore([&](auto put) {
        for (ChannelMessage& m : card) put(m);
    });
}

}  // namespace

// A cold boot with the card (Q337): the conversations read back by the ordinary caps, each keeping at
// least its newest message when the text is more than the bytes kept, the least recent cut first.
void test_direct_history_restore_keeps_each_conversation() {
    DirectHistory h(50, 3 * 1024);
    PublicKey bob{{1}}, carol{{2}}, dave{{3}};
    const PublicKey* nodes[] = {&bob, &carol, &dave};
    const char* names[] = {"Bob", "Carol", "Dave"};
    DirectCard card;
    uint32_t heard = 1000;
    for (int p = 0; p < 3; ++p)  // 3 x 20 x 100 bytes, more than 3 KB: Bob's the oldest, Dave's the newest
        for (int i = 0; i < 20; ++i)
            card.add(*nodes[p], names[p], cardMessage(std::string(names[p]) + " " + std::to_string(i) + std::string(90, '.'), heard++));
    TEST_ASSERT_EQUAL_size_t(60, card.into(h));
    TEST_ASSERT_EQUAL_size_t(3, h.threads().size());
    TEST_ASSERT_TRUE(h.bytes() <= 3 * 1024);
    for (int p = 0; p < 3; ++p) {
        const DirectHistory::Thread* t = h.find(*nodes[p]);
        TEST_ASSERT_NOT_NULL(t);
        TEST_ASSERT_EQUAL_STRING(names[p], t->name.c_str());
        TEST_ASSERT_EQUAL_STRING((std::string(names[p]) + " 19" + std::string(90, '.')).c_str(), t->messages.back().text.c_str());
        TEST_ASSERT_EQUAL_INT(0, t->unread);
    }
    TEST_ASSERT_EQUAL_STRING("Dave", h.threads().front().name.c_str());  // the most recent first
    TEST_ASSERT_EQUAL_STRING("Bob", h.threads().back().name.c_str());
    TEST_ASSERT_EQUAL_size_t(1, h.find(bob)->messages.size());  // the least recent cut first
    TEST_ASSERT_TRUE(h.find(carol)->messages.size() > 1);
    TEST_ASSERT_EQUAL_size_t(20, h.find(dave)->messages.size());
}

// Read back after a boot without the card, or at a start while messages come (Q337): "restored, then
// live". The card's go first, by the ordinary caps, in the room the live ones leave; the live ones come
// back after them as they were, so the caps never take one of them for a message from the card.
void test_direct_history_restore_keeps_the_live_messages() {
    DirectHistory h(4, 1000);
    PublicKey bob{{1}}, carol{{2}};
    ChannelMessage sending = cardMessage("live 2", 2001, true);
    sending.id = 7;
    sending.state = MessageState::Sending;
    h.add(bob, "Bob", cardMessage("live 1", 2000), true);
    h.add(bob, "Bob", sending, false);
    DirectCard card;
    card.add(bob, "", cardMessage("card 1", 1000));
    card.add(bob, "", cardMessage("card 2", 1001));
    card.add(bob, "", cardMessage("card 3", 1002, true));
    card.add(bob, "", cardMessage("live 1", 2000));  // its copy on the card: once
    ChannelMessage failed = cardMessage("live 2", 2001, true);
    failed.state = MessageState::Failed;  // 'me:sending' read back
    card.add(bob, "", failed);
    TEST_ASSERT_EQUAL_size_t(3, card.into(h));
    const std::deque<ChannelMessage>& m = h.find(bob)->messages;
    TEST_ASSERT_EQUAL_size_t(4, m.size());  // 4 kept: the card's oldest went, no live one
    TEST_ASSERT_EQUAL_STRING("card 2", m[0].text.c_str());
    TEST_ASSERT_EQUAL_STRING("card 3", m[1].text.c_str());
    TEST_ASSERT_EQUAL_STRING("live 1", m[2].text.c_str());
    TEST_ASSERT_EQUAL_STRING("live 2", m[3].text.c_str());
    TEST_ASSERT_TRUE(m[3].state == MessageState::Sending);  // the live one's state, not its copy's
    TEST_ASSERT_EQUAL_UINT32(7, m[3].id);
    TEST_ASSERT_TRUE(h.update(7, MessageState::Delivered));
    TEST_ASSERT_EQUAL_STRING("Bob", h.find(bob)->name.c_str());
    TEST_ASSERT_EQUAL_INT(1, h.totalUnread());

    // A conversation only on the card comes after those with live messages.
    DirectCard other;
    other.add(carol, "Carol", cardMessage("old", 3000));
    TEST_ASSERT_EQUAL_size_t(1, other.into(h));
    TEST_ASSERT_EQUAL_STRING("Bob", h.threads().front().name.c_str());
    TEST_ASSERT_EQUAL_STRING("Carol", h.threads().back().name.c_str());

    // Eight conversations live: one only on the card stays there.
    for (uint8_t k = 3; k < 3 + DirectHistory::kThreads; ++k) {
        PublicKey key{{k}};
        h.add(key, "n", cardMessage("x", 4000 + k), false);
    }
    PublicKey dave{{99}};
    DirectCard late;
    late.add(dave, "Dave", cardMessage("old", 900));
    late.into(h);
    TEST_ASSERT_NULL(h.find(dave));
    TEST_ASSERT_EQUAL_size_t(DirectHistory::kThreads, h.threads().size());
}

// The bytes too: the card's get what the live ones leave, so a less recent live conversation isn't cut
// for a more recent one's messages from the card.
void test_direct_history_restore_gives_the_card_the_room_left() {
    DirectHistory h(10, 300);
    PublicKey bob{{1}}, carol{{2}};
    std::string fifty(46, '.');
    h.add(carol, "Carol", cardMessage("c 1" + fifty + "!", 2000), false);
    h.add(carol, "Carol", cardMessage("c 2" + fifty + "!", 2001), false);
    h.add(bob, "Bob", cardMessage("b 1" + fifty + "!", 2002), false);
    h.add(bob, "Bob", cardMessage("b 2" + fifty + "!", 2003), false);
    DirectCard card;
    for (int i = 1; i <= 4; ++i) card.add(bob, "Bob", cardMessage("o " + std::to_string(i) + fifty, 1000 + i));
    card.into(h);
    TEST_ASSERT_TRUE(h.bytes() <= 300);
    TEST_ASSERT_EQUAL_size_t(2, h.find(carol)->messages.size());  // both live ones
    const std::deque<ChannelMessage>& b = h.find(bob)->messages;
    TEST_ASSERT_EQUAL_size_t(4, b.size());
    TEST_ASSERT_EQUAL_STRING(("o 3" + fifty).c_str(), b[0].text.c_str());
    TEST_ASSERT_EQUAL_STRING(("o 4" + fifty).c_str(), b[1].text.c_str());
    TEST_ASSERT_EQUAL_STRING(("b 2" + fifty + "!").c_str(), b[3].text.c_str());
    TEST_ASSERT_EQUAL_STRING("Bob", h.threads().front().name.c_str());  // the order as it was
}

// A restore leaves the unread counts as they were: what comes from the card is never unread.
void test_direct_history_restore_keeps_the_unread_counts() {
    DirectHistory h(50, 3 * 1024);
    PublicKey bob{{1}}, carol{{2}}, dave{{3}};
    h.add(bob, "Bob", cardMessage("hi", 2000), true);
    h.add(carol, "Carol", cardMessage("yo", 2001), true);
    h.add(bob, "Bob", cardMessage("again", 2002), true);
    DirectCard card;
    card.add(dave, "Dave", cardMessage("old", 1000));
    card.add(bob, "Bob", cardMessage("older", 1001));
    card.add(carol, "Carol", cardMessage("oldest", 1002));
    card.add(bob, "Bob", cardMessage("hi", 2000));
    TEST_ASSERT_EQUAL_size_t(3, card.into(h));
    TEST_ASSERT_EQUAL_INT(2, h.find(bob)->unread);
    TEST_ASSERT_EQUAL_INT(1, h.find(carol)->unread);
    TEST_ASSERT_EQUAL_INT(0, h.find(dave)->unread);
    TEST_ASSERT_EQUAL_INT(3, h.totalUnread());
    TEST_ASSERT_EQUAL_size_t(3, h.find(bob)->messages.size());
}

// The card has a message as formatMessageLine wrote it: tabs and line breaks as spaces (tidyText). Its
// copy is still the live one's, and shows once.
void test_restore_matches_the_text_as_the_card_has_it() {
    TEST_ASSERT_EQUAL_STRING("a b  c d", tidyText("a\nb\r\nc\td").c_str());
    DirectHistory d(50, 1000);
    PublicKey bob{{1}};
    d.add(bob, "Bob", cardMessage("two\nlines", 2000), false);
    DirectCard card;
    card.add(bob, "Bob", cardMessage("two lines", 2000));
    TEST_ASSERT_EQUAL_size_t(0, card.into(d));
    TEST_ASSERT_EQUAL_size_t(1, d.find(bob)->messages.size());
    TEST_ASSERT_EQUAL_STRING("two\nlines", d.find(bob)->messages.front().text.c_str());

    MessageHistory h(1, 50, 1000);
    h.add(cardMessage("two\tfields", 2000));
    TEST_ASSERT_EQUAL_size_t(0, restoreChannels(h, {cardMessage("two fields", 2000)}));
    TEST_ASSERT_EQUAL_size_t(1, h.of(0).size());
    // Same text and times, but one is own and the other not: two messages.
    TEST_ASSERT_EQUAL_size_t(1, restoreChannels(h, {cardMessage("two fields", 2000, true)}));
    TEST_ASSERT_EQUAL_size_t(2, h.of(0).size());
}

// A channel's messages at a start (Q337): the card holds the 50 kept and those heard since the start
// began; the history holds those heard live. They stay, with their ids and states; the card's oldest go.
void test_history_restore_keeps_the_live_messages() {
    MessageHistory h(2, 50, 64 * 1024);
    ChannelMessage own = cardMessage("me: on its way", 2001, true);
    own.id = 5;
    own.state = MessageState::Sending;
    h.add(cardMessage("live 1", 2000));
    h.add(own);
    h.add(cardMessage("live 3", 2002, false, 1));
    std::vector<ChannelMessage> card;
    for (uint32_t i = 0; i < 50; ++i) card.push_back(cardMessage("card " + std::to_string(i), 1000 + i));
    card.push_back(cardMessage("live 1", 2000));
    ChannelMessage failed = cardMessage("me: on its way", 2001, true);
    failed.state = MessageState::Failed;  // 'me:sending' read back
    card.push_back(failed);
    card.push_back(cardMessage("live 3", 2002, false, 1));
    TEST_ASSERT_EQUAL_size_t(50, restoreChannels(h, card));
    const std::deque<ChannelMessage>& m = h.of(0);
    TEST_ASSERT_EQUAL_size_t(50, m.size());
    TEST_ASSERT_EQUAL_STRING("card 2", m.front().text.c_str());  // the card's oldest two went
    TEST_ASSERT_EQUAL_STRING("live 1", m[48].text.c_str());
    TEST_ASSERT_EQUAL_STRING("me: on its way", m[49].text.c_str());
    TEST_ASSERT_TRUE(m[49].state == MessageState::Sending);
    TEST_ASSERT_EQUAL_UINT32(5, m[49].id);
    TEST_ASSERT_EQUAL_size_t(1, h.of(1).size());
    TEST_ASSERT_EQUAL_STRING("live 3", h.of(1).front().text.c_str());
    const ChannelMessage* found = nullptr;
    TEST_ASSERT_TRUE(h.update(5, MessageState::Repeated, &found));
    TEST_ASSERT_EQUAL_PTR(&m[49], found);

    // The bytes: the card's go first, the oldest anywhere, never a live one.
    MessageHistory small(2, 50, 30);
    small.add(cardMessage("live a", 2000, false, 1));  // 6 bytes
    small.add(cardMessage("live b", 2001));
    std::vector<ChannelMessage> older;
    for (uint32_t i = 0; i < 10; ++i) older.push_back(cardMessage("old " + std::to_string(i), 1000 + i, false, i % 2));  // 5 bytes
    restoreChannels(small, older);
    TEST_ASSERT_TRUE(small.bytes() <= 30);
    TEST_ASSERT_EQUAL_STRING("live b", small.of(0).back().text.c_str());
    TEST_ASSERT_EQUAL_STRING("live a", small.of(1).back().text.c_str());
    TEST_ASSERT_EQUAL_STRING("old 9", small.of(1)[small.of(1).size() - 2].text.c_str());  // the newest old ones stay
    TEST_ASSERT_EQUAL_size_t(27, small.bytes());  // old 7, 8 and 9 beside them
}

void test_history_caps() {
    MessageHistory h(2, 3, 30);
    for (int i = 0; i < 5; ++i) {
        ChannelMessage m;
        m.channel = 0;
        m.text = "m" + std::to_string(i);  // 2 bytes each
        h.add(m);
    }
    TEST_ASSERT_EQUAL_size_t(3, h.of(0).size());  // the newest 3
    TEST_ASSERT_EQUAL_STRING("m2", h.of(0).front().text.c_str());
    ChannelMessage big;
    big.channel = 1;
    big.text = std::string(26, 'x');  // 6 + 26 > 30: the oldest anywhere goes
    h.add(big);
    TEST_ASSERT_TRUE(h.bytes() <= 30);
    TEST_ASSERT_EQUAL_size_t(1, h.of(1).size());
    TEST_ASSERT_EQUAL_STRING("m3", h.of(0).front().text.c_str());  // m2, the oldest, went
}

void test_history_follows_the_channel_list() {
    MessageHistory h(3, 10, 1000);
    auto msg = [](uint8_t ch, const char* t) {
        ChannelMessage m;
        m.channel = ch;
        m.text = t;
        return m;
    };
    h.add(msg(0, "on Public"));
    h.add(msg(1, "on #a"));
    h.add(msg(2, "on #b"));
    h.remap({0, 2, -1});  // #a removed, #b moves up, a new channel last
    TEST_ASSERT_EQUAL_size_t(3, h.channels());
    TEST_ASSERT_EQUAL_STRING("on Public", h.of(0).front().text.c_str());
    TEST_ASSERT_EQUAL_STRING("on #b", h.of(1).front().text.c_str());
    TEST_ASSERT_EQUAL_UINT8(1, h.of(1).front().channel);
    TEST_ASSERT_TRUE(h.of(2).empty());
    TEST_ASSERT_EQUAL_size_t(std::strlen("on Public") + std::strlen("on #b"), h.bytes());
}

void test_advert_kept_and_updated() {
    Fixture f;
    ::mesh::LocalIdentity alice(&f.rng);
    f.hear(advert(alice, 1000, "Alice", ADV_TYPE_CHAT, 2, true), -95, 6.25f);
    TEST_ASSERT_EQUAL_size_t(1, f.events.nodes.size());
    TEST_ASSERT_TRUE(f.events.nodes[0].second);  // new
    NodeRecord n = f.events.nodes[0].first;
    TEST_ASSERT_EQUAL_STRING("Alice", n.name.c_str());
    TEST_ASSERT_EQUAL_UINT8(ADV_TYPE_CHAT, n.type);
    TEST_ASSERT_TRUE(n.hasLocation);
    TEST_ASSERT_EQUAL_INT32(50846600, n.lat);
    TEST_ASSERT_EQUAL_UINT8(2, n.hops);
    TEST_ASSERT_EQUAL_INT16(-95, n.rssi);
    TEST_ASSERT_EQUAL_FLOAT(6.25f, n.snr);
    TEST_ASSERT_EQUAL_UINT32(f.host.now, n.heardUtc);
    AdvertRoute first;
    TEST_ASSERT_TRUE(f.node.advertRoute(alice.pub_key, first));
    TEST_ASSERT_EQUAL_UINT8(2, first.len);  // two 1-byte hashes: the repeaters it came through
    TEST_ASSERT_EQUAL_HEX8(0xa0, first.path[0]);
    TEST_ASSERT_EQUAL_HEX8(0xa1, first.path[1]);

    f.hear(advert(alice, 1000, "Alice", ADV_TYPE_CHAT, 3, true));  // another repeater's copy: the same advert
    TEST_ASSERT_EQUAL_size_t(1, f.events.nodes.size());
    f.host.now += 60;
    f.hear(advert(alice, 2000, "Alice B"));  // newer: an update, not a new node
    TEST_ASSERT_EQUAL_size_t(2, f.events.nodes.size());
    TEST_ASSERT_FALSE(f.events.nodes[1].second);
    std::vector<NodeRecord> all = f.node.nodes();
    TEST_ASSERT_EQUAL_size_t(1, all.size());
    TEST_ASSERT_EQUAL_STRING("Alice B", all[0].name.c_str());
    AdvertRoute r;  // the last advert's path (M6: GET_ADVERT_PATH), found by the key's first 7 bytes
    TEST_ASSERT_TRUE(f.node.advertRoute(alice.pub_key, r));
    TEST_ASSERT_EQUAL_UINT8(0, r.len);  // "Alice B" came direct
    TEST_ASSERT_EQUAL_UINT32(f.host.now, r.heardUtc);
    uint8_t other[7] = {};
    TEST_ASSERT_FALSE(f.node.advertRoute(other, r));

    Counters c = f.node.counters();
    TEST_ASSERT_EQUAL_UINT32(2, c.adverts);
    TEST_ASSERT_EQUAL_UINT32(2, c.verified);
    TEST_ASSERT_EQUAL_UINT32(0, c.replays);
    TEST_ASSERT_EQUAL_UINT32(0, c.sendsRefused);
}

void test_replay_and_forgery_dropped() {
    Fixture f;
    ::mesh::LocalIdentity alice(&f.rng);
    f.hear(advert(alice, 2000, "Alice"));
    f.hear(advert(alice, 1500, "Old Alice"));  // signed, but older: a replay
    auto forged = advert(alice, 3000, "Mallory");
    forged[2 + 32 + 4 + 5] ^= 1;  // a bit of the signature
    f.hear(forged);
    TEST_ASSERT_EQUAL_size_t(1, f.events.nodes.size());
    Counters c = f.node.counters();
    TEST_ASSERT_EQUAL_UINT32(3, c.adverts);
    TEST_ASSERT_EQUAL_UINT32(2, c.verified);
    TEST_ASSERT_EQUAL_UINT32(1, c.replays);
    TEST_ASSERT_EQUAL_UINT32(1, c.forged());
    TEST_ASSERT_EQUAL_STRING("Alice", f.node.nodes()[0].name.c_str());
}

void test_channels_read() {
    Fixture f;
    ChannelSpec tag, other;
    hashtagChannel("#test", tag);
    hashtagChannel("#elsewhere", other);
    f.node.setChannels({publicChannel(), tag});
    f.hear(channelText(publicChannel(), 1791575000, "Alice: hello", 2), -100, -2.5f);
    f.hear(channelText(tag, 1791575001, "Bob: on #test"));
    f.hear(channelText(other, 1791575002, "Carol: not followed"));
    TEST_ASSERT_EQUAL_size_t(2, f.events.messages.size());
    ChannelMessage m = f.events.messages[0];
    TEST_ASSERT_EQUAL_UINT8(0, m.channel);
    TEST_ASSERT_EQUAL_STRING("Alice: hello", m.text.c_str());
    TEST_ASSERT_EQUAL_UINT32(1791575000, m.senderTimestamp);
    TEST_ASSERT_EQUAL_UINT8(2, m.hops);
    TEST_ASSERT_EQUAL_INT16(-100, m.rssi);
    TEST_ASSERT_EQUAL_FLOAT(-2.5f, m.snr);
    TEST_ASSERT_EQUAL_UINT8(1, f.events.messages[1].channel);
    Counters c = f.node.counters();
    TEST_ASSERT_EQUAL_UINT32(3, c.channelTexts);
    TEST_ASSERT_EQUAL_UINT32(2, c.channelRead);
    TEST_ASSERT_EQUAL_UINT32(1, c.undecodable());

    f.hear(channelText(publicChannel(), 1791575000, "Alice: hello", 3));  // a repeater's copy: once only
    TEST_ASSERT_EQUAL_size_t(2, f.events.messages.size());
}

void test_table_full_least_recently_heard_dropped() {  // MAX_CONTACTS: 24 (Q313)
    Fixture f;
    std::vector<::mesh::LocalIdentity> ids;
    for (int i = 0; i <= MAX_CONTACTS; ++i) {
        ids.emplace_back(&f.rng);
        f.host.now += 10;
        f.hear(advert(ids.back(), 1000, ("Node " + std::to_string(i)).c_str()));
    }
    std::vector<NodeRecord> all = f.node.nodes();
    TEST_ASSERT_EQUAL_size_t(MAX_CONTACTS, all.size());
    TEST_ASSERT_EQUAL_STRING(("Node " + std::to_string(MAX_CONTACTS)).c_str(), all.front().name.c_str());  // most recently heard first
    for (const NodeRecord& n : all) TEST_ASSERT_TRUE(n.name != "Node 0");
    TEST_ASSERT_EQUAL_UINT32(0, f.node.counters().sendsRefused);
}

// The list one place at a time (the companion app's contacts), and a node by its key's first bytes: the same
// nodes nodes() copies.
void test_nodes_by_place_and_by_prefix() {
    Fixture f;
    std::vector<::mesh::LocalIdentity> ids;
    for (int i = 0; i < 3; ++i) {
        ids.emplace_back(&f.rng);
        f.host.now += 10;
        f.hear(advert(ids.back(), 1000, ("Node " + std::to_string(i)).c_str()));
    }
    TEST_ASSERT_EQUAL_size_t(3, f.node.nodeCount());
    TEST_ASSERT_TRUE(f.node.nodeSlots() >= 3);
    std::vector<std::string> seen;
    NodeRecord n;
    for (size_t i = 0; i < f.node.nodeSlots(); ++i)
        if (f.node.nodeAt(i, n)) seen.push_back(n.name);
    TEST_ASSERT_EQUAL_size_t(3, seen.size());
    TEST_ASSERT_FALSE(f.node.nodeAt(f.node.nodeSlots(), n));
    TEST_ASSERT_TRUE(f.node.nodeByPrefix(ids[1].pub_key, 6, n));
    TEST_ASSERT_EQUAL_STRING("Node 1", n.name.c_str());
    TEST_ASSERT_TRUE(f.node.nodeByPrefix(ids[2].pub_key, 32, n));
    TEST_ASSERT_EQUAL_STRING("Node 2", n.name.c_str());
    uint8_t other[6] = {0};
    std::memcpy(other, ids[0].pub_key, 6);
    other[5] ^= 0xff;
    TEST_ASSERT_FALSE(f.node.nodeByPrefix(other, 6, n));
    TEST_ASSERT_FALSE(f.node.nodeByPrefix(other, 0, n));
    TEST_ASSERT_TRUE(f.node.forget(keyOf(ids[1])));
    TEST_ASSERT_EQUAL_size_t(2, f.node.nodeCount());
    TEST_ASSERT_FALSE(f.node.nodeByPrefix(ids[1].pub_key, 32, n));
}

void test_a_favourite_stays_when_the_table_is_full() {  // Q336, as upstream's contact flag
    Fixture f;
    std::vector<::mesh::LocalIdentity> ids;
    ids.emplace_back(&f.rng);
    f.hear(advert(ids.back(), 1000, "Node 0"));
    TEST_ASSERT_TRUE(f.node.setFavourite(keyOf(ids[0]), true));
    TEST_ASSERT_EQUAL_size_t(2, f.events.nodes.size());  // an event, so the service saves it
    TEST_ASSERT_TRUE(f.events.nodes[1].first.favourite);
    for (int i = 1; i <= MAX_CONTACTS; ++i) {
        ids.emplace_back(&f.rng);
        f.host.now += 10;
        f.hear(advert(ids.back(), 1000, ("Node " + std::to_string(i)).c_str()));
    }
    std::vector<NodeRecord> all = f.node.nodes();
    TEST_ASSERT_EQUAL_size_t(MAX_CONTACTS, all.size());
    bool kept = false;
    for (const NodeRecord& n : all) {
        if (n.name == "Node 0") kept = n.favourite;
        TEST_ASSERT_TRUE(n.name != "Node 1");  // the oldest that isn't a favourite went instead
    }
    TEST_ASSERT_TRUE(kept);
    PublicKey stranger{{}};
    TEST_ASSERT_FALSE(f.node.setFavourite(stranger, true));
}

void test_restored_nodes() {
    Fixture f;
    ::mesh::LocalIdentity alice(&f.rng);
    NodeRecord saved;
    saved.key = keyOf(alice);
    saved.name = "Alice";
    saved.type = ADV_TYPE_REPEATER;
    saved.advertTimestamp = 5000;
    saved.heardUtc = 1791570000;
    saved.rssi = -88;
    f.node.restore(saved);
    TEST_ASSERT_TRUE(f.events.nodes.empty());  // no event for what was already known
    std::vector<NodeRecord> all = f.node.nodes();
    TEST_ASSERT_EQUAL_size_t(1, all.size());
    TEST_ASSERT_EQUAL_INT16(-88, all[0].rssi);
    TEST_ASSERT_EQUAL_UINT32(1791570000, all[0].heardUtc);

    f.hear(advert(alice, 4000, "Alice"));  // older than what the card knew: a replay
    TEST_ASSERT_EQUAL_UINT32(1, f.node.counters().replays);
    f.hear(advert(alice, 6000, "Alice"));
    TEST_ASSERT_EQUAL_size_t(1, f.events.nodes.size());
    TEST_ASSERT_FALSE(f.events.nodes[0].second);
}

// What this device decided about a Node (favourite, a room's "since") and what its advert said come
// together by one rule: "since" only grows; the favourite is the one known unless chosen since.
void test_own_marks_merge_rule() {
    OwnMarks m = mergeOwnMarks({false, 500}, {true, 300}, false);
    TEST_ASSERT_TRUE(m.favourite);
    TEST_ASSERT_EQUAL_UINT32(500, m.since);
    m = mergeOwnMarks({false, 0}, {true, 300}, false);
    TEST_ASSERT_EQUAL_UINT32(300, m.since);
    m = mergeOwnMarks({false, 0}, {true, 0}, true);  // cleared on purpose: stays cleared
    TEST_ASSERT_FALSE(m.favourite);
    m = mergeOwnMarks({true, 0}, {false, 0}, true);  // set on purpose: stays set
    TEST_ASSERT_TRUE(m.favourite);
}

// A Node heard before the card is read back: the card's favourite and "since" still reach it, and a
// node event follows so that the newest line on the card carries them.
void test_restore_after_its_advert_keeps_the_marks() {
    Fixture f;
    ::mesh::LocalIdentity room(&f.rng), alice(&f.rng), bob(&f.rng);
    f.hear(advert(room, 6000, "Room", ADV_TYPE_ROOM));
    f.hear(advert(alice, 6000, "Alice"));
    f.hear(advert(bob, 6000, "Bob"));
    TEST_ASSERT_TRUE(f.node.setFavourite(keyOf(bob), true));  // chosen before the card was read
    size_t before = f.events.nodes.size();

    NodeRecord saved;
    saved.key = keyOf(room);
    saved.name = "Room";
    saved.type = ADV_TYPE_ROOM;
    saved.advertTimestamp = 5000;
    saved.favourite = true;
    saved.syncSince = 1794310000;
    f.node.restore(saved);
    NodeRecord back;
    TEST_ASSERT_TRUE(f.node.node(keyOf(room), back));
    TEST_ASSERT_TRUE(back.favourite);
    TEST_ASSERT_EQUAL_UINT32(1794310000, back.syncSince);
    TEST_ASSERT_EQUAL_UINT32(6000, back.advertTimestamp);  // what the advert said stays the advert's
    TEST_ASSERT_EQUAL_size_t(before + 1, f.events.nodes.size());
    TEST_ASSERT_TRUE(f.events.nodes.back().first.favourite);
    TEST_ASSERT_EQUAL_UINT32(1794310000, f.events.nodes.back().first.syncSince);
    TEST_ASSERT_FALSE(f.events.nodes.back().second);

    NodeRecord same;  // nothing to add: no event
    same.key = keyOf(alice);
    same.name = "Alice";
    same.type = ADV_TYPE_CHAT;
    f.node.restore(same);
    TEST_ASSERT_EQUAL_size_t(before + 1, f.events.nodes.size());

    NodeRecord old;  // the card says not a favourite, but it was chosen since the start
    old.key = keyOf(bob);
    old.name = "Bob";
    old.type = ADV_TYPE_CHAT;
    f.node.restore(old);
    TEST_ASSERT_TRUE(f.node.node(keyOf(bob), back));
    TEST_ASSERT_TRUE(back.favourite);
}

// A room pushed off the full table, heard again: its "since" is the one it had, so the next login
// doesn't have it send its posts again.
void test_a_room_pushed_off_the_table_keeps_its_since() {
    Fixture f;
    ::mesh::LocalIdentity room(&f.rng);
    NodeRecord saved;
    saved.key = keyOf(room);
    saved.name = "Room";
    saved.type = ADV_TYPE_ROOM;
    saved.advertTimestamp = 5000;
    saved.heardUtc = f.host.now - 3600;  // the least recently heard
    saved.syncSince = 1794310000;
    f.node.restore(saved);
    std::vector<::mesh::LocalIdentity> ids;
    for (int i = 0; i < MAX_CONTACTS; ++i) {
        ids.emplace_back(&f.rng);
        f.host.now += 10;
        f.hear(advert(ids.back(), 1000, ("Node " + std::to_string(i)).c_str()));
    }
    NodeRecord back;
    TEST_ASSERT_FALSE(f.node.node(keyOf(room), back));  // overwritten
    f.host.now += 10;
    f.hear(advert(room, 6000, "Room", ADV_TYPE_ROOM));
    TEST_ASSERT_TRUE(f.node.node(keyOf(room), back));
    TEST_ASSERT_EQUAL_UINT32(1794310000, back.syncSince);
    TEST_ASSERT_EQUAL_UINT32(1794310000, f.events.nodes.back().first.syncSince);  // and so on the card
    TEST_ASSERT_TRUE(f.events.nodes.back().second);
}

// More rooms off the table than are kept (Q342): one pushed off later takes the place of the oldest
// without a password, so the rooms a login is likely to keep their "since".
void test_kept_since_keeps_the_rooms_with_a_password() {
    Fixture f;
    std::vector<::mesh::LocalIdentity> rooms;
    for (size_t i = 0; i < NodePasswords::kMaxNodes; ++i) {  // those with a password first, as the Mesh Service gives them
        rooms.emplace_back(&f.rng);
        if (i < 2) f.events.passwords.push_back(keyOf(rooms.back()).hex());
        TEST_ASSERT_TRUE(f.node.keepSince(keyOf(rooms.back()), 1794300000 + i));
    }
    ::mesh::LocalIdentity room(&f.rng);
    NodeRecord saved;
    saved.key = keyOf(room);
    saved.name = "Room";
    saved.type = ADV_TYPE_ROOM;
    saved.advertTimestamp = 5000;
    saved.heardUtc = f.host.now - 3600;
    saved.syncSince = 1794310000;
    f.node.restore(saved);
    std::vector<::mesh::LocalIdentity> ids;
    for (int i = 0; i < MAX_CONTACTS; ++i) {  // the room pushed off the table: one more kept
        ids.emplace_back(&f.rng);
        f.host.now += 10;
        f.hear(advert(ids.back(), 1000, ("Node " + std::to_string(i)).c_str()));
    }
    NodeRecord back;
    TEST_ASSERT_FALSE(f.node.node(keyOf(room), back));
    const char* names[] = {"First", "Second", "Third"};
    for (size_t i = 0; i < 3; ++i) f.hear(advert(rooms[i], 6000, names[i], ADV_TYPE_ROOM));
    f.hear(advert(room, 6000, "Room", ADV_TYPE_ROOM));
    TEST_ASSERT_TRUE(f.node.node(keyOf(rooms[0]), back));
    TEST_ASSERT_EQUAL_UINT32(1794300000, back.syncSince);  // a password: kept
    TEST_ASSERT_TRUE(f.node.node(keyOf(rooms[1]), back));
    TEST_ASSERT_EQUAL_UINT32(1794300001, back.syncSince);
    TEST_ASSERT_TRUE(f.node.node(keyOf(rooms[2]), back));
    TEST_ASSERT_EQUAL_UINT32(0, back.syncSince);  // the oldest without one: gone
    TEST_ASSERT_TRUE(f.node.node(keyOf(room), back));
    TEST_ASSERT_EQUAL_UINT32(1794310000, back.syncSince);

    // All 12 kept have a password: one without, pushed off later, isn't kept, and none of them goes for it.
    Fixture g;
    std::vector<::mesh::LocalIdentity> locked;
    for (size_t i = 0; i < NodePasswords::kMaxNodes; ++i) {
        locked.emplace_back(&g.rng);
        g.events.passwords.push_back(keyOf(locked.back()).hex());
        TEST_ASSERT_TRUE(g.node.keepSince(keyOf(locked.back()), 1794300000 + i));
    }
    ::mesh::LocalIdentity open(&g.rng);
    saved.key = keyOf(open);
    saved.heardUtc = g.host.now - 3600;
    g.node.restore(saved);
    std::vector<::mesh::LocalIdentity> others;
    for (int i = 0; i < MAX_CONTACTS; ++i) {
        others.emplace_back(&g.rng);
        g.host.now += 10;
        g.hear(advert(others.back(), 1000, ("Node " + std::to_string(i)).c_str()));
    }
    TEST_ASSERT_FALSE(g.node.node(keyOf(open), back));
    g.hear(advert(locked[0], 6000, "First", ADV_TYPE_ROOM));
    g.hear(advert(open, 6000, "Room", ADV_TYPE_ROOM));
    TEST_ASSERT_TRUE(g.node.node(keyOf(locked[0]), back));
    TEST_ASSERT_EQUAL_UINT32(1794300000, back.syncSince);  // the oldest with a password: kept
    TEST_ASSERT_TRUE(g.node.node(keyOf(open), back));
    TEST_ASSERT_EQUAL_UINT32(0, back.syncSince);  // not kept
}

// Two lines of one Node in nodes.log: the newer advert's line wins (on a tie the later line), its
// favourite with it, as one cleared on purpose must stay cleared; "since" is the larger of the two, as
// a line made from an advert alone says 0.
void test_node_lines_merge_rule() {
    NodeRecord kept;
    kept.name = "Room";
    kept.advertTimestamp = 5000;
    kept.favourite = true;
    kept.syncSince = 1794310000;
    NodeRecord later = kept;
    later.name = "Room renamed";
    later.advertTimestamp = 6000;
    later.favourite = false;
    later.syncSince = 0;
    NodeRecord m = mergeNodeLines(kept, later);
    TEST_ASSERT_EQUAL_STRING("Room renamed", m.name.c_str());
    TEST_ASSERT_EQUAL_UINT32(6000, m.advertTimestamp);
    TEST_ASSERT_FALSE(m.favourite);
    TEST_ASSERT_EQUAL_UINT32(1794310000, m.syncSince);

    NodeRecord tie = kept;  // the same advert written again (a merge, a room's post): the later line
    tie.favourite = false;
    tie.syncSince = 1794310500;
    m = mergeNodeLines(kept, tie);
    TEST_ASSERT_FALSE(m.favourite);
    TEST_ASSERT_EQUAL_UINT32(1794310500, m.syncSince);

    NodeRecord older = kept;  // an older advert's line after a newer one: the newer stays, since the larger
    older.name = "Old name";
    older.advertTimestamp = 4000;
    older.favourite = false;
    older.syncSince = 1794320000;
    m = mergeNodeLines(kept, older);
    TEST_ASSERT_EQUAL_STRING("Room", m.name.c_str());
    TEST_ASSERT_TRUE(m.favourite);
    TEST_ASSERT_EQUAL_UINT32(1794320000, m.syncSince);
}

// A node's permissions (M7, Q422) ride on its line beside the favourite: a letter each, so a line
// without any is as before, and an older firmware refuses a line with some rather than misreading it.
void test_permissions_on_the_line() {
    NodeRecord n;
    for (int i = 0; i < 32; ++i) n.key.bytes[i] = static_cast<uint8_t>(i * 5);
    n.name = "Hill";
    n.type = ADV_TYPE_CHAT;
    n.hasLocation = true;
    n.favourite = true;
    n.permissions = kPermTelemetry | kPermCli;
    std::string line = formatNodeLine(n);
    TEST_ASSERT_TRUE(line.find("\tLFtc\t") != std::string::npos);
    NodeRecord back;
    TEST_ASSERT_TRUE(parseNodeLine(line, back));
    TEST_ASSERT_EQUAL_HEX8(kPermTelemetry | kPermCli, back.permissions);
    TEST_ASSERT_TRUE(back.favourite);
    TEST_ASSERT_TRUE(back.hasLocation);
    TEST_ASSERT_EQUAL_STRING("Hill", back.name.c_str());

    n.favourite = n.hasLocation = false;
    n.permissions = kPermissions;
    line = formatNodeLine(n);
    TEST_ASSERT_TRUE(line.find("\t-tlec\t") != std::string::npos);
    TEST_ASSERT_TRUE(parseNodeLine(line, back));
    TEST_ASSERT_EQUAL_HEX8(kPermissions, back.permissions);
    TEST_ASSERT_FALSE(back.favourite);

    n.permissions = 0;  // none: the line as before M7, which older firmware reads
    line = formatNodeLine(n);
    TEST_ASSERT_TRUE(line.find("\t-\t") != std::string::npos);
    back.permissions = 0xFF;
    TEST_ASSERT_TRUE(parseNodeLine(line, back));
    TEST_ASSERT_EQUAL_HEX8(0, back.permissions);

    for (const char* odd : {"\t-ct\t", "\t-tt\t", "\t-x\t", "\tL-\t", "\tFt\t"}) {
        std::string bad = line;
        bad.replace(bad.find("\t-\t"), 3, odd);
        TEST_ASSERT_FALSE_MESSAGE(parseNodeLine(bad, back), odd);
    }

    // Two lines of a node: the newer advert's line carries its permissions, as its favourite.
    NodeRecord kept = n;
    kept.advertTimestamp = 5000;
    kept.permissions = kPermCli;
    NodeRecord later = kept;
    later.advertTimestamp = 6000;
    later.permissions = kPermTelemetry;
    TEST_ASSERT_EQUAL_HEX8(kPermTelemetry, mergeNodeLines(kept, later).permissions);
    later.advertTimestamp = 4000;
    TEST_ASSERT_EQUAL_HEX8(kPermCli, mergeNodeLines(kept, later).permissions);
}

// The card read back after a start (the Mesh Service's loadNodes): a line this start's node wrote before the
// card was read (heard since the start) can't know the node's marks, and clears neither; an older one can.
void test_a_line_from_this_start_keeps_the_cards_marks() {
    NodeRecord kept;
    kept.key.bytes[0] = 7;
    kept.name = "Hill";
    kept.advertTimestamp = 5000;
    kept.heardUtc = 1794300000;
    kept.favourite = true;
    kept.permissions = kPermTelemetry | kPermCli;
    NodeRecord later = kept;  // its newer advert, heard this start: no marks
    later.advertTimestamp = 6000;
    later.heardUtc = 1794310100;
    later.favourite = false;
    later.permissions = 0;
    const uint32_t start = 1794310000;
    NodeRecord m = mergeCardNodeLines(kept, later, start);
    TEST_ASSERT_EQUAL_UINT32(6000, m.advertTimestamp);
    TEST_ASSERT_TRUE(m.favourite);
    TEST_ASSERT_EQUAL_HEX8(kPermTelemetry | kPermCli, m.permissions);

    later.permissions = kPermLocation;  // what it has is kept beside the card's
    TEST_ASSERT_EQUAL_HEX8(kPermTelemetry | kPermLocation | kPermCli, mergeCardNodeLines(kept, later, start).permissions);

    later.permissions = 0;
    later.heardUtc = start - 1;  // written before this start: a choice made then, kept as mergeNodeLines does
    m = mergeCardNodeLines(kept, later, start);
    TEST_ASSERT_FALSE(m.favourite);
    TEST_ASSERT_EQUAL_HEX8(0, m.permissions);

    later.heardUtc = 1794310100;  // the start's time not known: the lines as they are
    m = mergeCardNodeLines(kept, later, 0);
    TEST_ASSERT_FALSE(m.favourite);
    TEST_ASSERT_EQUAL_HEX8(0, m.permissions);
}

void test_permissions_set_and_restored() {  // Q422
    Fixture f;
    ::mesh::LocalIdentity alice(&f.rng), bob(&f.rng), carol(&f.rng);
    f.hear(advert(alice, 6000, "Alice"));
    size_t before = f.events.nodes.size();
    TEST_ASSERT_TRUE(f.node.setPermissions(keyOf(alice), kPermTelemetry | kPermCli));
    TEST_ASSERT_EQUAL_size_t(before + 1, f.events.nodes.size());  // an event, so the service saves it
    TEST_ASSERT_EQUAL_HEX8(kPermTelemetry | kPermCli, f.events.nodes.back().first.permissions);
    TEST_ASSERT_FALSE(f.events.nodes.back().first.favourite);
    TEST_ASSERT_TRUE(f.node.setFavourite(keyOf(alice), true));  // each mark apart
    NodeRecord back;
    TEST_ASSERT_TRUE(f.node.node(keyOf(alice), back));
    TEST_ASSERT_TRUE(back.favourite);
    TEST_ASSERT_EQUAL_HEX8(kPermTelemetry | kPermCli, back.permissions);
    TEST_ASSERT_TRUE(f.node.setPermissions(keyOf(alice), 0xFF));  // the favourite and unknown bits aren't taken
    TEST_ASSERT_TRUE(f.node.node(keyOf(alice), back));
    TEST_ASSERT_TRUE(back.favourite);
    TEST_ASSERT_EQUAL_HEX8(kPermissions, back.permissions);
    TEST_ASSERT_EQUAL_HEX8(kPermissions, f.node.nodes()[0].permissions);
    PublicKey stranger{{}};
    TEST_ASSERT_FALSE(f.node.setPermissions(stranger, kPermCli));

    OwnMarks m = mergeOwnMarks({false, 0, 0}, {false, 0, kPermCli}, false, false);
    TEST_ASSERT_EQUAL_HEX8(kPermCli, m.permissions);  // the card's, unless chosen since
    m = mergeOwnMarks({false, 0, 0}, {false, 0, kPermCli}, false, true);
    TEST_ASSERT_EQUAL_HEX8(0, m.permissions);

    // Heard before the card was read: the card's permissions reach it, unless chosen since the start.
    f.hear(advert(bob, 6000, "Bob"));
    f.hear(advert(carol, 6000, "Carol"));
    TEST_ASSERT_TRUE(f.node.setPermissions(keyOf(bob), kPermCli));
    before = f.events.nodes.size();
    NodeRecord card;
    card.key = keyOf(carol);
    card.name = "Carol";
    card.type = ADV_TYPE_CHAT;
    card.permissions = kPermTelemetry | kPermLocation;
    f.node.restore(card);
    TEST_ASSERT_TRUE(f.node.node(keyOf(carol), back));
    TEST_ASSERT_EQUAL_HEX8(kPermTelemetry | kPermLocation, back.permissions);
    TEST_ASSERT_EQUAL_size_t(before + 1, f.events.nodes.size());
    card.key = keyOf(bob);
    card.name = "Bob";
    f.node.restore(card);
    TEST_ASSERT_TRUE(f.node.node(keyOf(bob), back));
    TEST_ASSERT_EQUAL_HEX8(kPermCli, back.permissions);

    Fixture g;  // from the card at start
    card.key = keyOf(alice);
    card.name = "Alice";
    g.node.restore(card);
    TEST_ASSERT_TRUE(g.node.node(keyOf(alice), back));
    TEST_ASSERT_EQUAL_HEX8(kPermTelemetry | kPermLocation, back.permissions);
    TEST_ASSERT_TRUE(g.events.nodes.empty());
}

// A room the card knows but that didn't make the 24 Nodes given to the table at start: its "since" is
// handed over apart, and its next advert brings it back, so the next login doesn't fetch every post.
void test_a_room_left_off_at_start_keeps_its_since() {
    Fixture f;
    ::mesh::LocalIdentity room(&f.rng), alice(&f.rng);
    NodeRecord a;  // what was restored: not the room
    a.key = keyOf(alice);
    a.name = "Alice";
    a.type = ADV_TYPE_CHAT;
    a.advertTimestamp = 5000;
    f.node.restore(a);
    TEST_ASSERT_TRUE(f.node.keepSince(keyOf(room), 1794310000));
    NodeRecord back;
    TEST_ASSERT_FALSE(f.node.node(keyOf(room), back));  // not on the list for that
    TEST_ASSERT_TRUE(f.events.nodes.empty());

    f.hear(advert(room, 6000, "Room", ADV_TYPE_ROOM));
    TEST_ASSERT_TRUE(f.node.node(keyOf(room), back));
    TEST_ASSERT_EQUAL_UINT32(1794310000, back.syncSince);
    TEST_ASSERT_EQUAL_UINT32(1794310000, f.events.nodes.back().first.syncSince);  // and so on the card
    TEST_ASSERT_TRUE(f.events.nodes.back().second);
    TEST_ASSERT_FALSE(f.node.keepSince(keyOf(alice), 0));  // nothing to keep

    // At most NodePasswords::kMaxNodes are kept: one more is refused.
    std::vector<::mesh::LocalIdentity> rooms;
    for (size_t i = 0; i < NodePasswords::kMaxNodes; ++i) {
        rooms.emplace_back(&f.rng);
        TEST_ASSERT_TRUE(f.node.keepSince(keyOf(rooms.back()), 1794300000 + i));
    }
    ::mesh::LocalIdentity extra(&f.rng);
    TEST_ASSERT_FALSE(f.node.keepSince(keyOf(extra), 1794300100));
    f.hear(advert(extra, 6000, "Extra", ADV_TYPE_ROOM));
    TEST_ASSERT_TRUE(f.node.node(keyOf(extra), back));
    TEST_ASSERT_EQUAL_UINT32(0, back.syncSince);
    f.hear(advert(rooms.back(), 6000, "Twelfth", ADV_TYPE_ROOM));
    TEST_ASSERT_TRUE(f.node.node(keyOf(rooms.back()), back));
    TEST_ASSERT_EQUAL_UINT32(1794300000 + NodePasswords::kMaxNodes - 1, back.syncSince);
}

// A room heard before the card was read, and not among the 24 restored: its "since" reaches it at once,
// with a node event so that its line on the card carries it; a larger one it has already stays.
void test_a_room_heard_before_the_card_gets_its_kept_since() {
    Fixture f;
    ::mesh::LocalIdentity room(&f.rng);
    f.hear(advert(room, 6000, "Room", ADV_TYPE_ROOM));
    size_t before = f.events.nodes.size();
    TEST_ASSERT_TRUE(f.node.keepSince(keyOf(room), 1794310000));
    NodeRecord back;
    TEST_ASSERT_TRUE(f.node.node(keyOf(room), back));
    TEST_ASSERT_EQUAL_UINT32(1794310000, back.syncSince);
    TEST_ASSERT_EQUAL_size_t(before + 1, f.events.nodes.size());
    TEST_ASSERT_EQUAL_UINT32(1794310000, f.events.nodes.back().first.syncSince);
    TEST_ASSERT_FALSE(f.events.nodes.back().second);
    TEST_ASSERT_TRUE(f.node.keepSince(keyOf(room), 1794300000));  // older: nothing changes, no event
    TEST_ASSERT_TRUE(f.node.node(keyOf(room), back));
    TEST_ASSERT_EQUAL_UINT32(1794310000, back.syncSince);
    TEST_ASSERT_EQUAL_size_t(before + 1, f.events.nodes.size());
}

void test_meshcore_paces_itself_at_the_cap() {  // M5, Q305
    struct Peek : MeshNode {
        using MeshNode::MeshNode;
        float factor() const { return getAirtimeBudgetFactor(); }
    };
    FakeHost host;
    Recorder events;
    Peek peek(host, events);
    TEST_ASSERT_EQUAL_FLOAT(9.0f, peek.factor());  // 1 / (1 + 9) = 10%
}

// A host that sends: what upstream hands it, kept for the test to look at (M5).
struct SendingHost : FakeHost {
    bool allow = true;
    std::vector<std::vector<uint8_t>> sent;
    bool send(const uint8_t* data, size_t len) override {
        if (!allow) return false;
        sent.emplace_back(data, data + len);
        return true;
    }
    uint32_t airtimeFor(size_t len) override { return 10 + static_cast<uint32_t>(len); }
};

// Upstream sends once its clock has moved on, a pass of its loop at a time: as the Mesh Service runs
// it, every 100 ms.
static void pump(MeshNode& node, FakeHost& host, int passes = 5) {
    for (int i = 0; i < passes; ++i) {
        host.ms += 100;
        node.loop();
    }
}

void test_advert_zero_hop_and_flood() {  // M5, Q309
    SendingHost host;
    Recorder events;
    MeshNode node(host, events);
    SodiumRng rng;
    ::mesh::LocalIdentity me(&rng);
    node.begin(&me);
    TEST_ASSERT_TRUE(node.advertise(false, "roro9stack", true, 50.85, 4.35));
    pump(node, host);
    TEST_ASSERT_EQUAL_size_t(1, host.sent.size());
    ::mesh::Packet p;
    TEST_ASSERT_TRUE(p.readFrom(host.sent[0].data(), static_cast<uint8_t>(host.sent[0].size())));
    TEST_ASSERT_EQUAL_UINT8(PAYLOAD_TYPE_ADVERT, p.getPayloadType());
    TEST_ASSERT_TRUE(p.isRouteDirect());  // zero-hop: direct, no path: no repeater passes it on
    TEST_ASSERT_EQUAL_UINT8(0, p.getPathHashCount());
    TEST_ASSERT_EQUAL_UINT32(1, node.counters().sent);

    // Another node hears it: signed by our key, our name, the position given.
    Fixture other;
    other.hear(host.sent[0]);
    TEST_ASSERT_EQUAL_size_t(1, other.events.nodes.size());
    NodeRecord n = other.events.nodes[0].first;
    TEST_ASSERT_EQUAL_STRING("roro9stack", n.name.c_str());
    TEST_ASSERT_EQUAL_HEX8_ARRAY(me.pub_key, n.key.data(), 32);
    TEST_ASSERT_TRUE(n.hasLocation);
    TEST_ASSERT_EQUAL_INT32(50850000, n.lat);
    TEST_ASSERT_EQUAL_UINT8(ADV_TYPE_CHAT, n.type);

    host.now += 60;  // a newer advert: a newer timestamp, so not a replay
    host.ms += 600000;
    TEST_ASSERT_TRUE(node.advertise(true, "roro9stack"));
    pump(node, host);
    TEST_ASSERT_EQUAL_size_t(2, host.sent.size());
    TEST_ASSERT_TRUE(p.readFrom(host.sent[1].data(), static_cast<uint8_t>(host.sent[1].size())));
    TEST_ASSERT_TRUE(p.isRouteFlood());  // every repeater passes it on
    other.hear(host.sent[1]);
    TEST_ASSERT_EQUAL_size_t(2, other.events.nodes.size());
    TEST_ASSERT_FALSE(other.events.nodes[1].second);  // an update of the same node
    TEST_ASSERT_FALSE(other.events.nodes[1].first.hasLocation && other.events.nodes[1].first.lat != 50850000);
}

void test_refused_sends_are_dropped() {
    SendingHost host;
    host.allow = false;  // listening only, no clock, over the hour...
    Recorder events;
    MeshNode node(host, events);
    node.begin();
    TEST_ASSERT_TRUE(node.advertise(false, "roro9stack"));
    pump(node, host);
    TEST_ASSERT_TRUE(host.sent.empty());
    TEST_ASSERT_EQUAL_UINT32(1, node.counters().sendsRefused);
    host.allow = true;
    pump(node, host);
    TEST_ASSERT_TRUE(host.sent.empty());  // dropped, not kept for later
}

void test_queue_full() {
    Fixture f;
    ::mesh::LocalIdentity alice(&f.rng);
    auto raw = advert(alice, 1000, "Alice");
    for (size_t i = 0; i < detail::HostRadio::kQueue; ++i) TEST_ASSERT_TRUE(f.node.receive(raw.data(), raw.size(), -90, 5));
    TEST_ASSERT_FALSE(f.node.receive(raw.data(), raw.size(), -90, 5));
    TEST_ASSERT_EQUAL_UINT32(1, f.node.counters().dropped);
    f.node.loop();  // all read in one go
    TEST_ASSERT_EQUAL_size_t(1, f.events.nodes.size());
    TEST_ASSERT_EQUAL_UINT32(detail::HostRadio::kQueue, f.node.counters().packets);
}

// Five messages a Heltec V4 sent with upstream's own companion firmware (2026-11-10), captured by
// the device: Public, the hashtag channel #roro-test twice, a private test channel, Public again.
// Their path byte is 0x40: upstream's 2-byte path hashes, no hops. Adverts aren't kept here: they
// carry where the sender is.
void test_real_packets_from_upstream() {
    Fixture f;
    ChannelSpec tag, priv;
    TEST_ASSERT_TRUE(hashtagChannel("#roro-test", tag));
    TEST_ASSERT_TRUE(privateChannel("roro-private", "eaca5d944d9b82ab85bc6570e1aaa779", priv));
    f.node.setChannels({publicChannel(), tag, priv});
    const char* captured[] = {
        "15401139d7bd2f90366c0cf09967bfdaf9c03ecbc3e52eb3069fea08526eb303c98aff3305",
        "15409b719a377f69a813bd8b0da6a3ce746291a799649216f2cec871c1590a45aa70683590",
        "15409b1834a64c7fd5819c434f701d17f7ee1c547ea0850092f16d7865f346a9d99be2267f",
        "15409ff310f9eec0def5158a5a46656d060eef8ca6630779eb4e3a774f0fcdaafa7fc34339",
        "1540113d9a5a2efa0f5a9b8413b0b06fa37bd1f971df76180fd7c6dda8551d5df02d473c2d",
    };
    for (const char* hex : captured) {
        std::vector<uint8_t> raw(std::strlen(hex) / 2);
        for (size_t i = 0; i < raw.size(); ++i) raw[i] = static_cast<uint8_t>(std::stoi(std::string(hex + 2 * i, 2), nullptr, 16));
        f.hear(raw, -36, 13);
    }
    struct Want {
        uint8_t channel;
        uint32_t timestamp;
        const char* text;
    } want[] = {{0, 1794314787, "Heltec V4: Test"},
                {1, 1794314817, "Heltec V4: Test2"},
                {1, 1794314845, "Heltec V4: Test3"},
                {2, 1794314910, "Heltec V4: Bim him bim"},
                {0, 1794315439, "Heltec V4: Test 3"}};
    TEST_ASSERT_EQUAL_size_t(5, f.events.messages.size());
    for (size_t i = 0; i < 5; ++i) {
        TEST_ASSERT_EQUAL_UINT8(want[i].channel, f.events.messages[i].channel);
        TEST_ASSERT_EQUAL_UINT32(want[i].timestamp, f.events.messages[i].senderTimestamp);
        TEST_ASSERT_EQUAL_STRING(want[i].text, f.events.messages[i].text.c_str());
        TEST_ASSERT_EQUAL_UINT8(0, f.events.messages[i].hops);
    }
    TEST_ASSERT_EQUAL_UINT32(0, f.node.counters().undecodable());
}

void test_room_passwords() {  // Q341
    PublicKey a{{0x30, 0x62, 0xd5, 0xca, 1, 2, 3, 4}}, b{{0xff}};
    NodePasswords p("");
    std::string pw;
    TEST_ASSERT_FALSE(p.find(a, pw));
    TEST_ASSERT_TRUE(p.set(a, "hunter2"));
    TEST_ASSERT_TRUE(p.set(b, "other"));
    TEST_ASSERT_TRUE(p.set(a, "changed"));  // replaced, not added
    NodePasswords back(p.text());
    TEST_ASSERT_TRUE(back.find(a, pw));
    TEST_ASSERT_EQUAL_STRING("changed", pw.c_str());
    TEST_ASSERT_EQUAL_STRING("ff00000000000000\tother\n3062d5ca01020304\tchanged\n", back.text().c_str());
    TEST_ASSERT_FALSE(back.set(a, "sixteen-letters!"));  // upstream sends 15 at most
    TEST_ASSERT_FALSE(back.set(a, ""));
    back.forget(a);
    TEST_ASSERT_FALSE(back.has(a));
    TEST_ASSERT_TRUE(back.has(b));
    NodePasswords odd("garbage\nff00000000000000\tok\n");  // a line it can't read is dropped
    TEST_ASSERT_TRUE(odd.has(b));
    TEST_ASSERT_EQUAL_STRING("ff00000000000000\tok\n", odd.text().c_str());
}

int main() {
    UNITY_BEGIN();
    TEST_ASSERT_TRUE(sodium_init() >= 0);
    RUN_TEST(test_channels);
    RUN_TEST(test_log_lines);
    RUN_TEST(test_history_caps);
    RUN_TEST(test_own_messages_on_the_card);
    RUN_TEST(test_history_read_back);
    RUN_TEST(test_history_read_back_closes_what_was_sending);
    RUN_TEST(test_room_passwords);
    RUN_TEST(test_direct_history);
    RUN_TEST(test_direct_history_updates_only_what_is_on_its_way);
    RUN_TEST(test_direct_history_restore_keeps_each_conversation);
    RUN_TEST(test_direct_history_restore_keeps_the_live_messages);
    RUN_TEST(test_direct_history_restore_gives_the_card_the_room_left);
    RUN_TEST(test_direct_history_restore_keeps_the_unread_counts);
    RUN_TEST(test_restore_matches_the_text_as_the_card_has_it);
    RUN_TEST(test_history_restore_keeps_the_live_messages);
    RUN_TEST(test_own_marks_merge_rule);
    RUN_TEST(test_restore_after_its_advert_keeps_the_marks);
    RUN_TEST(test_a_room_pushed_off_the_table_keeps_its_since);
    RUN_TEST(test_kept_since_keeps_the_rooms_with_a_password);
    RUN_TEST(test_node_lines_merge_rule);
    RUN_TEST(test_permissions_on_the_line);
    RUN_TEST(test_a_line_from_this_start_keeps_the_cards_marks);
    RUN_TEST(test_permissions_set_and_restored);
    RUN_TEST(test_a_room_left_off_at_start_keeps_its_since);
    RUN_TEST(test_a_room_heard_before_the_card_gets_its_kept_since);
    RUN_TEST(test_history_follows_the_channel_list);
    RUN_TEST(test_advert_kept_and_updated);
    RUN_TEST(test_replay_and_forgery_dropped);
    RUN_TEST(test_channels_read);
    RUN_TEST(test_table_full_least_recently_heard_dropped);
    RUN_TEST(test_nodes_by_place_and_by_prefix);
    RUN_TEST(test_a_favourite_stays_when_the_table_is_full);
    RUN_TEST(test_restored_nodes);
    RUN_TEST(test_queue_full);
    RUN_TEST(test_advert_zero_hop_and_flood);
    RUN_TEST(test_refused_sends_are_dropped);
    RUN_TEST(test_meshcore_paces_itself_at_the_cap);
    RUN_TEST(test_real_packets_from_upstream);
    return UNITY_END();
}
