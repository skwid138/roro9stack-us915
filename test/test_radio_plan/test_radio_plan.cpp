// Who has the radio, and on what: the Scanner and the mesh sharing it (M4, Q291, Q292).
#include <unity.h>

#include "radio_plan.h"

using namespace roro::lora;

void setUp() {}
void tearDown() {}

static RadioSettings longFast() {
    ScanPreset p;
    TEST_ASSERT_TRUE(findScanPreset("LongFast", p));
    return settingsOf(p);
}

void test_mesh_settings_are_meshcore_eu_narrow() {
    RadioSettings m = meshSettings();
    TEST_ASSERT_EQUAL_UINT32(869618000, m.frequencyHz);
    TEST_ASSERT_EQUAL_FLOAT(62.5f, m.bwKHz);
    TEST_ASSERT_EQUAL_UINT8(8, m.sf);
    TEST_ASSERT_EQUAL_UINT8(8, m.cr);
    TEST_ASSERT_EQUAL_HEX8(0x12, m.syncWord);
    TEST_ASSERT_TRUE(sameSettings(m, settingsOf(scanPreset(kDefaultScanPreset))));
    TEST_ASSERT_FALSE(sameSettings(m, longFast()));
}

void test_nobody_wants_it() {
    RadioPlan p = planRadio(false, false, false, longFast());
    TEST_ASSERT_FALSE(p.listen);
    TEST_ASSERT_FALSE(p.meshPaused);
    TEST_ASSERT_EQUAL_size_t(0, p.ring);
}

void test_mesh_alone_listens_on_its_own_settings_with_a_small_ring() {
    RadioPlan p = planRadio(false, true, false, longFast());  // the Scanner's choice doesn't matter: it's closed
    TEST_ASSERT_TRUE(p.listen);
    TEST_ASSERT_FALSE(p.onScanner);
    TEST_ASSERT_FALSE(p.meshPaused);
    TEST_ASSERT_EQUAL_size_t(kMeshRing, p.ring);
}

void test_scanner_on_the_mesh_settings_shares() {
    RadioPlan p = planRadio(true, true, false, meshSettings());
    TEST_ASSERT_TRUE(p.listen);
    TEST_ASSERT_TRUE(p.onScanner);
    TEST_ASSERT_FALSE(p.meshPaused);
    TEST_ASSERT_EQUAL_size_t(kScannerRing, p.ring);
}

void test_scanner_elsewhere_pauses_the_mesh() {
    RadioPlan p = planRadio(true, true, false, longFast());
    TEST_ASSERT_TRUE(p.listen);
    TEST_ASSERT_TRUE(p.onScanner);
    TEST_ASSERT_TRUE(p.meshPaused);
}

void test_custom_settings_equal_to_the_mesh_share() {
    RadioSettings custom = meshSettings();  // typed in by hand, named "Custom", the same on air
    TEST_ASSERT_FALSE(planRadio(true, true, false, custom).meshPaused);
    custom.preamble = 8;
    TEST_ASSERT_TRUE(planRadio(true, true, false, custom).meshPaused);
}

void test_scanner_without_the_mesh() {
    RadioPlan p = planRadio(true, false, false, longFast());
    TEST_ASSERT_TRUE(p.listen);
    TEST_ASSERT_TRUE(p.onScanner);
    TEST_ASSERT_FALSE(p.meshPaused);
}

void test_a_sweep_takes_the_radio_and_pauses_the_mesh() {
    RadioPlan p = planRadio(true, true, true, meshSettings());
    TEST_ASSERT_FALSE(p.listen);
    TEST_ASSERT_TRUE(p.meshPaused);
    TEST_ASSERT_FALSE(planRadio(true, false, true, meshSettings()).meshPaused);
    TEST_ASSERT_TRUE(p.sweep);  // RadioService runs the Sweep on this, the plan's word
    TEST_ASSERT_TRUE(planRadio(false, false, true, meshSettings()).sweep);  // a Sweep with nobody listening
    TEST_ASSERT_FALSE(planRadio(true, true, false, meshSettings()).sweep);
}

// Transmit admission, the one test (re-check item 11).
static TxState onTheMesh() {
    TxState s;
    s.present = s.allowed = s.clockSet = s.meshClient = s.listening = true;
    s.tuned = meshSettings();
    return s;
}

void test_a_packet_goes_only_while_the_mesh_listens_on_its_own_settings() {
    TxState s = onTheMesh();
    TEST_ASSERT_EQUAL((int)TxVerdict::Ok, (int)admitTransmit(s, 100, 255));
    TEST_ASSERT_TRUE(onMesh(s));
    TxState sweeping = s;
    sweeping.sweeping = true;
    TEST_ASSERT_EQUAL((int)TxVerdict::NotOnMesh, (int)admitTransmit(sweeping, 100, 255));
    TxState paused = s;
    paused.meshPaused = true;
    TEST_ASSERT_EQUAL((int)TxVerdict::NotOnMesh, (int)admitTransmit(paused, 100, 255));
    TxState elsewhere = s;
    elsewhere.tuned = longFast();  // the Scanner's settings
    TEST_ASSERT_EQUAL((int)TxVerdict::NotOnMesh, (int)admitTransmit(elsewhere, 100, 255));
    TxState asleep = s;
    asleep.listening = false;
    TEST_ASSERT_FALSE(onMesh(asleep));
    TxState noMesh = s;
    noMesh.meshClient = false;
    TEST_ASSERT_FALSE(onMesh(noMesh));
}

void test_admission_says_the_first_reason_in_order() {
    TxState s = onTheMesh();
    s.pending = true;
    TEST_ASSERT_EQUAL((int)TxVerdict::Busy, (int)admitTransmit(s, 100, 255));
    TEST_ASSERT_EQUAL((int)TxVerdict::BadLength, (int)admitTransmit(s, 0, 255));
    TEST_ASSERT_EQUAL((int)TxVerdict::BadLength, (int)admitTransmit(s, 256, 255));
    s.clockSet = false;  // no time comes before the length
    TEST_ASSERT_EQUAL((int)TxVerdict::NoClock, (int)admitTransmit(s, 0, 255));
    s.allowed = false;  // the Region not confirmed comes before the time
    TEST_ASSERT_EQUAL((int)TxVerdict::NotAllowed, (int)admitTransmit(s, 0, 255));
    s.present = false;
    TEST_ASSERT_EQUAL((int)TxVerdict::NoRadio, (int)admitTransmit(s, 100, 255));
}

// Q308: nothing goes on air without the time, whoever asks: the console's `lora tx` as much as the mesh.
void test_nothing_goes_out_while_the_clock_is_not_set() {
    TxState s = onTheMesh();
    s.clockSet = false;
    TEST_ASSERT_EQUAL((int)TxVerdict::NoClock, (int)admitTransmit(s, 100, 255));
    TEST_ASSERT_TRUE(onMesh(s));  // it still listens on the mesh, it only doesn't send
    TEST_ASSERT_FALSE(TxState{}.clockSet);  // a state nobody filled in sends nothing
}

// Issue #20, as main.cpp had it: unchanged here (issue #23 is the owner's open question).
void test_gnss_waits_for_lora_only_if_chosen_and_never_while_tracking() {
    TEST_ASSERT_TRUE(gnssHoldsForLora(true, false, true));
    TEST_ASSERT_FALSE(gnssHoldsForLora(false, false, true));
    TEST_ASSERT_FALSE(gnssHoldsForLora(true, true, true));
    TEST_ASSERT_FALSE(gnssHoldsForLora(true, false, false));
}

// RadioLib 8 takes a bandwidth in whole Hz, one of the SX1262's ten exactly (SX126x::setBandwidth's switch):
// each, as our settings write it in kHz, lands on it; 125 alone would be 125 Hz, refused.
void test_bandwidths_in_hz_are_the_sx1262s() {
    const float kHz[] = {7.8f, 10.4f, 15.6f, 20.8f, 31.25f, 41.7f, 62.5f, 125, 250, 500};
    const uint32_t hz[] = {7800, 10400, 15600, 20800, 31250, 41700, 62500, 125000, 250000, 500000};
    for (size_t i = 0; i < sizeof hz / sizeof hz[0]; ++i) TEST_ASSERT_EQUAL_UINT32(hz[i], bandwidthHz(kHz[i]));
    TEST_ASSERT_EQUAL_UINT32(62500, bandwidthHz(meshSettings().bwKHz));
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_mesh_settings_are_meshcore_eu_narrow);
    RUN_TEST(test_nobody_wants_it);
    RUN_TEST(test_mesh_alone_listens_on_its_own_settings_with_a_small_ring);
    RUN_TEST(test_scanner_on_the_mesh_settings_shares);
    RUN_TEST(test_scanner_elsewhere_pauses_the_mesh);
    RUN_TEST(test_custom_settings_equal_to_the_mesh_share);
    RUN_TEST(test_scanner_without_the_mesh);
    RUN_TEST(test_a_sweep_takes_the_radio_and_pauses_the_mesh);
    RUN_TEST(test_a_packet_goes_only_while_the_mesh_listens_on_its_own_settings);
    RUN_TEST(test_admission_says_the_first_reason_in_order);
    RUN_TEST(test_nothing_goes_out_while_the_clock_is_not_set);
    RUN_TEST(test_gnss_waits_for_lora_only_if_chosen_and_never_while_tracking);
    RUN_TEST(test_bandwidths_in_hz_are_the_sx1262s);
    return UNITY_END();
}
