#pragma once

// Parses a single airport from an apt.dat file starting at a known byte offset
// (as recorded by AirportIndex).

#include "aptdat/Airport.h"

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string_view>

namespace aptdat {

// Returns the version number from an apt.dat header line such as
// "1200 Version - data cycle ...", or 0 if the line is not a version header.
int parseVersionHeader(std::string_view line);

// Parse the airport whose row 1/16/17 starts at `offset` in `aptDat`.
std::optional<Airport> parseAirport(const std::filesystem::path &aptDat, std::uint64_t offset);

} // namespace aptdat
