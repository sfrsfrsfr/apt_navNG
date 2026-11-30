#pragma once

// "Taxi Route" window, opened from the Plugins menu or the taxi_route
// command: the current airport's runway ends and parking positions (grouped
// by operation type: GA, Airline, Cargo, Mil, other), one of which can be
// selected as the destination; "Plan route" plans a route to it from the
// aircraft. Selection and route are reported to listeners (shown on the map).

#include "ImGuiXpWindow.h"

#include "aptmap/Destination.h"
#include "aptmap/MapGeometry.h"
#include "aptmap/MapRenderer.h"
#include "aptmap/MapSymbols.h"
#include "aptmap/TaxiRouter.h"

#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace aptnav {

using aptmap::Destination;

class TaxiRouteWindow : public ImGuiXpWindow {
public:
    explicit TaxiRouteWindow(const WindowParams &params);

    // Airport to list (nullptr = none); clears the selection.
    void setAirport(const aptmap::MapGeometry *geometry, std::string title);
    Destination selected() const { return selected_; }
    void setSelectionListener(std::function<void(Destination)> listener) { listener_ = std::move(listener); }
    // "Plan route": plans from the aircraft to the destination (the plugin
    // also shows it on the map); `clear` removes it from the map.
    void setRoutePlanner(std::function<aptmap::TaxiRoute(Destination)> plan, std::function<void()> clear)
    {
        planner_ = std::move(plan);
        clearRoute_ = std::move(clear);
    }

private:
    void buildUi() override;
    void select(Destination d);
    void resetRoute();
    void drawRunways(const aptmap::MapStyle &style);
    void drawParkings(const aptmap::MapStyle &style);
    // Selectable row: a click selects it (or deselects it if selected).
    void row(const std::string &label, Destination d);

    const aptmap::MapGeometry        *geometry_ = nullptr;
    std::string                       title_;
    std::vector<Destination>          runwayEnds_; // natural order of their names
    std::vector<aptmap::ParkingGroup> groups_;
    Destination                       selected_;
    bool                              scrollToSelected_ = false;
    std::function<void(Destination)>  listener_;
    std::function<aptmap::TaxiRoute(Destination)> planner_;
    std::function<void()>             clearRoute_;
    std::optional<aptmap::TaxiRoute>  route_;      // last "Plan route" result (also errors)
};

} // namespace aptnav
