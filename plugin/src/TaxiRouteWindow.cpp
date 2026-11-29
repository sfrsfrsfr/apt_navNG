#include "TaxiRouteWindow.h"

#include "aptmap/MapRenderer.h"

#include <imgui.h>

#include <algorithm>
#include <cstdio>

namespace aptnav {

namespace {

const char *typeName(aptdat::StartupType t)
{
    switch (t) {
    case aptdat::StartupType::Gate:    return "Gate";
    case aptdat::StartupType::Hangar:  return "Hangar";
    case aptdat::StartupType::TieDown: return "Tie-down";
    case aptdat::StartupType::Misc:    break;
    }
    return "";
}

// Group heading in its colour: "Airline (120)"
void heading(const char *name, std::size_t count, ImU32 colour)
{
    ImGui::PushStyleColor(ImGuiCol_Text, ImGui::ColorConvertU32ToFloat4(colour));
    ImGui::SeparatorText((std::string(name) + " (" + std::to_string(count) + ")").c_str());
    ImGui::PopStyleColor();
}

bool beginTable()
{
    if (!ImGui::BeginTable("##group", 3, ImGuiTableFlags_SizingStretchProp)) {
        return false;
    }
    ImGui::TableSetupColumn("name", ImGuiTableColumnFlags_WidthStretch, 3.0f);
    ImGui::TableSetupColumn("size", ImGuiTableColumnFlags_WidthStretch, 1.0f);
    ImGui::TableSetupColumn("type", ImGuiTableColumnFlags_WidthStretch, 1.5f);
    return true;
}

} // namespace

TaxiRouteWindow::TaxiRouteWindow(const WindowParams &params) : ImGuiXpWindow(params) {}

void TaxiRouteWindow::setAirport(const aptmap::MapGeometry *geometry, std::string title)
{
    geometry_ = geometry;
    title_ = std::move(title);
    groups_.clear();
    runwayEnds_.clear();
    if (geometry) {
        groups_ = aptmap::groupParkings(geometry->startups);
        for (std::size_t r = 0; r < geometry->runways.size(); ++r) {
            for (int end = 0; end < 2; ++end) {
                runwayEnds_.push_back(Destination::runwayEnd(static_cast<int>(r), end));
            }
        }
        std::stable_sort(runwayEnds_.begin(), runwayEnds_.end(), [&](const Destination &a, const Destination &b) {
            return aptmap::naturalLess(a.name(*geometry), b.name(*geometry));
        });
    }
    select({});
}

void TaxiRouteWindow::resetRoute()
{
    if (route_ && clearRoute_) {
        clearRoute_();
    }
    route_.reset();
}

void TaxiRouteWindow::select(Destination d)
{
    if (d == selected_) {
        return;
    }
    selected_ = d;
    resetRoute(); // a route belongs to its destination
    if (listener_) {
        listener_(d);
    }
}

void TaxiRouteWindow::row(const std::string &label, Destination d)
{
    ImGui::TableNextRow();
    ImGui::TableNextColumn();
    ImGui::PushID(static_cast<int>(d.kind) * 100000 + d.index);
    const bool isSelected = d == selected_;
    if (ImGui::Selectable(label.c_str(), isSelected, ImGuiSelectableFlags_SpanAllColumns)) {
        select(isSelected ? Destination{} : d); // click again to deselect
    }
    if (isSelected && scrollToSelected_) {
        ImGui::SetScrollHereY(0.3f);
        scrollToSelected_ = false;
    }
    ImGui::PopID();
}

void TaxiRouteWindow::drawRunways(const aptmap::MapStyle &style)
{
    if (runwayEnds_.empty()) {
        return;
    }
    heading("Runway", runwayEnds_.size(), style.runwayLabelText);
    ImGui::PushID("runways");
    if (beginTable()) {
        for (const Destination &d : runwayEnds_) {
            const auto &r = geometry_->runways[static_cast<std::size_t>(d.index / 2)];
            row(r.names[static_cast<std::size_t>(d.index % 2)], d);
            ImGui::TableNextColumn();
            ImGui::Text("%.0f m", r.lengthM);
            ImGui::TableNextColumn();
            ImGui::TextDisabled("%.0f m wide", r.widthM);
        }
        ImGui::EndTable();
    }
    ImGui::PopID();
}

void TaxiRouteWindow::drawParkings(const aptmap::MapStyle &style)
{
    const auto &startups = geometry_->startups;
    for (const auto &g : groups_) {
        heading(aptmap::parkingUseName(g.use), g.indices.size(), aptmap::parkingColour(style, g.use));
        ImGui::PushID(static_cast<int>(g.use));
        if (beginTable()) {
            for (const int i : g.indices) {
                const auto &s = startups[static_cast<std::size_t>(i)];
                row(aptmap::parkingName(s), Destination::parking(i));
                ImGui::TableNextColumn();
                if (s.widthClass >= 'A' && s.widthClass <= 'F') {
                    ImGui::Text("%c", s.widthClass);
                }
                ImGui::TableNextColumn();
                ImGui::TextDisabled("%s", typeName(s.type));
            }
            ImGui::EndTable();
        }
        ImGui::PopID();
    }
}

void TaxiRouteWindow::buildUi()
{
    const ImGuiIO &io = ImGui::GetIO();
    ImGui::SetNextWindowPos({0, 0});
    ImGui::SetNextWindowSize(io.DisplaySize);
    ImGui::Begin("##taxiroute", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                     ImGuiWindowFlags_NoBringToFrontOnFocus);

    if (!geometry_) {
        ImGui::TextUnformatted("No airport");
        ImGui::TextDisabled("The list fills once the aircraft is at an airport.");
        ImGui::End();
        return;
    }
    ImGui::TextUnformatted(title_.c_str());
    ImGui::TextDisabled("%zu runway ends, %zu parking positions", runwayEnds_.size(), geometry_->startups.size());

    // Destination
    ImGui::SeparatorText("Destination");
    if (selected_.valid(*geometry_)) {
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(selected_.name(*geometry_).c_str());
        ImGui::SameLine();
        if (ImGui::SmallButton("Show in list")) {
            scrollToSelected_ = true;
        }
        ImGui::SameLine();
        if (ImGui::SmallButton("Clear")) {
            select({});
        }
    } else {
        ImGui::AlignTextToFramePadding();
        ImGui::TextDisabled("Select a runway or parking position below.");
    }

    // Route from the aircraft to the destination
    ImGui::BeginDisabled(!selected_ || !planner_);
    if (ImGui::Button("Plan route")) {
        route_ = planner_(selected_);
    }
    ImGui::EndDisabled();
    if (route_ && route_->ok) {
        ImGui::SameLine();
        if (ImGui::SmallButton("Clear route")) {
            resetRoute();
        }
    }
    if (route_) {
        if (route_->ok) {
            std::string via;
            for (const auto &t : route_->taxiways) {
                via += (via.empty() ? "" : " > ") + t;
            }
            char len[32];
            std::snprintf(len, sizeof len, route_->lengthM >= 1000 ? "%.1f km" : "%.0f m",
                          route_->lengthM >= 1000 ? route_->lengthM / 1000.0 : route_->lengthM);
            if (!via.empty()) {
                ImGui::TextWrapped("Via %s", via.c_str());
            }
            ImGui::TextDisabled("%s", len);
            if (route_->source == aptmap::TaxiRoute::Source::Lines) {
                ImGui::TextDisabled("Along the taxi lines (no taxi route network).");
            }
            // Size check
            const ImVec4 amber{1.0f, 0.75f, 0.3f, 1.0f};
            const char cls = route_->aircraftClass;
            if (!cls) {
                ImGui::TextDisabled("Aircraft size unknown: taxiway widths not checked.");
            } else if (route_->source == aptmap::TaxiRoute::Source::Lines) {
                ImGui::TextDisabled("Aircraft class %c; taxi lines have no widths: not checked.", cls);
            } else if (route_->sizeChecked) {
                ImGui::TextDisabled("Aircraft class %c: all taxiways wide enough.", cls);
            } else {
                std::string narrow;
                for (const auto &t : route_->narrowTaxiways) {
                    narrow += (narrow.empty() ? "" : ", ") + t;
                }
                ImGui::PushStyleColor(ImGuiCol_Text, amber);
                ImGui::TextWrapped("Too narrow for class %c: %s (no route without %s).", cls, narrow.c_str(),
                                   route_->narrowTaxiways.size() == 1 ? "it" : "them");
                ImGui::PopStyleColor();
            }
            for (const auto &w : route_->warnings) {
                ImGui::PushStyleColor(ImGuiCol_Text, amber);
                ImGui::TextWrapped("%s", w.c_str());
                ImGui::PopStyleColor();
            }
        } else {
            ImGui::PushStyleColor(ImGuiCol_Text, ImVec4{1.0f, 0.45f, 0.4f, 1.0f});
            ImGui::TextWrapped("%s", route_->error.c_str());
            ImGui::PopStyleColor();
        }
    }

    // Runway ends, then parking positions by operation type
    const aptmap::MapStyle style = aptmap::MapStyle::overlay();
    if (ImGui::BeginChild("##destinations", {0, 0}, ImGuiChildFlags_Borders)) {
        if (runwayEnds_.empty() && groups_.empty()) {
            ImGui::TextDisabled("This airport has no runways or parking positions.");
        }
        drawRunways(style);
        drawParkings(style);
    }
    ImGui::EndChild();
    ImGui::End();
}

} // namespace aptnav
