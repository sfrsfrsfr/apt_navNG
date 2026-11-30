#pragma once

// Taxi route end point (destination, or the viewer's start): a parking
// position or a runway end (its threshold) of the current airport. No UI
// dependency (the colour is MapRenderer's destinationColour).

#include "aptmap/MapGeometry.h"
#include "aptmap/MapSymbols.h"

#include <algorithm>
#include <cctype>
#include <string>
#include <string_view>
#include <vector>

namespace aptmap {

struct Destination {
    enum class Kind { None, Parking, Runway };

    Kind kind = Kind::None;
    int  index = -1; // Parking: into MapGeometry::startups; Runway: runway index * 2 + end (0 / 1)

    static Destination parking(int i) { return {Kind::Parking, i}; }
    static Destination runwayEnd(int runway, int end) { return {Kind::Runway, runway * 2 + end}; }

    explicit operator bool() const { return kind != Kind::None; }
    bool operator==(const Destination &) const = default;

    // Refers to an existing parking position / runway end of `g`.
    bool valid(const MapGeometry &g) const
    {
        switch (kind) {
        case Kind::Parking: return index >= 0 && index < static_cast<int>(g.startups.size());
        case Kind::Runway:  return index >= 0 && index < static_cast<int>(g.runways.size()) * 2;
        case Kind::None:    break;
        }
        return false;
    }
    // Target point (local metres): the parking position or the runway threshold. Requires valid().
    Vec2 position(const MapGeometry &g) const
    {
        if (kind == Kind::Runway) {
            return g.runways[static_cast<std::size_t>(index / 2)].ends[static_cast<std::size_t>(index % 2)];
        }
        return g.startups[static_cast<std::size_t>(index)].pos;
    }
    // "113B", "RWY 08L". Requires valid().
    std::string name(const MapGeometry &g) const
    {
        if (kind == Kind::Runway) {
            return "RWY " + g.runways[static_cast<std::size_t>(index / 2)].names[static_cast<std::size_t>(index % 2)];
        }
        return parkingName(g.startups[static_cast<std::size_t>(index)]);
    }
};

// All runway ends of `g`, in natural order of their names (08L, 08R, 26L, ...).
inline std::vector<Destination> sortedRunwayEnds(const MapGeometry &g)
{
    std::vector<Destination> ends;
    for (std::size_t r = 0; r < g.runways.size(); ++r) {
        for (int end = 0; end < 2; ++end) {
            ends.push_back(Destination::runwayEnd(static_cast<int>(r), end));
        }
    }
    std::stable_sort(ends.begin(), ends.end(),
                     [&](const Destination &a, const Destination &b) { return naturalLess(a.name(g), b.name(g)); });
    return ends;
}

// Case-insensitive (ASCII) comparison.
inline bool equalsIgnoreCase(std::string_view a, std::string_view b)
{
    return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [](char x, char y) {
               return std::tolower(static_cast<unsigned char>(x)) == std::tolower(static_cast<unsigned char>(y));
           });
}

// Runway end ("08L", "RWY 08L", "Runway 08L") or parking position (its
// list name, see parkingName) of `g` named `text`, case-insensitively;
// a runway end wins. None if there is none.
inline Destination findDestination(const MapGeometry &g, std::string_view text)
{
    std::string_view rwy = text;
    for (const std::string_view prefix : {"runway ", "rwy "}) {
        if (rwy.size() > prefix.size() && equalsIgnoreCase(rwy.substr(0, prefix.size()), prefix)) {
            rwy.remove_prefix(prefix.size());
            break;
        }
    }
    for (std::size_t r = 0; r < g.runways.size(); ++r) {
        for (int end = 0; end < 2; ++end) {
            if (equalsIgnoreCase(g.runways[r].names[static_cast<std::size_t>(end)], rwy)) {
                return Destination::runwayEnd(static_cast<int>(r), end);
            }
        }
    }
    for (std::size_t i = 0; i < g.startups.size(); ++i) {
        if (equalsIgnoreCase(parkingName(g.startups[i]), text)) {
            return Destination::parking(static_cast<int>(i));
        }
    }
    return {};
}

} // namespace aptmap
