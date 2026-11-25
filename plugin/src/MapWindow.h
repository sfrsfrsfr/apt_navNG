#pragma once

// The airport map overlay: a borderless, input-transparent window that shows
// the current airport and the user aircraft. No UI elements of its own.

#include "ImGuiXpWindow.h"
#include "Settings.h"

#include "aptmap/MapGeometry.h"
#include "aptmap/MapRenderer.h"

#include <functional>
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
    // Called every frame before drawing, so the aircraft symbol (and the map in
    // follow / heading-up mode) moves at the sim's frame rate.
    using AircraftSource = std::function<std::optional<AircraftState>()>;
    void setAircraftSource(AircraftSource source) { aircraftSource_ = std::move(source); }

private:
    void buildUi() override;

    const Settings              &settings_;
    const aptmap::MapGeometry   *geometry_ = nullptr;
    std::string                  title_;
    std::string                  message_;
    AircraftSource               aircraftSource_;
    std::optional<AircraftState> aircraft_;     // read at the start of each frame
    aptmap::Camera               camera_;
};

} // namespace aptnav
