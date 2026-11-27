#pragma once

// Map symbols for aircraft: size as drawn and hit testing (no UI dependency;
// MapRenderer draws with these sizes).

#include "aptmap/Camera.h"

#include <span>

namespace aptmap {

// Aircraft symbol: position in local metres, true heading, real length.
struct AircraftMarker {
    Vec2  pos;
    float headingDeg = 0.0f;
    float lengthM = 30.0f;
};

// Length in screen pixels of an aircraft symbol as drawn at `metresPerPixel`.
float aircraftSymbolPx(const AircraftMarker &aircraft, double metresPerPixel);

// Index of the aircraft whose symbol is under `point` (viewport pixels, y
// down): within half the symbol length (at least 8 px) of its position; the
// nearest one if several; -1 if none.
int aircraftAt(std::span<const AircraftMarker> aircraft, const Camera &camera, Vec2 viewportSize, Vec2 point);

} // namespace aptmap
