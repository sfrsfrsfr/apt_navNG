#pragma once

// Render-ready geometry of one airport in local metres (see Projection.h):
// triangulated pavements, runway rectangles, painted lines split by type,
// taxi network, startup locations and pre-placed taxiway labels.
// Built once per airport; contains no rendering API.

#include "aptmap/Projection.h"

#include "aptdat/Airport.h"

#include <algorithm>
#include <array>
#include <limits>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace aptmap {

enum class SurfaceClass { Hard, Soft, Water, Transparent };
SurfaceClass classifySurface(int surfaceCode);

// Painted line categories (apt.dat line type codes collapsed for a map).
enum class LineClass { Centreline, Edge, RunwayHold, OtherHold, White, Red, Orange, Blue, Green, Other };
LineClass classifyLine(int lineType);
// Taxiway markings: yellow (1-14, 19, black-bordered 51-64) and coloured
// (red, orange, blue, green: 30-42, 80-92); the rest (roads 20-25 / 70-75,
// unknown types) are "other".
bool isTaxiLine(int lineType);
// Lines aircraft follow: taxiway centrelines (1, 7, 10 and their black-bordered
// 51, 57, 60) and parking lead-in lines (8, 9, 58, 59).
bool isGuideLine(int lineType);
// Painted width in metres of an apt.dat line type, as X-Plane draws it. For
// the black-bordered variants (51..92) the coloured part only: the border is
// not drawn on the map. Unknown types: 0.3 m.
float lineWidthMetres(int lineType);

struct Bounds {
    Vec2 min{1e30f, 1e30f};
    Vec2 max{-1e30f, -1e30f};

    bool valid() const { return min.x <= max.x && min.y <= max.y; }
    void add(Vec2 p);
    void add(const Bounds &b);
    bool intersects(const Bounds &o) const
    {
        return min.x <= o.max.x && o.min.x <= max.x && min.y <= o.max.y && o.min.y <= max.y;
    }
    bool contains(Vec2 p) const { return p.x >= min.x && p.x <= max.x && p.y >= min.y && p.y <= max.y; }
};

struct Mesh {
    std::vector<Vec2>          vertices;
    std::vector<std::uint32_t> indices;  // triangles
};

struct AreaShape {
    SurfaceClass                   surface = SurfaceClass::Hard;
    Mesh                           mesh;        // curves flattened at GeometryOptions::curveSegmentM
    Mesh                           coarseMesh;  // curves flattened at coarseCurveSegmentM (zoomed out)
    std::vector<std::vector<Vec2>> outlines;    // flattened rings (outer first)
    Bounds                         bounds;
};

struct LineShape {
    LineClass         cls = LineClass::Other;
    float             widthM = 0.3f;          // painted width (lineWidthMetres)
    bool              guide = false;          // aircraft follow it (isGuideLine): taxi route fallback
    bool              taxi = false;           // taxiway / coloured marking (isTaxiLine): "Taxi lines", else "Other lines"
    std::vector<Vec2> points;                 // polyline; closed rings repeat the first point
    Bounds            bounds;
    // Simplified copies for drawing zoomed out (Douglas-Peucker with
    // kLineLodToleranceM[i]); pick one with linePointsFor().
    std::array<std::vector<Vec2>, 3> simplified;
};

// Tolerances (m) of LineShape::simplified: a copy deviates at most this much.
inline constexpr std::array<float, 3> kLineLodToleranceM{0.5f, 1.5f, 4.0f};

// Polyline with every point whose removal moves the line by more than
// `toleranceM` kept (Douglas-Peucker); first and last point always kept.
std::vector<Vec2> simplifyPolyline(const std::vector<Vec2> &points, float toleranceM);

// The points to draw a line with at `metresPerPixel`: the coarsest
// simplified copy that stays within half a pixel, else the full line.
const std::vector<Vec2> &linePointsFor(const LineShape &line, double metresPerPixel);

// Taxiway edge lights along a painted line or pavement edge (apt.dat light
// codes 102 = blue, 106 = red).
enum class EdgeLight { Blue, Red };

struct LightShape {
    EdgeLight         colour = EdgeLight::Blue;
    std::vector<Vec2> points; // polyline the lights stand along
    Bounds            bounds;
};

struct Polyline {
    std::vector<Vec2> points;
    Bounds            bounds;
};

struct RunwayShape {
    std::array<Vec2, 4>        corners;       // e0+p, e1+p, e1-p, e0-p
    std::array<Vec2, 2>        ends;          // thresholds as in apt.dat (the runway itself)
    // Blast pads beyond each end (apt.dat overrun length, 0 = none): corners
    // like `corners`, from the end outwards (end+p, outer+p, outer-p, end-p)
    std::array<float, 2>               blastPadM{};
    std::array<std::array<Vec2, 4>, 2> blastPads{};
    // Displaced threshold of each end (apt.dat, metres from the end inwards; 0 = none)
    std::array<float, 2>               displacedM{};
    // Paved shoulders beside the runway and its blast pads (0 m = none):
    // left and right of ends[0] -> ends[1], each from the runway edge outwards
    float                              shoulderM = 0.0f;
    std::array<std::array<Vec2, 4>, 2> shoulders{};

    // Landing threshold of end `i`: the end moved inwards by its displacement
    Vec2 threshold(std::size_t i) const
    {
        const Vec2 d = ends[1] - ends[0];
        const float len = length(d);
        if (len <= 0.0f || displacedM[i] <= 0.0f) {
            return ends[i];
        }
        return ends[i] + d * ((i == 0 ? displacedM[i] : -displacedM[i]) / len);
    }
    // End `i` including its blast pad (labels go beyond it)
    Vec2 outerEnd(std::size_t i) const
    {
        const Vec2 d = ends[1] - ends[0];
        const float len = length(d);
        if (len <= 0.0f || blastPadM[i] <= 0.0f) {
            return ends[i];
        }
        return ends[i] + d * ((i == 0 ? -blastPadM[i] : blastPadM[i]) / len);
    }
    std::array<std::string, 2> names;
    float                      widthM = 0.0f;
    float                      lengthM = 0.0f;
    SurfaceClass               surface = SurfaceClass::Hard;
};

struct HelipadShape {
    std::array<Vec2, 4> corners;
    Vec2                centre;
    std::string         name;
};

struct TaxiEdgeShape {
    Vec2        a, b;
    bool        isRunway = false;
    bool        inActiveZone = false;
    std::string name;
    char        widthClass = 0;  // ICAO class 'A'..'F' ("taxiway_X"), 0 = not given
    bool        oneWay = false;  // only from a to b
};

// Operation type of a parking position (apt.dat row 1301).
enum class ParkingUse { Unknown, GeneralAviation, Airline, Cargo, Military };
ParkingUse parkingUse(std::string_view operationType); // "airline" -> Airline; unknown/"none" -> Unknown

struct StartupShape {
    Vec2                pos;
    float               headingDeg = 0.0f;
    aptdat::StartupType type = aptdat::StartupType::Misc;
    std::string         name;
    char                widthClass = 0;  // ICAO size class 'A'..'F'; 0 = not given (row 1301)
    ParkingUse          use = ParkingUse::Unknown; // from the row 1301 operation type
};

struct Label {
    Vec2        pos;
    std::string text;
    // Taxiway labels: distance (m) to the nearest label of the same taxiway
    // that ranks before this one (a longer stretch); infinite for the first.
    // Shown only at scales whose spacing (taxiwayLabelSpacingM) is no more.
    float       spacingM = std::numeric_limits<float>::infinity();
};

// Minimum distance between labels of the same taxiway at `metresPerPixel`:
// kTaxiLabelSpacingPx on screen, at most kTaxiLabelMaxSpacingM - so zoomed in,
// every stretch between junctions gets its name, zoomed out fewer do.
constexpr double kTaxiLabelSpacingPx = 60.0;
constexpr double kTaxiLabelMaxSpacingM = 300.0;
inline double taxiwayLabelSpacingM(double metresPerPixel)
{
    return std::min(kTaxiLabelSpacingPx * metresPerPixel, kTaxiLabelMaxSpacingM);
}
// Whether taxiway label `l` is shown at `metresPerPixel`.
inline bool taxiwayLabelShown(const Label &l, double metresPerPixel)
{
    return l.spacingM >= taxiwayLabelSpacingM(metresPerPixel);
}

struct MapGeometry {
    LocalProjection                projection;
    std::vector<Polyline>          boundaries;     // airport boundary rings (closed: first point repeated)
    std::vector<AreaShape>         pavements;
    std::vector<RunwayShape>       runways;
    std::vector<HelipadShape>      helipads;
    std::vector<LineShape>         lines;
    std::vector<LightShape>        edgeLights;     // taxiway edge lights (102 / 106)
    std::vector<TaxiEdgeShape>     taxiEdges;
    std::vector<Label>             taxiwayLabels;  // one per taxiway stretch between junctions (see Label::spacingM)
    std::vector<StartupShape>      startups;
    Bounds                         bounds;
    Bounds                         contentBounds;  // bounds without the airport boundary (else = bounds)
    // Convex hulls (counter-clockwise) of the same: fitting these instead of the
    // bounds keeps a rotated view tight (the bounds' empty corners would stick out)
    std::vector<Vec2>              outline;
    std::vector<Vec2>              contentOutline;
};

// Convex hull of `points` (counter-clockwise, no repeated first point).
std::vector<Vec2> convexHull(std::vector<Vec2> points);

struct GeometryOptions {
    double curveSegmentM = 2.0;      // Bezier flattening step
    double coarseCurveSegmentM = 8.0; // flattening step of the coarse pavement meshes
};

MapGeometry buildMapGeometry(const aptdat::Airport &airport, const GeometryOptions &options = {});

} // namespace aptmap
