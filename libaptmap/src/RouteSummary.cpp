#include "aptmap/RouteSummary.h"

#include <imgui.h>

#include <cstdio>
#include <string>

namespace aptmap {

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
    ImGui::TextDisabled("%s", len);
    if (route.source == TaxiRoute::Source::Lines) {
        ImGui::TextDisabled("Along the taxi lines (no taxi route network).");
    }
    // Size check
    const char cls = route.aircraftClass;
    if (!cls) {
        ImGui::TextDisabled("Aircraft size unknown: taxiway widths not checked.");
    } else if (route.source == TaxiRoute::Source::Lines) {
        ImGui::TextDisabled("Aircraft class %c; taxi lines have no widths: not checked.", cls);
    } else if (route.sizeChecked) {
        ImGui::TextDisabled("Aircraft class %c: all taxiways wide enough.", cls);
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
