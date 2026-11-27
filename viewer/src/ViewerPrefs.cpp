#include "ViewerPrefs.h"

#include <cstdlib>
#include <fstream>
#include <string>
#include <system_error>

namespace fs = std::filesystem;

namespace viewer {

namespace {

constexpr const char *kRootKey = "xplane_root";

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

std::optional<fs::path> rememberedXPlaneRoot(const fs::path &file)
{
    std::ifstream in(file);
    std::string line;
    while (std::getline(in, line)) {
        const auto eq = line.find('=');
        if (eq == std::string::npos) {
            continue;
        }
        auto trim = [](std::string s) {
            const auto b = s.find_first_not_of(" \t"), e = s.find_last_not_of(" \t\r");
            return b == std::string::npos ? std::string() : s.substr(b, e - b + 1);
        };
        if (trim(line.substr(0, eq)) == kRootKey) {
            const std::string value = trim(line.substr(eq + 1));
            if (!value.empty()) {
                return fromUtf8(value);
            }
        }
    }
    return std::nullopt;
}

bool rememberXPlaneRoot(const fs::path &root, const fs::path &file)
{
    std::error_code ec;
    fs::create_directories(file.parent_path(), ec);
    std::ofstream out(file, std::ios::trunc);
    out << "# aptnav-viewer preferences\n" << kRootKey << " = " << toUtf8(root) << "\n";
    return static_cast<bool>(out);
}

} // namespace viewer
