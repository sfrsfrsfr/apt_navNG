#pragma once

// In-memory model of one airport parsed from apt.dat.
// Plain data only; no X-Plane SDK and no rendering code in here.

#include <string>
#include <vector>

namespace aptdat {

struct LatLon {
    double lat = 0.0;
    double lon = 0.0;
};

struct RunwayEnd {
    std::string name;       // e.g. "09L"
    LatLon      threshold;
    double      displacedM = 0.0;
};

struct Runway {
    double                 widthM = 0.0;
    int                    surface = 0;
    std::vector<RunwayEnd> ends;   // 2 for land/water runways
};

struct Airport {
    std::string icao;          // apt.dat ident (row 1/16/17 field 4)
    std::string name;
    int         rowCode = 1;   // 1 = land, 16 = seaplane base, 17 = heliport
    double      elevationFt = 0.0;
    LatLon      reference;     // from 1302 datum_lat/datum_lon if present

    std::vector<Runway> runways;
    // TODO: pavements (110-116), linear features (120), boundary (130),
    //       taxi network (1201/1202), active zones (1204), startup
    //       locations (1300/1301), signs (20/21), frequencies (50-56, 1050-1056)
};

} // namespace aptdat
