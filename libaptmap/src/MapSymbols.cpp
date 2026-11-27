#include "aptmap/MapSymbols.h"

#include <algorithm>

namespace aptmap {

float aircraftSymbolPx(const AircraftMarker &aircraft, double metresPerPixel)
{
    return std::clamp(aircraft.lengthM / static_cast<float>(metresPerPixel), 14.0f, 400.0f);
}

int aircraftAt(std::span<const AircraftMarker> aircraft, const Camera &camera, Vec2 viewportSize, Vec2 point)
{
    if (point.x < 0 || point.y < 0 || point.x >= viewportSize.x || point.y >= viewportSize.y) {
        return -1;
    }
    int best = -1;
    float bestDist = 0.0f;
    for (std::size_t i = 0; i < aircraft.size(); ++i) {
        const float r = std::max(aircraftSymbolPx(aircraft[i], camera.metresPerPixel) * 0.5f, 8.0f);
        const float d = length(camera.toScreen(aircraft[i].pos, viewportSize) - point);
        if (d <= r && (best < 0 || d < bestDist)) {
            best = static_cast<int>(i);
            bestDist = d;
        }
    }
    return best;
}

float parkingSymbolPx(double metresPerPixel)
{
    if (!(metresPerPixel < kParkingArrowMaxMetresPerPixel)) {
        return 4.0f; // dot
    }
    return std::clamp(12.0f / static_cast<float>(metresPerPixel), 5.0f, 40.0f);
}

int parkingAt(std::span<const StartupShape> startups, const Camera &camera, Vec2 viewportSize, Vec2 point)
{
    if (!(camera.metresPerPixel < kParkingMaxMetresPerPixel) || point.x < 0 || point.y < 0 ||
        point.x >= viewportSize.x || point.y >= viewportSize.y) {
        return -1;
    }
    const float r = std::max(parkingSymbolPx(camera.metresPerPixel) * 0.6f, 8.0f);
    int best = -1;
    float bestDist = 0.0f;
    for (std::size_t i = 0; i < startups.size(); ++i) {
        const float d = length(camera.toScreen(startups[i].pos, viewportSize) - point);
        if (d <= r && (best < 0 || d < bestDist)) {
            best = static_cast<int>(i);
            bestDist = d;
        }
    }
    return best;
}

std::string parkingLabel(const StartupShape &s)
{
    std::string text = s.name;
    if (text.empty()) {
        switch (s.type) {
        case aptdat::StartupType::Gate:    text = "Gate"; break;
        case aptdat::StartupType::Hangar:  text = "Hangar"; break;
        case aptdat::StartupType::TieDown: text = "Tie-down"; break;
        case aptdat::StartupType::Misc:    text = "Parking"; break;
        }
    }
    std::string details;
    if (s.widthClass >= 'A' && s.widthClass <= 'F') {
        details = s.widthClass;
    }
    std::string op;
    switch (s.use) {
    case ParkingUse::GeneralAviation: op = "GA"; break;
    case ParkingUse::Airline:         op = "Airline"; break;
    case ParkingUse::Cargo:           op = "Cargo"; break;
    case ParkingUse::Military:        op = "Mil"; break;
    case ParkingUse::Unknown:         break;
    }
    if (!op.empty()) {
        details += (details.empty() ? "" : ", ") + op;
    }
    if (!details.empty()) {
        text += "\n" + details;
    }
    return text;
}

} // namespace aptmap
