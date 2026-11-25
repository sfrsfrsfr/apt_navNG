#include "aptdat/SceneryPacks.h"

#include <algorithm>
#include <fstream>
#include <istream>
#include <string>
#include <string_view>

namespace fs = std::filesystem;

namespace aptdat {

namespace {

constexpr std::string_view kPackPrefix         = "SCENERY_PACK ";
constexpr std::string_view kDisabledPackPrefix = "SCENERY_PACK_DISABLED ";
constexpr std::string_view kGlobalAirportsTag  = "*GLOBAL_AIRPORTS*";
constexpr std::string_view kUtf8Bom            = "\xEF\xBB\xBF";

std::string_view trimRight(std::string_view s)
{
    while (!s.empty() && (s.back() == '\r' || s.back() == '\n' || s.back() == ' ' || s.back() == '\t')) {
        s.remove_suffix(1);
    }
    return s;
}

// The ini is UTF-8; path(std::string) would use the local code page on Windows.
fs::path utf8Path(std::string_view s)
{
    return fs::path(std::u8string(s.begin(), s.end()));
}

fs::path resolvePackPath(std::string_view raw, const fs::path &xplaneRoot)
{
    // "Custom Scenery/LFSD/" -> no trailing separator, so filename() works
    while (raw.size() > 1 && (raw.back() == '/' || raw.back() == '\\')) {
        raw.remove_suffix(1);
    }
    fs::path p = utf8Path(raw);
    if (p.is_relative()) {
        p = xplaneRoot / p;
    }
    return p.lexically_normal();
}

} // namespace

fs::path globalAirportsPath(const fs::path &xplaneRoot)
{
    return (xplaneRoot / "Global Scenery" / "Global Airports").lexically_normal();
}

std::vector<SceneryPack> parseSceneryPacks(std::istream &in, const fs::path &xplaneRoot)
{
    std::vector<SceneryPack> packs;
    bool haveGlobalAirports = false;
    bool firstLine = true;

    std::string buffer;
    while (std::getline(in, buffer)) {
        std::string_view line = trimRight(buffer);
        if (firstLine && line.starts_with(kUtf8Bom)) {
            line.remove_prefix(kUtf8Bom.size());
        }
        firstLine = false;

        // Header ("I"/"A", "1000 Version", "SCENERY"), blank lines and unknown
        // keywords are ignored. DISABLED must be checked first: SCENERY_PACK is
        // a prefix of it. The path is the rest of the line (it contains spaces).
        bool enabled;
        if (line.starts_with(kDisabledPackPrefix)) {
            enabled = false;
            line.remove_prefix(kDisabledPackPrefix.size());
        } else if (line.starts_with(kPackPrefix)) {
            enabled = true;
            line.remove_prefix(kPackPrefix.size());
        } else {
            continue;
        }

        if (line.empty()) {
            continue;
        }

        if (line == kGlobalAirportsTag) {
            packs.push_back({globalAirportsPath(xplaneRoot), enabled, true});
            haveGlobalAirports = true;
        } else {
            packs.push_back({resolvePackPath(line, xplaneRoot), enabled, false});
        }
    }

    if (!haveGlobalAirports) {
        // X-Plane 11 rule: Global Airports below all custom scenery
        packs.push_back({globalAirportsPath(xplaneRoot), true, true});
    }
    return packs;
}

std::vector<SceneryPack> readSceneryPacks(const fs::path &xplaneRoot)
{
    const fs::path customScenery = xplaneRoot / "Custom Scenery";

    std::ifstream ini(customScenery / "scenery_packs.ini", std::ios::binary);
    if (ini) {
        return parseSceneryPacks(ini, xplaneRoot);
    }

    // No ini (X-Plane never started): every folder in Custom Scenery, alphabetical
    std::vector<SceneryPack> packs;
    std::error_code ec;
    for (fs::directory_iterator it(customScenery, ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code dirEc;
        if (it->is_directory(dirEc)) { // follows symlinks
            packs.push_back({it->path().lexically_normal(), true, false});
        }
    }
    std::sort(packs.begin(), packs.end(), [](const SceneryPack &a, const SceneryPack &b) {
        return a.path.filename() < b.path.filename();
    });

    packs.push_back({globalAirportsPath(xplaneRoot), true, true});
    return packs;
}

} // namespace aptdat
