#pragma once

// Reads Custom Scenery/scenery_packs.ini and returns the scenery packs in
// X-Plane's priority order (first entry wins when an airport exists twice).

#include <filesystem>
#include <vector>

namespace aptdat {

struct SceneryPack {
    std::filesystem::path path;               // absolute pack folder
    bool                  enabled = true;     // false for SCENERY_PACK_DISABLED
    bool                  isGlobalAirports = false; // the *GLOBAL_AIRPORTS* marker
};

// xplaneRoot: X-Plane installation folder (the one containing "Custom Scenery").
std::vector<SceneryPack> readSceneryPacks(const std::filesystem::path &xplaneRoot);

} // namespace aptdat
