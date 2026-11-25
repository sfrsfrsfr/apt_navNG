#include "aptmap/Projection.h"

#include <cmath>
#include <numbers>

namespace aptmap {

namespace {
constexpr double kEarthRadiusM = 6371008.8;
constexpr double kDeg = std::numbers::pi / 180.0;
} // namespace

float length(Vec2 v)
{
    return std::sqrt(v.x * v.x + v.y * v.y);
}

LocalProjection::LocalProjection(aptdat::LatLon origin)
    : origin_(origin),
      metresPerDegLat_(kEarthRadiusM * kDeg),
      metresPerDegLon_(kEarthRadiusM * kDeg * std::cos(origin.lat * kDeg))
{
}

Vec2 LocalProjection::toLocal(const aptdat::LatLon &p) const
{
    return {static_cast<float>((p.lon - origin_.lon) * metresPerDegLon_),
            static_cast<float>((p.lat - origin_.lat) * metresPerDegLat_)};
}

aptdat::LatLon LocalProjection::toGeo(Vec2 local) const
{
    aptdat::LatLon p;
    p.lat = origin_.lat + local.y / metresPerDegLat_;
    p.lon = metresPerDegLon_ > 0.0 ? origin_.lon + local.x / metresPerDegLon_ : origin_.lon;
    return p;
}

} // namespace aptmap
