#pragma once

// Viewer preferences kept between runs (the X-Plane folder chosen in the side
// panel, the map layer switches), as "key = value" lines in the user's config folder.

#include "aptmap/MapLayers.h"

#include <filesystem>
#include <map>
#include <optional>
#include <string>

namespace viewer {

using Prefs = std::map<std::string, std::string>;

// $XDG_CONFIG_HOME/aptnav-viewer.ini (else ~/.config/...) on Linux,
// ~/Library/Preferences/aptnav-viewer.ini on macOS, %APPDATA%\aptnav-viewer.ini on Windows.
std::filesystem::path prefsFile();

// All keys in the file (empty if it is missing).
Prefs readPrefs(const std::filesystem::path &file = prefsFile());
// Replaces the file with `prefs`; false if it cannot be written.
bool writePrefs(const Prefs &prefs, const std::filesystem::path &file = prefsFile());

// The X-Plane folder the user last chose (unset if none, or the file is missing).
std::optional<std::filesystem::path> rememberedXPlaneRoot(const std::filesystem::path &file = prefsFile());
// Stores it, keeping the other preferences; false if the file cannot be written.
bool rememberXPlaneRoot(const std::filesystem::path &root, const std::filesystem::path &file = prefsFile());

// Layer switches stored in the file; layers it does not mention keep their value.
void rememberedLayers(aptmap::MapLayers &layers, const std::filesystem::path &file = prefsFile());
// Stores them, keeping the other preferences; false if the file cannot be written.
bool rememberLayers(const aptmap::MapLayers &layers, const std::filesystem::path &file = prefsFile());

} // namespace viewer
