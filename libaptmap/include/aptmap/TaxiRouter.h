#pragma once

// Taxi route planning (no UI dependency): shortest suitable path from a point
// (the aircraft) to a point (a parking position, a runway threshold) along
// the airport's taxi route network (apt.dat 1201/1202), or - for airports
// without one - along the painted guide lines (taxiway centrelines and
// parking lead-in lines).

#include "aptmap/Destination.h"
#include "aptmap/MapGeometry.h"
#include "aptmap/MapSymbols.h" // sizeClassForWingspan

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
    // Size check (network only, aircraft class given): taxiways on the route
    // narrower than the aircraft's class. Only used when there is no route
    // without them; empty otherwise.
    std::vector<std::string> narrowTaxiways;
    bool                     sizeChecked = false; // the route respects the aircraft class (or none was needed)
    char                     aircraftClass = 0;   // the class it was planned for (RouteOptions)
    std::vector<std::string> warnings;            // further notes for the user (e.g. from the caller)
};

struct RouteOptions {
    double runwayCostFactor = 5.0;  // runway edges count this many times their length
    double maxAttachM = 300.0;      // from / to farther than this from the graph: no route
    // From / to are connected to every segment within the nearest distance +
    // attachSlackM (up to maxAttachSegments), so that e.g. a stand whose nearest
    // edge is its one-way exit lane is still reached over its entry lane. The
    // connections count attachCostFactor x their length (nearest preferred).
    double attachSlackM = 40.0;
    int    maxAttachSegments = 6;
    double attachCostFactor = 2.0;
    // With a taxi network: the guide lines within lineRegionM of start or
    // destination are added (each metre counting lineCostFactor, so the network
    // wins where both run side by side) and joined to the network where a line
    // point is within lineJoinM of an edge - the last stretch to a stand then
    // follows its lead-in line instead of a straight leg from the network.
    double lineRegionM = 400.0;
    double lineCostFactor = 1.2;
    double lineJoinM = 5.0;
    double lineAlongOneWayM = 8.0;  // a guide line segment this close to and along a one-way edge takes its direction
    double lineEndJoinM = 50.0;     // dead ends of guide lines (a lead-in ending short of the taxiway; hop costs attachCostFactor)
    // (guide lines crossing a network edge are also joined at the crossing)
    // A network edge connected only as the fallback (farther than attachSlackM
    // beyond the nearest edge, which is a guide line) counts this many times
    // the connection's length: used only if the guide lines lead nowhere.
    double fallbackCostFactor = 20.0;
    double lineSnapM = 6.0;         // guide lines: an end this close to another line joins it
    double lineMergeM = 1.5;        // guide lines: points this close are one node
    // ICAO size class of the aircraft ('A'..'F', 0 = unknown: no check).
    // Taxiways of a smaller class (apt.dat "taxiway_X") are avoided; if there
    // is no route without them, they are used and listed in narrowTaxiways.
    char   aircraftClass = 0;
};


// Plans a route from `from` to `to` (local metres of `geometry`). Uses the taxi
// network if the airport has one, else the guide lines in `geometry`.
TaxiRoute planTaxiRoute(const aptdat::Airport &airport, const MapGeometry &geometry, Vec2 from, Vec2 to,
                        const RouteOptions &options = {});

// Plans from `from` to a destination (runway threshold / parking position);
// for a parking position meant for a smaller size class than
// options.aircraftClass a warning is added to TaxiRoute::warnings.
TaxiRoute planTaxiRouteTo(const aptdat::Airport &airport, const MapGeometry &geometry, Vec2 from,
                          const Destination &to, const RouteOptions &options = {});

} // namespace aptmap
