// The Regions the radio is made for, and MeshCore's preset in each: EU868 as it always was, and US915.
#include <unity.h>

#include <cstring>
#include <string>

#include "airtime.h"
#include "meshcore_packet.h"
#include "radio_plan.h"
#include "region_plan.h"
#include "scan_presets.h"

using namespace roro::lora;

// Every test starts and ends in EU868, the default: the active Region is shared state.
void setUp() { TEST_ASSERT_TRUE(selectRegion("EU868")); }
void tearDown() { selectRegion("EU868"); }

void test_eu868_is_first_and_the_default() {
    TEST_ASSERT_TRUE(regionCount() >= 2);
    TEST_ASSERT_EQUAL_STRING("EU868", regionAt(0).id);
    TEST_ASSERT_EQUAL_STRING("EU868", defaultRegion().id);
    TEST_ASSERT_EQUAL_STRING("EU868", activeRegion().id);
}

void test_ids_are_unique_and_fit_the_setting() {
    for (size_t i = 0; i < regionCount(); ++i) {
        TEST_ASSERT_TRUE(std::strlen(regionAt(i).id) >= 1 && std::strlen(regionAt(i).id) <= 8);  // Setting::Region
        for (size_t j = i + 1; j < regionCount(); ++j) TEST_ASSERT_TRUE(std::strcmp(regionAt(i).id, regionAt(j).id) != 0);
    }
}

// EU behaviour is unchanged: the preset the firmware has always used (M4, Q292).
void test_eu868_keeps_meshcores_eu_uk_narrow() {
    const RegionPlan* eu = findRegion("EU868");
    TEST_ASSERT_NOT_NULL(eu);
    TEST_ASSERT_EQUAL_UINT32(869618000u, eu->mesh.frequencyHz);
    TEST_ASSERT_EQUAL_FLOAT(62.5f, eu->mesh.bwKHz);
    TEST_ASSERT_EQUAL_UINT8(8, eu->mesh.sf);
    TEST_ASSERT_EQUAL_UINT8(8, eu->mesh.cr);
    TEST_ASSERT_EQUAL_HEX8(0x12, eu->mesh.syncWord);
    TEST_ASSERT_EQUAL_UINT16(16, eu->mesh.preamble);
    TEST_ASSERT_EQUAL_UINT32(869400000u, eu->bandLowHz);  // ERC/REC 70-03 Annex 1 band h1.7: the cap's sub-band
    TEST_ASSERT_EQUAL_UINT32(869650000u, eu->bandHighHz);
}

// MeshCore's published "USA" preset (its suggested radio settings, and docs/faq.md 2.3): 910.525 MHz, BW 62.5 kHz,
// SF7, CR 4/5. The sync word and preamble are the same on every MeshCore network.
void test_us915_is_meshcores_usa_preset() {
    const RegionPlan* us = findRegion("US915");
    TEST_ASSERT_NOT_NULL(us);
    TEST_ASSERT_EQUAL_UINT32(910525000u, us->mesh.frequencyHz);
    TEST_ASSERT_EQUAL_FLOAT(62.5f, us->mesh.bwKHz);
    TEST_ASSERT_EQUAL_UINT8(7, us->mesh.sf);
    TEST_ASSERT_EQUAL_UINT8(5, us->mesh.cr);
    TEST_ASSERT_EQUAL_HEX8(0x12, us->mesh.syncWord);
    TEST_ASSERT_EQUAL_UINT16(16, us->mesh.preamble);
    TEST_ASSERT_EQUAL_UINT32(902000000u, us->bandLowHz);  // the 902-928 MHz ISM band
    TEST_ASSERT_EQUAL_UINT32(928000000u, us->bandHighHz);
    TEST_ASSERT_EQUAL_UINT32(62500, bandwidthHz(us->mesh.bwKHz));  // one of the SX1262's own bandwidths
}

// The whole channel, not only its centre, lies inside the Region's band, for every Region.
void test_every_regions_mesh_channel_is_inside_its_band() {
    for (size_t i = 0; i < regionCount(); ++i) {
        const RegionPlan& r = regionAt(i);
        TEST_ASSERT_TRUE(r.bandLowHz < r.bandHighHz);
        TEST_ASSERT_TRUE(inBand(r, r.mesh));
        uint32_t half = bandwidthHz(r.mesh.bwKHz) / 2;
        TEST_ASSERT_TRUE(r.mesh.frequencyHz - half >= r.bandLowHz);
        TEST_ASSERT_TRUE(r.mesh.frequencyHz + half <= r.bandHighHz);
    }
}

void test_in_band_refuses_a_channel_over_either_edge() {
    const RegionPlan& eu = *findRegion("EU868");
    const RegionPlan& us = *findRegion("US915");
    TEST_ASSERT_FALSE(inBand(eu, us.mesh));  // 910.525 MHz in Europe
    TEST_ASSERT_FALSE(inBand(us, eu.mesh));  // 869.618 MHz in the USA
    RadioSettings edge = us.mesh;
    edge.frequencyHz = 928000000u - bandwidthHz(edge.bwKHz) / 2;  // touching the top edge: inside
    TEST_ASSERT_TRUE(inBand(us, edge));
    edge.frequencyHz += 1;  // 1 Hz over
    TEST_ASSERT_FALSE(inBand(us, edge));
    edge.frequencyHz = 902000000u + bandwidthHz(edge.bwKHz) / 2 - 1;  // 1 Hz under the bottom edge
    TEST_ASSERT_FALSE(inBand(us, edge));
    RadioSettings wide = eu.mesh;
    wide.bwKHz = 500;  // 869.618 MHz at 500 kHz spills out of the 250 kHz sub-band
    TEST_ASSERT_FALSE(inBand(eu, wide));
}

// Only EU868 is known to firmware from before this table: its confirmation alone may stay where they read it.
void test_only_eu868_is_legacy() {
    for (size_t i = 0; i < regionCount(); ++i)
        TEST_ASSERT_EQUAL(std::strcmp(regionAt(i).id, "EU868") == 0, regionAt(i).legacy);
}

void test_find_takes_only_exact_ids() {
    TEST_ASSERT_NULL(findRegion(""));
    TEST_ASSERT_NULL(findRegion("US"));
    TEST_ASSERT_NULL(findRegion("us915"));
    TEST_ASSERT_NULL(findRegion("AU915"));
    TEST_ASSERT_NULL(findRegion("US915 "));
}

// The mesh's settings, and the Scanner's MeshCore preset, follow the active Region; the Scanner keeps its order.
void test_selecting_us915_moves_the_mesh_and_the_scanners_meshcore_preset() {
    TEST_ASSERT_TRUE(selectRegion("US915"));
    TEST_ASSERT_EQUAL_STRING("US915", activeRegion().id);
    RadioSettings m = meshSettings();
    TEST_ASSERT_EQUAL_UINT32(910525000u, m.frequencyHz);
    TEST_ASSERT_EQUAL_UINT8(7, m.sf);
    TEST_ASSERT_EQUAL_UINT8(5, m.cr);
    ScanPreset p = scanPreset(kDefaultScanPreset);
    TEST_ASSERT_EQUAL_STRING("MeshCore", p.name);
    TEST_ASSERT_TRUE(p.protocol == Protocol::MeshCore);
    TEST_ASSERT_TRUE(sameSettings(m, settingsOf(p)));
    TEST_ASSERT_EQUAL_size_t(8, scanPresetCount());  // a stored preset number means the same entry
    TEST_ASSERT_TRUE(onMesh([&] {
        TxState s;
        s.meshClient = s.listening = true;
        s.tuned = m;
        return s;
    }()));
}

// A transmission admitted on one Region's preset is not on the mesh once another is active.
void test_the_other_regions_preset_is_not_on_the_mesh() {
    TxState s;
    s.present = s.allowed = s.clockSet = s.meshClient = s.listening = true;
    s.tuned = findRegion("EU868")->mesh;
    TEST_ASSERT_TRUE(admitTransmit(s, 10, 255) == TxVerdict::Ok);
    TEST_ASSERT_TRUE(selectRegion("US915"));
    TEST_ASSERT_TRUE(admitTransmit(s, 10, 255) == TxVerdict::NotOnMesh);
    s.tuned = findRegion("US915")->mesh;
    TEST_ASSERT_TRUE(admitTransmit(s, 10, 255) == TxVerdict::Ok);
}

void test_an_unknown_region_changes_nothing() {
    TEST_ASSERT_TRUE(selectRegion("US915"));
    TEST_ASSERT_FALSE(selectRegion("AU915"));
    TEST_ASSERT_FALSE(selectRegion(""));
    TEST_ASSERT_EQUAL_STRING("US915", activeRegion().id);
    TEST_ASSERT_TRUE(selectRegion("EU868"));
    TEST_ASSERT_EQUAL_UINT32(869618000u, meshSettings().frequencyHz);
}

// The airtime cap is the same build-time constant in every Region (M5, Q305): in the USA it is a self-limit,
// not the law's. SF7 at 62.5 kHz is about half SF8's time on air.
void test_the_airtime_cap_is_the_same_and_us_packets_are_shorter() {
    TEST_ASSERT_EQUAL(100, MESH_AIRTIME_CAP_PERMILLE);
    const RadioSettings& eu = findRegion("EU868")->mesh;
    const RadioSettings& us = findRegion("US915")->mesh;
    uint32_t euMs = airtimeMs(60, eu.sf, eu.bwKHz, eu.cr, eu.preamble);
    uint32_t usMs = airtimeMs(60, us.sf, us.bwKHz, us.cr, us.preamble);
    TEST_ASSERT_TRUE(usMs < euMs);
    TEST_ASSERT_TRUE(usMs > 0);
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_eu868_is_first_and_the_default);
    RUN_TEST(test_ids_are_unique_and_fit_the_setting);
    RUN_TEST(test_eu868_keeps_meshcores_eu_uk_narrow);
    RUN_TEST(test_us915_is_meshcores_usa_preset);
    RUN_TEST(test_every_regions_mesh_channel_is_inside_its_band);
    RUN_TEST(test_in_band_refuses_a_channel_over_either_edge);
    RUN_TEST(test_only_eu868_is_legacy);
    RUN_TEST(test_find_takes_only_exact_ids);
    RUN_TEST(test_selecting_us915_moves_the_mesh_and_the_scanners_meshcore_preset);
    RUN_TEST(test_the_other_regions_preset_is_not_on_the_mesh);
    RUN_TEST(test_an_unknown_region_changes_nothing);
    RUN_TEST(test_the_airtime_cap_is_the_same_and_us_packets_are_shorter);
    return UNITY_END();
}
