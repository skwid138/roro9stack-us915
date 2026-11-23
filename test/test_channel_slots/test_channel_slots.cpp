#include <unity.h>

#include <string>
#include <vector>

#include "mesh_channels.h"
#include "slot_map.h"

using namespace roro;
using companion::SlotMap;
using mesh::ChannelSpec;

void setUp() {}
void tearDown() {}

static ChannelSpec hashtag(const char* name) {
    ChannelSpec c;
    TEST_ASSERT_TRUE(mesh::hashtagChannel(name, c));
    return c;
}

static ChannelSpec secret(const char* name) {
    ChannelSpec c;
    TEST_ASSERT_TRUE(mesh::privateChannel(name, "00112233445566778899aabbccddeeff", c));
    return c;
}

// The edit rules, once: Public stays first, names are unique, 8 at most.
void test_a_channel_is_added_once_and_to_eight_at_most() {
    std::vector<ChannelSpec> list = {mesh::publicChannel()};
    std::string why;
    TEST_ASSERT_TRUE(mesh::addChannel(list, hashtag("#a"), &why));
    TEST_ASSERT_FALSE(mesh::addChannel(list, hashtag("#a"), &why));
    TEST_ASSERT_EQUAL_STRING("there is already a channel #a", why.c_str());
    for (char n = 'b'; list.size() < mesh::kMaxChannels; ++n) TEST_ASSERT_TRUE(mesh::addChannel(list, hashtag((std::string("#") + n).c_str())));
    TEST_ASSERT_FALSE(mesh::addChannel(list, hashtag("#z"), &why));
    TEST_ASSERT_EQUAL_STRING("8 channels at most, Public included", why.c_str());
    TEST_ASSERT_EQUAL((int)mesh::kMaxChannels, (int)list.size());
}

void test_public_stays_and_a_removal_names_one_there() {
    std::vector<ChannelSpec> list = {mesh::publicChannel(), hashtag("#a")};
    std::string why;
    TEST_ASSERT_FALSE(mesh::removeChannel(list, "Public", &why));
    TEST_ASSERT_EQUAL_STRING("Public stays", why.c_str());
    TEST_ASSERT_FALSE(mesh::removeChannel(list, "#b", &why));
    TEST_ASSERT_TRUE(mesh::removeChannel(list, "#a", &why));
    TEST_ASSERT_EQUAL(1, (int)list.size());
}

void test_a_replacement_keeps_public_first_and_names_unique() {
    std::vector<ChannelSpec> list = {mesh::publicChannel(), hashtag("#a"), hashtag("#b")};
    TEST_ASSERT_FALSE(mesh::replaceChannel(list, 0, hashtag("#c")));
    TEST_ASSERT_FALSE(mesh::replaceChannel(list, 1, mesh::publicChannel()));
    TEST_ASSERT_FALSE(mesh::replaceChannel(list, 1, hashtag("#b")));
    TEST_ASSERT_FALSE(mesh::replaceChannel(list, 3, hashtag("#c")));
    TEST_ASSERT_TRUE(mesh::replaceChannel(list, 1, secret("priv")));
    TEST_ASSERT_EQUAL_STRING("priv", list[1].name.c_str());
    TEST_ASSERT_TRUE(mesh::replaceChannel(list, 1, secret("priv")));  // itself again
}

// The app's slots: first as the device's list, then each channel stays in its own.
void test_slots_start_as_the_list() {
    SlotMap m;
    m.rebind({"Public", "priv", "#open"});
    TEST_ASSERT_EQUAL(0, m.indexOf(0));
    TEST_ASSERT_EQUAL(1, m.indexOf(1));
    TEST_ASSERT_EQUAL(2, m.indexOf(2));
    TEST_ASSERT_EQUAL(-1, m.indexOf(3));
    TEST_ASSERT_EQUAL(-1, m.indexOf(companion::kMaxChannels));
    TEST_ASSERT_EQUAL(2, m.slotOf(2));
}

// The re-check's case: "priv" left on the device, the app still shows it in slot 1. A post to slot 1 must not go
// out on #open, which anyone who guesses the name reads.
void test_a_channel_leaving_empties_its_slot_and_moves_no_other() {
    SlotMap m;
    m.rebind({"Public", "priv", "#open"});
    m.rebind({"Public", "#open"});
    TEST_ASSERT_EQUAL(-1, m.indexOf(1));  // empty: a send to it is refused
    TEST_ASSERT_EQUAL(1, m.indexOf(2));   // #open, now the list's second, still in slot 2
    TEST_ASSERT_EQUAL(2, m.slotOf(1));    // what #open hears goes to the app as slot 2
}

void test_a_new_channel_takes_the_first_empty_slot() {
    SlotMap m;
    m.rebind({"Public", "priv", "#open"});
    m.rebind({"Public", "#open"});
    m.rebind({"Public", "#open", "#new"});
    TEST_ASSERT_EQUAL(2, m.indexOf(1));  // #new, in the slot priv left
    TEST_ASSERT_EQUAL(1, m.indexOf(2));
    TEST_ASSERT_EQUAL(1, m.slotOf(2));
}

void test_the_app_putting_a_channel_in_a_slot_keeps_it_there() {
    SlotMap m;
    m.rebind({"Public", "#a"});
    m.bind(5, "#b");
    m.rebind({"Public", "#a", "#b"});
    TEST_ASSERT_EQUAL(2, m.indexOf(5));
    TEST_ASSERT_EQUAL(-1, m.indexOf(2));
    TEST_ASSERT_EQUAL(5, m.slotOf(2));
    m.bind(1, "#c");  // in place of #a
    m.rebind({"Public", "#c", "#b"});
    TEST_ASSERT_EQUAL(1, m.indexOf(1));
    TEST_ASSERT_EQUAL(1, m.slotOf(1));
}

void test_a_new_order_moves_no_slot() {
    SlotMap m;
    m.rebind({"Public", "#a", "#b"});
    m.rebind({"Public", "#b", "#a"});  // the same channels, another order
    TEST_ASSERT_EQUAL(2, m.indexOf(1));  // #a still in slot 1
    TEST_ASSERT_EQUAL(1, m.indexOf(2));
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_a_channel_is_added_once_and_to_eight_at_most);
    RUN_TEST(test_public_stays_and_a_removal_names_one_there);
    RUN_TEST(test_a_replacement_keeps_public_first_and_names_unique);
    RUN_TEST(test_slots_start_as_the_list);
    RUN_TEST(test_a_channel_leaving_empties_its_slot_and_moves_no_other);
    RUN_TEST(test_a_new_channel_takes_the_first_empty_slot);
    RUN_TEST(test_the_app_putting_a_channel_in_a_slot_keeps_it_there);
    RUN_TEST(test_a_new_order_moves_no_slot);
    return UNITY_END();
}
