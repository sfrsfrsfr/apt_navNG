#pragma once

// Taxi route destination: a parking position or a runway end (its threshold)
// of the current airport.

#include "aptmap/MapGeometry.h"
#include "aptmap/MapRenderer.h"
#include "aptmap/MapSymbols.h"

#include <string>

namespace aptnav {

struct Destination {
    enum class Kind { None, Parking, Runway };

    Kind kind = Kind::None;
    int  index = -1; // Parking: into MapGeometry::startups; Runway: runway index * 2 + end (0 / 1)

    static Destination parking(int i) { return {Kind::Parking, i}; }
    static Destination runwayEnd(int runway, int end) { return {Kind::Runway, runway * 2 + end}; }

    explicit operator bool() const { return kind != Kind::None; }
    bool operator==(const Destination &) const = default;

    // Refers to an existing parking position / runway end of `g`.
    bool valid(const aptmap::MapGeometry &g) const
    {
        switch (kind) {
        case Kind::Parking: return index >= 0 && index < static_cast<int>(g.startups.size());
        case Kind::Runway:  return index >= 0 && index < static_cast<int>(g.runways.size()) * 2;
        case Kind::None:    break;
        }
        return false;
    }
    // Target point (local metres): the parking position or the runway threshold. Requires valid().
    aptmap::Vec2 position(const aptmap::MapGeometry &g) const
    {
        if (kind == Kind::Runway) {
            return g.runways[static_cast<std::size_t>(index / 2)].ends[static_cast<std::size_t>(index % 2)];
        }
        return g.startups[static_cast<std::size_t>(index)].pos;
    }
    // "113B", "RWY 08L". Requires valid().
    std::string name(const aptmap::MapGeometry &g) const
    {
        if (kind == Kind::Runway) {
            return "RWY " + g.runways[static_cast<std::size_t>(index / 2)].names[static_cast<std::size_t>(index % 2)];
        }
        return aptmap::parkingName(g.startups[static_cast<std::size_t>(index)]);
    }
    // Marker / list colour. Requires valid().
    ImU32 colour(const aptmap::MapStyle &style, const aptmap::MapGeometry &g) const
    {
        if (kind == Kind::Runway) {
            return style.runwayLabelText;
        }
        return aptmap::parkingColour(style, g.startups[static_cast<std::size_t>(index)].use);
    }
};

} // namespace aptnav
