#pragma once

// In-memory model of one airport parsed from apt.dat (format 1000-1200).
// Plain data in geographic coordinates; no X-Plane SDK and no rendering here.
// Numeric codes (surface, line and light types, ...) are kept as in apt.dat.

#include <array>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace aptdat {

struct LatLon {
    double lat = 0.0;
    double lon = 0.0;

    bool operator==(const LatLon &) const = default;
};

// ---------------------------------------------------------------------------
// Runways and helipads (rows 100, 101, 102)
// ---------------------------------------------------------------------------

struct RunwayEnd {
    std::string name;            // e.g. "09L"
    LatLon      threshold;
    double      displacedM = 0.0;
    double      overrunM = 0.0;  // blast pad / stopway
    int         markings = 0;
    int         approachLights = 0;
    bool        tdzLights = false;
    int         reil = 0;
};

enum class RunwayType { Land, Water };

struct Runway {
    RunwayType               type = RunwayType::Land;
    double                   widthM = 0.0;
    int                      surface = 0;      // 1 asphalt, 2 concrete, 3 grass, ... (13 water)
    int                      shoulder = 0;
    double                   smoothness = 0.25;
    bool                     centreLights = false;
    int                      edgeLights = 0;
    bool                     distanceSigns = false;
    bool                     buoys = false;    // water runways
    std::array<RunwayEnd, 2> ends;
};

struct Helipad {
    std::string name;            // e.g. "H1"
    LatLon      centre;
    double      headingDeg = 0.0;
    double      lengthM = 0.0;
    double      widthM = 0.0;
    int         surface = 0;
    int         markings = 0;
    int         shoulder = 0;
    double      smoothness = 0.25;
    int         edgeLights = 0;
};

// ---------------------------------------------------------------------------
// Pavements, linear features and boundaries (rows 110/120/130 + 111-116)
// ---------------------------------------------------------------------------

// One node of a path. `control` is the Bezier control point of rows 112/114/116:
// it shapes the curve leaving the node; its mirror (2*pos - control) shapes the
// curve arriving at the node. lineType/lightType apply to the segment that
// leaves the node (0 = none).
struct PathNode {
    LatLon                pos;
    std::optional<LatLon> control;
    int                   lineType = 0;    // 1..99 (painted lines, e.g. 1 = taxiway centreline)
    int                   lightType = 0;   // 101..199 (e.g. 101 = green centreline lights)
};

struct Path {
    std::vector<PathNode> nodes;
    bool                  closed = false;  // ended with 113/114 (ring) vs 115/116 (open chain)
};

struct Pavement {
    std::string       name;
    int               surface = 0;
    double            smoothness = 0.25;
    double            textureHeadingDeg = 0.0;
    std::vector<Path> rings;               // rings[0] = outer boundary, others = holes
};

struct LinearFeature {
    std::string       name;
    std::vector<Path> paths;
};

struct Boundary {
    std::string       name;
    std::vector<Path> rings;
};

// ---------------------------------------------------------------------------
// Taxi routing network (rows 1201, 1202, 1204)
// ---------------------------------------------------------------------------

enum class TaxiNodeUsage { Both, Dest, Init, Junction };

struct TaxiNode {
    int           id = 0;
    LatLon        pos;
    TaxiNodeUsage usage = TaxiNodeUsage::Both;
    std::string   name;
};

enum class ActiveZoneKind { Arrival, Departure, Ils };

struct ActiveZone {
    ActiveZoneKind           kind = ActiveZoneKind::Departure;
    std::vector<std::string> runways;      // e.g. {"04", "22"}
};

struct TaxiEdge {
    int                     from = 0;      // TaxiNode::id
    int                     to = 0;
    bool                    oneWay = false;
    bool                    isRunway = false;
    char                    widthClass = 0; // 'A'..'F' from "taxiway_X", 0 if unspecified
    std::string             name;           // taxiway name, may be empty
    std::vector<ActiveZone> activeZones;
};

// ---------------------------------------------------------------------------
// Startup locations, frequencies, signs (rows 1300/1301, 15, 50-56/1050-1056, 20)
// ---------------------------------------------------------------------------

enum class StartupType { Gate, Hangar, TieDown, Misc };

struct StartupLocation {
    LatLon                   pos;
    double                   headingDeg = 0.0;
    StartupType              type = StartupType::Misc;
    std::string              aircraftTypes;  // e.g. "jets|turboprops", "all"; empty for row 15
    std::string              name;
    // 1301 metadata (optional)
    char                     widthClass = 0; // 'A'..'F'
    std::string              operationType;  // "airline", "cargo", "general_aviation", ...
    std::vector<std::string> airlines;       // ICAO airline codes, e.g. "dlh"
};

enum class FrequencyType { Atis, Unicom, Delivery, Ground, Tower, Approach, Departure };

struct Frequency {
    FrequencyType type = FrequencyType::Unicom;
    std::uint32_t kHz = 0;                   // e.g. 118275 for 118.275 MHz
    std::string   name;
};

struct Sign {
    LatLon      pos;
    double      headingDeg = 0.0;
    int         size = 0;
    std::string text;                        // raw sign code, e.g. "{@Y}F{^r}"
};

// ---------------------------------------------------------------------------
// Airport
// ---------------------------------------------------------------------------

struct Airport {
    std::string ident;           // apt.dat ident (row 1/16/17), e.g. "EDDM"
    std::string name;
    int         rowCode = 1;     // 1 = land, 16 = seaplane base, 17 = heliport
    double      elevationFt = 0.0;

    // 1302 datum, else centre of the first runway/helipad; hasReference=false if neither.
    LatLon      reference;
    bool        hasReference = false;

    std::map<std::string, std::string> metadata;  // all 1302 rows (icao_code, city, ...)

    std::vector<Runway>          runways;
    std::vector<Helipad>         helipads;
    std::vector<Pavement>        pavements;
    std::vector<LinearFeature>   linearFeatures;
    std::vector<Boundary>        boundaries;
    std::vector<TaxiNode>        taxiNodes;
    std::vector<TaxiEdge>        taxiEdges;
    std::vector<StartupLocation> startupLocations;
    std::vector<Frequency>       frequencies;
    std::vector<Sign>            signs;
    // Not parsed yet: 14 viewpoint, 18 beacon, 19 windsock, 21 PAPI/VASI,
    // 1000-1110 ATC flows, 1206 ground vehicle edges, 1400/1401/1500 trucks/jetways.

    std::string icaoCode() const;    // metadata "icao_code" or empty
};

// Bezier-flattened coordinates of a path. Each curved segment is split into
// equal parameter steps, about maxSegmentM metres each (estimated from the
// control polygon; individual pieces can be somewhat longer, at most 64 steps
// per segment). Straight segments are not subdivided. Closed paths do not
// repeat the first point at the end.
std::vector<LatLon> tessellate(const Path &path, double maxSegmentM = 5.0);

} // namespace aptdat
