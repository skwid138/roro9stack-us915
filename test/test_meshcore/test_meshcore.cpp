#include <unity.h>

#include <cstring>
#include <string>
#include <vector>

#include "aes128.h"
#include "meshcore_channel.h"
#include "meshcore_key.h"
#include "meshcore_packet.h"
#include "packet_view.h"
#include "scan_presets.h"

using namespace roro;
using namespace roro::meshcore;

void setUp() {}
void tearDown() {}

// A flood advert relayed by two repeaters (1-byte hashes), from a repeater that says where it is.
static std::vector<uint8_t> advert(const char* name, bool location = true, uint8_t pathByte = 2) {
    std::vector<uint8_t> v = {static_cast<uint8_t>(0x04 << 2 | 0x01), pathByte};
    for (int i = 0; i < (pathByte & 0x3F) * ((pathByte >> 6) + 1); ++i) v.push_back(static_cast<uint8_t>(0xa3 + i));
    for (int i = 0; i < 32; ++i) v.push_back(static_cast<uint8_t>(0xc0 + i));  // key
    v.insert(v.end(), {0x00, 0x5e, 0xd0, 0x68});                              // timestamp
    v.insert(v.end(), 64, 0x55);                                               // signature
    v.push_back(static_cast<uint8_t>(0x80 | (location ? 0x10 : 0) | 0x02));   // named, repeater
    if (location) {
        int32_t lat = 50860320, lon = 4300480;
        for (int i = 0; i < 4; ++i) v.push_back(static_cast<uint8_t>(lat >> (8 * i)));
        for (int i = 0; i < 4; ++i) v.push_back(static_cast<uint8_t>(lon >> (8 * i)));
    }
    v.insert(v.end(), name, name + std::strlen(name));
    return v;
}

void test_header_route_type_and_path() {
    auto v = advert("Brussels-R1");
    Packet p;
    TEST_ASSERT_TRUE(parsePacket(v.data(), v.size(), p));
    TEST_ASSERT_TRUE(p.route == Route::Flood);
    TEST_ASSERT_TRUE(p.type == Payload::Advert);
    TEST_ASSERT_FALSE(p.hasTransport);
    TEST_ASSERT_EQUAL(2, p.hops);
    TEST_ASSERT_EQUAL(1, p.hashSize);
    TEST_ASSERT_EQUAL_HEX8(0xa3, p.path[0]);
    TEST_ASSERT_EQUAL_HEX8(0xc0, p.payload[0]);
}

void test_transport_codes_and_wider_hashes() {
    // Direct in a region, a text message, two hops of 2 bytes each.
    const uint8_t v[] = {0x02 << 2 | 0x03, 0x2b, 0x1a, 0x00, 0x00, 0x40 | 2, 0x11, 0x22, 0x33, 0x44, 0x7f, 0xa3, 0xde, 0xad, 1, 2, 3};
    Packet p;
    TEST_ASSERT_TRUE(parsePacket(v, sizeof v, p));
    TEST_ASSERT_TRUE(p.route == Route::TransportDirect);
    TEST_ASSERT_TRUE(p.hasTransport);
    TEST_ASSERT_EQUAL_HEX16(0x1a2b, p.transport[0]);
    TEST_ASSERT_EQUAL(2, p.hops);
    TEST_ASSERT_EQUAL(2, p.hashSize);
    TEST_ASSERT_EQUAL_size_t(7, p.payloadLen);
    TEST_ASSERT_EQUAL_HEX8(0x7f, p.payload[0]);
    TEST_ASSERT_TRUE(p.addressed());
}

void test_what_is_not_a_meshcore_packet() {
    Packet p;
    const uint8_t version[] = {0x40 | 0x05, 0x00, 1, 2};      // a version that doesn't exist yet
    const uint8_t reserved[] = {0x0c << 2 | 0x01, 0x00, 1, 2}; // a reserved type
    const uint8_t longPath[] = {0x05, 0x09, 1, 2, 3};          // nine hops, three bytes left
    const uint8_t badHash[] = {0x05, 0xc1, 1, 2, 3, 4};        // 4-byte hashes aren't defined
    TEST_ASSERT_FALSE(parsePacket(version, sizeof version, p));
    TEST_ASSERT_FALSE(parsePacket(reserved, sizeof reserved, p));
    TEST_ASSERT_FALSE(parsePacket(longPath, sizeof longPath, p));
    TEST_ASSERT_FALSE(parsePacket(badHash, sizeof badHash, p));
    TEST_ASSERT_FALSE(parsePacket(version, 1, p));
}

void test_advert() {
    auto v = advert("Brussels-R1");
    Packet p;
    Advert a;
    TEST_ASSERT_TRUE(parsePacket(v.data(), v.size(), p));
    TEST_ASSERT_TRUE(parseAdvert(p, a));
    TEST_ASSERT_EQUAL_STRING("Brussels-R1", a.name.c_str());
    TEST_ASSERT_EQUAL(2, a.kind);
    TEST_ASSERT_TRUE(a.hasLocation);
    TEST_ASSERT_EQUAL_INT32(50860320, a.latE6);
    TEST_ASSERT_EQUAL_INT32(4300480, a.lonE6);
    TEST_ASSERT_EQUAL_HEX32(0x68d05e00, a.timestamp);
    TEST_ASSERT_EQUAL_HEX8(0xc0, a.key[0]);

    auto plain = advert("n", false, 0);
    TEST_ASSERT_TRUE(parsePacket(plain.data(), plain.size(), p));
    TEST_ASSERT_TRUE(parseAdvert(p, a));
    TEST_ASSERT_FALSE(a.hasLocation);
    TEST_ASSERT_EQUAL_STRING("n", a.name.c_str());

    v.resize(60);  // cut short: still a packet, not an advert that can be read
    TEST_ASSERT_TRUE(parsePacket(v.data(), v.size(), p));
    TEST_ASSERT_FALSE(parseAdvert(p, a));
}

void test_rows() {
    auto v = advert("Brussels-R1");
    lora::PacketSummary s{v.data(), v.size(), -97.4f, 6.25f, true, lora::Protocol::MeshCore};
    TEST_ASSERT_EQUAL_STRING("21:45:07 -97 6.2 adv Brussels-R1 2h", lora::row(s, "21:45:07").c_str());
    auto longName = advert("A repeater with a very long name");
    lora::PacketSummary l{longName.data(), longName.size(), -117.0f, -12.25f, true, lora::Protocol::MeshCore};
    TEST_ASSERT_TRUE(lora::row(l, "21:45:07").size() <= 38);

    const uint8_t text[] = {0x02 << 2 | 0x02, 0x00, 0x7f, 0xa3, 0xde, 0xad, 1, 2, 3};
    lora::PacketSummary t{text, sizeof text, -80.0f, 9.0f, true, lora::Protocol::MeshCore};
    TEST_ASSERT_EQUAL_STRING("21:45:07 -80 9.0 txt a3>7f", lora::row(t, "21:45:07").c_str());

    const uint8_t group[] = {0x05 << 2 | 0x01, 0x01, 0x42, 0x11, 0xbe, 0xef, 1, 2, 3, 4};
    lora::PacketSummary g{group, sizeof group, -80.0f, 9.0f, true, lora::Protocol::MeshCore};
    TEST_ASSERT_EQUAL_STRING("21:45:07 -80 9.0 chan #11 1h", lora::row(g, "21:45:07").c_str());

    // Not MeshCore after all (sync word 0x12 is anyone's): the bytes are counted, no more.
    const uint8_t other[] = {0xff, 0x00, 1, 2};
    lora::PacketSummary o{other, sizeof other, -80.0f, 9.0f, true, lora::Protocol::MeshCore};
    TEST_ASSERT_EQUAL_STRING("21:45:07 -80 9.0 4 B", lora::row(o, "21:45:07").c_str());
}

void test_detail_lines() {
    auto v = advert("Brussels-R1");
    auto lines = lora::headerLines(v.data(), v.size(), lora::Protocol::MeshCore);
    TEST_ASSERT_EQUAL_size_t(5, lines.size());
    TEST_ASSERT_EQUAL_STRING("MeshCore advert, flood", lines[0].c_str());
    TEST_ASSERT_EQUAL_STRING("Through a3 a4", lines[1].c_str());
    TEST_ASSERT_EQUAL_STRING("Repeater Brussels-R1", lines[2].c_str());
    TEST_ASSERT_EQUAL_STRING("Key c0c1c2c3c4c5c6c7...", lines[3].c_str());
    TEST_ASSERT_EQUAL_STRING("At 50.86032, 4.30048", lines[4].c_str());

    const uint8_t group[] = {0x05 << 2 | 0x01, 0x00, 0x11, 0xbe, 0xef, 1, 2, 3, 4};
    lines = lora::headerLines(group, sizeof group, lora::Protocol::MeshCore);
    TEST_ASSERT_EQUAL_size_t(3, lines.size());
    TEST_ASSERT_EQUAL_STRING("MeshCore channel message, flood", lines[0].c_str());
    TEST_ASSERT_EQUAL_STRING("Heard first hand: no repeater yet", lines[1].c_str());
    TEST_ASSERT_EQUAL_STRING("Channel 0x11 (public?), 4 B encrypted", lines[2].c_str());

    const uint8_t text[] = {0x02 << 2 | 0x02, 0x01, 0x42, 0x7f, 0xa3, 0xde, 0xad, 1, 2, 3};
    lines = lora::headerLines(text, sizeof text, lora::Protocol::MeshCore);
    TEST_ASSERT_EQUAL_STRING("MeshCore text message, direct", lines[0].c_str());
    TEST_ASSERT_EQUAL_STRING("Route 42", lines[1].c_str());
    TEST_ASSERT_EQUAL_STRING("From ..a3 to ..7f, 3 B encrypted", lines[2].c_str());

    for (auto& l : lines) TEST_ASSERT_TRUE(l.size() <= 38);
    TEST_ASSERT_EQUAL_size_t(0, lora::headerLines(text, sizeof text, lora::Protocol::None).size());
}

// As received near Brussels on 2026-10-09: a search for repeaters, and one answering.
void test_discover_as_heard() {
    const uint8_t ask[] = {0x2e, 0x00, 0x80, 0x04, 0xbb, 0xdd, 0x5f, 0x5a, 0x00, 0x00, 0x00, 0x00};
    const uint8_t answer[] = {0x2e, 0x00, 0x92, 0x2d, 0xbb, 0xdd, 0x5f, 0x5a, 0x18, 0xa6, 0x3f, 0xae, 0xf4, 0x01, 0x9b, 0xee,
                              0xd0, 0x4f, 0xfd, 0xd3, 0xd1, 0x72, 0x65, 0xba, 0x4b, 0x9e, 0xeb, 0xd0, 0xdf, 0xb0, 0xb2, 0xc4,
                              0x94, 0xec, 0x50, 0x5b, 0x03, 0x20, 0x59, 0x9d};
    Packet p;
    Discover d;
    TEST_ASSERT_TRUE(parsePacket(ask, sizeof ask, p));
    TEST_ASSERT_TRUE(p.route == Route::Direct);
    TEST_ASSERT_TRUE(p.type == Payload::Control);
    TEST_ASSERT_TRUE(parseDiscover(p, d));
    TEST_ASSERT_FALSE(d.response);
    TEST_ASSERT_EQUAL_HEX8(0x04, d.kinds);
    TEST_ASSERT_EQUAL_HEX32(0x5a5fddbb, d.tag);
    TEST_ASSERT_TRUE(parsePacket(answer, sizeof answer, p));
    TEST_ASSERT_TRUE(parseDiscover(p, d));
    TEST_ASSERT_TRUE(d.response);
    TEST_ASSERT_EQUAL(2, d.kind);
    TEST_ASSERT_EQUAL_FLOAT(11.25f, d.snr);
    TEST_ASSERT_EQUAL_HEX32(0x5a5fddbb, d.tag);
    TEST_ASSERT_EQUAL_size_t(32, d.idLen);

    lora::PacketSummary a{ask, sizeof ask, -107.0f, -7.0f, true, lora::Protocol::MeshCore};
    TEST_ASSERT_EQUAL_STRING("20:44:01 -107 -7.0 who's there?", lora::row(a, "20:44:01").c_str());
    lora::PacketSummary r{answer, sizeof answer, -96.0f, 3.0f, true, lora::Protocol::MeshCore};
    TEST_ASSERT_EQUAL_STRING("20:44:02 -96 3.0 here 18a6", lora::row(r, "20:44:02").c_str());

    auto lines = lora::headerLines(ask, sizeof ask, lora::Protocol::MeshCore);
    TEST_ASSERT_EQUAL_size_t(4, lines.size());
    TEST_ASSERT_EQUAL_STRING("MeshCore control, direct", lines[0].c_str());
    TEST_ASSERT_EQUAL_STRING("No route in it: to a neighbour", lines[1].c_str());
    TEST_ASSERT_EQUAL_STRING("A search for nodes nearby", lines[2].c_str());
    TEST_ASSERT_EQUAL_STRING("Wanted: Repeater", lines[3].c_str());
    lines = lora::headerLines(answer, sizeof answer, lora::Protocol::MeshCore);
    TEST_ASSERT_EQUAL_size_t(5, lines.size());
    TEST_ASSERT_EQUAL_STRING("Repeater answering a search", lines[2].c_str());
    TEST_ASSERT_EQUAL_STRING("Key 18a63faef4019bee...", lines[3].c_str());
    TEST_ASSERT_EQUAL_STRING("It heard the search at 11.2 dB SNR", lines[4].c_str());
}

void test_aes128_decrypts_the_standard_block() {  // FIPS 197, appendix C.1
    uint8_t key[16], in[16] = {0x69, 0xc4, 0xe0, 0xd8, 0x6a, 0x7b, 0x04, 0x30, 0xd8, 0xcd, 0xb7, 0x80, 0x70, 0xb4, 0xc5, 0x5a}, out[16];
    for (int i = 0; i < 16; ++i) key[i] = static_cast<uint8_t>(i);
    Aes128(key).decryptBlock(in, out);
    for (int i = 0; i < 16; ++i) TEST_ASSERT_EQUAL_HEX8(i * 0x11, out[i]);
}

void test_aes128_encrypts_the_standard_block() {  // FIPS 197, appendix C.1
    const uint8_t want[16] = {0x69, 0xc4, 0xe0, 0xd8, 0x6a, 0x7b, 0x04, 0x30, 0xd8, 0xcd, 0xb7, 0x80, 0x70, 0xb4, 0xc5, 0x5a};
    uint8_t key[16], in[16], out[16];
    for (int i = 0; i < 16; ++i) {
        key[i] = static_cast<uint8_t>(i);
        in[i] = static_cast<uint8_t>(i * 0x11);
    }
    Aes128 aes;
    aes.setKey(key);
    aes.encryptBlock(in, out);
    TEST_ASSERT_EQUAL_HEX8_ARRAY(want, out, 16);
}

// Messages on the public channel, relayed twice, encrypted and signed with openssl:
// "Alice: hello from Brussels" and "Zo\xc3\xa9: \xc3\xa7a va ?", both sent at 1791575000.
static const uint8_t kHello[] = {0x15, 0x02, 0xa3, 0x7f, 0x11, 0x20, 0x14, 0x90, 0xb7, 0xe1, 0x1d, 0x46, 0x5f,
                                 0x3f, 0xac, 0x4f, 0x98, 0xa8, 0xc6, 0x07, 0x79, 0x4c, 0x96, 0x19, 0x5e, 0x54,
                                 0x60, 0x67, 0x2b, 0x2e, 0xec, 0x0e, 0xe4, 0x6a, 0xbc, 0x8b, 0x51, 0x38, 0xfd};
static const uint8_t kAccents[] = {0x15, 0x02, 0xa3, 0x7f, 0x11, 0x19, 0xdd, 0x85, 0x58, 0xc5, 0x73, 0x2d, 0x55,
                                   0x4d, 0xf4, 0xfd, 0x02, 0x47, 0xdc, 0xfa, 0xa2, 0xce, 0x3b, 0xcb, 0xb1, 0x8e,
                                   0x8f, 0x66, 0xc7, 0xd6, 0x61, 0x30, 0x3c, 0xbe, 0x29, 0xd7, 0xb8, 0x08, 0x26};

void test_public_channel_message() {
    TEST_ASSERT_EQUAL_HEX8(kPublicChannelHash, channelHash(channel(0)));
    Packet p;
    ChannelText t;
    TEST_ASSERT_TRUE(parsePacket(kHello, sizeof kHello, p));
    TEST_ASSERT_TRUE(readChannelText(p, t));
    TEST_ASSERT_EQUAL_STRING("Public", t.channel);
    TEST_ASSERT_EQUAL_UINT32(1791575000, t.timestamp);
    TEST_ASSERT_EQUAL_STRING("Alice", t.sender.c_str());
    TEST_ASSERT_EQUAL_STRING("hello from Brussels", t.text.c_str());

    TEST_ASSERT_TRUE(parsePacket(kAccents, sizeof kAccents, p));
    TEST_ASSERT_TRUE(readChannelText(p, t));
    TEST_ASSERT_EQUAL_STRING("Zo?", t.sender.c_str());  // one '?' for a character outside ASCII
    TEST_ASSERT_EQUAL_STRING("?a va ?", t.text.c_str());

    // One bit wrong and the check fails: nothing is made up from it.
    std::vector<uint8_t> bad(kHello, kHello + sizeof kHello);
    bad[20] ^= 1;
    TEST_ASSERT_TRUE(parsePacket(bad.data(), bad.size(), p));
    TEST_ASSERT_FALSE(readChannelText(p, t));
    // Another channel with the same first byte, or not whole blocks: left encrypted.
    bad.assign(kHello, kHello + sizeof kHello - 1);
    TEST_ASSERT_TRUE(parsePacket(bad.data(), bad.size(), p));
    TEST_ASSERT_FALSE(readChannelText(p, t));
}

void test_public_channel_message_shown() {
    lora::PacketSummary s{kHello, sizeof kHello, -97, 6.2f, true, lora::Protocol::MeshCore};
    std::string row = lora::row(s, "21:45:07");
    TEST_ASSERT_EQUAL_STRING("21:45:07 -97 6.2 Alice: hello from 2h", row.c_str());
    TEST_ASSERT_LESS_OR_EQUAL(38, row.size());
    auto lines = lora::headerLines(kHello, sizeof kHello, lora::Protocol::MeshCore);
    TEST_ASSERT_EQUAL_size_t(5, lines.size());
    TEST_ASSERT_EQUAL_STRING("MeshCore channel message, flood", lines[0].c_str());
    TEST_ASSERT_EQUAL_STRING("Through a3 7f", lines[1].c_str());
    TEST_ASSERT_EQUAL_STRING("On the Public channel, from Alice", lines[2].c_str());
    TEST_ASSERT_EQUAL_STRING("Sent 2026-10-09 19:43:20 UTC", lines[3].c_str());
    TEST_ASSERT_EQUAL_STRING("hello from Brussels", lines[4].c_str());
}

void test_scan_presets() {
    TEST_ASSERT_EQUAL_size_t(8, lora::scanPresetCount());
    TEST_ASSERT_EQUAL_STRING("MeshCore", lora::scanPreset(lora::kDefaultScanPreset).name);
    lora::ScanPreset p = lora::scanPreset(0);  // the order stays: a preset is stored by number
    TEST_ASSERT_EQUAL_STRING("LongFast", p.name);
    TEST_ASSERT_EQUAL_UINT32(869525000u, p.frequencyHz);
    TEST_ASSERT_EQUAL_HEX8(0x2B, p.syncWord);
    TEST_ASSERT_TRUE(lora::findScanPreset("meshcore", p));
    TEST_ASSERT_EQUAL_STRING("MeshCore", p.name);
    TEST_ASSERT_EQUAL_UINT32(869618000u, p.frequencyHz);
    TEST_ASSERT_EQUAL_FLOAT(62.5f, p.bwKHz);
    TEST_ASSERT_EQUAL(8, p.sf);
    TEST_ASSERT_EQUAL(8, p.cr);
    TEST_ASSERT_EQUAL_HEX8(0x12, p.syncWord);
    TEST_ASSERT_EQUAL(16, p.preamble);
    TEST_ASSERT_TRUE(p.protocol == lora::Protocol::MeshCore);
    TEST_ASSERT_TRUE(lora::protocolOf(0x12) == lora::Protocol::MeshCore);
    TEST_ASSERT_TRUE(lora::protocolOf(0x2B) == lora::Protocol::Meshtastic);
    TEST_ASSERT_TRUE(lora::protocolOf(0x34) == lora::Protocol::None);
    TEST_ASSERT_FALSE(lora::findScanPreset("ShortTurbo", p));
    TEST_ASSERT_FALSE(lora::findScanPreset("MeshCor", p));
}

// A Node's public key (the review of 2026-11-24, S7): the same 32 bytes in and out, compared whole, and
// in hex as the card's files and the console write it.
void test_public_key() {
    uint8_t raw[32];
    for (int i = 0; i < 32; ++i) raw[i] = static_cast<uint8_t>(0xa0 + i);
    PublicKey k = PublicKey::fromBytes(raw);
    TEST_ASSERT_EQUAL_HEX8_ARRAY(raw, k.data(), 32);
    TEST_ASSERT_EQUAL_HEX8(0xa3, k[3]);
    TEST_ASSERT_EQUAL_STRING("a0a1a2a3a4a5a6a7a8a9aaabacadaeafb0b1b2b3b4b5b6b7b8b9babbbcbdbebf", k.hex().c_str());
    TEST_ASSERT_EQUAL_STRING("a0a1a2a3", k.hex(4).c_str());
    TEST_ASSERT_EQUAL_STRING(k.hex().c_str(), k.hex(40).c_str());  // never past its 32 bytes
    TEST_ASSERT_EQUAL_STRING(std::string(64, '0').c_str(), PublicKey{}.hex().c_str());

    PublicKey back;
    TEST_ASSERT_TRUE(PublicKey::fromHex(k.hex(), back));
    TEST_ASSERT_TRUE(back == k);
    TEST_ASSERT_TRUE(PublicKey::fromHex("A0A1A2A3A4A5A6A7A8A9AAABACADAEAFB0B1B2B3B4B5B6B7B8B9BABBBCBDBEBF", back));
    TEST_ASSERT_TRUE(back == k);
    PublicKey kept = k;  // anything else: refused, and left as it was
    TEST_ASSERT_FALSE(PublicKey::fromHex(k.hex(31), kept));
    TEST_ASSERT_FALSE(PublicKey::fromHex(k.hex() + "00", kept));
    std::string bad = "00" + k.hex(31);
    bad[10] = 'g';
    TEST_ASSERT_FALSE(PublicKey::fromHex(bad, kept));
    TEST_ASSERT_TRUE(kept == k);

    PublicKey other = k;
    other.bytes[31] ^= 1;
    TEST_ASSERT_FALSE(other == k);
    TEST_ASSERT_TRUE(other != k);
    TEST_ASSERT_TRUE(other.startsWith(raw, 31));
    TEST_ASSERT_FALSE(other.startsWith(raw, 32));
    TEST_ASSERT_TRUE(k.startsWith(raw, 32));
    TEST_ASSERT_TRUE(k.startsWith(raw, 0));
    TEST_ASSERT_FALSE(k.startsWith(raw, 33));  // longer than a key
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_header_route_type_and_path);
    RUN_TEST(test_transport_codes_and_wider_hashes);
    RUN_TEST(test_what_is_not_a_meshcore_packet);
    RUN_TEST(test_advert);
    RUN_TEST(test_rows);
    RUN_TEST(test_detail_lines);
    RUN_TEST(test_discover_as_heard);
    RUN_TEST(test_aes128_decrypts_the_standard_block);
    RUN_TEST(test_aes128_encrypts_the_standard_block);
    RUN_TEST(test_public_channel_message);
    RUN_TEST(test_public_channel_message_shown);
    RUN_TEST(test_scan_presets);
    RUN_TEST(test_public_key);
    return UNITY_END();
}
