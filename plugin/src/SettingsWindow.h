#pragma once

// Settings dialog, opened from the Plugins menu or the settings command.
// Edits the shared Settings object and reports every change via callbacks.

#include "ImGuiXpWindow.h"
#include "Settings.h"

#include <functional>

namespace aptnav {

struct SettingsActions {
    std::function<void()>             changed;      // any setting edited (save + apply)
    std::function<bool()>             mapVisible;
    std::function<void(bool)>         setMapVisible;
    std::function<void(SnapPosition)> snap;
};

class SettingsWindow : public ImGuiXpWindow {
public:
    SettingsWindow(const WindowParams &params, Settings &settings, SettingsActions actions);

private:
    void buildUi() override;

    Settings       &settings_;
    SettingsActions actions_;
    double          lockedRatio_ = 0.0; // width / height while "keep aspect ratio" is on; 0 = capture
    bool            editEnlargedLayers_ = false; // Layers section edits the enlarged map's set
};

} // namespace aptnav
