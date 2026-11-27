#include "aptmap/MapSymbols.h"

#include <algorithm>

namespace aptmap {

float aircraftSymbolPx(const AircraftMarker &aircraft, double metresPerPixel)
{
    return std::clamp(aircraft.lengthM / static_cast<float>(metresPerPixel), 14.0f, 400.0f);
}

int aircraftAt(std::span<const AircraftMarker> aircraft, const Camera &camera, Vec2 viewportSize, Vec2 point)
{
    if (point.x < 0 || point.y < 0 || point.x >= viewportSize.x || point.y >= viewportSize.y) {
        return -1;
    }
    int best = -1;
    float bestDist = 0.0f;
    for (std::size_t i = 0; i < aircraft.size(); ++i) {
        const float r = std::max(aircraftSymbolPx(aircraft[i], camera.metresPerPixel) * 0.5f, 8.0f);
        const float d = length(camera.toScreen(aircraft[i].pos, viewportSize) - point);
        if (d <= r && (best < 0 || d < bestDist)) {
            best = static_cast<int>(i);
            bestDist = d;
        }
    }
    return best;
}

} // namespace aptmap
