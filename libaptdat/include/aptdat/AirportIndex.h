#pragma once

// Index of all airports across all enabled scenery packs:
// ICAO -> (apt.dat file, byte offset, priority). Built once in a background
// thread and cached on disk; individual airports are then parsed on demand.

#include "aptdat/SceneryPacks.h"

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace aptdat {

struct AirportLocation {
    std::filesystem::path aptDat;     // apt.dat containing the airport
    std::uint64_t         offset = 0; // byte offset of its row 1/16/17
    int                   priority = 0; // lower = higher priority (scenery_packs order)
};

class AirportIndex {
public:
    // Scan the apt.dat of every enabled pack. Blocking; call from a worker thread.
    void build(const std::vector<SceneryPack> &packs);

    std::optional<AirportLocation> find(std::string_view icao) const;
    std::size_t size() const { return entries_.size(); }

    // TODO: save/load a cache file keyed on apt.dat size + mtime.

private:
    std::unordered_map<std::string, AirportLocation> entries_;
};

} // namespace aptdat
