#include "MapWindow.h"

#include "aptmap/LabelLayout.h"

#include <imgui.h>

#include <algorithm>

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
        // Enlarged: the airport without its boundary (what the window size is computed for)
        camera_.fit(fitAirport_ ? geometry_->contentBounds : geometry_->bounds, vsize, kFitMargin);
    }

    // Other aircraft (read every frame, like the user aircraft)
    trafficMarkers_.clear();
    if (settings_.layers.traffic && trafficSource_) {
        trafficSource_(traffic_);
        for (const auto &t : traffic_) {
            trafficMarkers_.push_back({geometry_->projection.toLocal(t.position), t.headingDeg, 30.0f});
        }
    }

    aptmap::drawMap(dl, *geometry_, camera_, {0, 0}, size, settings_.layers, style, marker, trafficMarkers_);
    aptmap::drawNorthArrow(dl, camera_, {0, 0}, size, style);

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
