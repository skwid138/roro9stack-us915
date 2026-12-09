// Administering a repeater (M7 step 2, Q462-Q466, Q478-Q480): the login to any node but a chat node and its
// answer in each form, the favourite an admin login makes, the real-time gate, the status request, trace and
// path discovery, the RX log, and the one password store for rooms and repeaters. The repeater is a fake
// built on upstream's Mesh alone, answering as upstream's simple_repeater does (lib/companion/PROTOCOL.md,
// "For M7 step 2", 2.1-2.4).
#include <sodium.h>
#include <unity.h>

#include <cstring>
#include <string>
#include <vector>

#include "../mesh_pair.h"
#include "mesh_node.h"
#include "mesh_passwords.h"

using namespace roro::mesh;
using namespace pair_test;

void setUp() {}
void tearDown() {}

namespace {

struct RepeaterHost {
    LinkHost host;
};

// A repeater of one client: an access list of one entry, which a login with a password fills (2.1); a wrong
// password, or a timestamp no newer than the last, gets no answer at all (2.2). It answers the status (with
// its RepeaterStats) and telemetry requests of a client it knows, and passes a trace on when its hash is next.
struct FakeRepeater : RepeaterHost, roro::mesh::detail::Parts, ::mesh::Mesh {
    enum class Answer { New, OldOk, Refuse };
    std::string admin = "secret", guest = "";
    Answer answer = Answer::New;

    struct Login {
        uint32_t timestamp;
        std::string password;
        size_t len;  // the plaintext's, padding left out
    };
    std::vector<Login> logins;
    struct Request {
        uint32_t tag;
        std::vector<uint8_t> data;  // after the tag
    };
    std::vector<Request> requests;
    int pathsHeard = 0;  // PATH packets from the client (a reciprocal path)

    bool known = false;
    ::mesh::Identity client;
    uint8_t secret[PUB_KEY_SIZE] = {};
    uint8_t perms = 0;
    uint32_t lastTimestamp = 0, lastRequest = 0;
    uint8_t outPath[MAX_PATH_SIZE] = {};
    uint8_t outPathLen = OUT_PATH_UNKNOWN;

    explicit FakeRepeater(SodiumRng& rng)
        : roro::mesh::detail::Parts(host), ::mesh::Mesh(radio, clock, this->rng, rtc, pool, tables) {
        self_id = ::mesh::LocalIdentity(&rng);
        begin();
    }
    PublicKey key() const { return keyOf(self_id); }
    void receive(const std::vector<uint8_t>& p, float snr) { radio.push(p.data(), p.size(), -70, snr); }
    void pump() {
        do {
            loop();
        } while (radio.pending());
    }

    // As upstream's repeater: a flood is answered in a PATH, so the client learns its way here; a direct one
    // by the path it gave, or by flood.
    void reply(::mesh::Packet* request, const uint8_t* data, size_t len) {
        ::mesh::Packet* pkt = request->isRouteFlood()
                                  ? createPathReturn(client, secret, request->path, request->path_len,
                                                     PAYLOAD_TYPE_RESPONSE, data, len)
                                  : createDatagram(PAYLOAD_TYPE_RESPONSE, client, secret, data, len);
        if (!pkt) return;
        if (request->isRouteFlood() || outPathLen == OUT_PATH_UNKNOWN) sendFlood(pkt);
        else sendDirect(pkt, outPath, outPathLen);
    }

   protected:
    bool allowPacketForward(const ::mesh::Packet* pkt) override { return pkt->getPayloadType() == PAYLOAD_TYPE_TRACE; }
    int searchPeersByHash(const uint8_t* hash) override { return known && client.isHashMatch(hash) ? 1 : 0; }
    void getPeerSharedSecret(uint8_t* dest, int) override { std::memcpy(dest, secret, PUB_KEY_SIZE); }

    void onAnonDataRecv(::mesh::Packet* pkt, const uint8_t* s, const ::mesh::Identity& sender, uint8_t* data,
                        size_t len) override {
        if (pkt->getPayloadType() != PAYLOAD_TYPE_ANON_REQ || len < 4) return;
        uint32_t ts;
        std::memcpy(&ts, data, 4);
        size_t n = strnlen(reinterpret_cast<const char*>(data + 4), len - 4);
        std::string password(reinterpret_cast<const char*>(data + 4), n);
        logins.push_back({ts, password, 4 + n});
        uint8_t role;
        if (password == admin) role = 3;
        else if (password == guest) role = 0;
        else return;  // no answer at all
        if (known && std::memcmp(client.pub_key, sender.pub_key, PUB_KEY_SIZE) == 0 && ts <= lastTimestamp) return;
        known = true;
        client = sender;
        std::memcpy(secret, s, PUB_KEY_SIZE);
        perms = role;
        lastTimestamp = ts;
        if (pkt->isRouteFlood()) outPathLen = OUT_PATH_UNKNOWN;
        uint32_t now = getRTCClock()->getCurrentTime();
        uint8_t r[13] = {};
        std::memcpy(r, &now, 4);
        size_t rlen = 13;
        if (answer == Answer::OldOk) {
            std::memcpy(r + 4, "OK", 2);
            rlen = 6;
        } else if (answer == Answer::Refuse) {
            r[4] = 1;
            rlen = 5;
        } else {
            r[6] = role == 3 ? 1 : 0;
            r[7] = role;
            r[12] = 2;  // FIRMWARE_VER_LEVEL
        }
        reply(pkt, r, rlen);
    }

    void onPeerDataRecv(::mesh::Packet* pkt, uint8_t type, int, const uint8_t*, uint8_t* data, size_t len) override {
        if (type != PAYLOAD_TYPE_REQ || len < 5) return;
        uint32_t tag;
        std::memcpy(&tag, data, 4);
        requests.push_back({tag, std::vector<uint8_t>(data + 4, data + len)});
        if (tag <= lastRequest) return;  // v1.19.0's own replay counter for requests
        lastRequest = tag;
        std::vector<uint8_t> r(data, data + 4);  // the tag, reflected
        if (data[4] == 0x01) {  // RepeaterStats: 3950 mV, an empty queue, -116 dBm noise, then zeros
            const uint8_t stats[8] = {0x6e, 0x0f, 0x00, 0x00, 0x8c, 0xff, 0xb5, 0xff};
            r.insert(r.end(), stats, stats + sizeof stats);
            r.resize(4 + 56, 0);
        } else if (data[4] == 0x03) {
            const uint8_t lpp[] = {0x01, 0x74, 0x01, 0x8b};  // channel 1, 3.95 V
            r.insert(r.end(), lpp, lpp + sizeof lpp);
        } else {
            return;
        }
        reply(pkt, r.data(), r.size());
    }

    bool onPeerPathRecv(::mesh::Packet*, int, const uint8_t*, uint8_t* path, uint8_t path_len, uint8_t, uint8_t*,
                        uint8_t) override {
        ++pathsHeard;
        outPathLen = ::mesh::Packet::copyPath(outPath, path, path_len);
        return false;
    }
};

// This device (Alice) and the repeater, in range of each other; or with another repeater between them
// (`relay`, its hash), which passes floods on and the direct packets addressed through it.
struct Admin {
    SodiumRng rng;
    Side me{rng};
    FakeRepeater rep{rng};
    float snrAtRepeater = 7, snrHere = 7.5;
    uint8_t relay = 0;
    std::vector<std::vector<uint8_t>> fromMe;  // every packet this device sent, as carried

    Admin() {
        NodeRecord r;
        r.key = rep.key();
        r.name = "Rpt";
        r.type = ADV_TYPE_REPEATER;
        me.node.restore(r);
    }
    // A packet through the relay, as a repeater forwards it: a flood with the relay's hash added, a direct
    // one with it taken off; false if the relay doesn't pass it on.
    bool through(std::vector<uint8_t>& p) const {
        if (!relay) return true;
        uint8_t route = p[0] & PH_ROUTE_MASK;
        if (route == ROUTE_TYPE_FLOOD) {
            p.insert(p.begin() + 2 + (p[1] & 63), relay);
            ++p[1];
            return true;
        }
        if (route == ROUTE_TYPE_DIRECT && (p[1] & 63) > 0 && p[2] == relay) {
            p.erase(p.begin() + 2);
            --p[1];
            return true;
        }
        return false;
    }
    void run(int passes = 30) {
        for (int i = 0; i < passes; ++i) {
            me.host.ms += 100;
            rep.host.ms += 100;
            me.node.loop();
            rep.pump();
            for (auto p : me.host.out) {
                fromMe.push_back(p);
                if (through(p)) rep.receive(p, snrAtRepeater);
            }
            for (auto p : rep.host.out)
                if (through(p)) me.node.receive(p.data(), p.size(), -80, snrHere);
            me.host.out.clear();
            rep.host.out.clear();
        }
    }
    bool favourite() {
        NodeRecord n;
        return me.node.node(rep.key(), n) && n.favourite;
    }
};

}  // namespace

void test_admin_login_makes_a_favourite() {  // Q462, Q464, Q466
    Admin t;
    t.rep.host.now = 1794320500;  // the repeater's clock, as its answer gives it
    std::string why;
    TEST_ASSERT_TRUE(t.me.node.login(t.rep.key(), "secret", &why));
    t.run();
    // Upstream's non-room plaintext: the timestamp, then the password, no "since".
    TEST_ASSERT_EQUAL_size_t(1, t.rep.logins.size());
    TEST_ASSERT_EQUAL_STRING("secret", t.rep.logins[0].password.c_str());
    TEST_ASSERT_EQUAL_size_t(4 + 6, t.rep.logins[0].len);
    TEST_ASSERT_EQUAL_UINT32(t.me.host.now, t.rep.logins[0].timestamp);
    auto& l = t.me.events.logins;
    TEST_ASSERT_EQUAL_size_t(1, l.size());
    TEST_ASSERT_TRUE(l[0].ok);
    TEST_ASSERT_TRUE(l[0].admin);
    TEST_ASSERT_EQUAL_UINT8(3, l[0].permissions);
    TEST_ASSERT_EQUAL_UINT32(1794320500, l[0].serverClock);
    TEST_ASSERT_EQUAL_UINT8(2, l[0].firmwareLevel);
    TEST_ASSERT_EQUAL_UINT8(ADV_TYPE_REPEATER, l[0].nodeType);
    TEST_ASSERT_EQUAL_HEX8_ARRAY(t.rep.self_id.pub_key, l[0].key.data(), 32);
    // A favourite, with a node event so that it is saved; told before the login's answer.
    TEST_ASSERT_TRUE(t.favourite());
    TEST_ASSERT_TRUE(t.me.events.nodes.back().favourite);
    // The flood login was answered in a PATH: the way to it is known (zero hop), and it was told ours.
    Route r;
    TEST_ASSERT_TRUE(t.me.node.route(t.rep.key(), r));
    TEST_ASSERT_EQUAL_UINT8(0, r.len);
    TEST_ASSERT_EQUAL_INT(1, t.rep.pathsHeard);

    // Again: already a favourite, no node event for it.
    size_t events = t.me.events.nodes.size();
    t.me.host.now += 5;
    TEST_ASSERT_TRUE(t.me.node.login(t.rep.key(), "secret"));
    t.run();
    TEST_ASSERT_EQUAL_size_t(2, l.size());
    TEST_ASSERT_TRUE(l[1].ok);
    TEST_ASSERT_EQUAL_size_t(events, t.me.events.nodes.size());

    // Unmarked by the owner, it stays so until the next admin login.
    TEST_ASSERT_TRUE(t.me.node.setFavourite(t.rep.key(), false));
    TEST_ASSERT_FALSE(t.favourite());
}

void test_guest_and_old_answers_make_no_favourite() {
    Admin t;
    TEST_ASSERT_TRUE(t.me.node.login(t.rep.key(), ""));  // the guest password, empty by default (2.2)
    t.run();
    auto& l = t.me.events.logins;
    TEST_ASSERT_EQUAL_size_t(1, l.size());
    TEST_ASSERT_TRUE(l[0].ok);
    TEST_ASSERT_FALSE(l[0].admin);
    TEST_ASSERT_EQUAL_UINT8(0, l[0].permissions);
    TEST_ASSERT_EQUAL_UINT8(2, l[0].firmwareLevel);
    TEST_ASSERT_FALSE(t.favourite());

    // An old server's "OK": in, and nothing more known.
    t.rep.answer = FakeRepeater::Answer::OldOk;
    t.me.host.now += 5;
    TEST_ASSERT_TRUE(t.me.node.login(t.rep.key(), "secret"));
    t.run();
    TEST_ASSERT_EQUAL_size_t(2, l.size());
    TEST_ASSERT_TRUE(l[1].ok);
    TEST_ASSERT_FALSE(l[1].admin);
    TEST_ASSERT_EQUAL_UINT8(0, l[1].permissions);
    TEST_ASSERT_EQUAL_UINT32(0, l[1].serverClock);
    TEST_ASSERT_EQUAL_UINT8(0, l[1].firmwareLevel);
    TEST_ASSERT_EQUAL_UINT8(ADV_TYPE_REPEATER, l[1].nodeType);
    TEST_ASSERT_FALSE(t.favourite());
}

void test_login_refused_by_answer() {
    Admin t;
    t.rep.answer = FakeRepeater::Answer::Refuse;
    TEST_ASSERT_TRUE(t.me.node.login(t.rep.key(), "secret"));
    t.run();
    auto& l = t.me.events.logins;
    TEST_ASSERT_EQUAL_size_t(1, l.size());
    TEST_ASSERT_FALSE(l[0].ok);
    TEST_ASSERT_FALSE(t.favourite());
    TEST_ASSERT_EQUAL_size_t(0, t.me.events.responses.size());  // the login's answer, not a response
}

void test_wrong_password_gets_no_answer() {
    Admin t;
    TEST_ASSERT_TRUE(t.me.node.login(t.rep.key(), "guess"));
    t.run();
    TEST_ASSERT_EQUAL_size_t(1, t.rep.logins.size());  // heard, and left unanswered
    TEST_ASSERT_EQUAL_size_t(0, t.me.events.logins.size());
    TEST_ASSERT_EQUAL_size_t(0, t.me.events.responses.size());
    TEST_ASSERT_FALSE(t.favourite());
    // Not in its access list: a status request isn't answered either (2.1).
    Sent sent;
    TEST_ASSERT_TRUE(t.me.node.requestStatus(t.rep.key(), sent));
    t.run();
    TEST_ASSERT_EQUAL_size_t(0, t.rep.requests.size());
    TEST_ASSERT_EQUAL_size_t(0, t.me.events.responses.size());
}

void test_login_refusals_and_real_time() {  // Q462, Q465
    SodiumRng rng;
    LinkHost host;
    Recorder events;
    MeshNode node(host, events);
    ::mesh::LocalIdentity me(&rng), chat(&rng), room(&rng), rpt(&rng), sensor(&rng), stranger(&rng);
    node.begin(&me);
    const std::pair<::mesh::LocalIdentity*, uint8_t> nodes[] = {
        {&chat, ADV_TYPE_CHAT}, {&room, ADV_TYPE_ROOM}, {&rpt, ADV_TYPE_REPEATER}, {&sensor, ADV_TYPE_SENSOR}};
    for (auto& [id, type] : nodes) {
        NodeRecord r;
        r.key = keyOf(*id);
        r.name = "N";
        r.type = type;
        node.restore(r);
    }
    auto flush = [&] {  // what was queued goes out, within the airtime cap, so the pool has packets again
        for (int i = 0; i < 5; ++i) {
            host.ms += 3000;
            node.loop();
        }
    };
    std::string why;
    TEST_ASSERT_FALSE(node.login(keyOf(chat), "pw", &why));
    TEST_ASSERT_EQUAL_STRING("a chat node takes no login", why.c_str());
    TEST_ASSERT_FALSE(node.login(keyOf(stranger), "pw", &why));
    TEST_ASSERT_EQUAL_STRING("not a node heard advertising", why.c_str());
    TEST_ASSERT_TRUE(node.login(keyOf(sensor), "pw", &why));

    // No real time: the device's clock is seconds since start, which a repeater or a sensor would take as a
    // replay. Refused for them; rooms and chat nodes as before.
    host.now = 0;
    Sent sent;
    const uint8_t req[] = {0x07};
    for (const ::mesh::LocalIdentity* id : {&rpt, &sensor}) {
        why.clear();
        TEST_ASSERT_FALSE(node.login(keyOf(*id), "pw", &why));
        TEST_ASSERT_EQUAL_STRING("no real time yet", why.c_str());
        why.clear();
        TEST_ASSERT_FALSE(node.requestStatus(keyOf(*id), sent, &why));
        TEST_ASSERT_EQUAL_STRING("no real time yet", why.c_str());
        why.clear();
        TEST_ASSERT_FALSE(node.requestTelemetry(keyOf(*id), sent, &why));
        TEST_ASSERT_EQUAL_STRING("no real time yet", why.c_str());
        why.clear();
        TEST_ASSERT_FALSE(node.binaryRequest(keyOf(*id), req, sizeof req, sent, &why));
        TEST_ASSERT_EQUAL_STRING("no real time yet", why.c_str());
        why.clear();
        TEST_ASSERT_FALSE(node.sendCli(keyOf(*id), 1, "ver", sent, &why));
        TEST_ASSERT_EQUAL_STRING("no real time yet", why.c_str());
        why.clear();
        TEST_ASSERT_FALSE(node.discoverPath(keyOf(*id), sent, &why));
        TEST_ASSERT_EQUAL_STRING("no real time yet", why.c_str());
    }
    flush();
    TEST_ASSERT_TRUE(node.login(keyOf(room), "pw", &why));
    flush();
    TEST_ASSERT_TRUE(node.requestStatus(keyOf(room), sent, &why));  // a room answers it too
    flush();
    TEST_ASSERT_TRUE(node.sendCli(keyOf(chat), 3, "ver", sent, &why));
    flush();
    TEST_ASSERT_TRUE(node.requestTelemetry(keyOf(chat), sent, &why));
    flush();
    TEST_ASSERT_TRUE(node.anonRequest(keyOf(rpt), req, sizeof req, sent, &why));  // no login, no replay check
    flush();
    const uint8_t hash[] = {rpt.pub_key[0]};
    TEST_ASSERT_TRUE(node.sendTrace(1, 0, 0, hash, sizeof hash, sent, &why));  // no node's clock to check
}

void test_status_request_and_answer() {  // Q478
    Admin t;
    TEST_ASSERT_TRUE(t.me.node.login(t.rep.key(), "secret"));
    t.run();
    Sent sent;
    std::string why;
    TEST_ASSERT_TRUE(t.me.node.requestStatus(t.rep.key(), sent, &why));
    TEST_ASSERT_FALSE(sent.flood);  // the login taught the way
    TEST_ASSERT_TRUE(sent.tag != 0);
    TEST_ASSERT_TRUE(sent.timeoutMs > 0);
    t.run();
    // As upstream's command 27: type 01, 4 reserved bytes, 4 random ones.
    TEST_ASSERT_EQUAL_size_t(1, t.rep.requests.size());
    TEST_ASSERT_EQUAL_UINT32(sent.tag, t.rep.requests[0].tag);
    TEST_ASSERT_TRUE(t.rep.requests[0].data.size() >= 9);
    const uint8_t head[] = {0x01, 0, 0, 0, 0};
    TEST_ASSERT_EQUAL_HEX8_ARRAY(head, t.rep.requests[0].data.data(), sizeof head);
    auto& r = t.me.events.responses;
    TEST_ASSERT_EQUAL_size_t(1, r.size());
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ResponseKind::Status), static_cast<int>(r[0].kind));
    TEST_ASSERT_EQUAL_UINT32(sent.tag, r[0].tag);
    TEST_ASSERT_TRUE(r[0].data.size() >= 56);  // RepeaterStats, zeros after it up to the cipher's block
    const uint8_t stats[] = {0x6e, 0x0f, 0x00, 0x00, 0x8c, 0xff};
    TEST_ASSERT_EQUAL_HEX8_ARRAY(stats, r[0].data.data(), sizeof stats);
}

void test_trace_out_and_back() {  // Q479
    Admin t;
    Sent sent;
    std::string why;
    const uint8_t one[] = {t.rep.self_id.pub_key[0]};
    TEST_ASSERT_TRUE(t.me.node.sendTrace(0x01020304, 0x0a0b0c0d, 0, one, sizeof one, sent, &why));
    TEST_ASSERT_FALSE(sent.flood);
    TEST_ASSERT_EQUAL_HEX32(0x01020304, sent.tag);
    TEST_ASSERT_TRUE(sent.timeoutMs > 0);
    t.run();
    // On air: TRACE, direct, an empty path, then tag, auth, flags and the hashes.
    TEST_ASSERT_EQUAL_size_t(1, t.fromMe.size());
    const uint8_t air[] = {(PAYLOAD_TYPE_TRACE << PH_TYPE_SHIFT) | ROUTE_TYPE_DIRECT, 0, 4, 3, 2, 1, 0x0d, 0x0c,
                           0x0b, 0x0a, 0, t.rep.self_id.pub_key[0]};
    TEST_ASSERT_EQUAL_size_t(sizeof air, t.fromMe[0].size());
    TEST_ASSERT_EQUAL_HEX8_ARRAY(air, t.fromMe[0].data(), sizeof air);
    auto& tr = t.me.events.traces;
    TEST_ASSERT_EQUAL_size_t(1, tr.size());
    TEST_ASSERT_EQUAL_HEX32(0x01020304, tr[0].tag);
    TEST_ASSERT_EQUAL_HEX32(0x0a0b0c0d, tr[0].authCode);
    TEST_ASSERT_EQUAL_UINT8(0, tr[0].flags);
    TEST_ASSERT_EQUAL_UINT8(1, tr[0].hashLen);
    TEST_ASSERT_EQUAL_HEX8(t.rep.self_id.pub_key[0], tr[0].hashes[0]);
    TEST_ASSERT_EQUAL_UINT8(1, tr[0].snrCount);
    TEST_ASSERT_EQUAL_INT8(28, tr[0].snrs[0]);  // 7 dB at the repeater, x4
    TEST_ASSERT_EQUAL_FLOAT(7.5f, tr[0].lastSnr);

    // Two-byte hashes (flags 1).
    t.snrAtRepeater = -3.25f;
    const uint8_t two[] = {t.rep.self_id.pub_key[0], t.rep.self_id.pub_key[1]};
    TEST_ASSERT_TRUE(t.me.node.sendTrace(7, 0, 1, two, sizeof two, sent, &why));
    t.run();
    TEST_ASSERT_EQUAL_size_t(2, tr.size());
    TEST_ASSERT_EQUAL_UINT32(7, tr[1].tag);
    TEST_ASSERT_EQUAL_UINT8(2, tr[1].hashLen);
    TEST_ASSERT_EQUAL_UINT8(1, tr[1].snrCount);
    TEST_ASSERT_EQUAL_INT8(-13, tr[1].snrs[0]);

    // Not the repeater's hash: nobody passes it on, nothing comes back.
    const uint8_t other[] = {static_cast<uint8_t>(t.rep.self_id.pub_key[0] ^ 0xff)};
    TEST_ASSERT_TRUE(t.me.node.sendTrace(8, 0, 0, other, sizeof other, sent));
    t.run();
    TEST_ASSERT_EQUAL_size_t(2, tr.size());

    // Refusals: no hashes, a list not of whole hashes, more than TraceResult can keep when it comes back
    // (64 bytes: 64 hashes of 1 byte, 8 of 8 bytes).
    TEST_ASSERT_FALSE(t.me.node.sendTrace(9, 0, 0, one, 0, sent, &why));
    TEST_ASSERT_EQUAL_STRING("not a list of hashes", why.c_str());
    TEST_ASSERT_FALSE(t.me.node.sendTrace(9, 0, 1, one, 1, sent, &why));
    TEST_ASSERT_EQUAL_STRING("not a list of hashes", why.c_str());
    std::vector<uint8_t> many(72, 1);
    TEST_ASSERT_FALSE(t.me.node.sendTrace(9, 0, 0, many.data(), 65, sent, &why));
    TEST_ASSERT_EQUAL_STRING("too long: 64 bytes of hashes at most", why.c_str());
    TEST_ASSERT_FALSE(t.me.node.sendTrace(9, 0, 3, many.data(), 72, sent, &why));  // 9 hashes of 8 bytes
    TEST_ASSERT_TRUE(t.me.node.sendTrace(9, 0, 3, many.data(), 64, sent, &why));
    TEST_ASSERT_TRUE(t.me.node.sendTrace(10, 0, 0, many.data(), 64, sent, &why));
}

// Another node's trace, heard at its end with more hashes than TraceResult holds (upstream allows 64 of
// 2 bytes): dropped, not cut. One that fits comes through.
void test_long_trace_heard_is_dropped() {
    Admin t;
    auto trace = [&](uint8_t flags, size_t hashLen) {
        std::vector<uint8_t> p = {(PAYLOAD_TYPE_TRACE << PH_TYPE_SHIFT) | ROUTE_TYPE_DIRECT};
        uint8_t hops = static_cast<uint8_t>(hashLen >> flags);
        p.push_back(hops);  // its list used up: one SNR a hash
        p.insert(p.end(), hops, 20);
        const uint8_t head[] = {1, 0, 0, 0, 0, 0, 0, 0, flags};
        p.insert(p.end(), head, head + sizeof head);
        p.insert(p.end(), hashLen, 0x33);
        t.me.node.receive(p.data(), p.size(), -80, 5);
        t.me.node.loop();
    };
    trace(1, 66);  // 33 hashes of 2 bytes
    TEST_ASSERT_EQUAL_size_t(0, t.me.events.traces.size());
    trace(1, 64);
    TEST_ASSERT_EQUAL_size_t(1, t.me.events.traces.size());
    TEST_ASSERT_EQUAL_UINT8(64, t.me.events.traces[0].hashLen);
    TEST_ASSERT_EQUAL_UINT8(32, t.me.events.traces[0].snrCount);
    TEST_ASSERT_EQUAL_INT8(20, t.me.events.traces[0].snrs[31]);
}

void test_path_discovery() {  // Q479
    Admin t;
    t.relay = 0x5c;  // another repeater between them
    TEST_ASSERT_TRUE(t.me.node.login(t.rep.key(), "secret"));
    t.run();
    TEST_ASSERT_EQUAL_size_t(1, t.me.events.logins.size());
    Route r;
    TEST_ASSERT_TRUE(t.me.node.route(t.rep.key(), r));
    TEST_ASSERT_EQUAL_UINT8(1, r.len);
    TEST_ASSERT_TRUE(t.me.node.forgetRoute(t.rep.key()));
    int pathsBefore = t.rep.pathsHeard;
    size_t sentBefore = t.fromMe.size();

    Sent sent;
    std::string why;
    TEST_ASSERT_TRUE(t.me.node.discoverPath(t.rep.key(), sent, &why));
    TEST_ASSERT_TRUE(sent.flood);
    TEST_ASSERT_TRUE(sent.tag != 0);
    t.run();
    // A telemetry request, base only (upstream's inverse mask 0xFE).
    TEST_ASSERT_EQUAL_size_t(1, t.rep.requests.size());
    TEST_ASSERT_EQUAL_HEX8(0x03, t.rep.requests[0].data[0]);
    TEST_ASSERT_EQUAL_HEX8(0xfe, t.rep.requests[0].data[1]);
    auto& d = t.me.events.discovered;
    TEST_ASSERT_EQUAL_size_t(1, d.size());
    TEST_ASSERT_EQUAL_HEX8_ARRAY(t.rep.self_id.pub_key, d[0].node.data(), 32);
    TEST_ASSERT_EQUAL_UINT8(1, d[0].outLen);
    TEST_ASSERT_EQUAL_HEX8(0x5c, d[0].out[0]);
    TEST_ASSERT_EQUAL_UINT8(1, d[0].inLen);
    TEST_ASSERT_EQUAL_HEX8(0x5c, d[0].in[0]);
    // Its telemetry dropped, the route not stored, no path sent back: only the request went out.
    TEST_ASSERT_EQUAL_size_t(0, t.me.events.responses.size());
    TEST_ASSERT_TRUE(t.me.node.route(t.rep.key(), r));
    TEST_ASSERT_EQUAL_UINT8(0xff, r.len);
    TEST_ASSERT_EQUAL_INT(pathsBefore, t.rep.pathsHeard);
    TEST_ASSERT_EQUAL_size_t(sentBefore + 1, t.fromMe.size());

    // An answer to a plain telemetry request, after: a response as before, its PATH stored.
    t.me.host.now += 5;
    TEST_ASSERT_TRUE(t.me.node.requestTelemetry(t.rep.key(), sent));
    t.run();
    TEST_ASSERT_EQUAL_size_t(1, d.size());
    TEST_ASSERT_EQUAL_size_t(1, t.me.events.responses.size());
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ResponseKind::Telemetry), static_cast<int>(t.me.events.responses[0].kind));
    TEST_ASSERT_TRUE(t.me.node.route(t.rep.key(), r));
    TEST_ASSERT_EQUAL_UINT8(1, r.len);

    std::string w;
    PublicKey nobody{{0x42}};
    TEST_ASSERT_FALSE(t.me.node.discoverPath(nobody, sent, &w));
    TEST_ASSERT_EQUAL_STRING("not a node in the list", w.c_str());
}

void test_rx_log() {  // Q480
    Admin t;
    t.me.node.setRawLog(true);
    TEST_ASSERT_TRUE(t.me.node.login(t.rep.key(), ""));
    t.run();
    auto& raw = t.me.events.raw;
    TEST_ASSERT_EQUAL_size_t(1, raw.size());  // the login's answer, as the radio gave it
    TEST_ASSERT_EQUAL_FLOAT(7.5f, raw[0].snr);
    TEST_ASSERT_EQUAL_FLOAT(-80.0f, raw[0].rssi);
    TEST_ASSERT_EQUAL_HEX8(PAYLOAD_TYPE_PATH, (raw[0].bytes[0] >> PH_TYPE_SHIFT) & PH_TYPE_MASK);
    // Every packet, one not for this device and one that doesn't parse included.
    const uint8_t junk[] = {0xff};
    t.me.node.receive(junk, sizeof junk, -90, 1);
    t.me.node.loop();
    TEST_ASSERT_EQUAL_size_t(2, raw.size());
    TEST_ASSERT_EQUAL_HEX8(0xff, raw[1].bytes[0]);
    TEST_ASSERT_EQUAL_size_t(1, raw[1].bytes.size());

    t.me.node.setRawLog(false);
    t.me.host.now += 5;
    TEST_ASSERT_TRUE(t.me.node.login(t.rep.key(), "secret"));
    t.run();
    TEST_ASSERT_EQUAL_size_t(2, t.me.events.logins.size());
    TEST_ASSERT_EQUAL_size_t(2, raw.size());
}

void test_node_passwords_read_an_old_settings_text() {  // Q463: M6's rooms' text, read as it was
    PublicKey room{{0x30, 0x62, 0xd5, 0xca, 1, 2, 3, 4}}, rpt{{0x5a, 0x11}};
    NodePasswords p("3062d5ca01020304\thunter2\n");  // as M6 saved it under "mesh_rooms"
    std::string pw;
    TEST_ASSERT_TRUE(p.find(room, pw));
    TEST_ASSERT_EQUAL_STRING("hunter2", pw.c_str());
    TEST_ASSERT_TRUE(p.set(rpt, "admin-pw"));  // a repeater's beside it
    TEST_ASSERT_EQUAL_STRING("3062d5ca01020304\thunter2\n5a11000000000000\tadmin-pw\n", p.text().c_str());
    // Twelve nodes, rooms and repeaters together.
    for (uint8_t i = 0; i < NodePasswords::kMaxNodes - 2; ++i) TEST_ASSERT_TRUE(p.set(PublicKey{{0xa0, i}}, "pw"));
    TEST_ASSERT_FALSE(p.set(PublicKey{{0xb0}}, "pw"));
    TEST_ASSERT_TRUE(p.set(rpt, "changed"));  // replacing one is no more
}

int main() {
    UNITY_BEGIN();
    TEST_ASSERT_TRUE(sodium_init() >= 0);
    RUN_TEST(test_admin_login_makes_a_favourite);
    RUN_TEST(test_guest_and_old_answers_make_no_favourite);
    RUN_TEST(test_login_refused_by_answer);
    RUN_TEST(test_wrong_password_gets_no_answer);
    RUN_TEST(test_login_refusals_and_real_time);
    RUN_TEST(test_status_request_and_answer);
    RUN_TEST(test_trace_out_and_back);
    RUN_TEST(test_long_trace_heard_is_dropped);
    RUN_TEST(test_path_discovery);
    RUN_TEST(test_rx_log);
    RUN_TEST(test_node_passwords_read_an_old_settings_text);
    return UNITY_END();
}
