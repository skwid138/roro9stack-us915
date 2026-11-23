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

// The Places read from the card, and whether writing them back loses nothing: the file is exactly what
// placesGpx() makes of them (re-check item 8). A map program's file, one cut short, one over kMaxPlaces or
// with waypoints that aren't read is followed but not rewritten: a rewrite would keep only what is read.
struct ParsedPlaces {
    std::vector<Place> places;
    bool whole = true;
};
ParsedPlaces readPlaces(const std::string& gpx);

// The list the Compass leads to, and what may be done to it. The GNSS App keeps only the card around it.
class PlaceBook {
   public:
    void loaded(ParsedPlaces read);  // the card's file, read whole ("" when there is none)
    void forget();                   // the card went: read again next time
    bool isLoaded() const { return loaded_; }
    // "" when a Place may be marked or removed, otherwise why not.
    const char* whyNotChange() const;
    const char* whyNotMark() const;  // also: kMaxPlaces reached
    void add(const std::string& name, double latitude, double longitude);  // the new one is the target
    void remove(int index);                                                   // the target follows its Place
    const std::vector<Place>& places() const { return places_; }
    int target() const { return target_; }  // -1: none
    void setTarget(int index) { target_ = index >= 0 && index < static_cast<int>(places_.size()) ? index : -1; }
    std::string defaultName() const { return "Place " + std::to_string(places_.size() + 1); }
    std::string gpx() const { return placesGpx(places_); }

   private:
    std::vector<Place> places_;
    bool loaded_ = false, whole_ = false;
    int target_ = -1;
};

}  // namespace roro::gnss
