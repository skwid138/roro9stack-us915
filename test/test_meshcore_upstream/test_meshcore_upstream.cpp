// Upstream MeshCore's core (lib/meshcore_upstream) on our port: its keys, signatures, key exchange,
// ciphers and packets give the results upstream's own libraries give (M4, Q295).
#include <sodium.h>
#include <unity.h>

#include <Identity.h>
#include <Mesh.h>
#include <Packet.h>
#include <Utils.h>
#include <ed_25519.h>
#include <SHA256.h>
#include <base64.hpp>

#include <cstring>
#include <string>
#include <vector>

void setUp() {}
void tearDown() {}

static std::vector<uint8_t> hex(const char* s) {
    std::vector<uint8_t> out(std::strlen(s) / 2);
    sodium_hex2bin(out.data(), out.size(), s, std::strlen(s), nullptr, nullptr, nullptr);
    return out;
}

class SodiumRng : public mesh::RNG {
   public:
    void random(uint8_t* dest, size_t sz) override { randombytes_buf(dest, sz); }
};

// RFC 8032, section 7.1, tests 1 and 2: keys made from a seed and signatures, orlp's way, are
// the standard's.
void test_rfc8032_keys_and_signatures() {
    struct Case {
        const char *seed, *pub, *msg, *sig;
    } cases[] = {
        {"9d61b19deffd5a60ba844af492ec2cc44449c5697b326919703bac031cae7f60",
         "d75a980182b10ab7d54bfed3c964073a0ee172f3daa62325af021a68f707511a", "",
         "e5564300c360ac729086e2cc806e828a84877f1eb8e5d974d873e065224901555fb8821590a33bacc61e39701cf9b46bd25bf5f0595bbe24655141438e7a100b"},
        {"4ccd089b28ff96da9db6c346ec114e0f5b8a319f35aba624da8cf6ed4fb8a6fb",
         "3d4017c3e843895a92b70aa74d1b7ebc9c982ccf2ec4968cc0cd55f12af4660c", "72",
         "92a009a9f0d4cab8720e820b5f642540a2b27b5416503f8fb3762223ebdb69da085ac1e43e15996e458f3613d0f11d8c387b2eaeb4302aeeb00d291612bb0c00"},
    };
    for (const Case& c : cases) {
        auto seed = hex(c.seed), pub = hex(c.pub), msg = hex(c.msg), sig = hex(c.sig);
        uint8_t gotPub[32], prv[64], gotSig[64];
        ed25519_create_keypair(gotPub, prv, seed.data());
        TEST_ASSERT_EQUAL_HEX8_ARRAY(pub.data(), gotPub, 32);
        ed25519_sign(gotSig, msg.data(), msg.size(), gotPub, prv);
        TEST_ASSERT_EQUAL_HEX8_ARRAY(sig.data(), gotSig, 64);

        mesh::Identity id;
        std::memcpy(id.pub_key, pub.data(), 32);
        TEST_ASSERT_TRUE(id.verify(sig.data(), msg.data(), static_cast<int>(msg.size())));
        sig[10] ^= 1;
        TEST_ASSERT_FALSE(id.verify(sig.data(), msg.data(), static_cast<int>(msg.size())));
    }
}

// The same keys and signatures as libsodium's own, from random seeds.
void test_signatures_match_libsodium() {
    for (int i = 0; i < 32; ++i) {
        uint8_t seed[32], pub[32], prv[64], sodiumPub[32], sodiumSk[64], msg[100], sig[64], sodiumSig[64];
        randombytes_buf(seed, sizeof seed);
        randombytes_buf(msg, sizeof msg);
        size_t len = static_cast<size_t>(i * 3);
        ed25519_create_keypair(pub, prv, seed);
        crypto_sign_seed_keypair(sodiumPub, sodiumSk, seed);
        TEST_ASSERT_EQUAL_HEX8_ARRAY(sodiumPub, pub, 32);
        ed25519_sign(sig, msg, len, pub, prv);
        crypto_sign_detached(sodiumSig, nullptr, msg, len, sodiumSk);
        TEST_ASSERT_EQUAL_HEX8_ARRAY(sodiumSig, sig, 64);
    }
}

// Upstream's own known-good pair (Identity.cpp, validatePrivateKey): its public key is what its
// orlp-form private key gives, and the pair passes upstream's own key-exchange check.
void test_upstream_test_client_key() {
    auto prv = hex("7065e18fd9fabb70c1ed90dca19907de698c88b709ea146eafd93d9b830c7b60"
                   "c4681193c79bbc39945ba8064104bb618f8fd7a84a0af6f57033d6e8ddcd6471");
    auto pub = hex("1ec77175b0918ed206f9ae04ec136d6d5d4315bb26305427f645b492e9350c10");
    uint8_t derived[32];
    ed25519_derive_pub(derived, prv.data());
    TEST_ASSERT_EQUAL_HEX8_ARRAY(pub.data(), derived, 32);
    TEST_ASSERT_TRUE(mesh::LocalIdentity::validatePrivateKey(prv.data()));
}

// The key exchange gives both sides the same secret, and it is libsodium's X25519 on the keys moved
// to Curve25519, its own way.
void test_key_exchange() {
    SodiumRng rng;
    for (int i = 0; i < 16; ++i) {
        uint8_t seedA[32], seedB[32], pubA[32], prvA[64], pubB[32], prvB[64];
        rng.random(seedA, 32);
        rng.random(seedB, 32);
        ed25519_create_keypair(pubA, prvA, seedA);
        ed25519_create_keypair(pubB, prvB, seedB);
        uint8_t ab[32], ba[32];
        ed25519_key_exchange(ab, pubB, prvA);
        ed25519_key_exchange(ba, pubA, prvB);
        TEST_ASSERT_EQUAL_HEX8_ARRAY(ab, ba, 32);

        uint8_t skA[64], pkA[32], xSkA[32], xPkB[32], want[32];
        crypto_sign_seed_keypair(pkA, skA, seedA);
        crypto_sign_ed25519_sk_to_curve25519(xSkA, skA);
        TEST_ASSERT_EQUAL_INT(0, crypto_sign_ed25519_pk_to_curve25519(xPkB, pubB));
        TEST_ASSERT_EQUAL_INT(0, crypto_scalarmult(want, xSkA, xPkB));
        TEST_ASSERT_EQUAL_HEX8_ARRAY(want, ab, 32);
    }
}

// A key that isn't on the curve gives no secret, which upstream reads as unusable.
void test_key_exchange_refuses_a_bad_key() {
    uint8_t seed[32] = {1}, pub[32], prv[64], bad[32], secret[32];
    ed25519_create_keypair(pub, prv, seed);
    std::memset(bad, 0, sizeof bad);  // 01 00 ... 00 encodes the identity point, of small order
    bad[0] = 1;
    ed25519_key_exchange(secret, bad, prv);
    TEST_ASSERT_TRUE(mesh::Utils::isZeroes(secret, 32));
}

// Upstream's identities: made from a random seed, they sign, verify and exchange keys, and survive
// being written out and read back.
void test_local_identity() {
    SodiumRng rng;
    mesh::LocalIdentity a(&rng), b(&rng);
    const uint8_t msg[] = "advert body";
    uint8_t sig[64];
    a.sign(sig, msg, sizeof msg);
    TEST_ASSERT_TRUE(a.verify(sig, msg, sizeof msg));
    TEST_ASSERT_FALSE(b.verify(sig, msg, sizeof msg));

    uint8_t ab[32], ba[32];
    a.calcSharedSecret(ab, b);
    b.calcSharedSecret(ba, a);
    TEST_ASSERT_EQUAL_HEX8_ARRAY(ab, ba, 32);

    Stream s;
    TEST_ASSERT_TRUE(a.writeTo(s));
    mesh::LocalIdentity c;
    TEST_ASSERT_TRUE(c.readFrom(s));
    TEST_ASSERT_TRUE(c.matches(a));
    uint8_t sig2[64];
    c.sign(sig2, msg, sizeof msg);
    TEST_ASSERT_EQUAL_HEX8_ARRAY(sig, sig2, 64);  // Ed25519 signatures are deterministic

    uint8_t prvOnly[64];
    TEST_ASSERT_EQUAL_size_t(64, a.writeTo(prvOnly, sizeof prvOnly));
    mesh::LocalIdentity d;
    d.readFrom(prvOnly, sizeof prvOnly);  // the public key worked out again from the private one
    TEST_ASSERT_TRUE(d.matches(a));
}

// HMAC-SHA256, RFC 4231 test case 2.
void test_hmac_sha256() {
    const char* key = "Jefe";
    const char* data = "what do ya want for nothing?";
    auto want = hex("5bdcc146bf60754e6a042426089575c75a003f089d2739839dec58b964ec3843");
    SHA256 sha;
    uint8_t out[32];
    sha.resetHMAC(key, 4);
    sha.update(data, std::strlen(data));
    sha.finalizeHMAC(key, 4, out, 32);
    TEST_ASSERT_EQUAL_HEX8_ARRAY(want.data(), out, 32);
}

// A message on the public channel, made with openssl (test_meshcore's kHello): upstream's code reads
// it, through our ciphers, as lib/meshcore does.
static const uint8_t kHello[] = {0x15, 0x02, 0xa3, 0x7f, 0x11, 0x20, 0x14, 0x90, 0xb7, 0xe1, 0x1d, 0x46, 0x5f,
                                 0x3f, 0xac, 0x4f, 0x98, 0xa8, 0xc6, 0x07, 0x79, 0x4c, 0x96, 0x19, 0x5e, 0x54,
                                 0x60, 0x67, 0x2b, 0x2e, 0xec, 0x0e, 0xe4, 0x6a, 0xbc, 0x8b, 0x51, 0x38, 0xfd};

static mesh::GroupChannel publicChannel() {
    mesh::GroupChannel ch{};
    const char* psk = "izOH6cXN6mrJ5e26oRXNcg==";
    TEST_ASSERT_EQUAL_UINT(16, decode_base64(reinterpret_cast<const unsigned char*>(psk), std::strlen(psk), ch.secret));
    mesh::Utils::sha256(ch.hash, sizeof ch.hash, ch.secret, 16);
    return ch;
}

void test_public_channel_message() {
    mesh::GroupChannel ch = publicChannel();
    TEST_ASSERT_EQUAL_HEX8(0x11, ch.hash[0]);

    mesh::Packet p;
    TEST_ASSERT_TRUE(p.readFrom(kHello, sizeof kHello));
    TEST_ASSERT_EQUAL_UINT8(PAYLOAD_TYPE_GRP_TXT, p.getPayloadType());
    TEST_ASSERT_TRUE(p.isRouteFlood());
    TEST_ASSERT_EQUAL_UINT8(2, p.getPathHashCount());
    TEST_ASSERT_EQUAL_HEX8(ch.hash[0], p.payload[0]);

    uint8_t plain[MAX_PACKET_PAYLOAD + 1] = {};
    int len = mesh::Utils::MACThenDecrypt(ch.secret, plain, &p.payload[PATH_HASH_SIZE], p.payload_len - PATH_HASH_SIZE);
    TEST_ASSERT_TRUE(len > 5);
    uint32_t timestamp;
    std::memcpy(&timestamp, plain, 4);
    TEST_ASSERT_EQUAL_UINT32(1791575000, timestamp);
    TEST_ASSERT_EQUAL_STRING("Alice: hello from Brussels", reinterpret_cast<const char*>(plain + 5));

    uint8_t back[sizeof kHello];
    TEST_ASSERT_EQUAL_size_t(sizeof kHello, p.writeTo(back));
    TEST_ASSERT_EQUAL_HEX8_ARRAY(kHello, back, sizeof kHello);

    uint8_t tampered[sizeof kHello];
    std::memcpy(tampered, kHello, sizeof kHello);
    tampered[sizeof kHello - 1] ^= 1;
    TEST_ASSERT_TRUE(p.readFrom(tampered, sizeof tampered));
    TEST_ASSERT_EQUAL_INT(0, mesh::Utils::MACThenDecrypt(ch.secret, plain, &p.payload[1], p.payload_len - 1));
}

// What upstream encrypts, upstream decrypts: AES-128 encryption in our port matches its decryption.
void test_encrypt_then_mac_round_trip() {
    mesh::GroupChannel ch = publicChannel();
    const char text[] = "\x01\x02\x03\x04\x00Bob: the encryption half works";
    uint8_t enc[MAX_PACKET_PAYLOAD], dec[MAX_PACKET_PAYLOAD] = {};
    int encLen = mesh::Utils::encryptThenMAC(ch.secret, enc, reinterpret_cast<const uint8_t*>(text), sizeof text);
    TEST_ASSERT_EQUAL_INT(CIPHER_MAC_SIZE + 48, encLen);  // 37 bytes, padded to three blocks
    int decLen = mesh::Utils::MACThenDecrypt(ch.secret, dec, enc, encLen);
    TEST_ASSERT_EQUAL_INT(48, decLen);
    TEST_ASSERT_EQUAL_MEMORY(text, dec, sizeof text);
}

int main() {
    UNITY_BEGIN();
    TEST_ASSERT_TRUE(sodium_init() >= 0);
    RUN_TEST(test_rfc8032_keys_and_signatures);
    RUN_TEST(test_signatures_match_libsodium);
    RUN_TEST(test_upstream_test_client_key);
    RUN_TEST(test_key_exchange);
    RUN_TEST(test_key_exchange_refuses_a_bad_key);
    RUN_TEST(test_local_identity);
    RUN_TEST(test_hmac_sha256);
    RUN_TEST(test_public_channel_message);
    RUN_TEST(test_encrypt_then_mac_round_trip);
    return UNITY_END();
}
