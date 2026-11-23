#include <unity.h>

#include <cmath>
#include <string>

#include "places.h"

using namespace roro::gnss;

void setUp() {}
void tearDown() {}

void test_places_round_trip() {
    std::vector<Place> places = {{"Car", 50.8503123, 4.3517456}, {"Tent <A&B>", -33.9, -151.2}};
    std::string gpx = placesGpx(places);
    TEST_ASSERT_NOT_EQUAL(std::string::npos, gpx.find("<wpt lat=\"50.8503123\" lon=\"4.3517456\"><name>Car</name></wpt>"));
    TEST_ASSERT_NOT_EQUAL(std::string::npos, gpx.find("<name>Tent &lt;A&amp;B&gt;</name>"));
    TEST_ASSERT_NOT_EQUAL(std::string::npos, gpx.find("</gpx>"));
    std::vector<Place> back = parsePlaces(gpx);
    TEST_ASSERT_EQUAL(2, back.size());
    TEST_ASSERT_EQUAL_STRING("Car", back[0].name.c_str());
    TEST_ASSERT_TRUE(std::fabs(back[0].latitude - (50.8503123)) < 1e-7);
    TEST_ASSERT_TRUE(std::fabs(back[0].longitude - (4.3517456)) < 1e-7);
    TEST_ASSERT_EQUAL_STRING("Tent <A&B>", back[1].name.c_str());
    TEST_ASSERT_TRUE(std::fabs(back[1].longitude - (-151.2)) < 1e-7);
}

void test_an_empty_list_is_still_gpx() {
    std::string gpx = placesGpx({});
    TEST_ASSERT_NOT_EQUAL(std::string::npos, gpx.find("<gpx version=\"1.1\""));
    TEST_ASSERT_EQUAL(0, parsePlaces(gpx).size());
    TEST_ASSERT_EQUAL(0, parsePlaces("").size());
}

void test_waypoints_from_a_map_program() {
    std::string gpx =
        "<?xml version='1.0'?>\n<gpx>\n"
        "  <wpt lon='4.40' lat='51.22'>\n    <ele>7</ele>\n    <name>Antwerp</name>\n    <sym>City</sym>\n  </wpt>\n"
        "  <wpt lat=\"50.0\" lon=\"5.0\"/>\n"
        "  <wpt lat=\"95.0\" lon=\"5.0\"><name>Nowhere</name></wpt>\n"
        "  <wpt lat=\"x\" lon=\"5.0\"><name>Broken</name></wpt>\n"
        "  <wpt lat=\"50.5\" lon=\"5.5\"><desc>no name</desc></wpt>\n"
        "  <trk><trkseg><trkpt lat=\"1\" lon=\"2\"><name>not a place</name></trkpt></trkseg></trk>\n"
        "</gpx>\n";
    std::vector<Place> p = parsePlaces(gpx);
    TEST_ASSERT_EQUAL(3, p.size());
    TEST_ASSERT_EQUAL_STRING("Antwerp", p[0].name.c_str());
    TEST_ASSERT_TRUE(std::fabs(p[0].latitude - (51.22)) < 1e-7);
    TEST_ASSERT_TRUE(std::fabs(p[0].longitude - (4.40)) < 1e-7);
    TEST_ASSERT_EQUAL_STRING("Place 2", p[1].name.c_str());
    TEST_ASSERT_EQUAL_STRING("Place 3", p[2].name.c_str());
}

void test_a_cut_file_gives_what_is_whole() {
    std::string gpx = placesGpx({{"A", 1, 2}, {"B", 3, 4}});
    gpx.resize(gpx.find("<name>B"));
    std::vector<Place> p = parsePlaces(gpx);
    TEST_ASSERT_EQUAL(1, p.size());
    TEST_ASSERT_EQUAL_STRING("A", p[0].name.c_str());
}

void test_no_more_than_the_limit() {
    std::vector<Place> many(kMaxPlaces + 10, Place{"P", 1, 2});
    TEST_ASSERT_EQUAL(kMaxPlaces, parsePlaces(placesGpx(many)).size());
}

// What can be written back without losing anything (re-check item 8).
void test_only_a_file_as_this_device_writes_it_is_whole() {
    TEST_ASSERT_TRUE(readPlaces("").whole);  // none yet
    TEST_ASSERT_TRUE(readPlaces(placesGpx({{"A & B", 1.5, -2.25}, {"C", 3, 4}})).whole);
    std::vector<Place> many(kMaxPlaces + 1, Place{"P", 1, 2});
    TEST_ASSERT_FALSE(readPlaces(placesGpx(many)).whole);  // more than are kept
    std::string cut = placesGpx({{"A", 1, 2}, {"B", 3, 4}});
    cut.resize(cut.find("<name>B"));
    ParsedPlaces c = readPlaces(cut);
    TEST_ASSERT_FALSE(c.whole);
    TEST_ASSERT_EQUAL(1, c.places.size());  // still followed
    TEST_ASSERT_FALSE(readPlaces("<gpx><wpt lat=\"1\" lon=\"2\"><ele>7</ele><name>A</name></wpt></gpx>").whole);
}

void test_a_place_book_changes_only_a_whole_list() {
    PlaceBook b;
    TEST_ASSERT_EQUAL_STRING("Not read yet", b.whyNotMark());
    b.loaded(readPlaces("<gpx><wpt lat=\"1\" lon=\"2\"><sym>Flag</sym></wpt></gpx>"));
    TEST_ASSERT_EQUAL(1, b.places().size());
    TEST_ASSERT_NOT_EQUAL(0, (int)std::string(b.whyNotChange()).size());
    b.loaded(readPlaces(""));
    TEST_ASSERT_EQUAL_STRING("", b.whyNotMark());
    for (size_t i = 0; i < kMaxPlaces; i++) b.add("", 1, 2);
    TEST_ASSERT_EQUAL_STRING("Too many places", b.whyNotMark());
    TEST_ASSERT_EQUAL_STRING("", b.whyNotChange());  // removing still may
    TEST_ASSERT_EQUAL_STRING("Place 1", b.places()[0].name.c_str());
    b.forget();
    TEST_ASSERT_FALSE(b.isLoaded());
}

void test_the_target_follows_its_place_when_one_goes() {
    PlaceBook b;
    b.loaded(readPlaces(""));
    b.add("A", 1, 1);
    b.add("B", 2, 2);
    b.add("C", 3, 3);  // the target, at 2
    b.remove(0);
    TEST_ASSERT_EQUAL(1, b.target());
    TEST_ASSERT_EQUAL_STRING("C", b.places()[b.target()].name.c_str());
    b.remove(0);  // before it again
    TEST_ASSERT_EQUAL(0, b.target());
    b.add("D", 4, 4);
    b.setTarget(0);
    b.remove(1);  // after it
    TEST_ASSERT_EQUAL(0, b.target());
    b.remove(0);  // it
    TEST_ASSERT_EQUAL(-1, b.target());
    b.setTarget(5);
    TEST_ASSERT_EQUAL(-1, b.target());
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_places_round_trip);
    RUN_TEST(test_an_empty_list_is_still_gpx);
    RUN_TEST(test_waypoints_from_a_map_program);
    RUN_TEST(test_a_cut_file_gives_what_is_whole);
    RUN_TEST(test_no_more_than_the_limit);
    RUN_TEST(test_only_a_file_as_this_device_writes_it_is_whole);
    RUN_TEST(test_a_place_book_changes_only_a_whole_list);
    RUN_TEST(test_the_target_follows_its_place_when_one_goes);
    return UNITY_END();
}
