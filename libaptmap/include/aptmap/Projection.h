#pragma once

// Local flat projection around an airport reference point: x = metres east,
// y = metres north. Equirectangular, accurate to well below a metre within
// the ~10 km of an airport.

#include "aptdat/Airport.h"

namespace aptmap {

struct Vec2 {
    float x = 0.0f;
    float y = 0.0f;

    friend Vec2 operator+(Vec2 a, Vec2 b) { return {a.x + b.x, a.y + b.y}; }
    friend Vec2 operator-(Vec2 a, Vec2 b) { return {a.x - b.x, a.y - b.y}; }
    friend Vec2 operator*(Vec2 a, float s) { return {a.x * s, a.y * s}; }
    bool operator==(const Vec2 &) const = default;
};

float length(Vec2 v);

class LocalProjection {
public:
    LocalProjection() : LocalProjection(aptdat::LatLon{}) {}
    explicit LocalProjection(aptdat::LatLon origin);

    Vec2 toLocal(const aptdat::LatLon &p) const;
    aptdat::LatLon toGeo(Vec2 local) const;
    const aptdat::LatLon &origin() const { return origin_; }

private:
    aptdat::LatLon origin_;
    double metresPerDegLat_ = 0.0;
    double metresPerDegLon_ = 0.0;
};

} // namespace aptmap
