#include "aptdat/XPlaneInstalls.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <fstream>
#include <string>
#include <system_error>

namespace fs = std::filesystem;

namespace aptdat {

bool isXPlaneFolder(const fs::path &dir)
{
    std::error_code ec;
    return fs::is_directory(dir / "Resources", ec) &&
           (fs::is_directory(dir / "Custom Scenery", ec) || fs::is_directory(dir / "Global Scenery", ec));
}

std::vector<Subfolder> listSubfolders(const fs::path &dir)
{
    auto lower = [](std::string s) {
        for (char &ch : s) {
            ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
        }
        return s;
    };
    std::vector<Subfolder> out;
    std::error_code ec;
    for (fs::directory_iterator it(dir, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end;
         it.increment(ec)) {
        std::error_code tec;
        if (!it->is_directory(tec)) {
            continue;
        }
        const std::u8string u = it->path().filename().u8string();
        std::string name(u.begin(), u.end());
        if (name.empty() || name.front() == '.') {
            continue;
        }
        out.push_back({std::move(name), isXPlaneFolder(it->path())});
    }
    std::sort(out.begin(), out.end(), [&](const Subfolder &a, const Subfolder &b) { return lower(a.name) < lower(b.name); });
    return out;
}

std::vector<fs::path> findXPlaneInstalls(const std::vector<fs::path> &installLists, const std::vector<fs::path> &searchDirs)
{
    std::vector<fs::path> found;
    auto add = [&](fs::path dir) {
        if (dir.empty()) {
            return;
        }
        if (!dir.has_filename()) {
            dir = dir.parent_path(); // "/home/x/X-Plane 12/" as the installer writes it
        }
        if (!isXPlaneFolder(dir)) {
            return; // removed or moved since (installer lists keep old entries)
        }
        std::error_code ec;
        const fs::path canonical = fs::weakly_canonical(dir, ec);
        found.push_back(ec ? dir : canonical);
    };
    for (const auto &list : installLists) {
        std::ifstream in(list);
        std::string line;
        while (std::getline(in, line)) {
            while (!line.empty() && (line.back() == '\r' || line.back() == ' ' || line.back() == '\t')) {
                line.pop_back();
            }
            add(fs::path(std::u8string(line.begin(), line.end())));
        }
    }
    for (const auto &dir : searchDirs) {
        std::error_code ec;
        for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) {
            if (it->path().filename().string().starts_with("X-Plane")) {
                add(it->path());
            }
        }
    }
    std::sort(found.begin(), found.end());
    found.erase(std::unique(found.begin(), found.end()), found.end());
    return found;
}

std::vector<fs::path> findXPlaneInstalls()
{
    std::vector<fs::path> lists, dirs;
    auto addLists = [&](const fs::path &dir) {
        for (const char *name : {"x-plane_install_12.txt", "x-plane_install_11.txt"}) {
            lists.push_back(dir / name);
        }
    };
#if defined(_WIN32)
    if (const char *local = std::getenv("LOCALAPPDATA"); local && *local) {
        addLists(local);
    }
    const char *home = std::getenv("USERPROFILE");
#else
    const char *home = std::getenv("HOME");
#endif
    if (home && *home) {
#if defined(__APPLE__)
        addLists(fs::path(home) / "Library" / "Preferences");
#elif !defined(_WIN32)
        addLists(fs::path(home) / ".x-plane");
#endif
        dirs.emplace_back(home);
    }
    return findXPlaneInstalls(lists, dirs);
}

} // namespace aptdat
