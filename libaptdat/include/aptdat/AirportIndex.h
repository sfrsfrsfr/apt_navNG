#pragma once

// Index of all airports across all enabled scenery packs. Each airport is
// recorded once, from the highest-priority pack that contains it, with the
// byte offset of its header row so it can be parsed on demand.

#include "aptdat/Airport.h"
#include "aptdat/SceneryPacks.h"

#include <cstdint>
#include <filesystem>
#include <optional>
#include <stop_token>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace aptdat {

// Where to find one airport's data.
struct AirportLocation {
    std::filesystem::path aptDat;     // apt.dat containing the airport
    std::uint64_t         offset = 0; // byte offset of its row 1/16/17
};

// Summary of one airport, enough for search lists and "nearest airport".
struct IndexedAirport {
    std::string   ident;        // apt.dat ident (row 1/16/17), e.g. "EDDM", "K1"
    std::string   icaoCode;     // 1302 icao_code if present, else empty
    std::string   name;
    int           rowCode = 1;  // 1 = land, 16 = seaplane base, 17 = heliport
    double        elevationFt = 0.0;
    LatLon        position;     // 1302 datum, else centre of first runway/helipad
    bool          hasPosition = false;
    std::uint32_t fileIndex = 0;  // into AirportIndex::files(); lower = higher priority
    std::uint64_t offset = 0;
};

class AirportIndex {
public:
    // Scans "<pack>/Earth nav data/apt.dat" of every enabled pack, in order.
    // Blocking (about a second for Global Airports); call from a worker thread.
    // Returns false if cancelled via `stop` (the index is then left empty).
    bool build(const std::vector<SceneryPack> &packs, std::stop_token stop = {});

    // Lookup by apt.dat ident, case-insensitive.
    const IndexedAirport *find(std::string_view ident) const;
    std::optional<AirportLocation> locate(std::string_view ident) const;

    const std::vector<IndexedAirport> &airports() const { return airports_; }
    const std::vector<std::filesystem::path> &files() const { return files_; }
    std::size_t size() const { return airports_.size(); }

    // Number of airport entries skipped because a higher-priority pack had them.
    std::size_t overridden() const { return overridden_; }

private:
    struct StringHash {
        using is_transparent = void;
        std::size_t operator()(std::string_view s) const noexcept { return std::hash<std::string_view>{}(s); }
    };

    void scanFile(const std::filesystem::path &aptDat, std::uint32_t fileIndex, const std::stop_token &stop);

    std::vector<std::filesystem::path> files_;
    std::vector<IndexedAirport> airports_;
    std::unordered_map<std::string, std::uint32_t, StringHash, std::equal_to<>> byIdent_;
    std::size_t overridden_ = 0;
};

} // namespace aptdat
