// The device's own MeshCore identity (M5, Q306) and where its adverts say it is (Q307, Q317).
#include <sodium.h>
#include <unity.h>

#include <cmath>
#include <cstring>

#include "mesh_identity.h"

using namespace roro::mesh;

void setUp() {}
void tearDown() {}

struct SodiumRng : ::mesh::RNG {
    void random(uint8_t* d, size_t n) override { randombytes_buf(d, n); }
};

void test_made_keys_pass_upstreams_check() {
    SodiumRng rng;
    for (int i = 0; i < 20; ++i) {
        ::mesh::LocalIdentity id = makeIdentity(rng);
        TEST_ASSERT_NOT_EQUAL(0x00, id.pub_key[0]);
        TEST_ASSERT_NOT_EQUAL(0xFF, id.pub_key[0]);
        std::string hex = encodeIdentity(id);
        TEST_ASSERT_EQUAL_size_t(kIdentityHexLength, hex.size());
        ::mesh::LocalIdentity back;
        TEST_ASSERT_TRUE(decodeIdentity(hex, back));
        TEST_ASSERT_TRUE(back.matches(id));
        uint8_t sig1[64], sig2[64];
        const uint8_t msg[] = "same key, same signature";
        id.sign(sig1, msg, sizeof msg);
        back.sign(sig2, msg, sizeof msg);
        TEST_ASSERT_EQUAL_HEX8_ARRAY(sig1, sig2, 64);
    }
}

// Upstream's own known-good key (Identity.cpp): its private half alone gives the same identity.
void test_private_key_alone() {
    const char* prv = "7065e18fd9fabb70c1ed90dca19907de698c88b709ea146eafd93d9b830c7b60"
                      "c4681193c79bbc39945ba8064104bb618f8fd7a84a0af6f57033d6e8ddcd6471";
    ::mesh::LocalIdentity id;
    TEST_ASSERT_TRUE(decodeIdentity(prv, id));
    TEST_ASSERT_EQUAL_STRING("1ec77175b0918ed206f9ae04ec136d6d5d4315bb26305427f645b492e9350c10", publicKeyHex(id).c_str());
}

void test_kept_key_read_without_arithmetic() {
    SodiumRng rng;
    ::mesh::LocalIdentity id = makeIdentity(rng), back;
    std::string hex = encodeIdentity(id);
    TEST_ASSERT_TRUE(decodeIdentity(hex, back, nullptr, false));
    TEST_ASSERT_TRUE(back.matches(id));
    TEST_ASSERT_EQUAL_STRING(publicKeyHex(id).c_str(), storedPublicKey(hex).c_str());
    TEST_ASSERT_EQUAL_STRING("", storedPublicKey("abcd").c_str());
    TEST_ASSERT_FALSE(decodeIdentity(hex.substr(0, 128), back, nullptr, false));  // kept keys are whole
}

void test_bad_keys_refused() {
    SodiumRng rng;
    ::mesh::LocalIdentity id;
    std::string why;
    TEST_ASSERT_FALSE(decodeIdentity("1234", id, &why));
    TEST_ASSERT_EQUAL_STRING("a key is 192 hex digits (private, then public), or 128 (private alone)", why.c_str());
    TEST_ASSERT_FALSE(decodeIdentity(std::string(192, 'z'), id, &why));
    std::string a = encodeIdentity(makeIdentity(rng)), b = encodeIdentity(makeIdentity(rng));
    TEST_ASSERT_FALSE(decodeIdentity(a.substr(0, 128) + b.substr(128), id, &why));  // someone else's public key
    TEST_ASSERT_EQUAL_STRING("the public key isn't the private key's", why.c_str());
}

void test_advert_position() {
    double lat = 0, lon = 0;
    TEST_ASSERT_FALSE(advertPosition(AdvertPosition::Off, true, 50.84663, 4.35279, lat, lon));  // the default
    TEST_ASSERT_FALSE(advertPosition(AdvertPosition::Exact, false, 0, 0, lat, lon));  // no GNSS position
    TEST_ASSERT_TRUE(advertPosition(AdvertPosition::Exact, true, 50.84663, 4.35279, lat, lon));
    TEST_ASSERT_TRUE(std::fabs(lat - (50.84663)) < 1e-9);
    TEST_ASSERT_TRUE(advertPosition(AdvertPosition::Rounded, true, 50.84663, 4.35279, lat, lon));
    TEST_ASSERT_TRUE(std::fabs(lat - (50.85)) < 1e-9);
    TEST_ASSERT_TRUE(std::fabs(lon - (4.35)) < 1e-9);
    TEST_ASSERT_TRUE(advertPosition(AdvertPosition::Rounded, true, -33.86785, 151.20732, lat, lon));
    TEST_ASSERT_TRUE(std::fabs(lat - (-33.87)) < 1e-9);
    TEST_ASSERT_TRUE(std::fabs(lon - (151.21)) < 1e-9);
}

int main() {
    UNITY_BEGIN();
    TEST_ASSERT_TRUE(sodium_init() >= 0);
    RUN_TEST(test_made_keys_pass_upstreams_check);
    RUN_TEST(test_private_key_alone);
    RUN_TEST(test_bad_keys_refused);
    RUN_TEST(test_kept_key_read_without_arithmetic);
    RUN_TEST(test_advert_position);
    return UNITY_END();
}
