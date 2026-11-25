#include "aptdat/AirportIndex.h"

namespace aptdat {

void AirportIndex::build(const std::vector<SceneryPack> &packs)
{
    entries_.clear();
    (void)packs;
    // TODO: for each enabled pack (in order) open "<pack>/Earth nav data/apt.dat",
    //       record offset of every row 1/16/17; keep the first occurrence per ICAO.
}

std::optional<AirportLocation> AirportIndex::find(std::string_view icao) const
{
    if (auto it = entries_.find(std::string(icao)); it != entries_.end()) {
        return it->second;
    }
    return std::nullopt;
}

} // namespace aptdat
