#include "ViewerApp.h"
#include "ViewerPrefs.h"

#include "aptdat/AptDatParser.h"
#include "aptdat/SceneryPacks.h"
#include "aptdat/XPlaneInstalls.h"
#include "aptmap/RouteSummary.h"

#include <imgui.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <utility>
#include <cstring>
#include <span>

namespace viewer {

namespace {

// Same folder, also through symlinks ("X-Plane 12" -> "X-Plane 12.beta")
bool sameFolder(const std::filesystem::path &a, const std::filesystem::path &b)
{
    std::error_code ec1, ec2;
    const auto ca = std::filesystem::weakly_canonical(a, ec1), cb = std::filesystem::weakly_canonical(b, ec2);
    return (ec1 || ec2) ? a == b : ca == cb;
}

std::string lower(std::string_view s)
{
    std::string out(s);
    for (char &c : out) {
        if (c >= 'A' && c <= 'Z') {
            c = static_cast<char>(c - 'A' + 'a');
        }
    }
    return out;
}

std::string_view trim(std::string_view s)
{
    while (!s.empty() && (s.front() == ' ' || s.front() == '\t')) {
        s.remove_prefix(1);
    }
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t')) {
        s.remove_suffix(1);
    }
    return s;
}

bool startsWith(std::string_view text, std::string_view prefix)
{
    return lower(text.substr(0, prefix.size())) == prefix;
}

const char *frequencyName(aptdat::FrequencyType t)
{
    switch (t) {
    case aptdat::FrequencyType::Atis:      return "ATIS";
    case aptdat::FrequencyType::Unicom:    return "Unicom";
    case aptdat::FrequencyType::Delivery:  return "Delivery";
    case aptdat::FrequencyType::Ground:    return "Ground";
    case aptdat::FrequencyType::Tower:     return "Tower";
    case aptdat::FrequencyType::Approach:  return "Approach";
    case aptdat::FrequencyType::Departure: return "Departure";
    }
    return "?";
}

const char *surfaceName(aptmap::SurfaceClass s)
{
    switch (s) {
    case aptmap::SurfaceClass::Hard:        return "hard";
    case aptmap::SurfaceClass::Soft:        return "soft";
    case aptmap::SurfaceClass::Water:       return "water";
    case aptmap::SurfaceClass::Transparent: return "-";
    }
    return "?";
}

aptmap::Vec2 toVec(ImVec2 v)
{
    return {v.x, v.y};
}

} // namespace

ViewerApp::ViewerApp(ViewerOptions options) : options_(std::move(options))
{
    if (options_.usePrefs) {
        viewer::rememberedLayers(layers_);
    }
    layers_.taxiNetwork = layers_.taxiNetwork || options_.taxiNetwork;
    savedLayers_ = layers_; // written on the first change of a switch
    camera_.headingUpDeg = options_.headingUpDeg;
    installs_ = aptdat::findXPlaneInstalls();
    startIndex(options_.xplaneRoot, options_.airport);
}

void ViewerApp::startIndex(std::filesystem::path root, std::string airport)
{
    indexer_ = std::jthread(); // stops and joins a running indexer
    options_.xplaneRoot = std::move(root);
    const bool listed = std::any_of(installs_.begin(), installs_.end(),
                                    [&](const auto &dir) { return sameFolder(dir, options_.xplaneRoot); });
    if (!listed && aptdat::isXPlaneFolder(options_.xplaneRoot)) {
        installs_.push_back(options_.xplaneRoot);
        std::sort(installs_.begin(), installs_.end());
    }
    pendingAirport_ = std::move(airport);
    initialAirportDone_ = false;
    airport_.reset();
    geometry_ = {};
    index_ = {};
    results_.clear();
    searchDirty_ = true;
    sourceFile_.clear();
    resetRoute();
    error_.clear();
    hoverParking_ = -1;
    indexState_.store(IndexState::Running, std::memory_order_release);

    indexer_ = std::jthread([this, root = options_.xplaneRoot](std::stop_token stop) {
        const auto t0 = std::chrono::steady_clock::now();
        const auto packs = aptdat::readSceneryPacks(root);
        aptdat::AirportIndex index;
        const bool ok = index.build(packs, stop) && index.size() > 0;
        indexMs_ = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count();
        if (ok) {
            index_ = std::move(index);
        }
        if (!stop.stop_requested()) {
            indexState_.store(ok ? IndexState::Ready : IndexState::Failed, std::memory_order_release);
        }
    });
}

void ViewerApp::drawFolderChooser()
{
    // Full paths: installations are often named alike ("X-Plane 12", "X-Plane 12.beta")
    const std::string current = options_.xplaneRoot.generic_string();
    const ImGuiStyle &style = ImGui::GetStyle();
    const float browseWidth = ImGui::CalcTextSize("Browse...").x + style.FramePadding.x * 2;
    ImGui::SetNextItemWidth(-browseWidth - style.ItemSpacing.x);
    if (ImGui::BeginCombo("##xplane", current.c_str())) {
        for (const auto &dir : installs_) {
            const std::string label = dir.generic_string();
            const bool selected = sameFolder(dir, options_.xplaneRoot);
            if (ImGui::Selectable(label.c_str(), selected) && !selected) {
                viewer::rememberXPlaneRoot(dir);
                startIndex(dir, airport_ ? airport_->ident : pendingAirport_);
            }
        }
        if (installs_.empty()) {
            ImGui::TextDisabled("No X-Plane folders found");
        }
        ImGui::EndCombo();
    }
    ImGui::SetItemTooltip("X-Plane folder (remembered for the next start)");
    ImGui::SameLine();
    if (ImGui::Button("Browse...")) {
        // Start next to the current folder, where other installations usually are
        folderBrowser_.open(options_.xplaneRoot.parent_path());
    }
    ImGui::SetItemTooltip("Choose another X-Plane folder");
    std::filesystem::path chosen;
    if (folderBrowser_.draw(chosen)) {
        viewer::rememberXPlaneRoot(chosen);
        startIndex(chosen, airport_ ? airport_->ident : pendingAirport_);
    }
    ImGui::Separator();
}

ViewerApp::~ViewerApp() = default; // jthread requests stop and joins

bool ViewerApp::settled() const
{
    const auto state = indexState_.load(std::memory_order_acquire);
    return state == IndexState::Failed || (state == IndexState::Ready && initialAirportDone_ && !fitPending_);
}

void ViewerApp::loadAirport(const aptdat::IndexedAirport &entry)
{
    auto apt = aptdat::parseAirport(index_.files()[entry.fileIndex], entry.offset);
    if (!apt) {
        error_ = "could not parse " + entry.ident;
        return;
    }
    geometry_ = aptmap::buildMapGeometry(*apt);
    airport_ = std::move(apt);
    resetRoute();
    // Relative to the X-Plane folder where possible ("Custom Scenery/.../apt.dat");
    // the default airports just "Global Scenery"
    const std::filesystem::path &file = index_.files()[entry.fileIndex];
    const std::filesystem::path rel = file.lexically_relative(options_.xplaneRoot);
    if (rel.empty() || *rel.begin() == "..") {
        sourceFile_ = file.generic_string();
    } else if (*rel.begin() == "Global Scenery") {
        sourceFile_ = "Global Scenery";
    } else {
        sourceFile_ = rel.generic_string();
    }
    fitPending_ = true;
    drawMs_ = 0.0; // new airport: start the average afresh
}

const aptdat::IndexedAirport *ViewerApp::exactMatch(std::string_view query) const
{
    const std::string q = lower(trim(query));
    if (q.empty()) {
        return nullptr;
    }
    if (const auto *a = index_.find(q)) {
        return a; // ident (case-insensitive)
    }
    for (const auto &a : index_.airports()) {
        if (!a.icaoCode.empty() && lower(a.icaoCode) == q) {
            return &a; // 1302 icao_code, e.g. an airport filed under a local ident
        }
    }
    return nullptr;
}

void ViewerApp::updateSearch()
{
    const std::string q = lower(query_);
    if (!searchDirty_ && q == lastQuery_) {
        return;
    }
    searchDirty_ = false;
    lastQuery_ = q;
    results_.clear();
    if (q.empty()) {
        return;
    }
    // Ident / ICAO prefix matches first, then name substring matches (3+ chars)
    std::vector<const aptdat::IndexedAirport *> byName;
    for (const auto &a : index_.airports()) {
        if (startsWith(a.ident, q) || (!a.icaoCode.empty() && startsWith(a.icaoCode, q))) {
            results_.push_back(&a);
        } else if (q.size() >= 3 && lower(a.name).find(q) != std::string::npos) {
            byName.push_back(&a);
        }
    }
    std::sort(results_.begin(), results_.end(), [](auto *x, auto *y) {
        return x->ident.size() != y->ident.size() ? x->ident.size() < y->ident.size() : x->ident < y->ident;
    });
    results_.insert(results_.end(), byName.begin(), byName.end());
    if (results_.size() > 200) {
        results_.resize(200);
    }
}

void ViewerApp::frame()
{
    const ImGuiViewport *vp = ImGui::GetMainViewport();
    const float panelWidth = std::min(ImGui::GetFontSize() * 22.0f, vp->WorkSize.x * 0.45f);

    if (indexState_.load(std::memory_order_acquire) == IndexState::Ready && !initialAirportDone_) {
        initialAirportDone_ = true;
        if (!pendingAirport_.empty()) {
            if (const auto *e = index_.find(pendingAirport_)) {
                loadAirport(*e);
                planRouteOption();
            } else {
                error_ = pendingAirport_ + ": not found in this X-Plane folder";
            }
        }
    }

    const ImVec2 mapOrigin{vp->WorkPos.x + panelWidth, vp->WorkPos.y};
    const ImVec2 mapSize{vp->WorkSize.x - panelWidth, vp->WorkSize.y};
    // Fit on airport load / F, and again whenever the map area resizes as
    // long as the user has not zoomed or panned since (rotation keeps it)
    const bool resized = mapSize.x != fittedSize_.x || mapSize.y != fittedSize_.y;
    if ((fitPending_ || (autoFit_ && resized)) && airport_ && mapSize.x > 0 && mapSize.y > 0) {
        // The boundary counts only while it is shown
        camera_.fit(layers_.boundary ? geometry_.outline : geometry_.contentOutline, toVec(mapSize));
        autoFit_ = true;
        if (options_.metresPerPixel > 0.0) {
            camera_.metresPerPixel = options_.metresPerPixel;
            options_.metresPerPixel = 0.0; // only for the first airport
            autoFit_ = false;              // an explicit zoom
        }
        fittedSize_ = mapSize;
        fitPending_ = false;
    }

    drawMap(mapOrigin, mapSize);
    drawSidePanel(panelWidth);
}

void ViewerApp::resetRoute()
{
    runwayEnds_.clear();
    parkingGroups_.clear();
    if (airport_) {
        runwayEnds_ = aptmap::sortedRunwayEnds(geometry_);
        parkingGroups_ = aptmap::groupParkings(geometry_.startups);
    }
    routeFrom_ = routeTo_ = {};
    freeStart_ = pickingStart_ = pickPressed_ = false;
    freeStartHeading_.reset();
    manualText_[0] = '\0';
    route_.reset();
}

aptmap::RouteOptions ViewerApp::routeOptions() const
{
    aptmap::RouteOptions opt;
    opt.aircraftClass = routeClass_;
    if (freeStart_) {
        opt.startHeadingDeg = freeStartHeading_; // the route leaves ahead of the aircraft
    }
    return opt;
}

void ViewerApp::startChanged()
{
    if (manualText_[0]) {
        planManualRoute(); // from the new start / for the new size
    } else {
        route_.reset(); // planned for other end points / size
    }
}

bool ViewerApp::applyStartOption()
{
    double lat = 0.0, lon = 0.0, heading = 0.0;
    const int n = std::sscanf(options_.start.c_str(), "%lf,%lf,%lf", &lat, &lon, &heading);
    if (n < 2) {
        return false;
    }
    freeStart_ = true;
    freeStartPos_ = geometry_.projection.toLocal({lat, lon});
    freeStartHeading_ = n == 3 ? std::optional<double>(std::fmod(heading + 360.0, 360.0)) : std::nullopt;
    return true;
}

void ViewerApp::pickStart(aptmap::Vec2 mouse, aptmap::Vec2 viewportSize, bool inside)
{
    if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
        pickingStart_ = pickPressed_ = false;
        return;
    }
    if (!pickPressed_) {
        if (inside && !ImGui::GetIO().WantCaptureMouse && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
            pickPressed_ = true;
            pickPress_ = mouse;
            freeStart_ = true;
            routeFrom_ = {};
            freeStartPos_ = camera_.toLocal(mouse, viewportSize);
            freeStartHeading_.reset(); // a click without dragging: heading unknown
        }
        return;
    }
    // Dragging away from the position sets the heading (towards the mouse)
    if (length(mouse - pickPress_) >= 8.0f) {
        const aptmap::Vec2 d = camera_.toLocal(mouse, viewportSize) - freeStartPos_;
        freeStartHeading_ = std::fmod(std::atan2(d.x, d.y) * 180.0 / 3.14159265358979323846 + 360.0, 360.0);
    }
    if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
        pickPressed_ = pickingStart_ = false;
        startChanged();
    }
}

void ViewerApp::planManualRoute()
{
    const aptmap::ManualRouteSpec spec = aptmap::parseManualRoute(geometry_, manualText_);
    if (spec.taxiways.empty() && !spec.destination && spec.unknown.empty() && spec.incomplete.empty()) {
        route_.reset(); // emptied
        return;
    }
    routeTo_ = spec.destination; // the typed one (or none yet)
    if (!hasStart()) {
        route_ = aptmap::TaxiRoute{};
        route_->error = "Select where the route starts (From).";
        return;
    }
    route_ = aptmap::planManualRoute(*airport_, geometry_, startPoint(), spec, routeOptions());
}

void ViewerApp::planRouteOption()
{
    if (!airport_) {
        return;
    }
    if (!options_.start.empty()) {
        if (!applyStartOption()) {
            error_ = "--start: expected LAT,LON[,HEADING]";
        }
        options_.start.clear(); // only for the first airport
    }
    // FROM "start": the --start position
    auto fromStart = [&](const std::string &name) {
        if (name != "start") {
            return false;
        }
        if (!freeStart_) {
            error_ = "FROM start: no --start given";
        }
        return true;
    };
    if (!options_.manualRoute.empty()) {
        // "581:E1, N, 08L:C"
        const std::string m = std::exchange(options_.manualRoute, std::string{}); // only for the first airport
        const std::size_t c1 = m.find(':');
        const std::size_t c2 = c1 == std::string::npos ? c1 : m.find(':', c1 + 1);
        if (c1 == std::string::npos) {
            error_ = "--manual: expected FROM:VIA[:CLASS]";
            return;
        }
        const bool free = fromStart(m.substr(0, c1));
        if (free && !freeStart_) {
            return;
        }
        if (!free) {
            routeFrom_ = aptmap::findDestination(geometry_, m.substr(0, c1));
        }
        const std::string via = m.substr(c1 + 1, c2 == std::string::npos ? c2 : c2 - c1 - 1);
        routeClass_ = c2 != std::string::npos && m.size() == c2 + 2 ? m[c2 + 1] : 0;
        if (!free && !routeFrom_) {
            error_ = "--manual: unknown runway end or parking position " + m.substr(0, c1);
            return;
        }
        std::snprintf(manualText_, sizeof manualText_, "%s", via.c_str());
        planManualRoute();
        return;
    }
    if (options_.route.empty()) {
        return;
    }
    // "08L,606,C": runway end or parking position names, optional size class
    std::vector<std::string> parts;
    std::size_t start = 0;
    for (std::size_t comma; (comma = options_.route.find(',', start)) != std::string::npos; start = comma + 1) {
        parts.push_back(options_.route.substr(start, comma - start));
    }
    parts.push_back(options_.route.substr(start));
    options_.route.clear(); // only for the first airport
    auto find = [&](const std::string &name) {
        for (const auto &d : runwayEnds_) {
            if (d.name(geometry_) == name || d.name(geometry_) == "RWY " + name) {
                return d;
            }
        }
        for (std::size_t i = 0; i < geometry_.startups.size(); ++i) {
            if (aptmap::parkingName(geometry_.startups[i]) == name) {
                return aptmap::Destination::parking(static_cast<int>(i));
            }
        }
        return aptmap::Destination{};
    };
    if (parts.size() < 2) {
        error_ = "--route: expected FROM,TO[,CLASS]";
        return;
    }
    const bool free = fromStart(parts[0]);
    if (free && !freeStart_) {
        return;
    }
    if (!free) {
        routeFrom_ = find(parts[0]);
    }
    routeTo_ = find(parts[1]);
    routeClass_ = parts.size() > 2 && parts[2].size() == 1 ? parts[2][0] : 0;
    if (!hasStart() || !routeTo_) {
        error_ = "--route: unknown runway end or parking position";
        return;
    }
    route_ = aptmap::planTaxiRouteTo(*airport_, geometry_, startPoint(), routeTo_, routeOptions());
}

bool ViewerApp::routePointCombo(const char *id, aptmap::Destination &point, bool start)
{
    std::string preview = point.valid(geometry_) ? point.name(geometry_) : "Select...";
    const bool free = start && freeStart_;
    if (start && pickingStart_ && !pickPressed_) {
        preview = "Click on the map...";
    } else if (free) {
        char buf[48];
        std::snprintf(buf, sizeof buf, freeStartHeading_ ? "Position on the map, %03.0f" : "Position on the map",
                      freeStartHeading_.value_or(0.0));
        preview = buf;
    }
    bool changed = false;
    ImGui::SetNextItemWidth(-1);
    if (ImGui::BeginCombo(id, preview.c_str(), ImGuiComboFlags_HeightLargest)) {
        if (start) {
            if (ImGui::Selectable("Position on the map...", free)) {
                pickingStart_ = true; // placed by the next click on the map
            }
            ImGui::SetItemTooltip("Click on the map to place the aircraft; drag to set its heading");
        }
        auto item = [&](const aptmap::Destination &d) {
            ImGui::PushID(static_cast<int>(d.kind) * 100000 + d.index);
            const bool selected = !free && d == point;
            if (ImGui::Selectable(d.name(geometry_).c_str(), selected)) {
                point = d;
                changed = true;
                if (start) {
                    freeStart_ = pickingStart_ = false;
                }
            }
            if (selected) {
                ImGui::SetItemDefaultFocus();
            }
            ImGui::PopID();
        };
        if (!runwayEnds_.empty()) {
            ImGui::SeparatorText("Runway");
            for (const auto &d : runwayEnds_) {
                item(d);
            }
        }
        for (const auto &g : parkingGroups_) {
            ImGui::PushStyleColor(ImGuiCol_Text, ImGui::ColorConvertU32ToFloat4(aptmap::parkingColour(style_, g.use)));
            ImGui::SeparatorText(aptmap::parkingUseName(g.use));
            ImGui::PopStyleColor();
            for (const int i : g.indices) {
                item(aptmap::Destination::parking(i));
            }
        }
        ImGui::EndCombo();
    }
    return changed;
}

void ViewerApp::drawRoutePanel(float width)
{
    if (!airport_) {
        return;
    }
    if (route_) {
        ImGui::SetNextItemOpen(true, ImGuiCond_Once); // e.g. planned with --route
    }
    if (!ImGui::CollapsingHeader("Taxi route")) {
        return;
    }
    const float labelX = width * 0.22f;
    auto label = [&](const char *text) {
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(text);
        ImGui::SameLine(labelX);
    };
    bool changed = false;
    label("From");
    changed |= routePointCombo("##from", routeFrom_, true);
    if (pickingStart_) {
        ImGui::TextDisabled("Click on the map; drag to set the heading (Esc: cancel)");
    }
    if (freeStart_) {
        label("Heading");
        bool known = freeStartHeading_.has_value();
        if (ImGui::Checkbox("##hdgknown", &known)) {
            freeStartHeading_ = known ? std::optional<double>(0.0) : std::nullopt;
            changed = true;
        }
        ImGui::SetItemTooltip("Aircraft heading known: the route leaves ahead of it if possible");
        ImGui::SameLine();
        ImGui::BeginDisabled(!known);
        float h = static_cast<float>(freeStartHeading_.value_or(0.0));
        ImGui::SetNextItemWidth(-1);
        if (ImGui::SliderFloat("##hdg", &h, 0.0f, 359.0f, known ? "%03.0f deg" : "unknown")) {
            freeStartHeading_ = h;
            changed = true;
        }
        ImGui::EndDisabled();
    }
    label("To");
    if (routePointCombo("##to", routeTo_, false)) {
        changed = true;
        manualText_[0] = '\0'; // destination chosen here instead of typed
    }
    label("Aircraft");
    static const char *const classes[] = {"size unknown", "A  (wingspan < 15 m)", "B  (< 24 m)", "C  (< 36 m)",
                                          "D  (< 52 m)",  "E  (< 65 m)",          "F  (< 80 m)"};
    int cls = routeClass_ ? routeClass_ - 'A' + 1 : 0;
    ImGui::SetNextItemWidth(-1);
    if (ImGui::Combo("##class", &cls, classes, IM_ARRAYSIZE(classes))) {
        routeClass_ = cls ? static_cast<char>('A' + cls - 1) : 0;
        changed = true;
    }
    label("Via");
    ImGui::SetNextItemWidth(-1);
    if (ImGui::InputTextWithHint("##manual", "manual: taxiways, then destination", manualText_, sizeof manualText_)) {
        planManualRoute();
    }
    if (changed) {
        startChanged();
    }
    const bool ready = hasStart() && routeTo_.valid(geometry_) && (freeStart_ || !(routeFrom_ == routeTo_));
    ImGui::BeginDisabled(!ready);
    if (ImGui::Button("Plan route")) {
        manualText_[0] = '\0';
        route_ = aptmap::planTaxiRouteTo(*airport_, geometry_, startPoint(), routeTo_, routeOptions());
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (ImGui::Button("Clear")) {
        routeFrom_ = routeTo_ = {};
        freeStart_ = pickingStart_ = pickPressed_ = false;
        freeStartHeading_.reset();
        manualText_[0] = '\0';
        route_.reset();
    }
    if (route_) {
        aptmap::drawRouteSummary(*route_);
    }
}

void ViewerApp::drawSidePanel(float width)
{
    const ImGuiViewport *vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(vp->WorkPos);
    ImGui::SetNextWindowSize({width, vp->WorkSize.y});
    ImGui::Begin("AptNavNG", nullptr,
                 ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoCollapse |
                     ImGuiWindowFlags_NoBringToFrontOnFocus);

    drawFolderChooser();
    switch (indexState_.load(std::memory_order_acquire)) {
    case IndexState::Running:
        ImGui::TextUnformatted("Indexing airports...");
        ImGui::TextDisabled("%s", options_.xplaneRoot.generic_string().c_str());
        ImGui::End();
        return;
    case IndexState::Failed:
        ImGui::TextColored({1, 0.4f, 0.4f, 1}, "No airports found.");
        if (!error_.empty()) {
            ImGui::TextColored({1, 0.4f, 0.4f, 1}, "%s", error_.c_str());
        }
        ImGui::TextWrapped("Choose another X-Plane folder above.");
        ImGui::End();
        return;
    case IndexState::Ready:
        break;
    }

    ImGui::TextDisabled("%zu airports, indexed in %lld ms", index_.size(), indexMs_);
    ImGui::SetNextItemWidth(-1);
    // The list follows every edit (updateSearch compares the text); Enter
    // opens an airport whose ident or ICAO code matches exactly
    if (ImGui::InputTextWithHint("##search", "Search ICAO or name", query_, sizeof query_,
                                 ImGuiInputTextFlags_EnterReturnsTrue)) {
        if (const auto *exact = exactMatch(query_)) {
            loadAirport(*exact);
        }
        ImGui::SetKeyboardFocusHere(-1); // keep typing
    }
    updateSearch();
    if (!results_.empty()) {
        if (ImGui::BeginListBox("##results", {-1, ImGui::GetTextLineHeightWithSpacing() * 8})) {
            for (const auto *a : results_) {
                const std::string label = a->ident + "  " + a->name;
                if (ImGui::Selectable(label.c_str(), airport_ && airport_->ident == a->ident)) {
                    loadAirport(*a);
                }
            }
            ImGui::EndListBox();
        }
    }

    if (!error_.empty()) {
        ImGui::TextColored({1, 0.4f, 0.4f, 1}, "%s", error_.c_str());
    }

    ImGui::Separator();
    if (airport_) {
        drawAirportInfo();
    } else {
        ImGui::TextDisabled("Type an ICAO code to open an airport.");
    }

    drawRoutePanel(width);

    if (ImGui::CollapsingHeader("View", ImGuiTreeNodeFlags_DefaultOpen)) {
        float heading = static_cast<float>(camera_.headingUpDeg);
        ImGui::SetNextItemWidth(-1);
        if (ImGui::SliderFloat("##heading", &heading, 0.0f, 359.0f, "heading up %.0f deg")) {
            camera_.headingUpDeg = heading;
        }
        if (ImGui::Button("Fit (F)")) {
            fitPending_ = true;
        }
        ImGui::SameLine();
        if (ImGui::Button("North up (N)")) {
            camera_.headingUpDeg = 0.0;
        }
        // Map draw time (CPU, per frame). The viewer only redraws on input, so
        // a frame rate would say nothing about performance.
        ImGui::TextDisabled("%.2f m/px, %d labels (%d hidden), map %.2f ms", camera_.metresPerPixel,
                            drawStats_.labelsDrawn, drawStats_.labelsHidden, drawMs_);
        ImGui::TextDisabled("Drag: pan  Wheel: zoom  Right-drag: rotate");
    }

    if (ImGui::CollapsingHeader("Layers", ImGuiTreeNodeFlags_None)) {
        if (ImGui::Checkbox("Boundary", &layers_.boundary) && autoFit_) {
            fitPending_ = true; // the fitted area depends on it
        }
        ImGui::SameLine(width * 0.5f);
        ImGui::Checkbox("Pavements", &layers_.pavements);
        ImGui::Checkbox("Runways", &layers_.runways);
        ImGui::SameLine(width * 0.5f);
        ImGui::Checkbox("Taxi lines", &layers_.taxiLines);
        ImGui::Checkbox("Taxi network", &layers_.taxiNetwork);
        ImGui::SameLine(width * 0.5f);
        ImGui::Checkbox("Taxiway names", &layers_.taxiwayLabels);
        ImGui::Checkbox("Parking", &layers_.startups);
        ImGui::SameLine(width * 0.5f);
        ImGui::Checkbox("Parking names", &layers_.startupLabels);
        ImGui::Checkbox("Edge lights", &layers_.edgeLights);
        ImGui::SameLine(width * 0.5f);
        ImGui::Checkbox("Other lines", &layers_.otherLines);
    }
    if (options_.usePrefs && layers_ != savedLayers_) {
        viewer::rememberLayers(layers_); // a few bytes, only when a switch is clicked
        savedLayers_ = layers_;
    }

    ImGui::End();
}

void ViewerApp::drawAirportInfo()
{
    const auto &a = *airport_;
    const std::string ainfo = a.ident + " " + a.name;
    if (ImGui::TreeNode(ainfo.c_str())) {
        const std::string icao = a.icaoCode();
        ImGui::TextDisabled("ICAO %s   elevation %.0f ft", icao.empty() ? "-" : icao.c_str(), a.elevationFt);
        if (a.hasReference) {
            ImGui::TextDisabled("%.5f %.5f", a.reference.lat, a.reference.lon);
        }

        if (!geometry_.runways.empty() &&
            ImGui::BeginTable("runways", 4, ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_RowBg)) {
            ImGui::TableSetupColumn("Runway");
            ImGui::TableSetupColumn("Length");
            ImGui::TableSetupColumn("Width");
            ImGui::TableSetupColumn("Surface");
            ImGui::TableHeadersRow();
            for (const auto &r : geometry_.runways) {
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                ImGui::Text("%s/%s", r.names[0].c_str(), r.names[1].c_str());
                ImGui::TableNextColumn();
                ImGui::Text("%.0f m", r.lengthM);
                ImGui::TableNextColumn();
                ImGui::Text("%.0f m", r.widthM);
                ImGui::TableNextColumn();
                ImGui::TextUnformatted(surfaceName(r.surface));
            }
            ImGui::EndTable();
        }

        if (!a.frequencies.empty() && ImGui::CollapsingHeader("Frequencies")) {
            for (const auto &f : a.frequencies) {
                ImGui::Text("%-9s %3u.%03u  %s", frequencyName(f.type), f.kHz / 1000, f.kHz % 1000, f.name.c_str());
            }
        }
        ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
        ImGui::TextWrapped("%zu pavements, %zu lines, %zu taxi edges, %zu parking", a.pavements.size(),
                        geometry_.lines.size(), a.taxiEdges.size(), a.startupLocations.size());
        ImGui::PopStyleColor();
        ImGui::TreePop();
    }
}

void ViewerApp::drawMap(ImVec2 origin, ImVec2 size)
{
    if (size.x <= 0 || size.y <= 0) {
        return;
    }
    ImDrawList &dl = *ImGui::GetBackgroundDrawList();
    if (!airport_) {
        dl.AddRectFilled(origin, {origin.x + size.x, origin.y + size.y}, style_.background);
        return;
    }
    handleMapInput(origin, size);
    const auto t0 = std::chrono::steady_clock::now();
    const std::span<const aptmap::Vec2> route =
        route_ && route_->ok ? std::span<const aptmap::Vec2>(route_->points) : std::span<const aptmap::Vec2>();
    const std::span<const aptmap::Vec2> openTaxiway =
        route_ && route_->ok ? std::span<const aptmap::Vec2>(route_->openTaxiway) : std::span<const aptmap::Vec2>();
    // A free route start with a heading is drawn as the aircraft (size of its class)
    std::optional<aptmap::AircraftMarker> aircraft;
    if (freeStart_ && freeStartHeading_) {
        static const float lengths[] = {30.0f, 12.0f, 20.0f, 40.0f, 55.0f, 70.0f, 75.0f}; // unknown, A..F
        aircraft = aptmap::AircraftMarker{freeStartPos_, static_cast<float>(*freeStartHeading_),
                                          lengths[routeClass_ ? routeClass_ - 'A' + 1 : 0]};
    }
    drawStats_ =
        aptmap::drawMap(dl, geometry_, camera_, origin, size, layers_, style_, aircraft, {}, route, openTaxiway);
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    // Smoothed so the number is readable; the first frame of an airport sets it directly
    drawMs_ = drawMs_ > 0.0 ? drawMs_ * 0.9 + ms * 0.1 : ms;
    aptmap::drawScaleBar(dl, camera_, origin, size, style_);
    aptmap::drawNorthArrow(dl, camera_, origin, size, style_);
    // Taxi route end points
    if (freeStart_ && !freeStartHeading_) {
        const aptmap::Vec2 p = camera_.toScreen(freeStartPos_, toVec(size));
        aptmap::drawDestinationMarker(dl, style_, {origin.x + p.x, origin.y + p.y}, "From", style_.aircraft, origin, size);
    }
    for (const aptmap::Destination *d : {&routeFrom_, &routeTo_}) {
        if (d->valid(geometry_) && !(d == &routeFrom_ && freeStart_)) {
            const aptmap::Vec2 p = camera_.toScreen(d->position(geometry_), toVec(size));
            aptmap::drawDestinationMarker(dl, style_, {origin.x + p.x, origin.y + p.y},
                                          (d == &routeFrom_ ? "From " : "To ") + d->name(geometry_),
                                          aptmap::destinationColour(style_, geometry_, *d), origin, size);
        }
    }
    // Source apt.dat in the top-left corner
    if (!sourceFile_.empty()) {
        const float pad = ImGui::GetFontSize() * 0.35f;
        const ImVec2 ts = ImGui::CalcTextSize(sourceFile_.c_str());
        const ImVec2 p{origin.x + pad, origin.y + pad};
        dl.AddRectFilled({p.x - pad * 0.6f, p.y - pad * 0.3f}, {p.x + ts.x + pad * 0.6f, p.y + ts.y + pad * 0.3f},
                         style_.labelBackground, pad * 0.5f);
        dl.AddText(p, style_.runwayLabelText, sourceFile_.c_str());
    }
    // Label after the mouse rests on a parking position (or else a taxi
    // network segment) for 1 s
    constexpr int kEdgeIds = 0x1000000;
    const int hoverId = hoverParking_ >= 0 ? hoverParking_ + 1 : hoverEdge_ >= 0 ? kEdgeIds + hoverEdge_ : 0;
    const bool showHover = hover_.update(hoverId, ImGui::GetTime());
    if (showHover && hoverEdge_ >= 0) {
        const auto &e = geometry_.taxiEdges[static_cast<std::size_t>(hoverEdge_)];
        aptmap::drawHoverLabel(dl, aptmap::taxiEdgeLabel(e), {origin.x + hoverPoint_.x, origin.y + hoverPoint_.y}, 8.0f,
                               {style_.runwayLabelText, style_.labelBackground, style_.taxiEdge}, origin, size);
    }
    if (showHover && hoverParking_ >= 0) {
        const auto &s = geometry_.startups[static_cast<std::size_t>(hoverParking_)];
        const aptmap::Vec2 at = camera_.toScreen(s.pos, toVec(size));
        const ImU32 colour = aptmap::parkingColour(style_, s.use);
        aptmap::drawHoverLabel(dl, aptmap::parkingLabel(s), {origin.x + at.x, origin.y + at.y},
                               aptmap::parkingSymbolPx(camera_.metresPerPixel),
                               {colour, style_.parkingLabelBackground, colour}, origin, size);
    }
    if (!hoverText_.empty()) {
        const ImVec2 ts = ImGui::CalcTextSize(hoverText_.c_str());
        const float pad = ImGui::GetFontSize() * 0.5f;
        dl.AddText({origin.x + size.x - ts.x - pad, origin.y + size.y - ts.y - pad}, style_.runwayMarking,
                   hoverText_.c_str());
    }
}

void ViewerApp::handleMapInput(ImVec2 origin, ImVec2 size)
{
    ImGuiIO &io = ImGui::GetIO();
    const aptmap::Vec2 vsize = toVec(size);
    const aptmap::Vec2 mouse{io.MousePos.x - origin.x, io.MousePos.y - origin.y};
    const bool inside = mouse.x >= 0 && mouse.y >= 0 && mouse.x < size.x && mouse.y < size.y;

    hoverText_.clear();
    hoverParking_ = -1;
    hoverEdge_ = -1;
    if (pickingStart_) {
        pickStart(mouse, vsize, inside); // the left button places the route start instead of panning
    }
    if (inside && !io.WantCaptureMouse) {
        if (io.MouseWheel != 0.0f) {
            camera_.zoomAt(mouse, std::pow(1.25, io.MouseWheel), vsize);
            autoFit_ = false;
        }
        if (!pickingStart_ && !pickPressed_ && ImGui::IsMouseDragging(ImGuiMouseButton_Left, 0.0f) &&
            (io.MouseDelta.x != 0.0f || io.MouseDelta.y != 0.0f)) {
            camera_.pan(toVec(io.MouseDelta));
            autoFit_ = false;
        }
        if (ImGui::IsMouseDragging(ImGuiMouseButton_Right, 0.0f)) {
            camera_.rotate(io.MouseDelta.x * 0.3);
        }
        const auto geo = geometry_.projection.toGeo(camera_.toLocal(mouse, vsize));
        char buf[64];
        std::snprintf(buf, sizeof buf, "%.5f %.5f", geo.lat, geo.lon);
        hoverText_ = buf;
        if (!ImGui::IsAnyMouseDown()) {
            if (layers_.startups) {
                hoverParking_ = aptmap::parkingAt(geometry_.startups, camera_, vsize, mouse);
            }
            if (hoverParking_ < 0 && layers_.taxiNetwork) {
                hoverEdge_ = aptmap::taxiEdgeAt(geometry_.taxiEdges, camera_, vsize, mouse);
            }
            hoverPoint_ = mouse;
        }
    }

    if (!io.WantCaptureKeyboard) {
        const aptmap::Vec2 centre = vsize * 0.5f;
        if (ImGui::IsKeyPressed(ImGuiKey_F, false)) {
            fitPending_ = true;
        }
        if (ImGui::IsKeyPressed(ImGuiKey_N, false)) {
            camera_.headingUpDeg = 0.0;
        }
        if (ImGui::IsKeyPressed(ImGuiKey_Equal) || ImGui::IsKeyPressed(ImGuiKey_KeypadAdd)) {
            camera_.zoomAt(centre, 1.25, vsize);
            autoFit_ = false;
        }
        if (ImGui::IsKeyPressed(ImGuiKey_Minus) || ImGui::IsKeyPressed(ImGuiKey_KeypadSubtract)) {
            camera_.zoomAt(centre, 0.8, vsize);
            autoFit_ = false;
        }
        const float step = ImGui::GetFontSize() * 3.0f;
        const aptmap::Vec2 pans[] = {{step, 0}, {-step, 0}, {0, step}, {0, -step}};
        const ImGuiKey keys[] = {ImGuiKey_LeftArrow, ImGuiKey_RightArrow, ImGuiKey_UpArrow, ImGuiKey_DownArrow};
        for (int i = 0; i < 4; ++i) {
            if (ImGui::IsKeyPressed(keys[i])) {
                camera_.pan(pans[i]);
                autoFit_ = false;
            }
        }
    }
}

} // namespace viewer
