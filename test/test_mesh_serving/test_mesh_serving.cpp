// The mesh serving others (M7 step 1): remote commands both ways and their replay check, telemetry
// asked and answered by each node's permissions, binary and anonymous requests and their answers,
// channel data, control data, and the counts the companion's statistics give (Q422-Q436).
#include <sodium.h>
#include <unity.h>

#include <cstring>
#include <string>
#include <vector>

#include "../mesh_pair.h"
#include "mesh_channels.h"
#include "mesh_node.h"

using namespace roro::mesh;
using namespace pair_test;

void setUp() {}
void tearDown() {}

namespace {

// Upstream's handlers, reached as its dispatch would.
struct Probe : MeshNode {
    using MeshNode::MeshNode;
    std::string command(const ContactInfo& from, uint32_t ts, const char* text) {
        char reply[169 - 5] = {};  // upstream's buffer after its 5-byte header
        ::mesh::Packet pkt;
        pkt.header = 0;
        pkt.path_len = 0;
        onCLICommandRecv(from, &pkt, ts, text, reply);
        return reply;
    }
    void answer(const ContactInfo& from, const uint8_t* data, uint8_t len) { onContactResponse(from, data, len); }
};

// Bob, as a node that answers requests (a repeater, a sensor): a RESPONSE datagram to `to`.
struct Responder : MeshNode {
    using MeshNode::MeshNode;
    bool respond(const PublicKey& to, const std::vector<uint8_t>& data) {
        ContactInfo* c = lookupContactByPubKey(to.data(), PUB_KEY_SIZE);
        if (!c) return false;
        ::mesh::Packet* pkt =
            createDatagram(PAYLOAD_TYPE_RESPONSE, c->id, c->getSharedSecret(self_id), data.data(), data.size());
        if (!pkt) return false;
        ::mesh::Mesh::sendDirect(pkt, nullptr, 0);  // zero hop: Alice is a neighbour
        return true;
    }
};

// As upstream's dispatch hands a sender over: its key (the node's own entry is the list's).
ContactInfo contactOf(const ::mesh::LocalIdentity& id) {
    ContactInfo c{};
    std::memcpy(c.id.pub_key, id.pub_key, 32);
    return c;
}

// A node on the list, from the card.
void put(MeshNode& node, const ::mesh::LocalIdentity& id, const char* name, uint8_t type, uint8_t permissions = 0) {
    NodeRecord r;
    r.key = keyOf(id);
    r.name = name;
    r.type = type;
    r.permissions = permissions;
    node.restore(r);
}

const std::vector<uint8_t> kLpp = {0x01, 0x74, 0x01, 0x8b, 0x01, 0x67, 0x01, 0x9a};  // made up: 3.95 V, 41.0 C

}  // namespace

void test_cli_command_run_and_answered() {  // Q427, Q428
    Pair p;
    p.meet();
    TEST_ASSERT_TRUE(p.b.node.setPermissions(keyOf(p.a.id), kPermCli));
    p.b.events.reply = "v0.36.0";
    Sent sent;
    std::string why;
    TEST_ASSERT_TRUE(p.a.node.sendCli(keyOf(p.b.id), 3, "ver", sent, &why));
    TEST_ASSERT_TRUE(sent.flood);  // no route yet
    TEST_ASSERT_TRUE(sent.timeoutMs > 0);
    TEST_ASSERT_EQUAL_UINT32(0, sent.tag);  // no ACK expected
    p.run();
    TEST_ASSERT_EQUAL_size_t(1, p.b.events.commands.size());
    TEST_ASSERT_EQUAL_STRING("ver", p.b.events.commands[0].text.c_str());
    TEST_ASSERT_EQUAL_STRING("Alice", p.b.events.commands[0].node.name.c_str());
    TEST_ASSERT_EQUAL_HEX8(kPermCli, p.b.events.commands[0].node.permissions);
    TEST_ASSERT_EQUAL_size_t(0, p.b.events.cli.size());  // run, not handed over
    TEST_ASSERT_EQUAL_size_t(1, p.a.events.cli.size());
    TEST_ASSERT_EQUAL_UINT8(1, p.a.events.cli[0].txtType);  // the reply: CLI data
    TEST_ASSERT_EQUAL_STRING("v0.36.0", p.a.events.cli[0].text.c_str());
    TEST_ASSERT_EQUAL_HEX8_ARRAY(p.b.id.pub_key, p.a.events.cli[0].node.data(), 32);
    TEST_ASSERT_EQUAL_size_t(0, p.a.events.direct.size());  // not a message

    // CLI data (txt_type 1), as the app sends a repeater, is never run here: it goes to the Listener.
    TEST_ASSERT_TRUE(p.a.node.sendCli(keyOf(p.b.id), 1, "get name", sent));
    p.run();
    TEST_ASSERT_EQUAL_size_t(1, p.b.events.commands.size());
    TEST_ASSERT_EQUAL_size_t(1, p.b.events.cli.size());
    TEST_ASSERT_EQUAL_UINT8(1, p.b.events.cli[0].txtType);
    TEST_ASSERT_EQUAL_STRING("get name", p.b.events.cli[0].text.c_str());
}

void test_cli_command_without_permission() {  // Q428: no answer, handed over as txt_type 3
    Pair p;
    p.meet();
    TEST_ASSERT_TRUE(p.b.node.setPermissions(keyOf(p.a.id), kPermTelemetry | kPermLocation));  // not 0x10
    p.b.events.reply = "never sent";
    Sent sent;
    TEST_ASSERT_TRUE(p.a.node.sendCli(keyOf(p.b.id), 3, "ver", sent));
    p.run();
    TEST_ASSERT_EQUAL_size_t(0, p.b.events.commands.size());
    TEST_ASSERT_EQUAL_size_t(1, p.b.events.cli.size());
    TEST_ASSERT_EQUAL_UINT8(3, p.b.events.cli[0].txtType);
    TEST_ASSERT_EQUAL_STRING("ver", p.b.events.cli[0].text.c_str());
    TEST_ASSERT_EQUAL_STRING("Alice", p.b.events.cli[0].nodeName.c_str());
    TEST_ASSERT_EQUAL_size_t(0, p.a.events.cli.size());
}

void test_cli_replay_check() {  // Q429
    SodiumRng rng;
    LinkHost host;
    Recorder events;
    Probe node(host, events);
    ::mesh::LocalIdentity me(&rng), alice(&rng), carol(&rng), stranger(&rng);
    node.begin(&me);
    put(node, alice, "Alice", ADV_TYPE_CHAT, kPermCli);
    put(node, carol, "Carol", ADV_TYPE_CHAT, kPermCli);
    events.reply = "ok";
    ContactInfo a = contactOf(alice);
    TEST_ASSERT_EQUAL_STRING("", node.command(contactOf(stranger), 1794320100, "ver").c_str());  // not on the list
    TEST_ASSERT_EQUAL_size_t(0, events.commands.size());
    TEST_ASSERT_EQUAL_STRING("ok", node.command(a, 1794320100, "ver").c_str());
    TEST_ASSERT_EQUAL_STRING("Alice", events.commands[0].node.name.c_str());
    TEST_ASSERT_EQUAL_STRING("", node.command(a, 1794320100, "ver").c_str());  // a retry: nothing
    TEST_ASSERT_EQUAL_STRING("", node.command(a, 1794320099, "ver").c_str());  // older: dropped
    TEST_ASSERT_EQUAL_size_t(1, events.commands.size());
    TEST_ASSERT_EQUAL_STRING("ok", node.command(a, 1794320101, "board").c_str());
    TEST_ASSERT_EQUAL_size_t(2, events.commands.size());
    // Each node has its own last command.
    ContactInfo c = contactOf(carol);
    TEST_ASSERT_EQUAL_STRING("ok", node.command(c, 1794320000, "ver").c_str());
    TEST_ASSERT_EQUAL_size_t(3, events.commands.size());
    TEST_ASSERT_EQUAL_size_t(0, events.cli.size());  // none was handed over as a message

    // No reply: nothing goes back. A long one is cut to what one packet carries, on a character.
    events.reply = "";
    TEST_ASSERT_EQUAL_STRING("", node.command(a, 1794320102, "ver").c_str());
    events.reply = std::string(MeshNode::kMaxCliReply - 1, 'x') + "\xc3\xa9";  // "é" across the limit
    std::string cut = node.command(a, 1794320103, "ver");
    TEST_ASSERT_EQUAL_size_t(MeshNode::kMaxCliReply - 1, cut.size());
}

void test_cli_send_refusals() {
    Pair p;
    Sent sent;
    std::string why;
    TEST_ASSERT_FALSE(p.a.node.sendCli(keyOf(p.b.id), 3, "ver", sent, &why));
    TEST_ASSERT_EQUAL_STRING("not a node in the list", why.c_str());
    p.meet();
    TEST_ASSERT_FALSE(p.a.node.sendCli(keyOf(p.b.id), 0, "ver", sent, &why));
    TEST_ASSERT_EQUAL_STRING("a remote command is CLI data (1) or a CLI command (3)", why.c_str());
    TEST_ASSERT_FALSE(p.a.node.sendCli(keyOf(p.b.id), 2, "ver", sent, &why));
    TEST_ASSERT_FALSE(p.a.node.sendCli(keyOf(p.b.id), 3, "", sent, &why));
    TEST_ASSERT_EQUAL_STRING("nothing to send", why.c_str());
    TEST_ASSERT_FALSE(p.a.node.sendCli(keyOf(p.b.id), 3, std::string(161, 'x'), sent, &why));
    TEST_ASSERT_EQUAL_STRING("too long: 160 bytes at most", why.c_str());
    TEST_ASSERT_EQUAL_UINT32(1, p.a.host.sentCount);  // only its advert went
}

// Upstream's CLI send sets its one timer, which a private message in flight waits on: the message's
// attempts keep their own time.
void test_cli_send_leaves_a_message_in_flight_alone() {
    auto secondAttemptAfter = [](bool cli) {
        Pair p;
        p.meet();
        p.carryBtoA = false;  // no ACK comes back
        uint32_t id = p.a.node.sendDirect(keyOf(p.b.id), "anyone?");
        p.run(1);
        if (cli) {
            p.run(10);
            Sent sent;
            p.a.node.sendCli(keyOf(p.b.id), 3, "ver", sent);
        }
        for (int pass = cli ? 11 : 1; pass < 200; ++pass) {
            int sends = 0;
            for (auto& u : p.a.events.updates)
                if (u.id == id && u.state == SendState::Sent) ++sends;
            if (sends == 2) return pass;
            p.run(1);
        }
        return -1;
    };
    int alone = secondAttemptAfter(false);
    TEST_ASSERT_TRUE(alone > 11);  // the command went while the message waited for its ACK
    TEST_ASSERT_EQUAL_INT(alone, secondAttemptAfter(true));
}

void test_telemetry_by_permission() {  // Q424, Q426
    struct Case {
        uint8_t permissions;
        bool answered;
        uint8_t kinds;
    };
    const Case cases[] = {
        {0, false, 0},
        {kPermLocation, false, 0},  // location is worth nothing without base
        {kPermCli, false, 0},
        {kPermTelemetry, true, kTelemetryBase},
        {kPermTelemetry | kPermLocation, true, kTelemetryBase | kTelemetryLocation},
        {kPermTelemetry | kPermEnvironment, true, kTelemetryBase},  // environment never (Q423)
    };
    for (const Case& c : cases) {
        Pair p;
        p.meet();
        p.b.node.setPermissions(keyOf(p.a.id), c.permissions);
        p.b.events.telemetry = kLpp;
        Sent sent;
        std::string why;
        TEST_ASSERT_TRUE(p.a.node.requestTelemetry(keyOf(p.b.id), sent, &why));
        TEST_ASSERT_NOT_EQUAL(0, sent.tag);
        TEST_ASSERT_TRUE(sent.flood);
        p.run();
        TEST_ASSERT_EQUAL_size_t(c.answered ? 1 : 0, p.b.events.telemetryAsked.size());
        TEST_ASSERT_EQUAL_size_t(c.answered ? 1 : 0, p.a.events.responses.size());
        if (!c.answered) continue;
        TEST_ASSERT_EQUAL_HEX8(c.kinds, p.b.events.telemetryAsked[0].kinds);
        TEST_ASSERT_EQUAL_STRING("Alice", p.b.events.telemetryAsked[0].node.name.c_str());
        const auto& r = p.a.events.responses[0];
        TEST_ASSERT_EQUAL_INT(static_cast<int>(ResponseKind::Telemetry), static_cast<int>(r.kind));
        TEST_ASSERT_EQUAL_UINT32(sent.tag, r.tag);
        TEST_ASSERT_EQUAL_HEX8_ARRAY(p.b.id.pub_key, r.node.data(), 32);
        TEST_ASSERT_EQUAL_size_t(10, r.data.size());  // padded with zeros to the cipher's block, as upstream gives it
        TEST_ASSERT_EQUAL_HEX8_ARRAY(kLpp.data(), r.data.data(), kLpp.size());
        // It came flood: the answer came back in a PATH, which taught Alice the way to Bob.
        Route route;
        TEST_ASSERT_TRUE(p.a.node.route(keyOf(p.b.id), route));
        TEST_ASSERT_EQUAL_HEX8(0, route.len);
    }
}

void test_telemetry_mask_and_no_reading() {  // the request's inverse mask; the device's own "nothing to give"
    Pair p;
    p.meet();
    p.b.node.setPermissions(keyOf(p.a.id), kPermTelemetry | kPermLocation);
    p.b.events.telemetry = kLpp;
    Sent sent;
    const uint8_t baseOnly[] = {0x03, 0xFE, 0, 0, 0, 1, 2, 3, 4};  // as upstream's path discovery asks
    TEST_ASSERT_TRUE(p.a.node.binaryRequest(keyOf(p.b.id), baseOnly, sizeof baseOnly, sent));
    p.run();
    TEST_ASSERT_EQUAL_size_t(1, p.b.events.telemetryAsked.size());
    TEST_ASSERT_EQUAL_HEX8(kTelemetryBase, p.b.events.telemetryAsked[0].kinds);
    TEST_ASSERT_EQUAL_size_t(1, p.a.events.responses.size());
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ResponseKind::Binary), static_cast<int>(p.a.events.responses[0].kind));
    TEST_ASSERT_EQUAL_UINT32(sent.tag, p.a.events.responses[0].tag);

    const uint8_t none[] = {0x03, 0xFF, 0, 0, 0, 1, 2, 3, 4};  // masks out base: no answer
    TEST_ASSERT_TRUE(p.a.node.binaryRequest(keyOf(p.b.id), none, sizeof none, sent));
    p.run();
    TEST_ASSERT_EQUAL_size_t(1, p.b.events.telemetryAsked.size());
    TEST_ASSERT_EQUAL_size_t(1, p.a.events.responses.size());

    p.b.events.telemetry.clear();  // the device has nothing to give: no answer
    TEST_ASSERT_TRUE(p.a.node.requestTelemetry(keyOf(p.b.id), sent));
    p.run();
    TEST_ASSERT_EQUAL_size_t(2, p.b.events.telemetryAsked.size());
    TEST_ASSERT_TRUE(p.b.events.telemetryAsked[1].max >= 19);  // voltage, GPS and temperature fit
    TEST_ASSERT_EQUAL_size_t(1, p.a.events.responses.size());

    const uint8_t status[] = {0x01, 0, 0, 0, 0};  // any other request: no answer (Q432)
    TEST_ASSERT_TRUE(p.a.node.binaryRequest(keyOf(p.b.id), status, sizeof status, sent));
    p.run();
    TEST_ASSERT_EQUAL_size_t(1, p.a.events.responses.size());
}

void test_request_refusals() {
    Pair p;
    Sent sent;
    std::string why;
    const uint8_t req[] = {0x01};
    TEST_ASSERT_FALSE(p.a.node.requestTelemetry(keyOf(p.b.id), sent, &why));
    TEST_ASSERT_EQUAL_STRING("not a node in the list", why.c_str());
    TEST_ASSERT_FALSE(p.a.node.binaryRequest(keyOf(p.b.id), req, 1, sent, &why));
    p.meet();
    TEST_ASSERT_FALSE(p.a.node.binaryRequest(keyOf(p.b.id), req, 0, sent, &why));
    TEST_ASSERT_EQUAL_STRING("nothing to send", why.c_str());
    std::vector<uint8_t> big(MeshNode::kMaxRequest + 1, 1);
    TEST_ASSERT_FALSE(p.a.node.binaryRequest(keyOf(p.b.id), big.data(), big.size(), sent, &why));
    TEST_ASSERT_TRUE(p.a.node.binaryRequest(keyOf(p.b.id), big.data(), MeshNode::kMaxRequest, sent, &why));
    big.assign(MeshNode::kMaxAnonRequest + 1, 1);
    TEST_ASSERT_FALSE(p.a.node.anonRequest(keyOf(p.b.id), big.data(), big.size(), sent, &why));
    TEST_ASSERT_FALSE(p.a.node.anonRequest(keyOf(p.b.id), req, 0, sent, &why));
    TEST_ASSERT_TRUE(p.a.node.anonRequest(keyOf(p.b.id), big.data(), MeshNode::kMaxAnonRequest, sent, &why));
}

void test_responses_matched_or_not() {  // Q426: v1.18.0 hands over what matches nothing too
    SodiumRng rng;
    LinkHost host;
    Recorder events;
    Probe a(host, events);
    ::mesh::LocalIdentity me(&rng), bobId(&rng);
    a.begin(&me);
    put(a, bobId, "Bob", ADV_TYPE_REPEATER);
    Sent sent;
    const uint8_t req[] = {0x06, 0, 0, 0, 0};  // a repeater's neighbours
    TEST_ASSERT_TRUE(a.binaryRequest(keyOf(bobId), req, sizeof req, sent));
    ContactInfo bob = contactOf(bobId);
    uint8_t answer[8];
    std::memcpy(answer, &sent.tag, 4);
    std::memcpy(answer + 4, "\x01\x02\x03\x04", 4);
    a.answer(bob, answer, sizeof answer);
    a.answer(bob, answer, sizeof answer);  // the same again: nothing waits for it now
    const uint8_t stray[] = {9, 9, 9, 9};  // only a tag
    a.answer(bob, stray, sizeof stray);
    auto& r = events.responses;
    TEST_ASSERT_EQUAL_size_t(3, r.size());
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ResponseKind::Binary), static_cast<int>(r[0].kind));
    TEST_ASSERT_EQUAL_UINT32(sent.tag, r[0].tag);
    TEST_ASSERT_EQUAL_size_t(4, r[0].data.size());
    TEST_ASSERT_EQUAL_HEX8(0x01, r[0].data[0]);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ResponseKind::Unmatched), static_cast<int>(r[1].kind));
    TEST_ASSERT_EQUAL_size_t(8, r[1].data.size());  // the whole response, tag included
    TEST_ASSERT_EQUAL_HEX8_ARRAY(answer, r[1].data.data(), 8);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ResponseKind::Unmatched), static_cast<int>(r[2].kind));
    TEST_ASSERT_EQUAL_UINT32(0x09090909, r[2].tag);
    TEST_ASSERT_EQUAL_size_t(4, r[2].data.size());
    TEST_ASSERT_EQUAL_size_t(0, events.logins.size());
}

void test_room_login_answer_is_not_a_response() {  // the login keeps its own answer (M6, Q339)
    SodiumRng rng;
    LinkHost host;
    Recorder events;
    Probe node(host, events);
    ::mesh::LocalIdentity me(&rng), room(&rng);
    node.begin(&me);
    put(node, room, "Room", ADV_TYPE_ROOM);
    TEST_ASSERT_TRUE(node.login(keyOf(room), "secret"));
    ContactInfo from = contactOf(room);
    const uint8_t yes[] = {0x10, 0x20, 0x30, 0x40, 0, 0, 3};
    node.answer(from, yes, sizeof yes);
    TEST_ASSERT_EQUAL_size_t(1, events.logins.size());
    TEST_ASSERT_EQUAL_size_t(0, events.responses.size());
}

// Q434: a node not in the list is asked through upstream's transient slots, and stays off the list.
void test_anonymous_request_to_a_node_not_listed() {
    SodiumRng rng;
    Side a(rng);
    LinkHost bobHost;
    Recorder bobEvents;
    Responder bob(bobHost, bobEvents);
    ::mesh::LocalIdentity bobId(&rng);
    bob.begin(&bobId);
    auto carry = [&](int passes) {
        for (int i = 0; i < passes; ++i) {
            a.host.ms += 100;
            bobHost.ms += 100;
            a.node.loop();
            bob.loop();
            for (auto& pk : a.host.out) bob.receive(pk.data(), pk.size(), -60, 10);
            for (auto& pk : bobHost.out) a.node.receive(pk.data(), pk.size(), -70, 6);
            a.host.out.clear();
            bobHost.out.clear();
        }
    };
    a.node.advertise(false, "Alice");  // Bob hears Alice; Alice never hears Bob
    carry(5);
    a.host.out.clear();

    Sent sent;
    std::string why;
    const uint8_t basic[] = {0x03, 0x00};  // a repeater's "basic", reply path zero hop
    TEST_ASSERT_TRUE(a.node.anonRequest(keyOf(bobId), basic, sizeof basic, sent, &why));
    TEST_ASSERT_FALSE(sent.flood);  // zero hop, to a neighbour
    TEST_ASSERT_NOT_EQUAL(0, sent.tag);
    TEST_ASSERT_TRUE(sent.timeoutMs > 0);
    carry(5);
    NodeRecord n;
    TEST_ASSERT_EQUAL_size_t(0, a.node.nodeCount());
    TEST_ASSERT_TRUE(a.node.nodes().empty());
    TEST_ASSERT_FALSE(a.node.node(keyOf(bobId), n));
    TEST_ASSERT_FALSE(a.node.nodeByPrefix(bobId.pub_key, 6, n));
    for (size_t i = 0; i < a.node.nodeSlots(); ++i) TEST_ASSERT_FALSE(a.node.nodeAt(i, n));

    // Bob answers: through the transient slot, the answer is read and handed over as Anon.
    std::vector<uint8_t> answer(reinterpret_cast<uint8_t*>(&sent.tag), reinterpret_cast<uint8_t*>(&sent.tag) + 4);
    answer.insert(answer.end(), {0x11, 0x22, 0x33, 0x44, 0x00});  // made-up clock, features 0
    TEST_ASSERT_TRUE(bob.respond(keyOf(a.id), answer));
    carry(5);
    TEST_ASSERT_EQUAL_size_t(1, a.events.responses.size());
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ResponseKind::Anon), static_cast<int>(a.events.responses[0].kind));
    TEST_ASSERT_EQUAL_UINT32(sent.tag, a.events.responses[0].tag);
    TEST_ASSERT_EQUAL_size_t(12, a.events.responses[0].data.size());  // 5, and zeros to the cipher's block
    TEST_ASSERT_EQUAL_HEX8_ARRAY(answer.data() + 4, a.events.responses[0].data.data(), 5);
    TEST_ASSERT_EQUAL_HEX8_ARRAY(bobId.pub_key, a.events.responses[0].node.data(), 32);
    TEST_ASSERT_EQUAL_size_t(0, a.events.nodes.size());  // no node event, no path event
    TEST_ASSERT_EQUAL_size_t(0, a.events.paths.size());
    TEST_ASSERT_EQUAL_size_t(0, a.node.nodeCount());

    // Bob's advert puts him on the list as a node new to it.
    bob.advertise(false, "Bob");
    carry(5);
    TEST_ASSERT_EQUAL_size_t(1, a.node.nodeCount());
    TEST_ASSERT_EQUAL_size_t(1, a.events.nodes.size());
    TEST_ASSERT_TRUE(a.node.node(keyOf(bobId), n));
}

void test_anonymous_requests_share_eight_slots() {
    Pair p;
    p.meet();
    Sent sent;
    const uint8_t data[] = {0x02};
    for (int i = 0; i < 12; ++i) {  // more strangers than slots: the oldest slot is taken again
        ::mesh::LocalIdentity stranger(&p.rng);
        TEST_ASSERT_TRUE(p.a.node.anonRequest(keyOf(stranger), data, sizeof data, sent));
        p.run(30);  // gone out, at the airtime cap's pace: upstream holds 4 packets at most
    }
    TEST_ASSERT_EQUAL_size_t(1, p.a.node.nodeCount());  // Bob only
    TEST_ASSERT_EQUAL_size_t(1, p.a.node.nodes().size());
    // A node in the list is asked as itself: by flood while no route is known.
    TEST_ASSERT_TRUE(p.a.node.anonRequest(keyOf(p.b.id), data, sizeof data, sent));
    TEST_ASSERT_TRUE(sent.flood);
}

void test_node_restored_over_its_transient_slot() {
    Pair p;
    Sent sent;
    const uint8_t data[] = {0x02};
    TEST_ASSERT_TRUE(p.a.node.anonRequest(keyOf(p.b.id), data, sizeof data, sent));
    NodeRecord r;
    r.key = keyOf(p.b.id);
    r.name = "Bob";
    r.type = ADV_TYPE_CHAT;
    p.a.node.restore(r);
    NodeRecord back;
    TEST_ASSERT_TRUE(p.a.node.node(keyOf(p.b.id), back));
    TEST_ASSERT_EQUAL_size_t(1, p.a.node.nodeCount());
}

void test_channel_data_both_ways() {  // Q433
    Pair p;
    ChannelSpec tag;
    hashtagChannel("#roro-test", tag);
    p.a.node.setChannels({publicChannel(), tag});
    p.b.node.setChannels({publicChannel(), tag});
    std::string why;
    const uint8_t hi[] = {0x68, 0x69};
    TEST_ASSERT_TRUE(p.a.node.sendChannelData(1, 0xFF, nullptr, 0xFFFF, hi, sizeof hi, &why));
    p.run(5);
    TEST_ASSERT_EQUAL_size_t(1, p.b.events.channelData.size());
    const auto& d = p.b.events.channelData[0];
    TEST_ASSERT_EQUAL_UINT8(1, d.channel);
    TEST_ASSERT_EQUAL_HEX8(0, d.pathLen);  // flood, no hops
    TEST_ASSERT_EQUAL_HEX16(0xFFFF, d.type);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 10, d.snr);
    TEST_ASSERT_EQUAL_size_t(2, d.data.size());
    TEST_ASSERT_EQUAL_HEX8_ARRAY(hi, d.data.data(), 2);
    TEST_ASSERT_EQUAL_size_t(0, p.b.events.channel.size());  // bytes, not a message

    TEST_ASSERT_TRUE(p.a.node.sendChannelData(1, 0, nullptr, 0x0102, hi, sizeof hi, &why));  // direct, zero hop
    p.run(5);
    TEST_ASSERT_EQUAL_size_t(2, p.b.events.channelData.size());
    TEST_ASSERT_EQUAL_HEX8(0xFF, p.b.events.channelData[1].pathLen);  // came direct
    TEST_ASSERT_EQUAL_HEX16(0x0102, p.b.events.channelData[1].type);

    p.b.node.setChannels({publicChannel()});  // a channel Bob doesn't follow: nothing
    TEST_ASSERT_TRUE(p.a.node.sendChannelData(1, 0xFF, nullptr, 0xFFFF, hi, sizeof hi));
    p.run(5);
    TEST_ASSERT_EQUAL_size_t(2, p.b.events.channelData.size());

    TEST_ASSERT_FALSE(p.a.node.sendChannelData(2, 0xFF, nullptr, 0xFFFF, hi, sizeof hi, &why));
    TEST_ASSERT_EQUAL_STRING("no such channel", why.c_str());
    TEST_ASSERT_FALSE(p.a.node.sendChannelData(1, 0xFF, nullptr, 0, hi, sizeof hi, &why));
    TEST_ASSERT_EQUAL_STRING("data type 0 is reserved", why.c_str());
    std::vector<uint8_t> big(MeshNode::kMaxChannelData + 1, 7);
    TEST_ASSERT_FALSE(p.a.node.sendChannelData(1, 0xFF, nullptr, 0xFFFF, big.data(), big.size(), &why));
    TEST_ASSERT_TRUE(p.a.node.sendChannelData(1, 0xFF, nullptr, 0xFFFF, big.data(), MeshNode::kMaxChannelData, &why));
    const uint8_t path[] = {0x5a, 0x7c};
    TEST_ASSERT_FALSE(p.a.node.sendChannelData(1, 0xC2, path, 0xFFFF, hi, sizeof hi, &why));  // 4-byte hashes
    TEST_ASSERT_EQUAL_STRING("not a path", why.c_str());
    TEST_ASSERT_TRUE(p.a.node.sendChannelData(1, 2, path, 0xFFFF, hi, sizeof hi, &why));
}

void test_control_data_both_ways() {  // Q435
    Pair p;
    std::string why;
    const uint8_t discover[] = {0x80, 0x04, 0x11, 0x22, 0x33, 0x44};
    TEST_ASSERT_TRUE(p.a.node.sendControl(discover, sizeof discover, &why));
    p.run(3);
    TEST_ASSERT_EQUAL_size_t(1, p.b.events.control.size());
    TEST_ASSERT_EQUAL_size_t(sizeof discover, p.b.events.control[0].payload.size());
    TEST_ASSERT_EQUAL_HEX8_ARRAY(discover, p.b.events.control[0].payload.data(), sizeof discover);
    TEST_ASSERT_EQUAL_INT16(-60, p.b.events.control[0].rssi);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 10, p.b.events.control[0].snr);
    TEST_ASSERT_EQUAL_size_t(0, p.a.events.control.size());  // the device doesn't answer discovery

    const uint8_t plain[] = {0x10, 0x04};
    TEST_ASSERT_FALSE(p.a.node.sendControl(plain, sizeof plain, &why));
    TEST_ASSERT_EQUAL_STRING("control data starts with bit 7 set", why.c_str());
    TEST_ASSERT_FALSE(p.a.node.sendControl(plain, 0, &why));
}

void test_stats() {  // Q436
    Pair p;
    p.meet();
    Sent sent;
    p.a.node.sendCli(keyOf(p.b.id), 1, "x", sent);  // flood
    p.run(10);
    Stats s = p.a.node.stats();
    TEST_ASSERT_EQUAL_UINT32(2, s.sent);  // its advert, the command
    TEST_ASSERT_EQUAL_UINT32(1, s.sentFlood);
    TEST_ASSERT_EQUAL_UINT32(1, s.sentDirect);  // the zero-hop advert
    TEST_ASSERT_EQUAL_UINT32(1, s.received);  // Bob's advert
    TEST_ASSERT_EQUAL_UINT32(1, s.receivedFlood + s.receivedDirect);
    TEST_ASSERT_TRUE(s.rxAirMs > 0);
    TEST_ASSERT_EQUAL_INT16(-60, s.lastRssi);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 10, s.lastSnr);
    TEST_ASSERT_EQUAL_UINT8(0, s.queued);
}

int main() {
    UNITY_BEGIN();
    TEST_ASSERT_TRUE(sodium_init() >= 0);
    RUN_TEST(test_cli_command_run_and_answered);
    RUN_TEST(test_cli_command_without_permission);
    RUN_TEST(test_cli_replay_check);
    RUN_TEST(test_cli_send_refusals);
    RUN_TEST(test_cli_send_leaves_a_message_in_flight_alone);
    RUN_TEST(test_telemetry_by_permission);
    RUN_TEST(test_telemetry_mask_and_no_reading);
    RUN_TEST(test_request_refusals);
    RUN_TEST(test_responses_matched_or_not);
    RUN_TEST(test_room_login_answer_is_not_a_response);
    RUN_TEST(test_anonymous_request_to_a_node_not_listed);
    RUN_TEST(test_anonymous_requests_share_eight_slots);
    RUN_TEST(test_node_restored_over_its_transient_slot);
    RUN_TEST(test_channel_data_both_ways);
    RUN_TEST(test_control_data_both_ways);
    RUN_TEST(test_stats);
    return UNITY_END();
}
