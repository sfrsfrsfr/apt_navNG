#include "aptmap/RouteSummary.h"

#include <imgui.h>

#include <cstdio>
#include <string>

namespace aptmap {

namespace {

// Disabled-colour text, wrapped at the window edge (the viewer's side panel is narrow)
void disabledWrapped(const std::string &text)
{
    ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
    ImGui::TextWrapped("%s", text.c_str());
    ImGui::PopStyleColor();
}

} // namespace

void drawRouteSummary(const TaxiRoute &route)
{
    const ImVec4 amber{1.0f, 0.75f, 0.3f, 1.0f};
    if (!route.ok) {
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4{1.0f, 0.45f, 0.4f, 1.0f});
        ImGui::TextWrapped("%s", route.error.c_str());
        ImGui::PopStyleColor();
        return;
    }
    std::string via;
    for (const auto &t : route.taxiways) {
        via += (via.empty() ? "" : " > ") + t;
    }
    char len[32];
    std::snprintf(len, sizeof len, route.lengthM >= 1000 ? "%.1f km" : "%.0f m",
                  route.lengthM >= 1000 ? route.lengthM / 1000.0 : route.lengthM);
    if (!via.empty()) {
        ImGui::TextWrapped("Via %s", via.c_str());
    }
    if (route.toDestination) {
        disabledWrapped(len);
    } else {
        disabledWrapped(std::string(len) + " to the last taxiway; next: a taxiway or the destination.");
    }
    if (route.source == TaxiRoute::Source::Lines) {
        disabledWrapped("Along the taxi lines (no taxi route network).");
    }
    // Size check
    const char cls = route.aircraftClass;
    if (!cls) {
        disabledWrapped("Aircraft size unknown: taxiway widths not checked.");
    } else if (route.source == TaxiRoute::Source::Lines) {
        disabledWrapped(std::string("Aircraft class ") + cls + "; taxi lines have no widths: not checked.");
    } else if (route.sizeChecked) {
        disabledWrapped(std::string("Aircraft class ") + cls + ": all taxiways wide enough.");
    } else {
        std::string narrow;
        for (const auto &t : route.narrowTaxiways) {
            narrow += (narrow.empty() ? "" : ", ") + t;
        }
        ImGui::PushStyleColor(ImGuiCol_Text, amber);
        ImGui::TextWrapped("Too narrow for class %c: %s (no route without %s).", cls, narrow.c_str(),
                           route.narrowTaxiways.size() == 1 ? "it" : "them");
        ImGui::PopStyleColor();
    }
    for (const auto &w : route.warnings) {
        ImGui::PushStyleColor(ImGuiCol_Text, amber);
        ImGui::TextWrapped("%s", w.c_str());
        ImGui::PopStyleColor();
    }
}

} // namespace aptmap
