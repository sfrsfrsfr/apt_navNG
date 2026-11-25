#pragma once

// Which map layers are drawn. Plain data (no UI dependency) so that settings
// code can store it without pulling in the renderer.

namespace aptmap {

struct MapLayers {
    bool boundary = true;
    bool pavements = true;
    bool runways = true;
    bool lines = true;
    bool taxiNetwork = false;
    bool runwayLabels = true;
    bool taxiwayLabels = true;
    bool startups = true;
    bool startupLabels = true;

    bool operator==(const MapLayers &) const = default;
};

} // namespace aptmap
