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

#include <optional>
#include <string>
#include <string_view>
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
    // Manual route (planManualRoute) without a destination yet: the route
    // ends where it joins the last taxiway entered, and that taxiway is given
    // here whole (segments as point pairs a, b, a, b, ...), as where it will
    // be left is not known yet.
    bool                     toDestination = true;
    std::vector<Vec2>        openTaxiway;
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
    double lineAlongM = 8.0;        // a guide line segment this close to and along a network edge takes its taxiway name, runway cost and one-way direction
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
    // Parking destinations: arriving against the stand's heading costs up to
    // this much (scaled by the angle: 0 along it, all of it from 90 degrees
    // off - sideways is as bad as opposite), so a stand reachable from both
    // sides is entered the way it faces. 0 = off.
    double arrivalAgainstHeadingCostM = 300.0;
    // Other parking positions: a piece of route passing within
    // otherStandRadiusM of one costs otherStandCostM more (taxiing through a
    // stand); those within sameStandRadiusM of the start (where the aircraft
    // is parked) or of a parking destination (the stand itself and its
    // alternative positions) do not count. A route that still crosses one
    // names it in the warnings.
    double otherStandRadiusM = 8.0;
    double otherStandCostM = 1000.0;
    double sameStandRadiusM = 20.0;
    // A plain yellow line that is no guide line (apt.dat 2 / 52, painted like
    // a centreline) passing within standLineM of the start or destination
    // stand is followed like a lead-in line (some sceneries mark stands so).
    double standLineM = 2.0;
    // Parking destinations are also connected to the first segment straight
    // behind them (against the stand's heading, within +- behindStandAngleDeg,
    // up to behindStandM away), so the last leg rolls in along the heading
    // where the stand has no lead-in line. 0 m = off.
    double behindStandAngleDeg = 25.0;
    double behindStandM = 120.0;
    // Sharpest turn from one piece of the route to the next (also across short
    // pieces: joins, split stubs); sharper ones - turning back on the spot or
    // looping around - only if there is no other way (then warned about).
    double maxTurnDeg = 120.0;
    // True heading of the aircraft at the start (none = unknown). Away from a
    // parking position (more than sameStandRadiusM; at a stand it may be
    // pushed back) a route leaving behind the aircraft (its first pieces
    // turning more than maxTurnDeg from the heading) costs startTurnBackCostM
    // more, so one ahead is taken unless it is that much longer (warned about).
    std::optional<double> startHeadingDeg;
    double startTurnBackCostM = 1000.0;
    // Runway destinations: the runway is finally entered at most this far off
    // its takeoff direction and not taxied against it (crossing it on the way
    // is fine). Other routes only if there is no such one (then warned about).
    // 180 = off.
    double maxRunwayEntryDeg = 110.0;
    // Manual routes: in the gaps (before the first taxiway entered, between
    // two that do not meet, after the last) everything but the entered
    // taxiways - other taxiways, lines, connections - counts this many times
    // its length, so entered ones that meet are joined directly.
    double offListCostFactor = 3.0;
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

// Manual route as entered: "S, S2, 606" - taxiways in order, then the
// destination (runway end or parking position).
struct ManualRouteSpec {
    std::vector<std::string> taxiways;    // taxiway names as in the scenery
    Destination              destination; // the last entry, if it names a runway end / parking position
    std::vector<std::string> unknown;     // entries before the last that name no taxiway
    std::string              incomplete;  // the last entry, if it names nothing (still being typed)
};

// Parses a comma-separated list. Entries are matched case-insensitively;
// a runway's taxiway name "09/27" also matches "09" and "27". The last
// entry is the destination if it names one (findDestination), even if a
// taxiway has the same name.
ManualRouteSpec parseManualRoute(const MapGeometry &geometry, std::string_view text);

// Plans from `from` along spec.taxiways in their order (each taxiway only
// along itself, one-way edges respected) to spec.destination. Gaps are
// filled: before the first taxiway (from a stand), between two that do not
// meet and after the last one any lanes, lines and other taxiways may be
// used (counting offListCostFactor; other taxiways listed in the warnings). Without a destination the route ends where it joins the last
// taxiway (toDestination false, openTaxiway set). Taxiways too narrow for
// options.aircraftClass are used but listed in narrowTaxiways.
TaxiRoute planManualRoute(const aptdat::Airport &airport, const MapGeometry &geometry, Vec2 from,
                          const ManualRouteSpec &spec, const RouteOptions &options = {});

} // namespace aptmap
