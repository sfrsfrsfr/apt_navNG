// aptdat-dump <X-Plane root> [ICAO]
// Without ICAO: lists scenery packs and index statistics.
// With ICAO: shows the index entry and the parsed airport.

#include "aptdat/AirportIndex.h"
#include "aptdat/AptDatParser.h"
#include "aptdat/SceneryPacks.h"
#include "aptnav/Version.h"

#include <chrono>
#include <iomanip>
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
        // list packs in priority order (- = disabled, G = Global Airports)
        for (const auto &p : packs) {
            std::cout << "  " << (p.enabled ? ' ' : '-') << (p.isGlobalAirports ? 'G' : ' ') << ' '
                      << p.path.generic_string() << "\n";
        }
    }

    const auto t0 = std::chrono::steady_clock::now();
    aptdat::AirportIndex index;
    index.build(packs);
    const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0);

    std::size_t withPosition = 0;
    for (const auto &a : index.airports()) {
        withPosition += a.hasPosition ? 1 : 0;
    }
    std::cout << index.size() << " airports from " << index.files().size() << " apt.dat files in "
              << ms.count() << " ms (" << index.overridden() << " overridden, "
              << index.size() - withPosition << " without position)\n";

    if (argc >= 3) {
        const aptdat::IndexedAirport *a = index.find(argv[2]);
        if (!a) {
            std::cerr << argv[2] << ": not found\n";
            return 1;
        }
        std::cout << std::setprecision(9)
                  << "ident:    " << a->ident << "\n"
                  << "icao:     " << (a->icaoCode.empty() ? "-" : a->icaoCode) << "\n"
                  << "name:     " << a->name << "\n"
                  << "type:     " << a->rowCode << "\n"
                  << "elev ft:  " << a->elevationFt << "\n"
                  << "position: ";
        if (a->hasPosition) {
            std::cout << a->position.lat << " " << a->position.lon << "\n";
        } else {
            std::cout << "-\n";
        }
        std::cout << "file:     " << index.files()[a->fileIndex].generic_string() << " @ " << a->offset << "\n";

        const auto apt = aptdat::parseAirport(index.files()[a->fileIndex], a->offset);
        if (!apt) {
            std::cerr << argv[2] << ": parse failed (parser not implemented yet)\n";
            return 1;
        }
        std::cout << apt->runways.size() << " runways\n";
    }
    return 0;
}
