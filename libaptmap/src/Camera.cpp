#include "aptmap/Camera.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace aptmap {

namespace {
constexpr double kDeg = std::numbers::pi / 180.0;
} // namespace

Vec2 Camera::toScreen(Vec2 local, Vec2 viewportSize) const
{
    // Rotate counter-clockwise by headingUp so that heading points to screen-up.
    const double c = std::cos(headingUpDeg * kDeg), s = std::sin(headingUpDeg * kDeg);
    const double dx = local.x - centre.x, dy = local.y - centre.y;
    const double rx = dx * c - dy * s;
    const double ry = dx * s + dy * c;
    return {static_cast<float>(viewportSize.x * 0.5 + rx / metresPerPixel),
            static_cast<float>(viewportSize.y * 0.5 - ry / metresPerPixel)};
}

Vec2 Camera::toLocal(Vec2 screen, Vec2 viewportSize) const
{
    const double c = std::cos(headingUpDeg * kDeg), s = std::sin(headingUpDeg * kDeg);
    const double rx = (screen.x - viewportSize.x * 0.5) * metresPerPixel;
    const double ry = -(screen.y - viewportSize.y * 0.5) * metresPerPixel;
    return {static_cast<float>(centre.x + rx * c + ry * s),
            static_cast<float>(centre.y - rx * s + ry * c)};
}

void Camera::zoomAt(Vec2 screen, double factor, Vec2 viewportSize)
{
    if (!(factor > 0.0)) {
        return;
    }
    const Vec2 before = toLocal(screen, viewportSize);
    metresPerPixel = std::clamp(metresPerPixel / factor, kMinMetresPerPixel, kMaxMetresPerPixel);
    const Vec2 after = toLocal(screen, viewportSize);
    centre = centre + (before - after);
}

void Camera::pan(Vec2 screenDelta)
{
    // Content follows the mouse: centre moves opposite to the drag.
    const Vec2 origin = toLocal({0, 0}, {0, 0});
    const Vec2 moved = toLocal(screenDelta, {0, 0});
    centre = centre - (moved - origin);
}

void Camera::rotate(double degrees)
{
    headingUpDeg = std::fmod(headingUpDeg + degrees, 360.0);
    if (headingUpDeg < 0.0) {
        headingUpDeg += 360.0;
    }
}

void Camera::fit(const Bounds &bounds, Vec2 viewportSize, double margin)
{
    if (!bounds.valid()) {
        return;
    }
    const Vec2 corners[] = {bounds.min, {bounds.max.x, bounds.min.y}, bounds.max, {bounds.min.x, bounds.max.y}};
    fit(corners, viewportSize, margin);
}

void Camera::fit(std::span<const Vec2> points, Vec2 viewportSize, double margin)
{
    if (points.empty() || viewportSize.x <= 0 || viewportSize.y <= 0) {
        return;
    }
    // Extent in view-aligned axes (u across, v up the screen)
    const double c = std::cos(headingUpDeg * kDeg), s = std::sin(headingUpDeg * kDeg);
    double minU = 1e300, maxU = -1e300, minV = 1e300, maxV = -1e300;
    for (const Vec2 p : points) {
        const double u = p.x * c - p.y * s, v = p.x * s + p.y * c;
        minU = std::min(minU, u);
        maxU = std::max(maxU, u);
        minV = std::min(minV, v);
        maxV = std::max(maxV, v);
    }
    const double cu = (minU + maxU) * 0.5, cv = (minV + maxV) * 0.5;
    centre = {static_cast<float>(cu * c + cv * s), static_cast<float>(-cu * s + cv * c)};
    const double scale = 1.0 + 2.0 * margin;
    const double mpp = std::max((maxU - minU) * scale / viewportSize.x, (maxV - minV) * scale / viewportSize.y);
    metresPerPixel = std::clamp(mpp, kMinMetresPerPixel, kMaxMetresPerPixel);
}

} // namespace aptmap
