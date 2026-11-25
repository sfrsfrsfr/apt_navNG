#pragma once

// Reads Custom Scenery/scenery_packs.ini and returns the scenery packs in
// X-Plane's priority order (first entry wins when an airport exists twice).

#include <filesystem>
#include <iosfwd>
#include <vector>

namespace aptdat {

struct SceneryPack {
    std::filesystem::path path;               // absolute pack folder, no trailing separator
    bool                  enabled = true;     // false for SCENERY_PACK_DISABLED
    bool                  isGlobalAirports = false; // the *GLOBAL_AIRPORTS* entry

    bool operator==(const SceneryPack &) const = default;
};

// Path of "Global Scenery/Global Airports" below the X-Plane root.
std::filesystem::path globalAirportsPath(const std::filesystem::path &xplaneRoot);

// Parses scenery_packs.ini content. Relative pack paths are resolved against
// xplaneRoot. All packs are returned, including disabled ones and packs that
// contain no apt.dat; filtering is up to the caller. If the file has no
// *GLOBAL_AIRPORTS* entry (pre X-Plane 12), Global Airports is appended last.
std::vector<SceneryPack> parseSceneryPacks(std::istream &in, const std::filesystem::path &xplaneRoot);

// Reads "<xplaneRoot>/Custom Scenery/scenery_packs.ini". If the file does not
// exist, falls back to all folders in Custom Scenery (alphabetical, enabled)
// followed by Global Airports. Does not need X-Plane; safe on any thread.
std::vector<SceneryPack> readSceneryPacks(const std::filesystem::path &xplaneRoot);

} // namespace aptdat
