#pragma once

// Global plugin settings, stored as "key = value" text in
// X-Plane/Output/preferences/AptNavNG.ini. No X-Plane SDK dependency.

#include "aptmap/MapLayers.h"

#include <filesystem>
#include <iosfwd>

namespace aptnav {

enum class ViewMode { FitAirport, FollowAircraft };
// Size of the map when it is shown automatically after landing.
enum class AutoShowSize { Normal, Enlarged, LastUsed };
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
    int snapMargin = 20;   // distance to the screen edge for snap commands
    int snapPosition = -1; // last snap (SnapPosition; a changed margin applies to it), -1 = never snapped
    int enlargeMaxPercent = 80; // enlarged map window (toggle_size): at most this share of the screen
    bool keepAspectRatio = true; // width/height edits keep the current ratio
    bool autoShow = true;        // show the map when the aircraft lands at an airport
    AutoShowSize autoShowSize = AutoShowSize::Normal;

    // Appearance (0..1, 1 = solid). The settings window shows these as
    // transparency (100 % - opacity).
    float backgroundOpacity = 0.1f;  // = 90 % transparency
    float surfaceOpacity = 0.6f;     // = 40 % transparency; ground surfaces and label backgrounds

    // View
    ViewMode viewMode = ViewMode::FitAirport;
    float    followMetresPerPixel = 1.0f;
    bool     headingUp = false;

    aptmap::MapLayers layers;          // normal map
    aptmap::MapLayers enlargedLayers;  // enlarged map (toggle_size)

    // Brings every value into its valid range.
    void clamp();

    bool operator==(const Settings &) const = default;
};

// Whether auto show opens the enlarged map; `lastEnlarged` = the size the map
// had when it was last shown (not saved: normal after an X-Plane start).
inline bool autoShowEnlarged(AutoShowSize size, bool lastEnlarged)
{
    return size == AutoShowSize::Enlarged || (size == AutoShowSize::LastUsed && lastEnlarged);
}

// Map window size limits (boxels). With a locked aspect ratio (width / height)
// the limits are narrowed so that both sides stay in range at that ratio.
struct SizeLimits {
    int minWidth = 200, maxWidth = 4000, minHeight = 150, maxHeight = 4000;
};
SizeLimits windowSizeLimits(bool keepAspectRatio, double ratio);

// Set one side of the map window; with keepAspectRatio the other side follows
// `ratio`. Both sides are clamped to windowSizeLimits().
void setWindowWidth(Settings &s, int width, double ratio);
void setWindowHeight(Settings &s, int height, double ratio);

// Reads settings; unknown keys and invalid values are ignored (defaults kept).
Settings readSettings(std::istream &in);
void writeSettings(std::ostream &out, const Settings &settings);

// File helpers. load: false if the file does not exist or cannot be read
// (settings left unchanged). save: writes a temporary file and renames it.
bool loadSettings(const std::filesystem::path &file, Settings &settings);
bool saveSettings(const std::filesystem::path &file, const Settings &settings);

} // namespace aptnav
