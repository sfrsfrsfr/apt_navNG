#include "MapWindow.h"

#include "aptmap/LabelLayout.h"

#include <imgui.h>

#include <XPLMProcessing.h>

#include <algorithm>
#include <cstdio>

namespace aptnav {

MapWindow::MapWindow(const WindowParams &params, const Settings &settings)
    : ImGuiXpWindow(params), settings_(settings)
{
}

void MapWindow::setAirport(const aptmap::MapGeometry *geometry, std::string title)
{
    geometry_ = geometry;
    title_ = std::move(title);
    ++airportSerial_;
    readableMpp_.reset();
}

void MapWindow::updateReadableScale()
{
    // Needs the window's ImGui frame (font metrics); cheap, but only done once
    // per airport. Measured with all name layers on, so the enlarged size
    // depends on the airport only, not on which layers are shown.
    if (measuredSerial_ == airportSerial_) {
        return;
    }
    measuredSerial_ = airportSerial_;
    aptmap::MapLayers layers;
    layers.runways = layers.runwayLabels = layers.taxiwayLabels = true;
    readableMpp_ = aptmap::readableMetresPerPixel(*geometry_, layers, ImGui::GetFontSize(),
                                                  [](const std::string &text) {
                                                      const ImVec2 s = ImGui::CalcTextSize(text.c_str());
                                                      return aptmap::Vec2{s.x, s.y};
                                                  });
    if (readableListener_) {
        readableListener_();
    }
}

void MapWindow::updateHover(ImDrawList &dl, const aptmap::MapStyle &style, ImVec2 viewportSize)
{
    // Aircraft are drawn on top of parking positions, so they win
    const aptmap::Vec2 vsize{viewportSize.x, viewportSize.y};
    int traffic = -1, parking = -1;
    float mx, my;
    if (mousePosition(mx, my)) {
        traffic = aptmap::aircraftAt(trafficMarkers_, camera_, vsize, {mx, my});
        if (traffic < 0 && layers().startups) {
            parking = aptmap::parkingAt(geometry_->startups, camera_, vsize, {mx, my});
        }
    }
    constexpr int kParkingIds = 0x1000000; // above any 24-bit mode-S id
    const int id = traffic >= 0   ? traffic_[static_cast<std::size_t>(traffic)].modeS
                   : parking >= 0 ? kParkingIds + parking
                                  : 0;
    if (!hover_.update(id, XPLMGetElapsedTime())) {
        return;
    }
    if (traffic >= 0) {
        const auto &a = traffic_[static_cast<std::size_t>(traffic)];
        const auto &m = trafficMarkers_[static_cast<std::size_t>(traffic)];
        std::string text = a.callsign;
        if (!a.icaoType.empty()) {
            text += (text.empty() ? "" : "  ") + a.icaoType;
        }
        if (text.empty()) {
            char hex[16];
            std::snprintf(hex, sizeof hex, "%06X", static_cast<unsigned>(a.modeS) & 0xFFFFFFu);
            text = hex; // nothing else known: the mode-S id
        }
        const aptmap::Vec2 at = camera_.toScreen(m.pos, vsize);
        aptmap::drawHoverLabel(dl, text, {at.x, at.y}, aptmap::aircraftSymbolPx(m, camera_.metresPerPixel),
                               {style.runwayLabelText, style.labelBackground, style.trafficOutline}, {0, 0},
                               viewportSize);
    } else {
        const auto &s = geometry_->startups[static_cast<std::size_t>(parking)];
        const aptmap::Vec2 at = camera_.toScreen(s.pos, vsize);
        const ImU32 colour = aptmap::parkingColour(style, s.use);
        aptmap::drawHoverLabel(dl, aptmap::parkingLabel(s), {at.x, at.y},
                               aptmap::parkingSymbolPx(camera_.metresPerPixel),
                               {colour, style.parkingLabelBackground, colour}, {0, 0}, viewportSize);
    }
}

void MapWindow::buildUi()
{
    ImDrawList &dl = *ImGui::GetBackgroundDrawList();
    const ImVec2 size = ImGui::GetIO().DisplaySize;
    aircraft_ = aircraftSource_ ? aircraftSource_() : std::nullopt; // current position every frame
    aptmap::MapStyle style =
        aptmap::MapStyle::overlay().withOpacity(settings_.backgroundOpacity, settings_.surfaceOpacity);
    constexpr float radius = 12.0f; // rounded window corners, px
    style.cornerRadius = radius;
    setCornerRadius(radius); // clips everything below to the rounded window

    auto centredText = [&](const std::string &text) {
        const ImVec2 ts = ImGui::CalcTextSize(text.c_str());
        const float pad = ImGui::GetFontSize() * 0.4f;
        const ImVec2 p{(size.x - ts.x) * 0.5f, (size.y - ts.y) * 0.5f};
        dl.AddRectFilled({p.x - pad, p.y - pad}, {p.x + ts.x + pad, p.y + ts.y + pad}, style.labelBackground,
                         pad * 0.5f);
        dl.AddText(p, style.runwayLabelText, text.c_str());
    };

    if (!geometry_) {
        dl.AddRectFilled({0, 0}, size, style.background, radius);
        centredText(message_.empty() ? "No airport" : message_);
        return;
    }

    updateReadableScale();

    std::optional<aptmap::AircraftMarker> marker;
    if (aircraft_) {
        marker = aptmap::AircraftMarker{geometry_->projection.toLocal(aircraft_->position), aircraft_->headingDeg,
                                        30.0f};
    }

    const aptmap::Vec2 vsize{size.x, size.y};
    camera_.headingUpDeg = settings_.headingUp && aircraft_ && !fitAirport_ ? aircraft_->headingDeg : 0.0;
    if (settings_.viewMode == ViewMode::FollowAircraft && marker && !fitAirport_) {
        camera_.centre = marker->pos;
        camera_.metresPerPixel = settings_.followMetresPerPixel;
    } else {
        // Without the boundary when enlarged (the window is sized for that) or when it is hidden
        const bool withBoundary = !fitAirport_ && layers().boundary;
        camera_.fit(withBoundary ? geometry_->outline : geometry_->contentOutline, vsize, kFitMargin);
    }

    // Other aircraft (read every frame, like the user aircraft)
    trafficMarkers_.clear();
    if (layers().traffic && trafficSource_) {
        trafficSource_(traffic_);
        for (const auto &t : traffic_) {
            trafficMarkers_.push_back({geometry_->projection.toLocal(t.position), t.headingDeg, 30.0f, !t.onGround});
        }
    }

    aptmap::MapLayers shown = layers(); // normal or enlarged map
    shown.edgeLights = false;           // viewer only: not drawn in the sim
    shown.otherLines = false;           // viewer only: the sim map shows taxi lines only
    aptmap::drawMap(dl, *geometry_, camera_, {0, 0}, size, shown, style, marker, trafficMarkers_, route_);
    aptmap::drawNorthArrow(dl, camera_, {0, 0}, size, style);

    // Destination chosen in the taxi route window: ring + name, at any zoom
    if (destination_.valid(*geometry_)) {
        const aptmap::Vec2 p = camera_.toScreen(destination_.position(*geometry_), vsize);
        const ImU32 colour = destination_.colour(style, *geometry_);
        const float r = 9.0f;
        dl.AddCircle({p.x, p.y}, r + 1.5f, IM_COL32(0, 0, 0, 220), 24, 4.0f);
        dl.AddCircle({p.x, p.y}, r, colour, 24, 2.5f);
        aptmap::drawHoverLabel(dl, destination_.name(*geometry_), {p.x, p.y}, 2.0f * r + 4.0f,
                               {colour, style.parkingLabelBackground, colour}, {0, 0}, size);
    }

    // Traffic / parking label after the mouse rests on one for kHoverDelay
    updateHover(dl, style, size);

    // Airport name in the top-left corner
    if (!title_.empty()) {
        // Text far enough from the corner to stay clear of its rounding
        const float pad = std::max(ImGui::GetFontSize() * 0.35f, radius * 0.3f);
        const ImVec2 ts = ImGui::CalcTextSize(title_.c_str());
        dl.AddRectFilled({0, 0}, {ts.x + 2 * pad, ts.y + 2 * pad}, style.labelBackground, radius,
                         ImDrawFlags_RoundCornersTopLeft);
        dl.AddText({pad, pad}, style.runwayLabelText, title_.c_str());
    }
    if (!message_.empty()) {
        centredText(message_);
    }
}

} // namespace aptnav
