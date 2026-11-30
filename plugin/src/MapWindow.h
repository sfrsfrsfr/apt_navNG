#pragma once

// The airport map overlay: a borderless, input-transparent window that shows
// the current airport and the user aircraft. No UI elements of its own.

#include "ImGuiXpWindow.h"
#include "Settings.h"

#include "aptmap/Destination.h"
#include "aptmap/HoverDelay.h"
#include "aptmap/MapGeometry.h"
#include "aptmap/MapRenderer.h"

#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace aptnav {

using aptmap::Destination;

struct AircraftState {
    aptdat::LatLon position;
    float          headingDeg = 0.0f; // true heading
    bool           onGround = true;
    // Other aircraft only (TCAS targets)
    int            modeS = 0;         // 24-bit mode-S id, unique per aircraft
    std::string    callsign;          // flight id, may be empty
    std::string    icaoType;          // e.g. "A320", may be empty
};

class MapWindow : public ImGuiXpWindow {
public:
    static constexpr double kFitMargin = 0.03; // whole-airport view: margin per side (fraction)
    static constexpr double kHoverDelay = 1.0;  // seconds before a traffic / parking label shows

    MapWindow(const WindowParams &params, const Settings &settings);

    // Airport to show (nullptr = none loaded yet). Geometry must outlive its use here.
    void setAirport(const aptmap::MapGeometry *geometry, std::string title);
    // Message shown instead of / on top of the map (e.g. while indexing); empty = none.
    void setMessage(std::string message) { message_ = std::move(message); }
    // Called every frame before drawing, so the aircraft symbol (and the map in
    // follow / heading-up mode) moves at the sim's frame rate.
    using AircraftSource = std::function<std::optional<AircraftState>()>;
    void setAircraftSource(AircraftSource source) { aircraftSource_ = std::move(source); }

    // Other aircraft to show (those not onGround in the "in the air" colours);
    // also called every frame. Resting the mouse on one for kHoverDelay
    // seconds shows its callsign and type (on a parking position: its name,
    // size class and operation type).
    using TrafficSource = std::function<void(std::vector<AircraftState> &)>;
    void setTrafficSource(TrafficSource source) { trafficSource_ = std::move(source); }

    // Destination chosen in the taxi route window (parking position or runway
    // end): marked on the map with its name.
    void setDestination(Destination d) { destination_ = d; }
    // Planned taxi route (local metres; empty = none), drawn below the aircraft,
    // and the open last taxiway of a manual route being entered (segments as
    // point pairs; TaxiRoute::openTaxiway), drawn in the route colour too.
    void setRoute(std::vector<aptmap::Vec2> points, std::vector<aptmap::Vec2> openTaxiway)
    {
        route_ = std::move(points);
        openTaxiway_ = std::move(openTaxiway);
    }

    // Always show the whole airport north up (enlarged window), whatever the view settings.
    void setFitAirport(bool fit) { fitAirport_ = fit; }

    // Coarsest scale (m/px) at which the airport's taxiway labels are readable
    // (aptmap::readableMetresPerPixel with the window's font and all name
    // layers on, whatever the settings): unset until the first frame after an
    // airport is set; 0 = the airport has no taxiway names. `listener` is
    // called (during drawing) when it is measured.
    std::optional<double> readableMetresPerPixel() const { return readableMpp_; }
    void setReadableScaleListener(std::function<void()> listener) { readableListener_ = std::move(listener); }

private:
    void buildUi() override;

    const Settings              &settings_;
    const aptmap::MapGeometry   *geometry_ = nullptr;
    std::string                  title_;
    std::string                  message_;
    AircraftSource               aircraftSource_;
    std::optional<AircraftState> aircraft_;     // read at the start of each frame
    TrafficSource                trafficSource_;
    std::vector<AircraftState>   traffic_;      // reused every frame (no allocations)
    std::vector<aptmap::AircraftMarker> trafficMarkers_;
    aptmap::Camera               camera_;
    bool                         fitAirport_ = false;
    Destination                  destination_;
    std::vector<aptmap::Vec2>    route_;
    std::vector<aptmap::Vec2>    openTaxiway_;

    void updateReadableScale();
    // Layers of the current size (normal / enlarged)
    const aptmap::MapLayers &layers() const { return fitAirport_ ? settings_.enlargedLayers : settings_.layers; }
    void updateHover(ImDrawList &dl, const aptmap::MapStyle &style, ImVec2 viewportSize);
    aptmap::HoverDelay           hover_{kHoverDelay};
    std::optional<double>        readableMpp_;
    int                          airportSerial_ = 0;   // bumped by setAirport
    int                          measuredSerial_ = -1;
    std::function<void()>        readableListener_;
};

} // namespace aptnav
