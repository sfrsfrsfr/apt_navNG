// aptdat-dump <X-Plane root> [ICAO]
// Lists scenery packs, builds the airport index and dumps one airport.

#include "aptdat/AirportIndex.h"
#include "aptdat/AptDatParser.h"
#include "aptdat/SceneryPacks.h"
#include "aptnav/Version.h"

#include <iostream>

int main(int argc, char **argv)
{
    if (argc < 2) {
        std::cerr << "usage: " << argv[0] << " <X-Plane root> [ICAO]\n";
        return 2;
    }

    std::cout << "aptdat-dump " << aptnav::kVersion << "\n";

    const auto packs = aptdat::readSceneryPacks(argv[1]);
    std::cout << packs.size() << " scenery packs\n";
    if (argc == 2) {
        // without ICAO: list packs in priority order (- = disabled, G = Global Airports)
        for (const auto &p : packs) {
            std::cout << "  " << (p.enabled ? ' ' : '-') << (p.isGlobalAirports ? 'G' : ' ') << ' '
                      << p.path.generic_string() << "\n";
        }
    }

    aptdat::AirportIndex index;
    index.build(packs);
    std::cout << index.size() << " airports indexed\n";

    if (argc >= 3) {
        const auto loc = index.find(argv[2]);
        if (!loc) {
            std::cerr << argv[2] << ": not found\n";
            return 1;
        }
        const auto apt = aptdat::parseAirport(loc->aptDat, loc->offset);
        if (!apt) {
            std::cerr << argv[2] << ": parse failed\n";
            return 1;
        }
        std::cout << apt->icao << " " << apt->name << ": " << apt->runways.size() << " runways\n";
    }
    return 0;
}
