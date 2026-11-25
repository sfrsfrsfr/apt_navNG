#include "SettingsWindow.h"

#include <imgui.h>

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

    ImGui::SeparatorText("Map window");
    label("Width");
    changed |= ImGui::DragInt("##w", &s.windowWidth, 2.0f, 200, 4000, "%d px");
    label("Height");
    changed |= ImGui::DragInt("##h", &s.windowHeight, 2.0f, 150, 4000, "%d px");
    label("Move step");
    changed |= ImGui::DragInt("##step", &s.moveStep, 1.0f, 1, 2000, "%d px");
    label("Snap margin");
    changed |= ImGui::DragInt("##margin", &s.snapMargin, 1.0f, 0, 500, "%d px");
    ImGui::TextUnformatted("Snap to");
    ImGui::SameLine(labelWidth);
    struct SnapButton {
        const char  *text;
        SnapPosition pos;
    };
    for (const SnapButton b : {SnapButton{"Top left", SnapPosition::TopLeft}, SnapButton{"Top right", SnapPosition::TopRight},
                               SnapButton{"Centre", SnapPosition::Centre}}) {
        if (ImGui::SmallButton(b.text) && actions_.snap) {
            actions_.snap(b.pos);
        }
        ImGui::SameLine();
    }
    ImGui::NewLine();
    ImGui::Dummy({labelWidth - ImGui::GetStyle().ItemSpacing.x, 0});
    ImGui::SameLine();
    for (const SnapButton b : {SnapButton{"Bottom left", SnapPosition::BottomLeft},
                               SnapButton{"Bottom right", SnapPosition::BottomRight}}) {
        if (ImGui::SmallButton(b.text) && actions_.snap) {
            actions_.snap(b.pos);
        }
        ImGui::SameLine();
    }
    ImGui::NewLine();

    ImGui::SeparatorText("Transparency");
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
    ImGui::TextDisabled("0 %% = solid, 100 %% = invisible");

    ImGui::SeparatorText("View");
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

    ImGui::SeparatorText("Layers");
    auto pair = [&](const char *a, bool *va, const char *b, bool *vb) {
        changed |= ImGui::Checkbox(a, va);
        ImGui::SameLine(labelWidth);
        changed |= ImGui::Checkbox(b, vb);
    };
    pair("Boundary", &s.layers.boundary, "Pavements", &s.layers.pavements);
    pair("Runways", &s.layers.runways, "Runway names", &s.layers.runwayLabels);
    pair("Lines", &s.layers.lines, "Taxi network", &s.layers.taxiNetwork);
    pair("Taxiway names", &s.layers.taxiwayLabels, "Parking", &s.layers.startups);
    changed |= ImGui::Checkbox("Parking names", &s.layers.startupLabels);

    ImGui::Separator();
    if (ImGui::Button("Reset to defaults")) {
        const Settings defaults;
        // keep the window where it is; reset everything else
        Settings reset = defaults;
        reset.windowLeft = s.windowLeft;
        reset.windowTop = s.windowTop;
        s = reset;
        changed = true;
    }

    ImGui::End();

    if (changed) {
        s.clamp();
        if (actions_.changed) {
            actions_.changed();
        }
    }
}

} // namespace aptnav
