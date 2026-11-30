#pragma once

// Desktop viewer UI: airport search, info panel, layer switches and the map.
// Pure Dear ImGui; window and GL setup live in main.cpp.

#include "FolderBrowser.h"

#include "aptdat/AirportIndex.h"
#include "aptdat/Airport.h"
#include "aptmap/Camera.h"
#include "aptmap/HoverDelay.h"
#include "aptmap/MapGeometry.h"
#include "aptmap/MapRenderer.h"
#include "aptmap/MapSymbols.h"
#include "aptmap/TaxiRouter.h"

#include <atomic>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

namespace viewer {

struct ViewerOptions {
    std::filesystem::path xplaneRoot;
    std::string           airport;            // ident to open once indexed
    double                headingUpDeg = 0.0;
    double                metresPerPixel = 0.0; // 0 = fit airport
    bool                  taxiNetwork = false;
    std::string           route;              // "FROM,TO[,CLASS]": plan once the airport is shown
    std::string           manualRoute;        // "FROM:TAXIWAYS, DESTINATION[:CLASS]": manual route, likewise
    bool                  usePrefs = true;    // layer switches from / to the prefs file (off for screenshots)
};

class ViewerApp {
public:
    explicit ViewerApp(ViewerOptions options);
    ~ViewerApp();
    ViewerApp(const ViewerApp &) = delete;
    ViewerApp &operator=(const ViewerApp &) = delete;

    // Builds the UI for one frame (between ImGui::NewFrame() and ImGui::Render()).
    void frame();

    // Index finished and the requested airport (if any) is shown.
    bool settled() const;
    // Message for the console when something went wrong (no X-Plane, unknown ICAO).
    const std::string &error() const { return error_; }

private:
    enum class IndexState { Running, Ready, Failed };

    // (Re)indexes `root` in the background; drops the shown airport and reopens
    // `airport` (ident) from the new index when it is ready.
    void startIndex(std::filesystem::path root, std::string airport);
    // X-Plane folder chooser at the top of the side panel; a choice is remembered.
    void drawFolderChooser();
    void loadAirport(const aptdat::IndexedAirport &entry);
    void updateSearch();
    // Airport whose ident or ICAO code equals `query` (case-insensitive, spaces trimmed).
    const aptdat::IndexedAirport *exactMatch(std::string_view query) const;
    void drawSidePanel(float width);
    void drawAirportInfo();
    void drawMap(ImVec2 origin, ImVec2 size);
    void handleMapInput(ImVec2 origin, ImVec2 size);
    // Taxi route section: From / To (runway ends, parking positions), aircraft class
    void drawRoutePanel(float width);
    bool routePointCombo(const char *id, aptmap::Destination &point);
    void resetRoute();
    void planRouteOption(); // ViewerOptions::route / manualRoute
    void planManualRoute(); // from routeFrom_ along manualText_ (on every edit)

    ViewerOptions options_;

    std::atomic<IndexState> indexState_{IndexState::Running};
    aptdat::AirportIndex    index_;      // written by the worker before indexState_ = Ready
    std::jthread            indexer_;
    long long               indexMs_ = 0;

    char                                       query_[64] = {};
    std::string                                lastQuery_;
    bool                                       searchDirty_ = true;
    std::vector<const aptdat::IndexedAirport *> results_;

    std::optional<aptdat::Airport> airport_;
    aptmap::MapGeometry            geometry_;
    aptmap::Camera                 camera_;
    aptmap::MapLayers              layers_;
    aptmap::MapLayers              savedLayers_;         // as last written to the prefs file
    aptmap::MapStyle               style_ = aptmap::MapStyle::dark();
    aptmap::DrawStats              drawStats_;
    double                         drawMs_ = 0.0;   // smoothed aptmap::drawMap time
    bool                           fitPending_ = false;
    bool                           autoFit_ = false;     // refit when the map area resizes (until zoom/pan)
    ImVec2                         fittedSize_{};        // map area size of the last fit
    bool                           initialAirportDone_ = false;
    std::string                    pendingAirport_;      // reopened once indexing is done
    std::vector<std::filesystem::path> installs_;        // X-Plane folders found at start
    FolderBrowser                  folderBrowser_;       // "Browse..." for other X-Plane folders
    std::string                    error_;
    std::string                    hoverText_;
    std::string                    sourceFile_;          // apt.dat the airport came from (shown on the map)

    // Taxi route planning (per airport)
    std::vector<aptmap::Destination>  runwayEnds_;
    std::vector<aptmap::ParkingGroup> parkingGroups_;
    aptmap::Destination               routeFrom_, routeTo_;
    char                              routeClass_ = 0;   // aircraft size class, 0 = unknown
    char                              manualText_[256] = {}; // manual route: taxiways, then destination
    std::optional<aptmap::TaxiRoute>  route_;            // last "Plan route" / manual route result (also errors)
    int                            hoverParking_ = -1;   // parking position under the mouse this frame
    int                            hoverEdge_ = -1;      // else taxi network segment under the mouse
    aptmap::Vec2                   hoverPoint_{};        // mouse position in the map (px)
    aptmap::HoverDelay             hover_{1.0};          // its label shows after resting 1 s
};

} // namespace viewer
