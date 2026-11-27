#pragma once

// Map camera: which local point is at the viewport centre, scale and rotation.
// Screen coordinates are pixels with y pointing down, relative to the
// viewport's top-left corner.

#include "aptmap/MapGeometry.h"
#include "aptmap/Projection.h"

#include <span>

namespace aptmap {

struct Camera {
    Vec2   centre;                 // local metres shown at the viewport centre
    double metresPerPixel = 1.0;
    double headingUpDeg = 0.0;     // true heading shown at the top (0 = north up)

    Vec2 toScreen(Vec2 local, Vec2 viewportSize) const;
    Vec2 toLocal(Vec2 screen, Vec2 viewportSize) const;

    // Zoom by factor (>1 = closer), keeping the local point under `screen` fixed.
    void zoomAt(Vec2 screen, double factor, Vec2 viewportSize);
    // Move the map by a screen-space delta (drag).
    void pan(Vec2 screenDelta);
    // Rotate around the viewport centre.
    void rotate(double degrees);
    // Centre on bounds and choose a scale so they fit with a margin (fraction),
    // at the current rotation.
    void fit(const Bounds &bounds, Vec2 viewportSize, double margin = 0.05);
    // Same for a set of points (e.g. MapGeometry::outline): tight at any
    // rotation, centred on their extent as seen on screen.
    void fit(std::span<const Vec2> points, Vec2 viewportSize, double margin = 0.05);

    static constexpr double kMinMetresPerPixel = 0.02;
    static constexpr double kMaxMetresPerPixel = 200.0;
};

} // namespace aptmap
