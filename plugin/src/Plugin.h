#pragma once

// Plugin core: owns settings, the airport index, the airport locator, the
// map and settings windows, commands, the Plugins menu entry and the flight
// loop. Created in XPluginStart, destroyed in XPluginStop.

#include "Command.h"
#include "MapWindow.h"
#include "Traffic.h"
#include "Settings.h"
#include "SettingsWindow.h"
#include "TaxiRouteWindow.h"

#include "aptdat/Airport.h"
#include "aptdat/AirportIndex.h"
#include "aptmap/AirportLocator.h"
#include "aptmap/MapGeometry.h"

#include <XPLMDataAccess.h>
#include <XPLMMenus.h>
#include <XPLMProcessing.h>

#include <atomic>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <thread>
#include <vector>

namespace aptnav {

class Plugin {
public:
    Plugin();
    ~Plugin();
    Plugin(const Plugin &) = delete;
    Plugin &operator=(const Plugin &) = delete;

    void enable();
    void disable();
    void receiveMessage(int message, void *param);

private:
    static float flightLoopCb(float, float, int, void *ref);
    float flightLoop();

    std::optional<AircraftState> readAircraft() const;
    void updateLanding(const AircraftState &aircraft);
    void updateAirport(const AircraftState &aircraft);
    void loadAirport(const aptdat::IndexedAirport &entry);

    void setMapVisible(bool visible);
    void setEnlarged(bool enlarged);
    void toggleSettings();
    void toggleTaxiRoute();
    void taxiRouteClosed();       // also by the window's close box (taxiRouteLoop_)
    aptmap::TaxiRoute planRoute(Destination destination);
    aptmap::TaxiRoute planManualRoute(const aptmap::ManualRouteSpec &spec);
    std::optional<aptmap::Vec2> routeStart(aptmap::TaxiRoute &route, aptmap::RouteOptions &options);
    void showRoute(const aptmap::TaxiRoute &route, const std::string &to, const aptmap::RouteOptions &options);
    void snapWindow(SnapPosition where);
    void restoreSnapPosition();   // recognises a snapped window in settings that do not say so
    void applyWindowGeometry();   // settings (+ enlarged state) -> X-Plane window, clamped to the screen
    void settingsChanged();
    void saveSettingsNow();
    void updateMenu();

    std::filesystem::path xplaneRoot_;
    std::filesystem::path settingsFile_;
    Settings              settings_;
    bool                  settingsDirty_ = false;
    float                 dirtySince_ = 0.0f;
    int                   appliedSnapMargin_ = 0; // the window is re-snapped when the setting differs

    // Airport index, built in the background
    aptdat::AirportIndex  index_;     // written by indexer_ before indexReady_ = true
    std::atomic<bool>     indexReady_{false};
    std::atomic<bool>     indexFailed_{false};
    std::jthread          indexer_;

    std::unique_ptr<aptmap::AirportLocator> locator_;
    std::optional<aptdat::Airport>          airport_;
    aptmap::MapGeometry                     geometry_;
    std::string                             airportIdent_;
    bool                                    wasInRange_ = false;

    // Landing detection for "auto show": time the aircraft left the ground
    // (unset while on the ground) and a touchdown waiting for its airport.
    std::optional<float> airborneSince_;
    bool                 autoShowPending_ = false;

    std::unique_ptr<Traffic>        traffic_;   // other aircraft (TCAS datarefs)
    std::unique_ptr<MapWindow>      map_;
    std::unique_ptr<SettingsWindow> settingsWindow_;
    std::unique_ptr<TaxiRouteWindow> taxiRouteWindow_;

    std::vector<std::unique_ptr<Command>> commands_;
    XPLMCommandRef                        toggleMapCmd_ = nullptr;
    XPLMMenuID                            menu_ = nullptr;
    int                                   pluginsMenuItem_ = -1;
    int                                   menuShowMap_ = -1;
    int                                   menuEnlarge_ = -1;
    bool                                  enlarged_ = false; // not saved: starts normal
    bool                                  taxiRouteOpen_ = false;
    bool                                  enlargedForRoute_ = false; // back to normal when the taxi route window closes

    XPLMFlightLoopID loop_ = nullptr;
    XPLMFlightLoopID taxiRouteLoop_ = nullptr; // every frame while the taxi route window is open
    XPLMDataRef      latRef_ = nullptr, lonRef_ = nullptr, headingRef_ = nullptr, onGroundRef_ = nullptr;
    XPLMDataRef      wingSpanRef_ = nullptr; // float[64] TCAS wake data, slot 0 = user aircraft
};

} // namespace aptnav
