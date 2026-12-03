#include "SettingsWindow.h"

#include <imgui.h>

#include <cfloat>

namespace aptnav {

SettingsWindow::SettingsWindow(const WindowParams &params, Settings &settings, SettingsActions actions)
    : ImGuiXpWindow(params), settings_(settings), actions_(std::move(actions))
{
}

void SettingsWindow::buildUi()
{
    const ImGuiIO &io = ImGui::GetIO();
    ImGui::SetNextWindowPos({0, 0});
    ImGui::SetNextWindowSize(io.DisplaySize);
    ImGui::Begin("##settings", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                     ImGuiWindowFlags_NoBringToFrontOnFocus);

    Settings &s = settings_;
    bool changed = false;
    const float labelWidth = ImGui::GetFontSize() * 11.0f;
    auto label = [&](const char *text) {
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(text);
        ImGui::SameLine(labelWidth);
        ImGui::SetNextItemWidth(-1);
    };

    bool visible = actions_.mapVisible && actions_.mapVisible();
    if (ImGui::Checkbox("Show airport map", &visible) && actions_.setMapVisible) {
        actions_.setMapVisible(visible);
    }
    ImGui::SameLine(labelWidth); // one line; the second box lines up with the value column
    changed |= ImGui::Checkbox("Show automatically after landing", &s.autoShow);
    ImGui::BeginDisabled(!s.autoShow);
    label("Auto show map");
    ImGui::SetItemTooltip("Size of the map shown after landing. Last used: as it was when it closed");
    static int e = static_cast<int>(s.autoShowSize);
    ImGui::RadioButton("Normal", &e, 0); ImGui::SameLine();
    ImGui::RadioButton("Enlarged", &e, 1); ImGui::SameLine();
    ImGui::RadioButton("Last used", &e, 2);
    if ( e != static_cast<int>(s.autoShowSize)) {
        s.autoShowSize = static_cast<AutoShowSize>(e);
        changed = true;
    }
    ImGui::EndDisabled();

    ImGui::SeparatorText("View (Normal map)");
    int mode = s.viewMode == ViewMode::FollowAircraft ? 1 : 0;
    if (ImGui::RadioButton("Whole airport", &mode, 0)) {
        changed = true;
    }
    ImGui::SameLine();
    if (ImGui::RadioButton("Follow aircraft", &mode, 1)) {
        changed = true;
    }
    s.viewMode = mode == 1 ? ViewMode::FollowAircraft : ViewMode::FitAirport;
    ImGui::BeginDisabled(s.viewMode != ViewMode::FollowAircraft);
    label("Follow zoom");
    // Reversed range: dragging right zooms in (fewer metres per pixel)
    changed |= ImGui::SliderFloat("##zoom", &s.followMetresPerPixel, 20.0f, 0.05f, "%.2f m/px",
                                  ImGuiSliderFlags_Logarithmic);
    ImGui::EndDisabled();
    changed |= ImGui::Checkbox("Aircraft heading up (otherwise north up)", &s.headingUp);

    if (ImGui::CollapsingHeader("Map window", ImGuiTreeNodeFlags_None)) {
        // Snap buttons laid out like the screen (order = SnapPosition: row by row)
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted("Snap to");
        ImGui::SameLine(labelWidth);
        static const char *const snapLabels[] = {"Top left",    "Top middle",    "Top right",
                                                "Middle left", "Centre",        "Middle right",
                                                "Bottom left", "Bottom middle", "Bottom right"};
        if (ImGui::BeginTable("##snap", 3, ImGuiTableFlags_SizingStretchSame)) {
            for (int i = 0; i < 9; ++i) {
                ImGui::TableNextColumn();
                ImGui::PushID(i);
                if (ImGui::Button(snapLabels[i], {-FLT_MIN, 0}) && actions_.snap) {
                    actions_.snap(static_cast<SnapPosition>(i));
                }
                ImGui::PopID();
            }
            ImGui::EndTable();
        }
        label("Snap margin");
        changed |= ImGui::DragInt("##margin", &s.snapMargin, 1.0f, 0, 500, "%d px", ImGuiSliderFlags_AlwaysClamp);
        // Window size. With "keep aspect ratio" one side follows the other; the
        // ratio is captured when the lock is switched on (or the window opens).
        if (!s.keepAspectRatio || lockedRatio_ <= 0.0) {
            lockedRatio_ = static_cast<double>(s.windowWidth) / s.windowHeight;
        }
        const SizeLimits lim = windowSizeLimits(s.keepAspectRatio, lockedRatio_);
        int width = s.windowWidth, height = s.windowHeight;
        label("Width");
        if (ImGui::DragInt("##w", &width, 2.0f, lim.minWidth, lim.maxWidth, "%d px", ImGuiSliderFlags_AlwaysClamp)) {
            setWindowWidth(s, width, lockedRatio_);
            changed = true;
        }
        label("Height");
        if (ImGui::DragInt("##h", &height, 2.0f, lim.minHeight, lim.maxHeight, "%d px", ImGuiSliderFlags_AlwaysClamp)) {
            setWindowHeight(s, height, lockedRatio_);
            changed = true;
        }
        ImGui::Dummy({labelWidth - ImGui::GetStyle().ItemSpacing.x, 0});
        ImGui::SameLine();
        if (ImGui::Checkbox("Keep aspect ratio", &s.keepAspectRatio)) {
            lockedRatio_ = 0.0; // re-captured from the current size
            changed = true;
        }
        label("Enlarged map size max");
        changed |= ImGui::SliderInt("##enlarge", &s.enlargeMaxPercent, 30, 100, "%d %% of screen", ImGuiSliderFlags_AlwaysClamp);
        ImGui::TextWrapped("Enlarged map : the whole airport, as large as needed for "
                            "readable taxiway names, but at most this share of the screen "
                            "(never below the Normal map size)");
    }
    if (ImGui::CollapsingHeader("Transparency", ImGuiTreeNodeFlags_None)) {
        // Shown as transparency (0 % = solid); stored as opacity
        float bg = (1.0f - s.backgroundOpacity) * 100.0f, surf = (1.0f - s.surfaceOpacity) * 100.0f;
        label("Background");
        if (ImGui::SliderFloat("##bg", &bg, 0.0f, 100.0f, "%.0f %%")) {
            s.backgroundOpacity = 1.0f - bg / 100.0f;
            changed = true;
        }
        label("Surfaces & labels");
        if (ImGui::SliderFloat("##surf", &surf, 0.0f, 100.0f, "%.0f %%")) {
            s.surfaceOpacity = 1.0f - surf / 100.0f;
            changed = true;
        }
    }

    if (ImGui::CollapsingHeader("Layers", ImGuiTreeNodeFlags_None)) {
        // Separate sets for the normal and the enlarged map
        int which = editEnlargedLayers_ ? 1 : 0;
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted("Layers of");
        ImGui::SameLine(labelWidth);
        ImGui::RadioButton("Normal map", &which, 0);
        ImGui::SameLine();
        ImGui::RadioButton("Enlarged map", &which, 1);
        editEnlargedLayers_ = which == 1;
        aptmap::MapLayers &l = editEnlargedLayers_ ? s.enlargedLayers : s.layers;
        auto pair = [&](const char *a, bool *va, const char *b, bool *vb) {
            changed |= ImGui::Checkbox(a, va);
            ImGui::SameLine(labelWidth);
            changed |= ImGui::Checkbox(b, vb);
        };
        ImGui::PushID(which); // distinct widget ids per set
        pair("Taxi lines", &l.taxiLines, "Taxiway names", &l.taxiwayLabels);
        pair("Parking spots", &l.startups, "Parking names", &l.startupLabels);
        pair("Runways", &l.runways, "Runway names", &l.runwayLabels);
        pair("Boundary", &l.boundary, "Pavements", &l.pavements);
        changed |= ImGui::Checkbox("Traffic", &l.traffic);
        ImGui::PopID();
    }
    ImGui::TextUnformatted("  ");
    if (ImGui::Button("Reset to defaults..")) {
        ImGui::OpenPopup("Reset to defaults?");
    }

    // Always center this window when appearing
    ImVec2 center = ImGui::GetMainViewport()->GetCenter();
    ImGui::SetNextWindowPos(center, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));

    if (ImGui::BeginPopupModal("Reset to defaults?", NULL, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::Text("Are you sure?");
        if (ImGui::Button("OK", ImVec2(120, 0))) {
            ImGui::CloseCurrentPopup();
            const Settings defaults;
            // keep the window where it is; reset everything else
            Settings reset = defaults;
            reset.windowLeft = s.windowLeft;
            reset.windowTop = s.windowTop;
            reset.snapPosition = s.snapPosition;
            s = reset;
            lockedRatio_ = 0.0; // ratio of the default size
            changed = true;
        }
        ImGui::SetItemDefaultFocus();
        ImGui::SameLine();
        if (ImGui::Button("Cancel", ImVec2(120, 0))) { ImGui::CloseCurrentPopup(); }
        ImGui::EndPopup();
    }

    fitHeightToContent();
    ImGui::End();

    if (changed) {
        s.clamp();
        if (actions_.changed) {
            actions_.changed();
        }
    }
}

} // namespace aptnav
