#pragma once

// Finding X-Plane installations: the folders X-Plane's installer records
// (x-plane_install_12.txt / _11.txt) and X-Plane* folders in the home folder.

#include <filesystem>
#include <string>
#include <vector>

namespace aptdat {

// True if `dir` looks like an X-Plane folder (Resources plus Custom or Global Scenery).
bool isXPlaneFolder(const std::filesystem::path &dir);

struct Subfolder {
    std::string name;     // UTF-8
    bool        isXPlane; // isXPlaneFolder()
};

// Sub-folders of `dir` (for a folder browser), sorted case-insensitively;
// hidden ones (".name") left out; an unreadable folder gives an empty list.
std::vector<Subfolder> listSubfolders(const std::filesystem::path &dir);

// Existing X-Plane folders, sorted by path, without duplicates: those listed in
// `installLists` (one path per line, as X-Plane's installer writes them) and
// folders named "X-Plane*" directly in each of `searchDirs`.
std::vector<std::filesystem::path> findXPlaneInstalls(const std::vector<std::filesystem::path> &installLists,
                                                      const std::vector<std::filesystem::path> &searchDirs);

// Same with the platform's places: the installer lists in ~/.x-plane (Linux),
// ~/Library/Preferences (macOS) or %LOCALAPPDATA% (Windows), and the home folder.
std::vector<std::filesystem::path> findXPlaneInstalls();

} // namespace aptdat
