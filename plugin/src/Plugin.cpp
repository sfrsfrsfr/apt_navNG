#include "Plugin.h"

#include "Log.h"

#include "aptdat/AptDatParser.h"
#include "aptdat/SceneryPacks.h"
#include "aptmap/TaxiRouter.h"

#include <XPLMDisplay.h>
#include <XPLMPlugin.h>
#include <XPLMUtilities.h>

#include <algorithm>
#include <chrono>
#include <cmath>

namespace fs = std::filesystem;

namespace aptnav {

namespace {

constexpr float kLoopInterval = 1.0f;      // airport detection rate (s)
// A touchdown counts as a landing only after this long in the air; filters
// bounces and the short drop when X-Plane places the aircraft on a runway.
constexpr float kMinAirborneSeconds = 5.0f;
constexpr float kSaveDelay = 2.0f;         // save settings this long after the last change (s)
// Enlarged map: scale for airports without taxiway labels.
constexpr double kNoLabelsMetresPerPixel = 2.0;

fs::path systemPath()
{
    char buf[2048] = {};
    XPLMGetSystemPath(buf); // native paths enabled in XPluginStart
    return fs::path(buf);
}

fs::path settingsPath()
{
    char buf[2048] = {};
    XPLMGetPrefsPath(buf); // .../Output/preferences/<X-Plane prefs file>
    return fs::path(buf).parent_path() / "AptNavNG.ini";
}

struct ScreenBounds {
    int left = 0, top = 768, right = 1024, bottom = 0;
};

ScreenBounds screenBounds()
{
    ScreenBounds s;
    XPLMGetScreenBoundsGlobal(&s.left, &s.top, &s.right, &s.bottom);
    return s;
}

// Offset of the enlarged window on one axis: the same relative place between
// the snap margins as the normal window, so a window snapped to an edge or
// the centre stays there when it grows. Clamped to the screen.
int enlargedOffset(int offset, int size, int bigSize, int screen, int margin)
{
    const int range = screen - size - 2 * margin;
    const double frac = range > 0 ? static_cast<double>(offset - margin) / range : 0.5;
    const auto o = static_cast<int>(std::lround(margin + frac * (screen - bigSize - 2 * margin)));
    return std::clamp(o, 0, std::max(0, screen - bigSize));
}

// Window offset (from the screen's top-left) at a snap position. The margin
// applies at screen edges only; middle positions are centred.
struct WindowOffset {
    int  left = 0, top = 0;
    bool operator==(const WindowOffset &) const = default;
};

WindowOffset snapOffset(const Settings &s, int position)
{
    const ScreenBounds sb = screenBounds();
    const int sw = sb.right - sb.left, sh = sb.top - sb.bottom;
    const int w = s.windowWidth, h = s.windowHeight, m = s.snapMargin;
    // 3x3 grid: column 0/1/2 = left/middle/right, row 0/1/2 = top/middle/bottom.
    const int lefts[] = {m, (sw - w) / 2, sw - w - m};
    const int tops[] = {m, (sh - h) / 2, sh - h - m};
    return {lefts[position % 3], tops[position / 3]};
}

} // namespace

// ---------------------------------------------------------------------------
// Start / stop
// ---------------------------------------------------------------------------

Plugin::Plugin()
{
    xplaneRoot_ = systemPath();
    settingsFile_ = settingsPath();
    if (loadSettings(settingsFile_, settings_)) {
        log::write("settings loaded from " + settingsFile_.string());
    }

    latRef_ = XPLMFindDataRef("sim/flightmodel/position/latitude");
    lonRef_ = XPLMFindDataRef("sim/flightmodel/position/longitude");
    headingRef_ = XPLMFindDataRef("sim/flightmodel/position/true_psi");
    onGroundRef_ = XPLMFindDataRef("sim/flightmodel/failures/onground_any");
    wingSpanRef_ = XPLMFindDataRef("sim/cockpit2/tcas/targets/wake/wing_span_m");
    traffic_ = std::make_unique<Traffic>();

    // Windows
    const fs::path font = xplaneRoot_ / "Resources" / "fonts" / "DejaVuSans.ttf";
    WindowParams mapParams;
    mapParams.font = font;
    mapParams.fontSize = 14.0f;
    map_ = std::make_unique<MapWindow>(mapParams, settings_);
    map_->setAircraftSource([this] { return readAircraft(); });
    map_->setTrafficSource([this](std::vector<AircraftState> &out) {
        // On ground / in the air against the shown airport's elevation (apt.dat, feet)
        const double elevationM = airport_ ? airport_->elevationFt * 0.3048 : std::nan("");
        traffic_->read(out, elevationM);
    });
    map_->setReadableScaleListener([this] {
        const auto mpp = map_->readableMetresPerPixel();
        if (mpp && airport_) {
            log::write(airport_->ident + ": taxiway labels readable at " +
                       (*mpp > 0.0 ? std::to_string(*mpp).substr(0, 4) + " m/px" : std::string("- (none)")));
        }
        if (enlarged_) {
            applyWindowGeometry(); // size follows the new scale
        }
    });
    restoreSnapPosition();
    applyWindowGeometry();

    const ScreenBounds sb = screenBounds();
    WindowParams setParams;
    setParams.decorated = true;
    setParams.acceptInput = true;
    setParams.title = "AptNavNG Settings";
    setParams.font = font;
    setParams.fontSize = 14.0f;
    const int sw = 460, sh = 400; // the height follows the content from the first frame on
    setParams.left = (sb.left + sb.right - sw) / 2;
    setParams.right = setParams.left + sw;
    setParams.top = (sb.top + sb.bottom + sh) / 2;
    setParams.bottom = setParams.top - sh;
    settingsWindow_ = std::make_unique<SettingsWindow>(
        setParams, settings_,
        SettingsActions{
            [this] { settingsChanged(); },
            [this] { return map_->isVisible(); },
            [this](bool v) { setMapVisible(v); },
            [this](SnapPosition p) { snapWindow(p); },
        });
    settingsWindow_->setResizingLimits(400, 0, 1200, 0); // width only: the height fits the content

    WindowParams taxiParams = setParams;
    taxiParams.title = "AptNavNG Taxi Route";
    const int tw = 380, th = 520;
    taxiParams.left = (sb.left + sb.right - tw) / 2;
    taxiParams.right = taxiParams.left + tw;
    taxiParams.top = (sb.top + sb.bottom + th) / 2;
    taxiParams.bottom = taxiParams.top - th;
    taxiRouteWindow_ = std::make_unique<TaxiRouteWindow>(taxiParams);
    taxiRouteWindow_->setResizingLimits(300, 250, 1000, 1400);
    taxiRouteWindow_->setSelectionListener([this](Destination d) { map_->setDestination(d); });
    taxiRouteWindow_->setRoutePlanner([this](Destination d) { return planRoute(d); },
                                      [this] { map_->setRoute({}, {}); });
    taxiRouteWindow_->setManualRoutePlanner([this](const aptmap::ManualRouteSpec &s) { return planManualRoute(s); });

    // Commands (bind keys to them in X-Plane's keyboard settings)
    auto add = [this](const char *name, const char *desc, Command::Handler h) -> XPLMCommandRef {
        commands_.push_back(std::make_unique<Command>(std::string("aptnavng/") + name, desc, std::move(h)));
        return commands_.back()->ref();
    };
    auto onBegin = [](std::function<void()> f) {
        return [f = std::move(f)](XPLMCommandPhase phase) {
            if (phase == xplm_CommandBegin) {
                f();
            }
        };
    };
    toggleMapCmd_ = add("toggle_map", "AptNavNG: show/hide the airport map",
                        onBegin([this] { setMapVisible(!map_->isVisible()); }));
    const XPLMCommandRef sizeCmd = add("toggle_size", "AptNavNG: toggle normal/enlarged airport map",
                                       onBegin([this] {
                                           enlargedForRoute_ = false; // the user's choice: keep it
                                           setEnlarged(!enlarged_);
                                       }));
    const XPLMCommandRef taxiRouteCmd =
        add("taxi_route", "AptNavNG: open/close the taxi route window", onBegin([this] { toggleTaxiRoute(); }));
    const XPLMCommandRef settingsCmd =
        add("settings", "AptNavNG: open/close settings", onBegin([this] { toggleSettings(); }));
    struct Snap {
        const char  *name;
        const char  *where;
        SnapPosition pos;
    };
    for (const Snap s : {Snap{"snap_top_left", "top left", SnapPosition::TopLeft},
                         Snap{"snap_top_middle", "top middle", SnapPosition::TopMiddle},
                         Snap{"snap_top_right", "top right", SnapPosition::TopRight},
                         Snap{"snap_middle_left", "middle left", SnapPosition::MiddleLeft},
                         Snap{"snap_centre", "screen centre", SnapPosition::Centre},
                         Snap{"snap_middle_right", "middle right", SnapPosition::MiddleRight},
                         Snap{"snap_bottom_left", "bottom left", SnapPosition::BottomLeft},
                         Snap{"snap_bottom_middle", "bottom middle", SnapPosition::BottomMiddle},
                         Snap{"snap_bottom_right", "bottom right", SnapPosition::BottomRight}}) {
        add(s.name, (std::string("AptNavNG: map window to ") + s.where).c_str(),
            onBegin([this, pos = s.pos] { snapWindow(pos); }));
    }

    // Plugins menu
    pluginsMenuItem_ = XPLMAppendMenuItem(XPLMFindPluginsMenu(), APTNAV_PLUGIN_NAME, nullptr, 0);
    menu_ = XPLMCreateMenu(APTNAV_PLUGIN_NAME, XPLMFindPluginsMenu(), pluginsMenuItem_, nullptr, nullptr);
    // "Show airport map" carries a checkmark while the map is visible (updateMenu)
    menuShowMap_ = XPLMAppendMenuItemWithCommand(menu_, "Show airport map", toggleMapCmd_);
    menuEnlarge_ = XPLMAppendMenuItemWithCommand(menu_, "Enlarged map", sizeCmd); // checked while enlarged
    XPLMAppendMenuItemWithCommand(menu_, "Taxi Route", taxiRouteCmd);
    XPLMAppendMenuItemWithCommand(menu_, "Settings...", settingsCmd);
    updateMenu();

    // Airport index in the background (no X-Plane API calls on that thread)
    // Results are logged from the main thread: XPLM calls are not allowed here.
    indexer_ = std::jthread([this, root = xplaneRoot_](std::stop_token stop) {
        aptdat::AirportIndex index;
        const bool ok = index.build(aptdat::readSceneryPacks(root), stop) && index.size() > 0;
        if (stop.stop_requested()) {
            return;
        }
        if (ok) {
            index_ = std::move(index);
            indexReady_.store(true, std::memory_order_release);
        } else {
            indexFailed_.store(true, std::memory_order_release);
        }
    });

    XPLMCreateFlightLoop_t loop{};
    loop.structSize = sizeof(loop);
    loop.phase = xplm_FlightLoop_Phase_AfterFlightModel;
    loop.callbackFunc = flightLoopCb;
    loop.refcon = this;
    loop_ = XPLMCreateFlightLoop(&loop);

    // X-Plane does not report a click on a window's close box
    loop.callbackFunc = [](float, float, int, void *ref) {
        auto *self = static_cast<Plugin *>(ref);
        if (self->taxiRouteWindow_->isVisible()) {
            return -1.0f;
        }
        self->taxiRouteClosed();
        return 0.0f;
    };
    taxiRouteLoop_ = XPLMCreateFlightLoop(&loop);
}

Plugin::~Plugin()
{
    indexer_.request_stop();
    if (indexer_.joinable()) {
        indexer_.join();
    }
    if (loop_) {
        XPLMDestroyFlightLoop(loop_);
    }
    if (taxiRouteLoop_) {
        XPLMDestroyFlightLoop(taxiRouteLoop_);
    }
    saveSettingsNow();
    if (menu_) {
        XPLMDestroyMenu(menu_);
    }
    if (pluginsMenuItem_ >= 0) {
        XPLMRemoveMenuItem(XPLMFindPluginsMenu(), pluginsMenuItem_);
    }
    commands_.clear();
    settingsWindow_.reset();
    taxiRouteWindow_.reset();
    map_.reset();
}

void Plugin::enable()
{
    XPLMScheduleFlightLoop(loop_, -1.0f, 1);
}

void Plugin::disable()
{
    XPLMScheduleFlightLoop(loop_, 0.0f, 1);
    setMapVisible(false);
    settingsWindow_->setVisible(false);
    taxiRouteWindow_->setVisible(false);
    taxiRouteClosed();
    updateMenu();
    saveSettingsNow();
}

void Plugin::receiveMessage(int message, void *)
{
    if (message == XPLM_MSG_AIRPORT_LOADED) {
        // New flight / relocation: re-detect right away, no auto-close from the old state
        wasInRange_ = false;
        XPLMScheduleFlightLoop(loop_, -1.0f, 1);
    }
}

// ---------------------------------------------------------------------------
// Flight loop: airport detection, auto-close, deferred settings save
// ---------------------------------------------------------------------------

float Plugin::flightLoopCb(float, float, int, void *ref)
{
    return static_cast<Plugin *>(ref)->flightLoop();
}

float Plugin::flightLoop()
{
    const float now = XPLMGetElapsedTime();
    if (settingsDirty_ && now - dirtySince_ >= kSaveDelay) {
        saveSettingsNow();
    }

    if (indexFailed_.exchange(false)) {
        log::write("no airports found below " + xplaneRoot_.string());
        map_->setMessage("No airport data found");
    }
    if (!indexReady_.load(std::memory_order_acquire)) {
        if (!airport_) {
            map_->setMessage("Indexing airports...");
        }
        return kLoopInterval;
    }
    if (!locator_) {
        log::write(std::to_string(index_.size()) + " airports indexed from " + std::to_string(index_.files().size()) +
                   " apt.dat files");
        map_->setMessage("");
        locator_ = std::make_unique<aptmap::AirportLocator>(
            index_, [this](const aptdat::IndexedAirport &e) -> std::optional<aptmap::AirportArea> {
                auto apt = aptdat::parseAirport(index_.files()[e.fileIndex], e.offset);
                if (!apt) {
                    return std::nullopt;
                }
                return aptmap::computeArea(*apt);
            });
    }

    // Airport detection only; the map window reads the position itself every frame
    const auto aircraft = readAircraft();
    if (aircraft) {
        updateLanding(*aircraft);
        updateAirport(*aircraft);
    }
    updateMenu();

    // Detection runs once per second; while areas are still loading, sooner
    return locator_->current().pending ? 0.2f : kLoopInterval;
}

std::optional<AircraftState> Plugin::readAircraft() const
{
    if (!latRef_ || !lonRef_) {
        return std::nullopt;
    }
    AircraftState a;
    a.position = {XPLMGetDatad(latRef_), XPLMGetDatad(lonRef_)};
    a.headingDeg = headingRef_ ? XPLMGetDataf(headingRef_) : 0.0f;
    a.onGround = onGroundRef_ ? XPLMGetDatai(onGroundRef_) != 0 : true;
    return a;
}

void Plugin::updateLanding(const AircraftState &aircraft)
{
    const float now = XPLMGetElapsedTime();
    if (!aircraft.onGround) {
        if (!airborneSince_) {
            airborneSince_ = now;
        }
        autoShowPending_ = false;
        return;
    }
    if (airborneSince_ && now - *airborneSince_ >= kMinAirborneSeconds && settings_.autoShow) {
        autoShowPending_ = true; // shown by updateAirport once the airport is known
    }
    airborneSince_.reset();
}

void Plugin::updateAirport(const AircraftState &aircraft)
{
    const auto r = locator_->update(aircraft.position);
    if (r.pending) {
        return;
    }

    const bool inRange = r.airport != nullptr;
    if (inRange && r.airport->ident != airportIdent_) {
        loadAirport(*r.airport);
    }
    if (!inRange && wasInRange_ && !aircraft.onGround && map_->isVisible()) {
        // Left the airport in the air: close. The user reopens it (command/menu).
        log::write("left " + airportIdent_ + " airborne: closing the map");
        setMapVisible(false);
    }
    if (autoShowPending_ && inRange) {
        // Landed (or taxied into range after landing nearby): show once
        autoShowPending_ = false;
        if (settings_.autoShow && !map_->isVisible()) {
            log::write("landed at " + airportIdent_ + ": showing the map");
            if (settings_.autoShowSize != AutoShowSize::LastUsed) {
                enlargedForRoute_ = false; // the size is set explicitly
            }
            enlarged_ = autoShowEnlarged(settings_.autoShowSize, enlarged_);
            setMapVisible(true);
        }
    }
    if (!airport_) {
        map_->setMessage(inRange ? "" : "No airport within 1 NM");
    }
    wasInRange_ = inRange;
}

void Plugin::loadAirport(const aptdat::IndexedAirport &entry)
{
    const auto t0 = std::chrono::steady_clock::now();
    auto apt = aptdat::parseAirport(index_.files()[entry.fileIndex], entry.offset);
    if (!apt) {
        log::write("could not parse " + entry.ident);
        return;
    }
    geometry_ = aptmap::buildMapGeometry(*apt);
    airport_ = std::move(apt);
    airportIdent_ = entry.ident;
    map_->setAirport(&geometry_, airport_->ident + "  " + airport_->name);
    taxiRouteWindow_->setAirport(&geometry_, airport_->ident + "  " + airport_->name); // clears the destination
    map_->setMessage("");
    const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count();
    log::write("airport " + entry.ident + " loaded in " + std::to_string(ms) + " ms");
}

// ---------------------------------------------------------------------------
// Windows
// ---------------------------------------------------------------------------

void Plugin::setMapVisible(bool visible)
{
    if (visible) {
        applyWindowGeometry(); // screen size may have changed since
    }
    map_->setVisible(visible);
    updateMenu();
}

void Plugin::setEnlarged(bool enlarged)
{
    enlarged_ = enlarged;
    applyWindowGeometry();
    if (!map_->isVisible()) {
        setMapVisible(true); // the toggle also opens a hidden map
    }
    updateMenu();
}

std::optional<aptmap::Vec2> Plugin::routeStart(aptmap::TaxiRoute &route, aptmap::RouteOptions &options)
{
    const auto aircraft = readAircraft();
    if (!airport_ || !aircraft) {
        route.error = "No airport or aircraft position.";
        return std::nullopt;
    }
    // Aircraft size class from its wingspan (TCAS wake data, slot 0 = user aircraft)
    float span = 0.0f;
    if (wingSpanRef_ && XPLMGetDatavf(wingSpanRef_, &span, 0, 1) == 1) {
        options.aircraftClass = aptmap::sizeClassForWingspan(span);
    }
    options.startHeadingDeg = aircraft->headingDeg; // leave ahead of the aircraft (not at a stand)
    return geometry_.projection.toLocal(aircraft->position);
}

aptmap::TaxiRoute Plugin::planRoute(Destination destination)
{
    aptmap::TaxiRoute route;
    aptmap::RouteOptions options;
    const auto from = routeStart(route, options);
    if (!from || !destination.valid(geometry_)) {
        route.error = from ? "No destination." : route.error;
        map_->setRoute({}, {});
        return route;
    }
    route = aptmap::planTaxiRouteTo(*airport_, geometry_, *from, destination, options); // + stand size warning
    showRoute(route, destination.name(geometry_), options);
    return route;
}

aptmap::TaxiRoute Plugin::planManualRoute(const aptmap::ManualRouteSpec &spec)
{
    aptmap::TaxiRoute route;
    aptmap::RouteOptions options;
    const auto from = routeStart(route, options);
    if (!from) {
        map_->setRoute({}, {});
        return route;
    }
    route = aptmap::planManualRoute(*airport_, geometry_, *from, spec, options);
    // Logged only with a destination (it is planned on every key stroke)
    if (spec.destination) {
        std::string via;
        for (const auto &t : spec.taxiways) {
            via += (via.empty() ? "via " : ", ") + t;
        }
        showRoute(route, (spec.destination ? spec.destination.name(geometry_) : std::string("?")) + " (manual" +
                             (via.empty() ? "" : ", " + via) + ")",
                  options);
    } else {
        map_->setRoute(route.ok ? route.points : std::vector<aptmap::Vec2>{}, route.openTaxiway);
    }
    return route;
}

void Plugin::showRoute(const aptmap::TaxiRoute &route, const std::string &to, const aptmap::RouteOptions &options)
{
    map_->setRoute(route.ok ? route.points : std::vector<aptmap::Vec2>{}, route.openTaxiway);
    const std::string cls = options.aircraftClass ? std::string(" (class ") + options.aircraftClass + ")" : "";
    std::string notes;
    if (!route.narrowTaxiways.empty()) {
        notes += "; " + std::to_string(route.narrowTaxiways.size()) + " taxiways too narrow";
    }
    for (const auto &w : route.warnings) {
        notes += "; " + w;
    }
    log::write(airportIdent_ + ": route to " + to + cls + ": " +
               (route.ok ? std::to_string(static_cast<int>(route.lengthM)) + " m" + notes : route.error));
}

void Plugin::toggleTaxiRoute()
{
    if (taxiRouteWindow_->isVisible()) {
        taxiRouteWindow_->setVisible(false);
        taxiRouteClosed();
        return;
    }
    taxiRouteClosed(); // closed by its close box earlier in this frame
    // Destinations are chosen on the enlarged map; one the user enlarged before stays so
    enlargedForRoute_ = !enlarged_ || !map_->isVisible();
    setEnlarged(true);
    taxiRouteWindow_->setVisible(true); // in front of the map
    taxiRouteOpen_ = true;
    XPLMScheduleFlightLoop(taxiRouteLoop_, -1.0f, 1);
}

void Plugin::taxiRouteClosed()
{
    if (!taxiRouteOpen_) {
        return;
    }
    taxiRouteOpen_ = false;
    XPLMScheduleFlightLoop(taxiRouteLoop_, 0.0f, 1);
    if (enlargedForRoute_) {
        enlargedForRoute_ = false;
        enlarged_ = false; // a map hidden meanwhile stays hidden
        applyWindowGeometry();
        updateMenu();
    }
}

void Plugin::toggleSettings()
{
    settingsWindow_->setVisible(!settingsWindow_->isVisible());
    updateMenu();
}

void Plugin::applyWindowGeometry()
{
    const ScreenBounds sb = screenBounds();
    const int sw = sb.right - sb.left, sh = sb.top - sb.bottom;
    Settings &s = settings_;
    const int w = s.windowWidth, h = s.windowHeight;
    // Keep the window on screen (as far as it fits)
    s.windowLeft = std::clamp(s.windowLeft, 0, std::max(0, sw - w));
    s.windowTop = std::clamp(s.windowTop, 0, std::max(0, sh - h));
    int left = s.windowLeft, top = s.windowTop, width = w, height = h;
    if (enlarged_) {
        // Derived from the normal window (settings unchanged): same aspect ratio,
        // large enough to show the whole airport at the scale where its taxiway
        // labels are readable; at least the normal size, at most the set share
        // of the screen.
        double f = 1.0;
        const auto readable = map_->readableMetresPerPixel();
        if (airport_ && readable && geometry_.contentBounds.valid()) {
            // Without the airport boundary, which often reaches far beyond the pavements
            const aptmap::Bounds &b = geometry_.contentBounds;
            const double mpp = *readable > 0.0 ? *readable : kNoLabelsMetresPerPixel;
            const double margin = 1.0 + 2.0 * MapWindow::kFitMargin;
            const double contentW = (b.max.x - b.min.x) * margin / mpp;
            const double contentH = (b.max.y - b.min.y) * margin / mpp;
            f = std::max(contentW / w, contentH / h);
        }
        const double share = s.enlargeMaxPercent / 100.0;
        const double maxF = std::min(sw * share / w, sh * share / h);
        f = std::clamp(f, 1.0, std::max(1.0, maxF));
        width = static_cast<int>(std::lround(w * f));
        height = static_cast<int>(std::lround(h * f));
        left = enlargedOffset(s.windowLeft, w, width, sw, s.snapMargin);
        top = enlargedOffset(s.windowTop, h, height, sh, s.snapMargin);
    }
    map_->setGeometry(sb.left + left, sb.top - top, sb.left + left + width, sb.top - top - height);
    map_->setFitAirport(enlarged_);
}

void Plugin::snapWindow(SnapPosition where)
{
    settings_.snapPosition = static_cast<int>(where);
    const WindowOffset o = snapOffset(settings_, settings_.snapPosition);
    settings_.windowLeft = o.left;
    settings_.windowTop = o.top;
    appliedSnapMargin_ = settings_.snapMargin;
    settingsChanged();
}

void Plugin::restoreSnapPosition()
{
    appliedSnapMargin_ = settings_.snapMargin;
    const WindowOffset current{settings_.windowLeft, settings_.windowTop};
    for (int i = 0; settings_.snapPosition < 0 && i < 9; ++i) {
        if (snapOffset(settings_, i) == current) {
            settings_.snapPosition = i; // saved by a version without snap_position
        }
    }
}

// ---------------------------------------------------------------------------
// Settings and menu
// ---------------------------------------------------------------------------

void Plugin::settingsChanged()
{
    if (settings_.snapMargin != appliedSnapMargin_) {
        appliedSnapMargin_ = settings_.snapMargin;
        if (settings_.snapPosition >= 0) {
            const WindowOffset o = snapOffset(settings_, settings_.snapPosition);
            settings_.windowLeft = o.left;
            settings_.windowTop = o.top;
        }
    }
    applyWindowGeometry(); // size or position may have changed
    if (!settingsDirty_) {
        settingsDirty_ = true;
    }
    dirtySince_ = XPLMGetElapsedTime();
}

void Plugin::saveSettingsNow()
{
    if (!settingsDirty_) {
        return;
    }
    if (saveSettings(settingsFile_, settings_)) {
        settingsDirty_ = false;
    } else {
        log::write("could not save settings to " + settingsFile_.string());
        settingsDirty_ = false; // don't retry every second
    }
}

void Plugin::updateMenu()
{
    if (menu_ && menuShowMap_ >= 0) {
        XPLMCheckMenuItem(menu_, menuShowMap_, map_->isVisible() ? xplm_Menu_Checked : xplm_Menu_Unchecked);
        XPLMCheckMenuItem(menu_, menuEnlarge_, enlarged_ ? xplm_Menu_Checked : xplm_Menu_Unchecked);
    }
}

} // namespace aptnav
