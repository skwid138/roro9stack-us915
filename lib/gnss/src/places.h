#pragma once

#include <cstddef>
#include <string>
#include <vector>

namespace roro::gnss {

// A Place (issue #16): somewhere the user marked, to be led back to by the Compass.
struct Place {
    std::string name;
    double latitude = 0, longitude = 0;
};

constexpr const char* kPlacesPath = "/gnss/places.gpx";
constexpr size_t kMaxPlaces = 50;
constexpr size_t kPlaceNameBytes = 24;

// The Places are kept as GPX waypoints, so a map program opens the file, and a file made by one
// is read here: every <wpt> with a latitude and a longitude, named by its <name>.
std::vector<Place> parsePlaces(const std::string& gpx);
std::string placesGpx(const std::vector<Place>& places);

}  // namespace roro::gnss
