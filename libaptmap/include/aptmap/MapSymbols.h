#pragma once

// Map symbols for aircraft and parking positions: size as drawn, hit testing
// and hover label text (no UI dependency; MapRenderer draws with these sizes).

#include "aptmap/Camera.h"
#include "aptmap/MapGeometry.h"

#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace aptmap {

// Aircraft symbol: position in local metres, true heading, real length.
struct AircraftMarker {
    Vec2  pos;
    float headingDeg = 0.0f;
    float lengthM = 30.0f;
    bool  airborne = false; // other aircraft: drawn in the "in the air" colours
};

// Length in screen pixels of an aircraft symbol as drawn at `metresPerPixel`.
float aircraftSymbolPx(const AircraftMarker &aircraft, double metresPerPixel);

// Index of the aircraft whose symbol is under `point` (viewport pixels, y
// down): within half the symbol length (at least 8 px) of its position; the
// nearest one if several; -1 if none.
int aircraftAt(std::span<const AircraftMarker> aircraft, const Camera &camera, Vec2 viewportSize, Vec2 point);

// Parking positions are drawn below kParkingMaxMetresPerPixel only: as
// arrows (parking heading) below kParkingArrowMaxMetresPerPixel, coarser as
// small dots (arrows would merge on busy aprons).
constexpr double kParkingArrowMaxMetresPerPixel = 4.0;
constexpr double kParkingMaxMetresPerPixel = 8.0;

// Size in screen pixels of a parking position symbol at `metresPerPixel`
// (arrow length, or dot diameter).
float parkingSymbolPx(double metresPerPixel);

// Index of the parking position whose symbol is under `point` (as
// aircraftAt; at least 8 px); -1 if none or the symbols are not drawn at this scale.
int parkingAt(std::span<const StartupShape> startups, const Camera &camera, Vec2 viewportSize, Vec2 point);

// Hover label of a parking position: the name (or its type if unnamed), then,
// if the scenery gives them, size class and operation type on a second line:
// "Gate 31\nB, Airline".
std::string parkingLabel(const StartupShape &startup);

// ICAO aerodrome reference code letter for a wingspan (m): A < 15, B < 24,
// C < 36, D < 52, E < 65, else F; 0 for an unknown (<= 0) span.
char sizeClassForWingspan(double wingspanM);
// Largest wingspan (m) of a class: A 15, B 24, C 36, D 52, E 65, F 80; 0 if none.
double maxWingspanForClass(char sizeClass);

// Index of the taxi network segment within 6 px of `point` (viewport
// pixels), the nearest if several; -1 if none.
int taxiEdgeAt(std::span<const TaxiEdgeShape> edges, const Camera &camera, Vec2 viewportSize, Vec2 point);
// Hover label of a taxi network segment: its name ("Runway 08L/26R" for
// runway segments), then the width class with the largest wingspan:
// "A3\nC (36 m)", plus "one-way" if so.
std::string taxiEdgeLabel(const TaxiEdgeShape &edge);

// Short name of an operation type: "GA", "Airline", "Cargo", "Mil"; "Other" for Unknown.
const char *parkingUseName(ParkingUse use);

// Name of a parking position for lists: its name, or its type if unnamed.
std::string parkingName(const StartupShape &startup);

// Natural order: runs of digits compare by value ("A2" < "A10" < "B1"),
// letters case-insensitively.
bool naturalLess(std::string_view a, std::string_view b);

// Parking positions grouped by operation type in the order GA, Airline,
// Cargo, Mil, then those without one; each group in natural name order;
// empty groups left out. Indices into `startups`.
struct ParkingGroup {
    ParkingUse       use = ParkingUse::Unknown;
    std::vector<int> indices;
};
std::vector<ParkingGroup> groupParkings(std::span<const StartupShape> startups);

} // namespace aptmap
