#pragma once

// Parses a single airport from apt.dat (format 1000-1200).

#include "aptdat/Airport.h"

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string_view>

namespace aptdat {

// Returns the version number from an apt.dat header line such as
// "1200 Version - data cycle ...", or 0 if the line is not a version header.
int parseVersionHeader(std::string_view line);

// Parses the airport whose row 1/16/17 starts at byte `offset` in `aptDat`
// (as recorded by AirportIndex). Returns nullopt if the file cannot be read
// or there is no airport header at that offset. Unknown or malformed rows
// are skipped.
std::optional<Airport> parseAirport(const std::filesystem::path &aptDat, std::uint64_t offset);

// Parses the first airport found in apt.dat text (lines before its row
// 1/16/17 are ignored). Mainly for tests and tools.
std::optional<Airport> parseAirportText(std::string_view aptDatText);

} // namespace aptdat
