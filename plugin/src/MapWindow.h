#pragma once

// The airport map overlay: a borderless, input-transparent window that shows
// the current airport and the user aircraft. No UI elements of its own.

#include "ImGuiXpWindow.h"
#include "Settings.h"

#include "aptmap/MapGeometry.h"
#include "aptmap/MapRenderer.h"

#include <optional>
#include <string>

namespace aptnav {

struct AircraftState {
    aptdat::LatLon position;
    float          headingDeg = 0.0f; // true heading
    bool           onGround = true;
};

class MapWindow : public ImGuiXpWindow {
public:
    MapWindow(const WindowParams &params, const Settings &settings);

    // Airport to show (nullptr = none loaded yet). Geometry must outlive its use here.
    void setAirport(const aptmap::MapGeometry *geometry, std::string title);
    // Message shown instead of / on top of the map (e.g. while indexing); empty = none.
    void setMessage(std::string message) { message_ = std::move(message); }
    void setAircraft(const std::optional<AircraftState> &aircraft) { aircraft_ = aircraft; }

private:
    void buildUi() override;

    const Settings              &settings_;
    const aptmap::MapGeometry   *geometry_ = nullptr;
    std::string                  title_;
    std::string                  message_;
    std::optional<AircraftState> aircraft_;
    aptmap::Camera               camera_;
};

} // namespace aptnav
