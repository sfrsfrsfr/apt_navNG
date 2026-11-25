#pragma once

// Global plugin settings, stored as "key = value" text in
// X-Plane/Output/preferences/AptNavNG.ini. No X-Plane SDK dependency.

#include "aptmap/MapLayers.h"

#include <filesystem>
#include <iosfwd>

namespace aptnav {

enum class ViewMode { FitAirport, FollowAircraft };
// Row by row like the screen; the order is used as a 3x3 grid index (keep it).
enum class SnapPosition {
    TopLeft, TopMiddle, TopRight,
    MiddleLeft, Centre, MiddleRight,
    BottomLeft, BottomMiddle, BottomRight,
};

struct Settings {
    // Map window, in X-Plane boxels
    int windowWidth = 600;
    int windowHeight = 450;
    int windowLeft = 40;   // offset of the window's top-left corner from the screen's top-left
    int windowTop = 80;
    int moveStep = 100;    // per move command
    int snapMargin = 20;   // distance to the screen edge for snap commands

    // Appearance (0..1, 1 = solid). The settings window shows these as
    // transparency (100 % - opacity).
    float backgroundOpacity = 0.1f;  // = 90 % transparency
    float surfaceOpacity = 0.6f;     // = 40 % transparency; ground surfaces and label backgrounds

    // View
    ViewMode viewMode = ViewMode::FitAirport;
    float    followMetresPerPixel = 1.0f;
    bool     headingUp = false;

    aptmap::MapLayers layers;

    // Brings every value into its valid range.
    void clamp();

    bool operator==(const Settings &) const = default;
};

// Reads settings; unknown keys and invalid values are ignored (defaults kept).
Settings readSettings(std::istream &in);
void writeSettings(std::ostream &out, const Settings &settings);

// File helpers. load: false if the file does not exist or cannot be read
// (settings left unchanged). save: writes a temporary file and renames it.
bool loadSettings(const std::filesystem::path &file, Settings &settings);
bool saveSettings(const std::filesystem::path &file, const Settings &settings);

} // namespace aptnav
