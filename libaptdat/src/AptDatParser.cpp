#include "aptdat/AptDatParser.h"

#include <charconv>

namespace aptdat {

int parseVersionHeader(std::string_view line)
{
    int version = 0;
    auto [ptr, ec] = std::from_chars(line.data(), line.data() + line.size(), version);
    if (ec != std::errc{} || std::string_view(ptr, line.data() + line.size()).substr(0, 8) != " Version") {
        return 0;
    }
    return version;
}

std::optional<Airport> parseAirport(const std::filesystem::path &aptDat, std::uint64_t offset)
{
    (void)aptDat;
    (void)offset;
    // TODO: seek to offset, read rows until the next 1/16/17/99.
    return std::nullopt;
}

} // namespace aptdat
