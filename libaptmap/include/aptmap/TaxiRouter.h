#pragma once

// Taxi route planning (no UI dependency): shortest suitable path from a point
// (the aircraft) to a point (a parking position, a runway threshold) along
// the airport's taxi route network (apt.dat 1201/1202), or - for airports
// without one - along the painted guide lines (taxiway centrelines and
// parking lead-in lines).

#include "aptmap/MapGeometry.h"

#include "aptdat/Airport.h"

#include <string>
#include <vector>

namespace aptmap {

struct TaxiRoute {
    enum class Source { Network, Lines };

    bool                     ok = false;
    std::string              error;     // why no route was found (ok = false)
    Source                   source = Source::Network;
    std::vector<Vec2>        points;    // local metres: from, the path, to
    std::vector<std::string> taxiways;  // names along the way (network only; repeats merged)
    double                   lengthM = 0.0;
};

struct RouteOptions {
    double runwayCostFactor = 5.0;  // runway edges count this many times their length
    double maxAttachM = 300.0;      // from / to farther than this from the graph: no route
    double lineSnapM = 6.0;         // guide lines: an end this close to another line joins it
    double lineMergeM = 1.5;        // guide lines: points this close are one node
};

// Plans a route from `from` to `to` (local metres of `geometry`). Uses the taxi
// network if the airport has one, else the guide lines in `geometry`.
TaxiRoute planTaxiRoute(const aptdat::Airport &airport, const MapGeometry &geometry, Vec2 from, Vec2 to,
                        const RouteOptions &options = {});

} // namespace aptmap
