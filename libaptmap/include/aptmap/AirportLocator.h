#pragma once

// Finds "the current airport" for an aircraft position:
//   1. an airport whose area contains the aircraft (the current one is kept
//      while it still does, so overlapping airports don't flicker), else
//   2. the nearest airport whose area is within maxDistanceM, else none.
// An airport's area is its boundary (row 130) or, without one, the convex
// hull of its pavements, runways, taxi network and parking positions.
// Areas are loaded lazily through a callback and cached.

#include "aptdat/Airport.h"
#include "aptdat/AirportIndex.h"

#include <functional>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace aptmap {

struct AirportArea {
    std::vector<std::vector<aptdat::LatLon>> polygons; // inside any polygon = inside the airport
};

AirportArea computeArea(const aptdat::Airport &airport);

// (namespace scope: GCC rejects a nested struct with member initialisers as a default argument)
struct AirportLocatorConfig {
    double searchRadiusM = 15000.0;  // candidates: airport reference within this radius
    double maxDistanceM = 1852.0;    // outside every area: nearest area within this distance
    int    maxLoadsPerUpdate = 2;    // bounds the work per update() call
};

class AirportLocator {
public:
    using Config = AirportLocatorConfig;

    using AreaLoader = std::function<std::optional<AirportArea>(const aptdat::IndexedAirport &)>;

    struct Result {
        const aptdat::IndexedAirport *airport = nullptr; // nullptr = no airport in range
        double distanceM = 0.0;                          // to the area, 0 when inside
        bool   inside = false;
        bool   pending = false; // areas still loading; airport/inside are from the previous update
    };

    AirportLocator(const aptdat::AirportIndex &index, AreaLoader loader, Config config = {});

    Result update(const aptdat::LatLon &aircraft);
    const Result &current() const { return current_; }

private:
    const aptdat::AirportIndex &index_;
    AreaLoader                  loader_;
    Config                      config_;
    Result                      current_;
    std::unordered_map<std::string, std::optional<AirportArea>> cache_;
};

// Distance in metres from `p` to the area (0 if inside).
double distanceToArea(const AirportArea &area, const aptdat::LatLon &p);

} // namespace aptmap
