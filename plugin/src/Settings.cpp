#include "Settings.h"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <istream>
#include <locale>
#include <ostream>
#include <sstream>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>

namespace aptnav {

namespace {

std::string_view trim(std::string_view s)
{
    while (!s.empty() && (s.front() == ' ' || s.front() == '\t')) {
        s.remove_prefix(1);
    }
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r')) {
        s.remove_suffix(1);
    }
    return s;
}

// Locale-independent number parsing ("0.5" regardless of the user's locale)
template <typename T>
bool parse(std::string_view text, T &out)
{
    std::istringstream in{std::string(text)};
    in.imbue(std::locale::classic());
    T v{};
    in >> v;
    if (!in || in.peek() != std::char_traits<char>::eof()) {
        return false;
    }
    out = v;
    return true;
}

bool parseBool(std::string_view text, bool &out)
{
    if (text == "1" || text == "true" || text == "yes" || text == "on") {
        out = true;
        return true;
    }
    if (text == "0" || text == "false" || text == "no" || text == "off") {
        out = false;
        return true;
    }
    return false;
}

// One table drives reading and writing, so keys cannot drift apart.
template <typename Fn>
void forEachBool(Settings &s, Fn &&fn)
{
    fn("keep_aspect_ratio", s.keepAspectRatio);
    fn("auto_show", s.autoShow);
    fn("heading_up", s.headingUp);
    // Layers: normal map "layer_*", enlarged map "enlarged_layer_*"
    for (auto [prefix, layers] : {std::pair<const char *, aptmap::MapLayers *>{"layer_", &s.layers},
                                  {"enlarged_layer_", &s.enlargedLayers}}) {
        auto key = [p = std::string(prefix)](const char *name) { return p + name; };
        fn(key("boundary"), layers->boundary);
        fn(key("pavements"), layers->pavements);
        fn(key("runways"), layers->runways);
        fn(key("taxi_lines"), layers->taxiLines); // older files: "lines" (read as this)
        fn(key("taxi_network"), layers->taxiNetwork);
        fn(key("runway_labels"), layers->runwayLabels);
        fn(key("taxiway_labels"), layers->taxiwayLabels);
        fn(key("parking"), layers->startups);
        fn(key("parking_labels"), layers->startupLabels);
        fn(key("traffic"), layers->traffic);
    }
}

template <typename Fn>
void forEachInt(Settings &s, Fn &&fn)
{
    fn("window_width", s.windowWidth);
    fn("window_height", s.windowHeight);
    fn("window_left", s.windowLeft);
    fn("window_top", s.windowTop);
    fn("snap_margin", s.snapMargin);
    fn("snap_position", s.snapPosition);
    fn("enlarge_max_screen", s.enlargeMaxPercent);
}

template <typename Fn>
void forEachFloat(Settings &s, Fn &&fn)
{
    fn("background_opacity", s.backgroundOpacity);
    fn("surface_opacity", s.surfaceOpacity);
    fn("follow_metres_per_pixel", s.followMetresPerPixel);
}

} // namespace

void Settings::clamp()
{
    windowWidth = std::clamp(windowWidth, 200, 4000);
    windowHeight = std::clamp(windowHeight, 150, 4000);
    windowLeft = std::clamp(windowLeft, -20000, 20000);
    windowTop = std::clamp(windowTop, -20000, 20000);
    snapMargin = std::clamp(snapMargin, 0, 500);
    if (snapPosition < 0 || snapPosition > static_cast<int>(SnapPosition::BottomRight)) {
        snapPosition = -1;
    }
    backgroundOpacity = std::clamp(backgroundOpacity, 0.0f, 1.0f);
    enlargeMaxPercent = std::clamp(enlargeMaxPercent, 30, 100);
    surfaceOpacity = std::clamp(surfaceOpacity, 0.0f, 1.0f);
    followMetresPerPixel = std::clamp(followMetresPerPixel, 0.05f, 20.0f);
}

SizeLimits windowSizeLimits(bool keepAspectRatio, double ratio)
{
    SizeLimits l;
    if (!keepAspectRatio || !(ratio > 0.0)) {
        return l;
    }
    // Narrow width first, then derive height from the narrowed width, so that
    // every width in range maps to a height in range (and vice versa).
    l.minWidth = std::max(l.minWidth, static_cast<int>(std::ceil(l.minHeight * ratio)));
    l.maxWidth = std::min(l.maxWidth, static_cast<int>(std::floor(l.maxHeight * ratio)));
    l.minHeight = std::max(l.minHeight, static_cast<int>(std::ceil(l.minWidth / ratio)));
    l.maxHeight = std::min(l.maxHeight, static_cast<int>(std::floor(l.maxWidth / ratio)));
    l.maxWidth = std::max(l.maxWidth, l.minWidth);     // extreme ratios: keep ranges non-empty
    l.maxHeight = std::max(l.maxHeight, l.minHeight);
    return l;
}

void setWindowWidth(Settings &s, int width, double ratio)
{
    const SizeLimits l = windowSizeLimits(s.keepAspectRatio, ratio);
    s.windowWidth = std::clamp(width, l.minWidth, l.maxWidth);
    if (s.keepAspectRatio && ratio > 0.0) {
        s.windowHeight = std::clamp(static_cast<int>(std::lround(s.windowWidth / ratio)), l.minHeight, l.maxHeight);
    }
}

void setWindowHeight(Settings &s, int height, double ratio)
{
    const SizeLimits l = windowSizeLimits(s.keepAspectRatio, ratio);
    s.windowHeight = std::clamp(height, l.minHeight, l.maxHeight);
    if (s.keepAspectRatio && ratio > 0.0) {
        s.windowWidth = std::clamp(static_cast<int>(std::lround(s.windowHeight * ratio)), l.minWidth, l.maxWidth);
    }
}

Settings readSettings(std::istream &in)
{
    Settings s;
    std::string line;
    while (std::getline(in, line)) {
        std::string_view l = trim(line);
        if (l.empty() || l.front() == '#' || l.front() == ';') {
            continue;
        }
        const auto eq = l.find('=');
        if (eq == std::string_view::npos) {
            continue;
        }
        std::string key(trim(l.substr(0, eq)));
        const std::string_view value = trim(l.substr(eq + 1));
        // Older files: one "lines" layer, now "taxi_lines" (the other lines are not drawn in the sim)
        if (key == "layer_lines" || key == "enlarged_layer_lines") {
            key.replace(key.size() - 5, 5, "taxi_lines");
        }

        if (key == "view_mode") {
            if (value == "fit") {
                s.viewMode = ViewMode::FitAirport;
            } else if (value == "follow") {
                s.viewMode = ViewMode::FollowAircraft;
            }
            continue;
        }
        if (key == "auto_show_size") {
            if (value == "normal") {
                s.autoShowSize = AutoShowSize::Normal;
            } else if (value == "enlarged") {
                s.autoShowSize = AutoShowSize::Enlarged;
            } else if (value == "last_used") {
                s.autoShowSize = AutoShowSize::LastUsed;
            }
            continue;
        }
        forEachBool(s, [&](std::string_view k, bool &v) {
            if (k == key) {
                parseBool(value, v);
            }
        });
        forEachInt(s, [&](std::string_view k, int &v) {
            if (k == key) {
                parse(value, v);
            }
        });
        forEachFloat(s, [&](std::string_view k, float &v) {
            if (k == key) {
                parse(value, v);
            }
        });
    }
    s.clamp();
    return s;
}

void writeSettings(std::ostream &out, const Settings &settings)
{
    Settings s = settings; // forEach* need non-const access
    std::ostringstream o;
    o.imbue(std::locale::classic());
    o << "# AptNavNG settings (written by the plugin; edit while X-Plane is not running)\n";
    o << "view_mode = " << (s.viewMode == ViewMode::FollowAircraft ? "follow" : "fit") << "\n";
    static const char *const sizeNames[] = {"normal", "enlarged", "last_used"};
    o << "auto_show_size = " << sizeNames[static_cast<int>(s.autoShowSize)] << "\n";
    forEachInt(s, [&](std::string_view k, int &v) { o << k << " = " << v << "\n"; });
    forEachFloat(s, [&](std::string_view k, float &v) { o << k << " = " << v << "\n"; });
    forEachBool(s, [&](std::string_view k, bool &v) { o << k << " = " << (v ? 1 : 0) << "\n"; });
    out << o.str();
}

bool loadSettings(const std::filesystem::path &file, Settings &settings)
{
    std::ifstream in(file, std::ios::binary);
    if (!in) {
        return false;
    }
    settings = readSettings(in);
    return true;
}

bool saveSettings(const std::filesystem::path &file, const Settings &settings)
{
    auto tmp = file;
    tmp += ".tmp";
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        if (!out) {
            return false;
        }
        writeSettings(out, settings);
        if (!out.flush()) {
            return false;
        }
    }
    std::error_code ec;
    std::filesystem::rename(tmp, file, ec);
    if (ec) {
        std::filesystem::remove(tmp, ec);
        return false;
    }
    return true;
}

} // namespace aptnav
