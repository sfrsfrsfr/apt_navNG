#pragma once

// Viewer preferences kept between runs (currently the X-Plane folder chosen
// in the side panel), as "key = value" lines in the user's config folder.

#include <filesystem>
#include <optional>

namespace viewer {

// $XDG_CONFIG_HOME/aptnav-viewer.ini (else ~/.config/...) on Linux,
// ~/Library/Preferences/aptnav-viewer.ini on macOS, %APPDATA%\aptnav-viewer.ini on Windows.
std::filesystem::path prefsFile();

// The X-Plane folder the user last chose (unset if none, or the file is missing).
std::optional<std::filesystem::path> rememberedXPlaneRoot(const std::filesystem::path &file = prefsFile());
// Stores it; false if the file cannot be written.
bool rememberXPlaneRoot(const std::filesystem::path &root, const std::filesystem::path &file = prefsFile());

} // namespace viewer
