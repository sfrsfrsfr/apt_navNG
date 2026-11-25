// aptdat-dump <X-Plane root>            list scenery packs and index statistics
// aptdat-dump <X-Plane root> <ICAO>     index entry and parsed airport summary
// aptdat-dump <X-Plane root> --all      parse every indexed airport (stress test)

#include "aptdat/AirportIndex.h"
#include "aptdat/AptDatParser.h"
#include "aptdat/SceneryPacks.h"
#include "aptnav/Version.h"

#include <chrono>
#include <cstring>
#include <iomanip>
#include <iostream>

namespace {

using Clock = std::chrono::steady_clock;

long long msSince(Clock::time_point t0)
{
    return std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - t0).count();
}

std::size_t pathNodes(const std::vector<aptdat::Path> &paths)
{
    std::size_t n = 0;
    for (const auto &p : paths) {
        n += p.nodes.size();
    }
    return n;
}

void printAirport(const aptdat::Airport &apt)
{
    std::size_t paveRings = 0, paveNodes = 0, linePaths = 0, lineNodes = 0, zones = 0;
    for (const auto &p : apt.pavements) {
        paveRings += p.rings.size();
        paveNodes += pathNodes(p.rings);
    }
    for (const auto &l : apt.linearFeatures) {
        linePaths += l.paths.size();
        lineNodes += pathNodes(l.paths);
    }
    for (const auto &e : apt.taxiEdges) {
        zones += e.activeZones.size();
    }

    std::cout << "parsed:   " << apt.ident << " " << apt.name << "\n"
              << "  runways         " << apt.runways.size() << "\n";
    for (const auto &r : apt.runways) {
        std::cout << "    " << std::setw(4) << r.ends[0].name << "/" << std::left << std::setw(4) << r.ends[1].name
                  << std::right << " " << r.widthM << " m" << (r.type == aptdat::RunwayType::Water ? " (water)" : "")
                  << "\n";
    }
    std::cout << "  helipads        " << apt.helipads.size() << "\n"
              << "  pavements       " << apt.pavements.size() << " (" << paveRings << " rings, " << paveNodes
              << " nodes)\n"
              << "  linear features " << apt.linearFeatures.size() << " (" << linePaths << " paths, " << lineNodes
              << " nodes)\n"
              << "  boundaries      " << apt.boundaries.size() << "\n"
              << "  taxi nodes      " << apt.taxiNodes.size() << "\n"
              << "  taxi edges      " << apt.taxiEdges.size() << " (" << zones << " active zones)\n"
              << "  startups        " << apt.startupLocations.size() << "\n"
              << "  frequencies     " << apt.frequencies.size() << "\n";
    for (const auto &f : apt.frequencies) {
        std::cout << "    " << f.kHz / 1000 << "." << std::setw(3) << std::setfill('0') << f.kHz % 1000
                  << std::setfill(' ') << " " << f.name << "\n";
    }
    std::cout << "  signs           " << apt.signs.size() << "\n"
              << "  metadata        " << apt.metadata.size() << "\n";
}

int parseAll(const aptdat::AirportIndex &index)
{
    const auto t0 = Clock::now();
    std::size_t failed = 0, rows = 0, mismatched = 0;
    for (const auto &entry : index.airports()) {
        const auto apt = aptdat::parseAirport(index.files()[entry.fileIndex], entry.offset);
        if (!apt) {
            if (++failed <= 10) {
                std::cerr << "parse failed: " << entry.ident << "\n";
            }
            continue;
        }
        if (apt->ident != entry.ident || apt->hasReference != entry.hasPosition) {
            if (++mismatched <= 10) {
                std::cerr << "index/parser mismatch: " << entry.ident << "\n";
            }
        }
        rows += apt->runways.size() + apt->helipads.size() + apt->taxiNodes.size() + apt->taxiEdges.size() +
                apt->startupLocations.size() + apt->frequencies.size() + apt->signs.size() +
                apt->pavements.size() + apt->linearFeatures.size();
    }
    std::cout << "parsed " << index.size() - failed << "/" << index.size() << " airports in " << msSince(t0)
              << " ms, " << failed << " failed, " << mismatched << " index mismatches, " << rows
              << " elements\n";
    return failed == 0 && mismatched == 0 ? 0 : 1;
}

} // namespace

int main(int argc, char **argv)
{
    if (argc < 2) {
        std::cerr << "usage: " << argv[0] << " <X-Plane root> [ICAO | --all]\n";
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

    const auto t0 = Clock::now();
    aptdat::AirportIndex index;
    index.build(packs);
    const auto buildMs = msSince(t0);

    std::size_t withPosition = 0;
    for (const auto &a : index.airports()) {
        withPosition += a.hasPosition ? 1 : 0;
    }
    std::cout << index.size() << " airports from " << index.files().size() << " apt.dat files in " << buildMs
              << " ms (" << index.overridden() << " overridden, " << index.size() - withPosition
              << " without position)\n";

    if (argc < 3) {
        return 0;
    }
    if (std::strcmp(argv[2], "--all") == 0) {
        return parseAll(index);
    }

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

    const auto t1 = Clock::now();
    const auto apt = aptdat::parseAirport(index.files()[a->fileIndex], a->offset);
    const auto parseMs = msSince(t1);
    if (!apt) {
        std::cerr << argv[2] << ": parse failed\n";
        return 1;
    }
    std::cout << std::setprecision(6);
    printAirport(*apt);
    std::cout << "parse time: " << parseMs << " ms\n";
    return 0;
}
