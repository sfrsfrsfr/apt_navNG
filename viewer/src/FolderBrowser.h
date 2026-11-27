#pragma once

// Folder browser for choosing an X-Plane folder inside the viewer (Dear ImGui
// modal; no native dialog dependency). Listing: aptdat::listSubfolders.

#include "aptdat/XPlaneInstalls.h"

#include <filesystem>
#include <vector>

namespace viewer {

class FolderBrowser {
public:
    // Opens the browser at `start` (falls back to its nearest existing parent,
    // else the home folder).
    void open(std::filesystem::path start);
    // Draws the modal while open; true (and `chosen` set) when the user picked
    // an X-Plane folder.
    bool draw(std::filesystem::path &chosen);

private:
    void go(std::filesystem::path dir);

    bool                      openRequested_ = false;
    std::filesystem::path     dir_;
    std::vector<aptdat::Subfolder> entries_;
};

} // namespace viewer
