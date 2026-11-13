// Two MeshCore nodes talking (M5 step 4): channel messages, private ones with their ACKs and
// retries (Q310, Q311). Each node's packets reach the other through a link the test controls.
#include <sodium.h>
#include <unity.h>

#include <cstring>
#include <string>
#include <vector>

#include "mesh_channels.h"
#include "mesh_node.h"

using namespace roro::mesh;

void setUp() {}
void tearDown() {}

namespace {

struct LinkHost : Host {
    uint32_t ms = 1000, now = 1794320000;
    std::vector<std::vector<uint8_t>> out;  // sent, not yet carried
    uint32_t sentCount = 0;
    uint32_t millis() override { return ms; }
    uint32_t utc() override { return now; }
    void random(uint8_t* o, size_t n) override { randombytes_buf(o, n); }
    bool send(const uint8_t* d, size_t n) override {
        out.emplace_back(d, d + n);
        ++sentCount;
        return true;
    }
    uint32_t airtimeFor(size_t len) override { return 50 + static_cast<uint32_t>(len); }
};

struct Recorder : Listener {
    std::vector<NodeRecord> nodes;
    std::vector<ChannelMessage> channel;
    std::vector<DirectMessage> direct;
    std::vector<SendUpdate> updates;
    void onNode(const NodeRecord& n, bool) override { nodes.push_back(n); }
    void onChannelMessage(const ChannelMessage& m) override { channel.push_back(m); }
    void onDirectMessage(const DirectMessage& m) override { direct.push_back(m); }
    void onSendUpdate(const SendUpdate& u) override { updates.push_back(u); }
    std::vector<std::vector<uint8_t>> paths;
    void onPathUpdated(const uint8_t key[32]) override { paths.emplace_back(key, key + 32); }
    bool last(uint32_t id, SendState s) const {
        for (auto it = updates.rbegin(); it != updates.rend(); ++it)
            if (it->id == id) return it->state == s;
        return false;
    }
};

struct SodiumRng : ::mesh::RNG {
    void random(uint8_t* d, size_t n) override { randombytes_buf(d, n); }
};

struct Side {
    LinkHost host;
    Recorder events;
    MeshNode node{host, events};
    ::mesh::LocalIdentity id;
    explicit Side(SodiumRng& rng) : id(&rng) { node.begin(&id); }
};

struct Pair {
    SodiumRng rng;
    Side a{rng}, b{rng};
    bool carryAtoB = true, carryBtoA = true;
    // Time goes by, 100 ms a pass, packets crossing the link as they are sent.
    void run(int passes = 30) {
        for (int i = 0; i < passes; ++i) {
            a.host.ms += 100;
            b.host.ms += 100;
            a.node.loop();
            b.node.loop();
            for (auto& p : a.host.out)
                if (carryAtoB) b.node.receive(p.data(), p.size(), -60, 10);
            for (auto& p : b.host.out)
                if (carryBtoA) a.node.receive(p.data(), p.size(), -60, 10);
            a.host.out.clear();
            b.host.out.clear();
        }
    }
    void meet() {  // each hears the other's advert
        a.node.advertise(false, "Alice");
        b.node.advertise(false, "Bob");
        run(10);
    }
};

}  // namespace

void test_they_meet() {
    Pair p;
    p.meet();
    TEST_ASSERT_EQUAL_size_t(1, p.a.events.nodes.size());
    TEST_ASSERT_EQUAL_STRING("Bob", p.a.events.nodes[0].name.c_str());
    TEST_ASSERT_EQUAL_STRING("Alice", p.b.events.nodes[0].name.c_str());
}

void test_private_message_delivered_then_direct() {
    Pair p;
    p.meet();
    uint32_t first = p.a.node.sendDirect(p.b.id.pub_key, "hello Bob");
    TEST_ASSERT_NOT_EQUAL(0, first);
    p.run();
    TEST_ASSERT_EQUAL_size_t(1, p.b.events.direct.size());
    TEST_ASSERT_EQUAL_STRING("hello Bob", p.b.events.direct[0].text.c_str());
    TEST_ASSERT_EQUAL_STRING("Alice", p.b.events.direct[0].peerName.c_str());
    TEST_ASSERT_EQUAL_HEX8_ARRAY(p.a.id.pub_key, p.b.events.direct[0].peer, 32);
    TEST_ASSERT_TRUE(p.a.events.last(first, SendState::Delivered));  // Bob's ACK came back

    // The first went flood and Bob answered with the way back: the second goes direct.
    uint32_t sentBefore = p.a.host.sentCount;
    uint32_t second = p.a.node.sendDirect(p.b.id.pub_key, "again");
    p.run();
    TEST_ASSERT_TRUE(p.a.events.last(second, SendState::Delivered));
    TEST_ASSERT_EQUAL_size_t(2, p.b.events.direct.size());
    TEST_ASSERT_EQUAL_UINT32(sentBefore + 1, p.a.host.sentCount);  // one attempt was enough
}

void test_private_message_fails_after_three_attempts() {
    Pair p;
    p.meet();
    p.carryBtoA = false;  // Bob hears it, his ACKs never arrive
    uint32_t id = p.a.node.sendDirect(p.b.id.pub_key, "anyone?");
    p.run(400);  // 40 s: three timeouts
    TEST_ASSERT_TRUE(p.a.events.last(id, SendState::Failed));
    int sends = 0;
    for (auto& u : p.a.events.updates)
        if (u.id == id && u.state == SendState::Sent) ++sends;
    TEST_ASSERT_EQUAL_INT(MeshNode::kAttempts, sends);
    TEST_ASSERT_EQUAL_size_t(1, p.b.events.direct.size());  // the retries are the same message to Bob
    TEST_ASSERT_EQUAL_size_t(0, p.a.node.directQueued());
}

void test_messages_wait_their_turn() {
    Pair p;
    p.meet();
    uint32_t one = p.a.node.sendDirect(p.b.id.pub_key, "one");
    uint32_t two = p.a.node.sendDirect(p.b.id.pub_key, "two");
    TEST_ASSERT_EQUAL_size_t(2, p.a.node.directQueued());
    p.run(60);
    TEST_ASSERT_TRUE(p.a.events.last(one, SendState::Delivered));
    TEST_ASSERT_TRUE(p.a.events.last(two, SendState::Delivered));
    TEST_ASSERT_EQUAL_STRING("one", p.b.events.direct[0].text.c_str());
    TEST_ASSERT_EQUAL_STRING("two", p.b.events.direct[1].text.c_str());
}

void test_refusals() {
    Pair p;
    std::string why;
    TEST_ASSERT_EQUAL_UINT32(0, p.a.node.sendDirect(p.b.id.pub_key, "hi", &why));  // never heard
    TEST_ASSERT_EQUAL_STRING("not a node heard advertising", why.c_str());
    p.meet();
    TEST_ASSERT_EQUAL_UINT32(0, p.a.node.sendDirect(p.b.id.pub_key, std::string(161, 'x'), &why));
    TEST_ASSERT_EQUAL_UINT32(0, p.a.node.sendChannel(5, "Alice", "hi", &why));
    TEST_ASSERT_EQUAL_STRING("no such channel", why.c_str());
}

void test_channel_message_and_its_echo() {
    Pair p;
    ChannelSpec tag;
    hashtagChannel("#roro-test", tag);
    p.a.node.setChannels({publicChannel(), tag});
    p.b.node.setChannels({publicChannel(), tag});
    uint32_t id = p.a.node.sendChannel(1, "Alice", "on the hashtag");
    TEST_ASSERT_NOT_EQUAL(0, id);
    TEST_ASSERT_TRUE(p.a.events.last(id, SendState::Sent));
    p.carryBtoA = false;
    p.run(10);
    TEST_ASSERT_EQUAL_size_t(1, p.b.events.channel.size());
    TEST_ASSERT_EQUAL_STRING("Alice: on the hashtag", p.b.events.channel[0].text.c_str());
    TEST_ASSERT_EQUAL_UINT8(1, p.b.events.channel[0].channel);

    // A repeater passes it on: its copy, one hop longer, comes back to Alice.
    p.a.host.out.clear();
    uint32_t id2 = p.a.node.sendChannel(1, "Alice", "echo me");
    for (int i = 0; i < 5 && p.a.host.out.empty(); ++i) {
        p.a.host.ms += 100;
        p.a.node.loop();
    }
    TEST_ASSERT_EQUAL_size_t(1, p.a.host.out.size());
    std::vector<uint8_t> echo = p.a.host.out[0];
    // flood, path 0 -> one 1-byte hash added by the repeater
    echo.insert(echo.begin() + 2, 0x7e);
    echo[1] = 1;
    p.a.node.receive(echo.data(), echo.size(), -80, 3);
    p.a.host.ms += 100;
    p.a.node.loop();
    TEST_ASSERT_TRUE(p.a.events.last(id2, SendState::Repeated));
    TEST_ASSERT_EQUAL_size_t(0, p.a.events.channel.size());  // its own message isn't read back as news
}

// What the companion app reads and changes (M6): a node's route, whether a message came direct, a
// node forgotten until its next advert (Q326).
void test_routes_learned_forgotten_and_nodes_forgotten() {
    Pair p;
    p.meet();
    Route r;
    TEST_ASSERT_TRUE(p.a.node.route(p.b.id.pub_key, r));
    TEST_ASSERT_EQUAL_HEX8(0xFF, r.len);  // heard, never answered: no route yet
    uint8_t stranger[32] = {1, 2, 3};
    TEST_ASSERT_FALSE(p.a.node.route(stranger, r));

    p.a.node.sendDirect(p.b.id.pub_key, "hello Bob");  // flood; Bob's answer brings the way back
    p.run();
    TEST_ASSERT_FALSE(p.b.events.direct.at(0).direct);
    TEST_ASSERT_TRUE(p.a.node.route(p.b.id.pub_key, r));
    TEST_ASSERT_EQUAL_HEX8(0, r.len);  // zero hops: direct, the two hear each other
    TEST_ASSERT_EQUAL_size_t(1, p.a.events.paths.size());
    TEST_ASSERT_EQUAL_HEX8_ARRAY(p.b.id.pub_key, p.a.events.paths[0].data(), 32);
    p.a.node.sendDirect(p.b.id.pub_key, "again");
    p.run();
    TEST_ASSERT_TRUE(p.b.events.direct.at(1).direct);

    TEST_ASSERT_TRUE(p.a.node.forgetRoute(p.b.id.pub_key));
    TEST_ASSERT_TRUE(p.a.node.route(p.b.id.pub_key, r));
    TEST_ASSERT_EQUAL_HEX8(0xFF, r.len);

    TEST_ASSERT_TRUE(p.a.node.forget(p.b.id.pub_key));
    TEST_ASSERT_TRUE(p.a.node.nodes().empty());
    TEST_ASSERT_FALSE(p.a.node.forget(p.b.id.pub_key));
    TEST_ASSERT_EQUAL_UINT32(0, p.a.node.sendDirect(p.b.id.pub_key, "gone"));
    p.b.host.now += 60;  // its next advert brings it back
    p.b.node.advertise(false, "Bob");
    p.run(10);
    TEST_ASSERT_EQUAL_size_t(1, p.a.node.nodes().size());
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_routes_learned_forgotten_and_nodes_forgotten);
    TEST_ASSERT_TRUE(sodium_init() >= 0);
    RUN_TEST(test_they_meet);
    RUN_TEST(test_private_message_delivered_then_direct);
    RUN_TEST(test_private_message_fails_after_three_attempts);
    RUN_TEST(test_messages_wait_their_turn);
    RUN_TEST(test_refusals);
    RUN_TEST(test_channel_message_and_its_echo);
    return UNITY_END();
}
