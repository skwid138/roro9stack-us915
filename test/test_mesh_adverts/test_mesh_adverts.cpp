// Adverts as bytes, and the raw sends (M7 step 3, Q481, Q490): a node's advert kept in its line on the card as
// received and read back, the newest first; this device's own exported; an advert shared zero hop and imported
// by the node list's rules; raw data out and in; raw packets refused unless they parse; and the path hash mode
// of the floods this device starts.
#include <sodium.h>
#include <unity.h>

#include <helpers/AdvertDataHelpers.h>

#include <algorithm>
#include <cstring>
#include <string>
#include <vector>

#include "../mesh_pair.h"
#include "mesh_log.h"
#include "mesh_node.h"

using namespace roro::mesh;
using namespace pair_test;

void setUp() {}
void tearDown() {}

namespace {

constexpr uint32_t kNow = 1794320000;

// An advert as a node signs it, by `route` (its transport codes 11 22 33 44 when the route has them), `hops`
// 1-byte hashes in its path.
std::vector<uint8_t> advert(const ::mesh::LocalIdentity& id, uint32_t timestamp, const char* name, uint8_t hops = 0,
                            uint8_t route = ROUTE_TYPE_FLOOD, bool location = false) {
    uint8_t app[MAX_ADVERT_DATA_SIZE];
    AdvertDataBuilder b = location ? AdvertDataBuilder(ADV_TYPE_CHAT, name, 50.8466, 4.3528)
                                   : AdvertDataBuilder(ADV_TYPE_CHAT, name);
    uint8_t appLen = b.encodeTo(app);
    std::vector<uint8_t> signed_(id.pub_key, id.pub_key + 32);
    signed_.insert(signed_.end(), reinterpret_cast<uint8_t*>(&timestamp), reinterpret_cast<uint8_t*>(&timestamp) + 4);
    signed_.insert(signed_.end(), app, app + appLen);
    uint8_t sig[64];
    id.sign(sig, signed_.data(), static_cast<int>(signed_.size()));

    std::vector<uint8_t> raw = {static_cast<uint8_t>(PAYLOAD_TYPE_ADVERT << PH_TYPE_SHIFT | route)};
    if (route == ROUTE_TYPE_TRANSPORT_FLOOD || route == ROUTE_TYPE_TRANSPORT_DIRECT)
        raw.insert(raw.end(), {0x11, 0x22, 0x33, 0x44});
    raw.push_back(hops);
    for (uint8_t i = 0; i < hops; ++i) raw.push_back(static_cast<uint8_t>(0xa0 + i));
    raw.insert(raw.end(), id.pub_key, id.pub_key + 32);
    raw.insert(raw.end(), reinterpret_cast<uint8_t*>(&timestamp), reinterpret_cast<uint8_t*>(&timestamp) + 4);
    raw.insert(raw.end(), sig, sig + 64);
    raw.insert(raw.end(), app, app + appLen);
    return raw;
}

NodeRecord record() {
    NodeRecord n;
    for (int i = 0; i < 32; ++i) n.key.bytes[i] = static_cast<uint8_t>(i * 7);
    n.name = "Brussels R1";
    n.type = 2;
    n.advertTimestamp = 1791575000;
    n.heardUtc = 1791575100;
    n.rssi = -97;
    n.snr = -3.25f;
    n.hops = 2;
    n.syncSince = 1794310000;
    return n;
}

size_t tabs(const std::string& line) { return static_cast<size_t>(std::count(line.begin(), line.end(), '\t')); }

// What a node sends while time goes by, 100 ms a pass: MeshCore paces its sends at the airtime cap.
std::vector<std::vector<uint8_t>> sentBy(Side& s, int passes = 60) {
    std::vector<std::vector<uint8_t>> all;
    for (int i = 0; i < passes; ++i) {
        s.host.ms += 100;
        s.node.loop();
        all.insert(all.end(), s.host.out.begin(), s.host.out.end());
        s.host.out.clear();
    }
    return all;
}

uint8_t typeOf(const std::vector<uint8_t>& raw) { return (raw[0] >> PH_TYPE_SHIFT) & PH_TYPE_MASK; }
uint8_t routeOf(const std::vector<uint8_t>& raw) { return raw[0] & PH_ROUTE_MASK; }

}  // namespace

// Q481: the advert as received, in hex before the name; the name stays last, and the field count tells the forms.
void test_node_line_carries_the_advert() {
    NodeRecord n = record();
    std::vector<uint8_t> raw = {0x11, 0x00, 0xde, 0xad, 0xbe, 0xef, 0x0a};
    std::string line = formatNodeLine(n, raw.data(), raw.size());
    TEST_ASSERT_EQUAL_size_t(12, tabs(line));  // 13 fields
    TEST_ASSERT_TRUE(line.find("\t1794310000\t1100deadbeef0a\tBrussels R1") != std::string::npos);
    NodeRecord back;
    std::vector<uint8_t> got = {1};
    TEST_ASSERT_TRUE(parseNodeLine(line, back, &got));
    TEST_ASSERT_EQUAL_size_t(raw.size(), got.size());
    TEST_ASSERT_EQUAL_HEX8_ARRAY(raw.data(), got.data(), raw.size());
    TEST_ASSERT_EQUAL_STRING("Brussels R1", back.name.c_str());
    TEST_ASSERT_EQUAL_UINT32(1794310000, back.syncSince);
    TEST_ASSERT_EQUAL_UINT32(1791575000, back.advertTimestamp);
    TEST_ASSERT_TRUE(n.key == back.key);
    TEST_ASSERT_TRUE(parseNodeLine(line, back));  // read without asking for the advert (the start's read-back)
    TEST_ASSERT_EQUAL_STRING("Brussels R1", back.name.c_str());

    // A line written for anything else has none: the 12-field form, as before.
    line = formatNodeLine(n);
    TEST_ASSERT_EQUAL_size_t(11, tabs(line));
    TEST_ASSERT_EQUAL_STRING(line.c_str(), formatNodeLine(n, raw.data(), 0).c_str());
    TEST_ASSERT_TRUE(parseNodeLine(line, back, &got));
    TEST_ASSERT_TRUE(got.empty());
    TEST_ASSERT_EQUAL_STRING("Brussels R1", back.name.c_str());

    // Lines from before: 12 fields (Q342) and 11 (no "since"), as the card holds them.
    std::string key = n.key.hex();
    got = {1};
    TEST_ASSERT_TRUE(parseNodeLine("1791575100\t" + key + "\t1791575000\t2\t0\t0\t-F\t-97\t-3.2\t2\t1794310000\tOld R1", back, &got));
    TEST_ASSERT_TRUE(got.empty());
    TEST_ASSERT_TRUE(back.favourite);
    TEST_ASSERT_EQUAL_UINT32(1794310000, back.syncSince);
    TEST_ASSERT_EQUAL_STRING("Old R1", back.name.c_str());
    got = {1};
    TEST_ASSERT_TRUE(parseNodeLine("1791575100\t" + key + "\t1791575000\t2\t0\t0\t-\t-97\t-3.2\t2\tOlder R1", back, &got));
    TEST_ASSERT_TRUE(got.empty());
    TEST_ASSERT_EQUAL_UINT32(0, back.syncSince);
    TEST_ASSERT_EQUAL_STRING("Older R1", back.name.c_str());
    // Upper-case hex reads too.
    TEST_ASSERT_TRUE(parseNodeLine("1791575100\t" + key + "\t1791575000\t2\t0\t0\t-\t-97\t-3.2\t2\t0\tDEAD\tUp", back, &got));
    TEST_ASSERT_EQUAL_size_t(2, got.size());
    TEST_ASSERT_EQUAL_HEX8(0xad, got[1]);

    // An advert field that isn't one: the line is refused, as any field that doesn't read.
    const char* bad[] = {"", "abc", "zz", "de ad"};
    for (const char* field : bad) {
        std::string odd = "1791575100\t" + key + "\t1791575000\t2\t0\t0\t-\t-97\t-3.2\t2\t0\t" + field + "\tName";
        TEST_ASSERT_FALSE_MESSAGE(parseNodeLine(odd, back, &got), field);
    }
    std::vector<uint8_t> big(kMaxAdvertBytes + 1, 0x5a);  // longer than any packet
    TEST_ASSERT_FALSE(parseNodeLine(formatNodeLine(n, big.data(), big.size()), back));
    big.pop_back();
    TEST_ASSERT_TRUE(parseNodeLine(formatNodeLine(n, big.data(), big.size()), back, &got));
    TEST_ASSERT_EQUAL_size_t(kMaxAdvertBytes, got.size());
}

// Q481: of a node's lines, the newest advert's bytes win, as mergeNodeLines takes a line; a line without one
// leaves them, and other nodes' lines are no matter.
void test_last_advert_is_the_newest() {
    NodeRecord n = record(), other = record();
    other.key.bytes[0] ^= 0xff;
    std::vector<uint8_t> a = {0x11, 0x00, 0xaa}, b = {0x11, 0x00, 0xbb}, c = {0x11, 0x00, 0xcc},
                         d = {0x11, 0x00, 0xdd}, x = {0x11, 0x00, 0xee};
    LastAdvert last(n.key);
    TEST_ASSERT_TRUE(last.advert().empty());
    last.line(formatNodeLine(n));  // no advert yet
    TEST_ASSERT_TRUE(last.advert().empty());
    n.advertTimestamp = 100;
    last.line(formatNodeLine(n, a.data(), a.size()));
    TEST_ASSERT_EQUAL_HEX8(0xaa, last.advert()[2]);
    other.advertTimestamp = 900;
    last.line(formatNodeLine(other, x.data(), x.size()));  // another node's
    TEST_ASSERT_EQUAL_HEX8(0xaa, last.advert()[2]);
    n.advertTimestamp = 200;
    last.line(formatNodeLine(n, b.data(), b.size()));
    TEST_ASSERT_EQUAL_HEX8(0xbb, last.advert()[2]);
    n.advertTimestamp = 150;  // older, written later (a clock that was ahead)
    last.line(formatNodeLine(n, c.data(), c.size()));
    TEST_ASSERT_EQUAL_HEX8(0xbb, last.advert()[2]);
    n.advertTimestamp = 200;
    n.favourite = true;  // a favourite marked since: its line has no advert
    last.line(formatNodeLine(n));
    TEST_ASSERT_EQUAL_HEX8(0xbb, last.advert()[2]);
    last.line(formatNodeLine(n, d.data(), d.size()));  // the same advert's time: the later line
    TEST_ASSERT_EQUAL_HEX8(0xdd, last.advert()[2]);
    last.line("garbage");
    last.line("");
    std::string cut = formatNodeLine(n, a.data(), a.size());
    last.line(cut.substr(0, cut.size() - 12));  // cut short in its advert: refused
    TEST_ASSERT_EQUAL_size_t(3, last.advert().size());
    TEST_ASSERT_EQUAL_HEX8(0xdd, last.advert()[2]);
    // The node map merges as before; the advert stays on the card only.
    NodeRecord kept = record(), later = record();
    kept.advertTimestamp = 200;
    later.advertTimestamp = 150;
    TEST_ASSERT_EQUAL_UINT32(200, mergeNodeLines(kept, later).advertTimestamp);

    LastAdvert none(other.key);
    none.line(formatNodeLine(n, a.data(), a.size()));
    TEST_ASSERT_TRUE(none.advert().empty());
}

// Q481: what onAdvert hands over is the advert as upstream keeps it to share: its route flood, its path as heard,
// without transport codes. Replays hand nothing over.
void test_advert_captured_as_received() {
    SodiumRng rng;
    Side me(rng);
    ::mesh::LocalIdentity them(&rng);
    std::vector<uint8_t> heard = advert(them, kNow, "Them", 2);
    me.node.receive(heard.data(), heard.size(), -80, 6);
    me.node.loop();
    TEST_ASSERT_EQUAL_size_t(1, me.events.adverts.size());
    TEST_ASSERT_TRUE(me.events.adverts[0].isNew);
    TEST_ASSERT_EQUAL_STRING("Them", me.events.adverts[0].node.name.c_str());
    TEST_ASSERT_EQUAL_size_t(heard.size(), me.events.adverts[0].raw.size());
    TEST_ASSERT_EQUAL_HEX8_ARRAY(heard.data(), me.events.adverts[0].raw.data(), heard.size());
    TEST_ASSERT_EQUAL_size_t(1, me.events.nodes.size());  // onNode too, as before

    // By transport flood: kept as a flood, the codes left out.
    std::vector<uint8_t> scoped = advert(them, kNow + 10, "Them", 1, ROUTE_TYPE_TRANSPORT_FLOOD);
    me.node.receive(scoped.data(), scoped.size(), -80, 6);
    me.node.loop();
    TEST_ASSERT_EQUAL_size_t(2, me.events.adverts.size());
    std::vector<uint8_t> want = scoped;
    want[0] = static_cast<uint8_t>((want[0] & ~PH_ROUTE_MASK) | ROUTE_TYPE_FLOOD);
    want.erase(want.begin() + 1, want.begin() + 5);
    TEST_ASSERT_EQUAL_size_t(want.size(), me.events.adverts[1].raw.size());
    TEST_ASSERT_EQUAL_HEX8_ARRAY(want.data(), me.events.adverts[1].raw.data(), want.size());

    // A replay: nothing.
    me.node.receive(heard.data(), heard.size(), -80, 6);
    me.node.loop();
    TEST_ASSERT_EQUAL_size_t(2, me.events.adverts.size());

    // A neighbour's zero-hop advert (direct): kept as a flood with an empty path, as upstream does.
    Pair p;
    p.meet();
    TEST_ASSERT_FALSE(p.b.events.adverts.empty());
    const std::vector<uint8_t>& got = p.b.events.adverts.back().raw;
    TEST_ASSERT_EQUAL_UINT8(PAYLOAD_TYPE_ADVERT, typeOf(got));
    TEST_ASSERT_EQUAL_UINT8(ROUTE_TYPE_FLOOD, routeOf(got));
    TEST_ASSERT_EQUAL_HEX8(0, got[1]);
    TEST_ASSERT_EQUAL_HEX8_ARRAY(p.a.id.pub_key, got.data() + 2, 32);
}

// Q481: this device's own advert, fresh, signed, flood with an empty path, sent nowhere; another node imports it
// as an advert heard, its position with it, and sends nothing either.
void test_own_advert_exported_and_imported() {
    Pair p;
    std::vector<uint8_t> raw;
    TEST_ASSERT_TRUE(p.a.node.exportSelf("Alice", true, 50.8466, 4.3528, raw));
    TEST_ASSERT_TRUE(raw.size() >= 2 + 32 + 4 + 64);
    TEST_ASSERT_EQUAL_UINT8(PAYLOAD_TYPE_ADVERT, typeOf(raw));
    TEST_ASSERT_EQUAL_UINT8(ROUTE_TYPE_FLOOD, routeOf(raw));
    TEST_ASSERT_EQUAL_HEX8(0, raw[1]);
    TEST_ASSERT_EQUAL_HEX8_ARRAY(p.a.id.pub_key, raw.data() + 2, 32);
    TEST_ASSERT_TRUE(sentBy(p.a).empty());  // nothing on air

    std::vector<uint8_t> plain;  // without a position: shorter, and none on the other side
    TEST_ASSERT_TRUE(p.a.node.exportSelf("Alice", false, 0, 0, plain));
    TEST_ASSERT_TRUE(plain.size() < raw.size());

    p.b.node.receive(raw.data(), raw.size(), -60, 10);  // heard before: a radio copy marks it seen
    p.b.node.loop();
    TEST_ASSERT_EQUAL_size_t(1, p.b.events.adverts.size());
    TEST_ASSERT_TRUE(p.b.node.forget(keyOf(p.a.id)));
    TEST_ASSERT_TRUE(p.b.node.importAdvert(raw.data(), raw.size()));  // taken again: the seen table forgets it
    TEST_ASSERT_EQUAL_size_t(1, p.b.events.adverts.size());  // at the next loop, not now
    std::vector<std::vector<uint8_t>> sent = sentBy(p.b);
    TEST_ASSERT_TRUE(sent.empty());
    TEST_ASSERT_EQUAL_size_t(2, p.b.events.adverts.size());
    NodeRecord n;
    TEST_ASSERT_TRUE(p.b.node.node(keyOf(p.a.id), n));
    TEST_ASSERT_EQUAL_STRING("Alice", n.name.c_str());
    TEST_ASSERT_TRUE(n.hasLocation);
    TEST_ASSERT_INT32_WITHIN(1, 50846600, n.lat);
    TEST_ASSERT_INT32_WITHIN(1, 4352800, n.lon);
    TEST_ASSERT_EQUAL_INT16(0, n.rssi);  // not heard: no signal of its own
    TEST_ASSERT_EQUAL_FLOAT(0, n.snr);
    TEST_ASSERT_EQUAL_HEX8_ARRAY(raw.data(), p.b.events.adverts.back().raw.data(), raw.size());  // on the card as given
}

// Q481, Q326: an import is an advert heard, by the list's rules: a replay or a forgery is taken, then dropped;
// a forgotten node comes back by its next one; anything but an advert is refused, and nothing goes on air.
void test_import_follows_the_list_rules() {
    SodiumRng rng;
    Side me(rng);
    ::mesh::LocalIdentity them(&rng);
    PublicKey key = keyOf(them);
    std::vector<uint8_t> v2 = advert(them, kNow + 200, "Them v2", 3), v1 = advert(them, kNow + 100, "Them v1");
    std::string why;
    TEST_ASSERT_TRUE(me.node.importAdvert(v2.data(), v2.size(), &why));
    me.node.loop();
    NodeRecord n;
    TEST_ASSERT_TRUE(me.node.node(key, n));
    TEST_ASSERT_EQUAL_STRING("Them v2", n.name.c_str());
    TEST_ASSERT_EQUAL_UINT8(3, n.hops);  // its path as given
    TEST_ASSERT_EQUAL_UINT32(1, me.node.counters().verified);

    TEST_ASSERT_TRUE(me.node.importAdvert(v1.data(), v1.size()));  // older: a replay, dropped
    me.node.loop();
    TEST_ASSERT_TRUE(me.node.node(key, n));
    TEST_ASSERT_EQUAL_STRING("Them v2", n.name.c_str());
    TEST_ASSERT_EQUAL_UINT32(1, me.node.counters().replays);

    std::vector<uint8_t> forged = advert(them, kNow + 300, "Them v3");
    forged[2 + 32 + 4 + 10] ^= 0x01;  // a byte of its signature
    TEST_ASSERT_TRUE(me.node.importAdvert(forged.data(), forged.size()));  // taken, as upstream answers OK
    me.node.loop();
    TEST_ASSERT_TRUE(me.node.node(key, n));
    TEST_ASSERT_EQUAL_STRING("Them v2", n.name.c_str());
    TEST_ASSERT_EQUAL_UINT32(1, me.node.counters().forged());

    // A transport direct route: taken as a flood, its codes left out.
    std::vector<uint8_t> v4 = advert(them, kNow + 400, "Them v4", 0, ROUTE_TYPE_TRANSPORT_DIRECT);
    TEST_ASSERT_TRUE(me.node.importAdvert(v4.data(), v4.size()));
    me.node.loop();
    TEST_ASSERT_TRUE(me.node.node(key, n));
    TEST_ASSERT_EQUAL_STRING("Them v4", n.name.c_str());
    TEST_ASSERT_EQUAL_UINT8(ROUTE_TYPE_FLOOD, routeOf(me.events.adverts.back().raw));

    // Forgotten (Q326): back by an advert imported, as by one heard.
    TEST_ASSERT_TRUE(me.node.forget(key));
    TEST_ASSERT_FALSE(me.node.node(key, n));
    TEST_ASSERT_TRUE(me.node.importAdvert(v4.data(), v4.size()));
    me.node.loop();
    TEST_ASSERT_TRUE(me.node.node(key, n));

    // Its own advert: taken, and not a node.
    std::vector<uint8_t> own;
    TEST_ASSERT_TRUE(me.node.exportSelf("Me", false, 0, 0, own));
    size_t nodes = me.node.nodeCount();
    TEST_ASSERT_TRUE(me.node.importAdvert(own.data(), own.size()));
    me.node.loop();
    TEST_ASSERT_EQUAL_size_t(nodes, me.node.nodeCount());

    // Refused: not an advert, too short to be one, nothing.
    const uint8_t rawData[] = {0x3e, 0x00, 0xde, 0xad, 0xbe, 0xef};
    TEST_ASSERT_FALSE(me.node.importAdvert(rawData, sizeof rawData, &why));
    TEST_ASSERT_EQUAL_STRING("not an advert", why.c_str());
    TEST_ASSERT_FALSE(me.node.importAdvert(v2.data(), 2 + 3 + 32 + 4 + 63));
    TEST_ASSERT_FALSE(me.node.importAdvert(v2.data(), 1));
    TEST_ASSERT_FALSE(me.node.importAdvert(nullptr, 0));
    std::vector<uint8_t> badPath = v2;
    badPath[1] = 0xc1;  // 4-byte hashes: reserved
    TEST_ASSERT_FALSE(me.node.importAdvert(badPath.data(), badPath.size()));
    std::vector<uint8_t> v2Header = v2;
    v2Header[0] |= 0x40;  // payload version 2
    TEST_ASSERT_FALSE(me.node.importAdvert(v2Header.data(), v2Header.size()));
    TEST_ASSERT_TRUE(sentBy(me).empty());
}

// Q481: shared, the advert goes zero hop with transport codes {0, 0}, its payload as received; a neighbour takes
// the node from it. Only an advert is shared.
void test_share_goes_zero_hop_nowhere() {
    Pair p;
    ::mesh::LocalIdentity them(&p.rng);
    std::vector<uint8_t> raw = advert(them, kNow, "Them", 3);
    TEST_ASSERT_TRUE(p.a.node.shareAdvert(raw.data(), raw.size()));
    std::vector<std::vector<uint8_t>> sent = sentBy(p.a);
    TEST_ASSERT_EQUAL_size_t(1, sent.size());
    const std::vector<uint8_t>& out = sent[0];
    TEST_ASSERT_EQUAL_UINT8(PAYLOAD_TYPE_ADVERT, typeOf(out));
    TEST_ASSERT_EQUAL_UINT8(ROUTE_TYPE_TRANSPORT_DIRECT, routeOf(out));
    const uint8_t nowhere[5] = {0, 0, 0, 0, 0};  // the codes, then an empty path
    TEST_ASSERT_EQUAL_HEX8_ARRAY(nowhere, out.data() + 1, 5);
    size_t payload = 2 + 3;
    TEST_ASSERT_EQUAL_size_t(raw.size() - payload, out.size() - 6);
    TEST_ASSERT_EQUAL_HEX8_ARRAY(raw.data() + payload, out.data() + 6, raw.size() - payload);

    p.b.node.receive(out.data(), out.size(), -60, 10);
    p.b.node.loop();
    NodeRecord n;
    TEST_ASSERT_TRUE(p.b.node.node(keyOf(them), n));
    TEST_ASSERT_EQUAL_STRING("Them", n.name.c_str());

    std::string why;
    const uint8_t rawData[] = {0x3e, 0x00, 0xde, 0xad, 0xbe, 0xef};
    TEST_ASSERT_FALSE(p.a.node.shareAdvert(rawData, sizeof rawData, &why));
    TEST_ASSERT_EQUAL_STRING("not an advert", why.c_str());
    TEST_ASSERT_FALSE(p.a.node.shareAdvert(raw.data(), 40, &why));
    TEST_ASSERT_FALSE(p.a.node.shareAdvert(nullptr, 0, &why));
    TEST_ASSERT_TRUE(sentBy(p.a).empty());
}

// Q490: raw data goes direct by the path given, its payload as given; heard direct for this device, once.
void test_raw_data_out_and_in() {
    Pair p;
    const uint8_t payload[] = {0x01, 0x02, 0x03, 0x04, 0x05};
    std::string why;
    TEST_ASSERT_TRUE(p.a.node.sendRawData(0, nullptr, payload, sizeof payload, &why));
    std::vector<std::vector<uint8_t>> sent = sentBy(p.a);
    TEST_ASSERT_EQUAL_size_t(1, sent.size());
    const uint8_t want[] = {static_cast<uint8_t>(PAYLOAD_TYPE_RAW_CUSTOM << PH_TYPE_SHIFT | ROUTE_TYPE_DIRECT), 0x00,
                            0x01, 0x02, 0x03, 0x04, 0x05};
    TEST_ASSERT_EQUAL_size_t(sizeof want, sent[0].size());
    TEST_ASSERT_EQUAL_HEX8_ARRAY(want, sent[0].data(), sizeof want);

    p.b.node.receive(sent[0].data(), sent[0].size(), -61, 7.5f);
    p.b.node.loop();
    p.b.node.receive(sent[0].data(), sent[0].size(), -61, 7.5f);  // the same again: seen
    p.b.node.loop();
    TEST_ASSERT_EQUAL_size_t(1, p.b.events.rawData.size());
    TEST_ASSERT_EQUAL_size_t(sizeof payload, p.b.events.rawData[0].payload.size());
    TEST_ASSERT_EQUAL_HEX8_ARRAY(payload, p.b.events.rawData[0].payload.data(), sizeof payload);
    TEST_ASSERT_EQUAL_INT16(-61, p.b.events.rawData[0].rssi);
    TEST_ASSERT_FLOAT_WITHIN(0.3f, 7.5f, p.b.events.rawData[0].snr);

    // By a path of one hop: its bytes follow; the next node isn't the end, so it isn't handed over there.
    const uint8_t hop[] = {0x77};
    TEST_ASSERT_TRUE(p.a.node.sendRawData(1, hop, payload, 4, &why));
    sent = sentBy(p.a);
    TEST_ASSERT_EQUAL_size_t(1, sent.size());
    TEST_ASSERT_EQUAL_HEX8(0x01, sent[0][1]);
    TEST_ASSERT_EQUAL_HEX8(0x77, sent[0][2]);
    p.b.node.receive(sent[0].data(), sent[0].size(), -61, 7.5f);
    p.b.node.loop();
    TEST_ASSERT_EQUAL_size_t(1, p.b.events.rawData.size());

    // 2-byte hashes: two of them, 4 bytes of path.
    const uint8_t twoHops[] = {0x11, 0x22, 0x33, 0x44};
    TEST_ASSERT_TRUE(p.a.node.sendRawData(0x42, twoHops, payload, 4, &why));
    sent = sentBy(p.a);
    TEST_ASSERT_EQUAL_size_t(1, sent.size());
    TEST_ASSERT_EQUAL_size_t(1 + 1 + 4 + 4, sent[0].size());

    // Refused, nothing sent.
    TEST_ASSERT_FALSE(p.a.node.sendRawData(0xFF, nullptr, payload, 4, &why));
    TEST_ASSERT_EQUAL_STRING("raw data goes direct: a flood isn't supported", why.c_str());
    TEST_ASSERT_FALSE(p.a.node.sendRawData(0xC1, hop, payload, 4, &why));
    TEST_ASSERT_EQUAL_STRING("not a path", why.c_str());
    TEST_ASSERT_FALSE(p.a.node.sendRawData(0x7F, hop, payload, 4, &why));  // 63 hashes of 2 bytes: over 64 bytes
    TEST_ASSERT_EQUAL_STRING("not a path", why.c_str());
    TEST_ASSERT_FALSE(p.a.node.sendRawData(1, nullptr, payload, 4, &why));
    TEST_ASSERT_EQUAL_STRING("not a path", why.c_str());
    TEST_ASSERT_FALSE(p.a.node.sendRawData(0, nullptr, payload, 3, &why));
    TEST_ASSERT_EQUAL_STRING("too short: 4 bytes at least", why.c_str());
    std::vector<uint8_t> big(MAX_PACKET_PAYLOAD + 1, 0x5a);
    TEST_ASSERT_FALSE(p.a.node.sendRawData(0, nullptr, big.data(), big.size(), &why));
    TEST_ASSERT_EQUAL_STRING("too long: 184 bytes at most", why.c_str());
    TEST_ASSERT_TRUE(sentBy(p.a).empty());
    TEST_ASSERT_TRUE(p.a.node.sendRawData(0, nullptr, big.data(), MAX_PACKET_PAYLOAD, &why));  // the most
    TEST_ASSERT_EQUAL_size_t(1, sentBy(p.a).size());
}

// Q490: a raw packet goes as it is, only if upstream's parser takes it.
void test_raw_packets_must_parse() {
    SodiumRng rng;
    Side me(rng);
    std::string why;
    const std::vector<uint8_t> ok = {0x3e, 0x00, 0xde, 0xad, 0xbe, 0xef};  // PROTOCOL.md's example
    TEST_ASSERT_TRUE(me.node.sendRawPacket(ok.data(), ok.size(), &why));
    std::vector<std::vector<uint8_t>> sent = sentBy(me);
    TEST_ASSERT_EQUAL_size_t(1, sent.size());
    TEST_ASSERT_EQUAL_size_t(ok.size(), sent[0].size());
    TEST_ASSERT_EQUAL_HEX8_ARRAY(ok.data(), sent[0].data(), ok.size());
    const std::vector<uint8_t> scoped = {0x3c, 0x01, 0x02, 0x03, 0x04, 0x00, 0xab};  // transport flood, its codes
    TEST_ASSERT_TRUE(me.node.sendRawPacket(scoped.data(), scoped.size(), &why));
    sent = sentBy(me);
    TEST_ASSERT_EQUAL_size_t(1, sent.size());
    TEST_ASSERT_EQUAL_HEX8_ARRAY(scoped.data(), sent[0].data(), scoped.size());

    struct Case {
        std::vector<uint8_t> raw;
        const char* why;
    };
    std::vector<uint8_t> fat = {0x3e, 0x00};
    fat.resize(2 + MAX_PACKET_PAYLOAD + 1, 0x5a);
    std::vector<uint8_t> huge(MAX_TRANS_UNIT + 1, 0x00);
    huge[0] = 0x3e;
    const Case refused[] = {
        {{0x3e}, "too short to be a packet"},
        {{0x3c, 0x00, 0x00}, "too short to be a packet"},  // transport codes cut
        {{0x7e, 0x00, 0xde, 0xad}, "not a packet that parses"},  // payload version 2
        {{0x3e, 0xc1, 0x01, 0x02, 0x03, 0x04}, "not a packet that parses"},  // path mode 3
        {{0x3e, 0x05, 0x01, 0x02}, "not a packet that parses"},  // a path longer than the packet
        {fat, "not a packet that parses"},  // a payload over 184
        {huge, "too long: 255 bytes at most"},
    };
    for (const Case& c : refused) {
        why.clear();
        TEST_ASSERT_FALSE(me.node.sendRawPacket(c.raw.data(), c.raw.size(), &why));
        TEST_ASSERT_EQUAL_STRING(c.why, why.c_str());
    }
    TEST_ASSERT_FALSE(me.node.sendRawPacket(nullptr, 0, &why));
    TEST_ASSERT_TRUE(sentBy(me).empty());
}

// Q490: every flood this device starts asks for (mode + 1)-byte hashes: channel messages, its flood advert, a
// private message without a route; a zero-hop advert has no path. The other side still reads them.
void test_path_hash_mode_on_every_flood() {
    Pair p;
    p.meet();
    TEST_ASSERT_EQUAL_UINT8(0, p.a.node.pathHashMode());
    auto first = [](const std::vector<std::vector<uint8_t>>& sent, uint8_t type) -> std::vector<uint8_t> {
        for (const auto& s : sent)
            if (typeOf(s) == type) return s;
        return {};
    };
    std::vector<std::vector<uint8_t>> sent;

    TEST_ASSERT_NOT_EQUAL(0, p.a.node.sendChannel(0, "Alice", "default"));
    sent = sentBy(p.a);
    std::vector<uint8_t> s = first(sent, PAYLOAD_TYPE_GRP_TXT);
    TEST_ASSERT_FALSE(s.empty());
    TEST_ASSERT_EQUAL_HEX8(0x00, s[1]);

    const uint8_t want[3] = {0x00, 0x40, 0x80};
    for (uint8_t mode = 0; mode <= 2; ++mode) {
        p.a.node.setPathHashMode(mode);
        TEST_ASSERT_EQUAL_UINT8(mode, p.a.node.pathHashMode());
        TEST_ASSERT_NOT_EQUAL(0, p.a.node.sendChannel(0, "Alice", "hello " + std::to_string(mode)));
        sent = sentBy(p.a);
        s = first(sent, PAYLOAD_TYPE_GRP_TXT);
        TEST_ASSERT_FALSE(s.empty());
        TEST_ASSERT_EQUAL_UINT8(ROUTE_TYPE_FLOOD, routeOf(s));
        TEST_ASSERT_EQUAL_HEX8(want[mode], s[1]);
        size_t before = p.b.events.channel.size();
        p.b.node.receive(s.data(), s.size(), -60, 10);
        p.b.node.loop();
        TEST_ASSERT_EQUAL_size_t(before + 1, p.b.events.channel.size());
        TEST_ASSERT_EQUAL_STRING(("Alice: hello " + std::to_string(mode)).c_str(), p.b.events.channel.back().text.c_str());

        TEST_ASSERT_TRUE(p.a.node.advertise(true, "Alice"));
        s = first(sentBy(p.a), PAYLOAD_TYPE_ADVERT);
        TEST_ASSERT_FALSE(s.empty());
        TEST_ASSERT_EQUAL_HEX8(want[mode], s[1]);
    }

    // A private message with no route known goes by flood, through upstream's own call (sendFloodScoped).
    p.a.node.setPathHashMode(1);
    TEST_ASSERT_TRUE(p.a.node.forgetRoute(keyOf(p.b.id)));
    TEST_ASSERT_NOT_EQUAL(0, p.a.node.sendDirect(keyOf(p.b.id), "by flood"));
    s = first(sentBy(p.a), PAYLOAD_TYPE_TXT_MSG);
    TEST_ASSERT_FALSE(s.empty());
    TEST_ASSERT_EQUAL_UINT8(ROUTE_TYPE_FLOOD, routeOf(s));
    TEST_ASSERT_EQUAL_HEX8(0x40, s[1]);

    TEST_ASSERT_TRUE(p.a.node.advertise(false, "Alice"));  // zero hop: no path to ask for
    s = first(sentBy(p.a), PAYLOAD_TYPE_ADVERT);
    TEST_ASSERT_FALSE(s.empty());
    TEST_ASSERT_EQUAL_HEX8(0x00, s[1]);

    p.a.node.setPathHashMode(3);  // not a mode: upstream's default
    TEST_ASSERT_EQUAL_UINT8(0, p.a.node.pathHashMode());
}

int main() {
    UNITY_BEGIN();
    TEST_ASSERT_TRUE(sodium_init() >= 0);
    RUN_TEST(test_node_line_carries_the_advert);
    RUN_TEST(test_last_advert_is_the_newest);
    RUN_TEST(test_advert_captured_as_received);
    RUN_TEST(test_own_advert_exported_and_imported);
    RUN_TEST(test_import_follows_the_list_rules);
    RUN_TEST(test_share_goes_zero_hop_nowhere);
    RUN_TEST(test_raw_data_out_and_in);
    RUN_TEST(test_raw_packets_must_parse);
    RUN_TEST(test_path_hash_mode_on_every_flood);
    return UNITY_END();
}
