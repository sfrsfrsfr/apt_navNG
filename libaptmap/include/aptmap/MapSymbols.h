#pragma once

// Map symbols for aircraft and parking positions: size as drawn, hit testing
// and hover label text (no UI dependency; MapRenderer draws with these sizes).

#include "aptmap/Camera.h"
#include "aptmap/MapGeometry.h"

#include <span>
#include <string>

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

} // namespace aptmap
