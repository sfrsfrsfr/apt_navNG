#include "aptmap/MapSymbols.h"

#include <algorithm>
#include <cstdio>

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

namespace {
constexpr double kClassSpans[] = {15.0, 24.0, 36.0, 52.0, 65.0, 80.0}; // upper limits A..F
}

char sizeClassForWingspan(double m)
{
    if (!(m > 0.0)) {
        return 0;
    }
    for (int i = 0; i < 5; ++i) {
        if (m < kClassSpans[i]) {
            return static_cast<char>('A' + i);
        }
    }
    return 'F';
}

double maxWingspanForClass(char c)
{
    return c >= 'A' && c <= 'F' ? kClassSpans[c - 'A'] : 0.0;
}

int taxiEdgeAt(std::span<const TaxiEdgeShape> edges, const Camera &camera, Vec2 viewportSize, Vec2 point)
{
    if (point.x < 0 || point.y < 0 || point.x >= viewportSize.x || point.y >= viewportSize.y) {
        return -1;
    }
    float best = 6.0f;
    int index = -1;
    for (std::size_t i = 0; i < edges.size(); ++i) {
        const Vec2 a = camera.toScreen(edges[i].a, viewportSize), b = camera.toScreen(edges[i].b, viewportSize);
        const Vec2 ab = b - a;
        const float len2 = ab.x * ab.x + ab.y * ab.y;
        const float t = len2 > 0.0f ? std::clamp(((point.x - a.x) * ab.x + (point.y - a.y) * ab.y) / len2, 0.0f, 1.0f)
                                    : 0.0f;
        const float d = length(point - (a + ab * t));
        if (d <= best) {
            best = d;
            index = static_cast<int>(i);
        }
    }
    return index;
}

std::string taxiEdgeLabel(const TaxiEdgeShape &e)
{
    std::string text;
    if (e.isRunway) {
        text = "Runway" + (e.name.empty() ? std::string() : " " + e.name);
    } else {
        text = e.name.empty() ? "Taxiway (unnamed)" : e.name;
        if (const double span = maxWingspanForClass(e.widthClass); span > 0.0) {
            char line[64];
            std::snprintf(line, sizeof line, "\n%c (%.0f m)", e.widthClass, span);
            text += line;
        } else {
            text += "\nNo width class";
        }
    }
    if (e.oneWay) {
        text += "\none-way";
    }
    return text;
}

const char *parkingUseName(ParkingUse use)
{
    switch (use) {
    case ParkingUse::GeneralAviation: return "GA";
    case ParkingUse::Airline:         return "Airline";
    case ParkingUse::Cargo:           return "Cargo";
    case ParkingUse::Military:        return "Mil";
    case ParkingUse::Unknown:         break;
    }
    return "Other";
}

std::string parkingName(const StartupShape &s)
{
    if (!s.name.empty()) {
        return s.name;
    }
    switch (s.type) {
    case aptdat::StartupType::Gate:    return "Gate";
    case aptdat::StartupType::Hangar:  return "Hangar";
    case aptdat::StartupType::TieDown: return "Tie-down";
    case aptdat::StartupType::Misc:    break;
    }
    return "Parking";
}

std::string parkingLabel(const StartupShape &s)
{
    std::string text = parkingName(s);
    std::string details;
    if (s.widthClass >= 'A' && s.widthClass <= 'F') {
        details = s.widthClass;
    }
    if (s.use != ParkingUse::Unknown) {
        details += (details.empty() ? "" : ", ") + std::string(parkingUseName(s.use));
    }
    if (!details.empty()) {
        text += "\n" + details;
    }
    return text;
}

bool naturalLess(std::string_view a, std::string_view b)
{
    auto digit = [](char c) { return c >= '0' && c <= '9'; };
    auto lower = [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; };
    std::size_t i = 0, j = 0;
    while (i < a.size() && j < b.size()) {
        if (digit(a[i]) && digit(b[j])) {
            // Compare the numbers: skip leading zeros, then longer is larger, then digit by digit
            std::size_t i0 = i, j0 = j;
            while (i0 < a.size() && a[i0] == '0') ++i0;
            while (j0 < b.size() && b[j0] == '0') ++j0;
            std::size_t i1 = i0, j1 = j0;
            while (i1 < a.size() && digit(a[i1])) ++i1;
            while (j1 < b.size() && digit(b[j1])) ++j1;
            if (i1 - i0 != j1 - j0) {
                return i1 - i0 < j1 - j0;
            }
            const int c = a.substr(i0, i1 - i0).compare(b.substr(j0, j1 - j0));
            if (c != 0) {
                return c < 0;
            }
            i = i1;
            j = j1;
            continue;
        }
        const char ca = lower(a[i]), cb = lower(b[j]);
        if (ca != cb) {
            return ca < cb;
        }
        ++i;
        ++j;
    }
    return a.size() - i < b.size() - j; // shorter rest first ("A" < "A1")
}

std::vector<ParkingGroup> groupParkings(std::span<const StartupShape> startups)
{
    std::vector<ParkingGroup> groups;
    for (const ParkingUse use : {ParkingUse::GeneralAviation, ParkingUse::Airline, ParkingUse::Cargo,
                                 ParkingUse::Military, ParkingUse::Unknown}) {
        ParkingGroup g;
        g.use = use;
        for (std::size_t i = 0; i < startups.size(); ++i) {
            if (startups[i].use == use) {
                g.indices.push_back(static_cast<int>(i));
            }
        }
        if (g.indices.empty()) {
            continue;
        }
        std::stable_sort(g.indices.begin(), g.indices.end(), [&](int x, int y) {
            return naturalLess(parkingName(startups[static_cast<std::size_t>(x)]),
                               parkingName(startups[static_cast<std::size_t>(y)]));
        });
        groups.push_back(std::move(g));
    }
    return groups;
}

} // namespace aptmap
