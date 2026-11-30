#include "ViewerPrefs.h"

#include <cstdlib>
#include <fstream>
#include <string>
#include <system_error>
#include <utility>

namespace fs = std::filesystem;

namespace viewer {

namespace {

constexpr const char *kRootKey = "xplane_root";

// Layer switches shown in the side panel ("traffic" is plugin only)
constexpr std::pair<const char *, bool aptmap::MapLayers::*> kLayerKeys[] = {
    {"layer.boundary", &aptmap::MapLayers::boundary},
    {"layer.pavements", &aptmap::MapLayers::pavements},
    {"layer.runways", &aptmap::MapLayers::runways},
    {"layer.taxi_lines", &aptmap::MapLayers::taxiLines},
    {"layer.other_lines", &aptmap::MapLayers::otherLines},
    {"layer.edge_lights", &aptmap::MapLayers::edgeLights},
    {"layer.taxi_network", &aptmap::MapLayers::taxiNetwork},
    {"layer.taxiway_names", &aptmap::MapLayers::taxiwayLabels},
    {"layer.parking", &aptmap::MapLayers::startups},
    {"layer.parking_names", &aptmap::MapLayers::startupLabels},
};

fs::path fromUtf8(const std::string &s) { return fs::path(std::u8string(s.begin(), s.end())); }

std::string toUtf8(const fs::path &p)
{
    const std::u8string u = p.generic_u8string();
    return {u.begin(), u.end()};
}

} // namespace

fs::path prefsFile()
{
    const char *home = std::getenv(
#if defined(_WIN32)
        "USERPROFILE"
#else
        "HOME"
#endif
    );
    const fs::path homeDir = home ? home : ".";
#if defined(_WIN32)
    const char *appData = std::getenv("APPDATA");
    return (appData && *appData ? fs::path(appData) : homeDir) / "aptnav-viewer.ini";
#elif defined(__APPLE__)
    return homeDir / "Library" / "Preferences" / "aptnav-viewer.ini";
#else
    const char *xdg = std::getenv("XDG_CONFIG_HOME");
    return (xdg && *xdg ? fs::path(xdg) : homeDir / ".config") / "aptnav-viewer.ini";
#endif
}

Prefs readPrefs(const fs::path &file)
{
    auto trim = [](const std::string &s) {
        const auto b = s.find_first_not_of(" \t"), e = s.find_last_not_of(" \t\r");
        return b == std::string::npos ? std::string() : s.substr(b, e - b + 1);
    };
    Prefs prefs;
    std::ifstream in(file);
    std::string line;
    while (std::getline(in, line)) {
        const auto eq = line.find('=');
        if (eq == std::string::npos || trim(line).starts_with('#')) {
            continue;
        }
        const std::string key = trim(line.substr(0, eq));
        if (!key.empty()) {
            prefs[key] = trim(line.substr(eq + 1));
        }
    }
    return prefs;
}

bool writePrefs(const Prefs &prefs, const fs::path &file)
{
    std::error_code ec;
    fs::create_directories(file.parent_path(), ec);
    std::ofstream out(file, std::ios::trunc);
    out << "# aptnav-viewer preferences\n";
    for (const auto &[key, value] : prefs) {
        out << key << " = " << value << "\n";
    }
    return static_cast<bool>(out);
}

std::optional<fs::path> rememberedXPlaneRoot(const fs::path &file)
{
    const Prefs prefs = readPrefs(file);
    const auto it = prefs.find(kRootKey);
    if (it == prefs.end() || it->second.empty()) {
        return std::nullopt;
    }
    return fromUtf8(it->second);
}

bool rememberXPlaneRoot(const fs::path &root, const fs::path &file)
{
    Prefs prefs = readPrefs(file);
    prefs[kRootKey] = toUtf8(root);
    return writePrefs(prefs, file);
}

void rememberedLayers(aptmap::MapLayers &layers, const fs::path &file)
{
    const Prefs prefs = readPrefs(file);
    for (const auto &[key, member] : kLayerKeys) {
        const auto it = prefs.find(key);
        if (it != prefs.end() && (it->second == "1" || it->second == "0")) {
            layers.*member = it->second == "1";
        }
    }
}

bool rememberLayers(const aptmap::MapLayers &layers, const fs::path &file)
{
    Prefs prefs = readPrefs(file);
    for (const auto &[key, member] : kLayerKeys) {
        prefs[key] = layers.*member ? "1" : "0";
    }
    return writePrefs(prefs, file);
}

} // namespace viewer
