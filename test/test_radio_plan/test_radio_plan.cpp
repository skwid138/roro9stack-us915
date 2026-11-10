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
    return UNITY_END();
}
