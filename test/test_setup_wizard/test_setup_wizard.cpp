#include <unity.h>

#include "../memory_store.h"
#include "event_bus.h"
#include "region_plan.h"
#include "setup_wizard.h"

using namespace roro;

struct Fixture {
    MemoryStore store;
    EventBus bus;
    Settings settings{store, bus};
    SetupWizard wizard{settings, "roro9stack 2fa4"};
    Fixture() { settings.load(); }
};

using Step = SetupWizard::Step;

void setUp() { roro::lora::selectRegion("EU868"); }
void tearDown() { roro::lora::selectRegion("EU868"); }

static void assertStep(Step expected, const SetupWizard& w) {
    TEST_ASSERT_EQUAL(static_cast<int>(expected), static_cast<int>(w.step()));
}

void test_walks_through_every_step_with_defaults() {
    Fixture f;
    assertStep(Step::Welcome, f.wizard);
    TEST_ASSERT_TRUE(f.wizard.next());
    assertStep(Step::LongName, f.wizard);
    TEST_ASSERT_EQUAL_STRING("roro9stack 2fa4", f.wizard.editor().text().c_str());
    TEST_ASSERT_TRUE(f.wizard.next());
    assertStep(Step::Region, f.wizard);  // no short name: MeshCore's nodes have one name
    TEST_ASSERT_TRUE(f.wizard.next());
    assertStep(Step::Timezone, f.wizard);
    TEST_ASSERT_TRUE(f.wizard.next());
    assertStep(Step::Done, f.wizard);
    TEST_ASSERT_FALSE(f.wizard.finished());
    TEST_ASSERT_TRUE(f.wizard.next());
    TEST_ASSERT_TRUE(f.wizard.finished());
}

void test_nothing_is_saved_until_the_end() {
    Fixture f;
    for (int i = 0; i < 4; i++) f.wizard.next();  // to Done, not past it
    TEST_ASSERT_FALSE(f.settings.getBool(Setting::SetupDone));
    TEST_ASSERT_FALSE(f.settings.getBool(Setting::RegionConfirmed));
    TEST_ASSERT_TRUE(f.store.ints.empty() && f.store.strings.empty());
}

void test_finishing_saves_names_region_timezone_and_marks_setup_done() {
    Fixture f;
    f.wizard.next();
    f.wizard.editor().setText("Cl\xC3\xA9ment");
    f.wizard.next();
    f.wizard.next();  // region
    f.wizard.selectChoice(1);  // second timezone
    f.wizard.next();
    f.wizard.next();
    TEST_ASSERT_EQUAL_STRING("Cl\xC3\xA9ment", f.settings.getString(Setting::LongName).c_str());
    TEST_ASSERT_EQUAL_STRING("EU868", f.settings.getString(Setting::Region).c_str());
    TEST_ASSERT_TRUE(f.settings.getBool(Setting::RegionConfirmed));
    TEST_ASSERT_TRUE(f.settings.getBool(Setting::SetupDone));
    TEST_ASSERT_TRUE(f.settings.getString(Setting::Timezone) != "CET-1CEST,M3.5.0,M10.5.0/3");
}

void test_empty_name_cannot_advance_and_explains_why() {
    Fixture f;
    f.wizard.next();
    f.wizard.editor().setText("");
    TEST_ASSERT_FALSE(f.wizard.next());
    assertStep(Step::LongName, f.wizard);
    TEST_ASSERT_FALSE(f.wizard.error().empty());
}

void test_back_returns_to_the_previous_step_keeping_input() {
    Fixture f;
    f.wizard.next();
    f.wizard.editor().setText("Alice");
    f.wizard.next();
    f.wizard.back();
    assertStep(Step::LongName, f.wizard);
    TEST_ASSERT_EQUAL_STRING("Alice", f.wizard.editor().text().c_str());
    f.wizard.back();
    f.wizard.back();
    assertStep(Step::Welcome, f.wizard);
}

void test_region_step_offers_eu868_then_us915() {
    Fixture f;
    f.wizard.next();
    f.wizard.next();
    TEST_ASSERT_EQUAL(2, f.wizard.choiceCount());
    TEST_ASSERT_EQUAL(0, f.wizard.selectedChoice());  // EU868 stays the default
    TEST_ASSERT_TRUE(f.wizard.choiceLabel(0).find("EU868") != std::string::npos);
    TEST_ASSERT_TRUE(f.wizard.choiceLabel(1).find("US915") != std::string::npos);
}

// Choosing US915 keeps and confirms it; the radio takes it at the next start (region_plan.h), so until then the
// device doesn't transmit.
void test_choosing_us915_saves_it_and_transmits_after_a_restart() {
    Fixture f;
    f.wizard.next();
    f.wizard.next();  // to the Region
    f.wizard.selectChoice(1);
    f.wizard.next();
    f.wizard.next();
    f.wizard.next();
    TEST_ASSERT_TRUE(f.wizard.finished());
    TEST_ASSERT_EQUAL_STRING("US915", f.settings.getString(Setting::Region).c_str());
    TEST_ASSERT_TRUE(f.settings.regionConfirmed());
    TEST_ASSERT_FALSE(f.settings.getBool(Setting::RegionConfirmed));  // EU868's flag: older firmware reads it
    TEST_ASSERT_FALSE(f.settings.canTransmit());
    roro::lora::selectRegion(f.settings.getString(Setting::Region));
    TEST_ASSERT_TRUE(f.settings.canTransmit());
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_walks_through_every_step_with_defaults);
    RUN_TEST(test_nothing_is_saved_until_the_end);
    RUN_TEST(test_finishing_saves_names_region_timezone_and_marks_setup_done);
    RUN_TEST(test_empty_name_cannot_advance_and_explains_why);
    RUN_TEST(test_back_returns_to_the_previous_step_keeping_input);
    RUN_TEST(test_region_step_offers_eu868_then_us915);
    RUN_TEST(test_choosing_us915_saves_it_and_transmits_after_a_restart);
    return UNITY_END();
}
