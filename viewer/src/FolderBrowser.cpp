#include "FolderBrowser.h"

#include <imgui.h>

#include <algorithm>
#include <cstdlib>
#include <system_error>

namespace fs = std::filesystem;

namespace viewer {

namespace {

constexpr const char *kPopup = "Choose X-Plane folder";

std::string utf8(const fs::path &p)
{
    const std::u8string u = p.u8string();
    return {u.begin(), u.end()};
}

fs::path homeFolder()
{
#if defined(_WIN32)
    const char *home = std::getenv("USERPROFILE");
#else
    const char *home = std::getenv("HOME");
#endif
    return home && *home ? fs::path(home) : fs::current_path();
}

} // namespace

void FolderBrowser::open(fs::path start)
{
    std::error_code ec;
    while (!start.empty() && !fs::is_directory(start, ec) && start.has_parent_path() && start != start.parent_path()) {
        start = start.parent_path();
    }
    go(fs::is_directory(start, ec) ? start : homeFolder());
    openRequested_ = true;
}

void FolderBrowser::go(fs::path dir)
{
    std::error_code ec;
    const fs::path abs = fs::absolute(dir, ec);
    dir_ = (ec ? dir : abs).lexically_normal();
    if (dir_.has_relative_path() && !dir_.has_filename()) {
        dir_ = dir_.parent_path(); // "/home/x/" -> "/home/x"
    }
    entries_ = aptdat::listSubfolders(dir_);
}

bool FolderBrowser::draw(fs::path &chosen)
{
    if (openRequested_) {
        ImGui::OpenPopup(kPopup);
        openRequested_ = false;
    }
    const float em = ImGui::GetFontSize();
    ImGui::SetNextWindowSize({em * 34.0f, em * 26.0f}, ImGuiCond_Appearing);
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, {0.5f, 0.5f});
    if (!ImGui::BeginPopupModal(kPopup, nullptr, ImGuiWindowFlags_NoSavedSettings)) {
        return false;
    }
    bool picked = false;
    fs::path next; // navigation is applied after drawing the list

    // Navigation row
    ImGui::BeginDisabled(!dir_.has_relative_path());
    if (ImGui::Button("Up")) {
        next = dir_.parent_path();
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (ImGui::Button("Home")) {
        next = homeFolder();
    }
#if defined(_WIN32)
    for (char d = 'A'; d <= 'Z'; ++d) {
        const std::string drive = std::string(1, d) + ":\\";
        std::error_code ec;
        if (fs::exists(drive, ec)) {
            ImGui::SameLine();
            if (ImGui::Button(drive.substr(0, 2).c_str())) {
                next = drive;
            }
        }
    }
#endif
    ImGui::TextWrapped("%s", utf8(dir_).c_str());

    // Sub-folders: click to open; X-Plane folders marked
    const bool here = aptdat::isXPlaneFolder(dir_);
    const float footer = ImGui::GetFrameHeightWithSpacing() * 2.0f;
    if (ImGui::BeginChild("##folders", {0, -footer}, ImGuiChildFlags_Borders)) {
        if (entries_.empty()) {
            ImGui::TextDisabled("(no sub-folders)");
        }
        for (const auto &e : entries_) {
            if (e.isXPlane) {
                ImGui::PushStyleColor(ImGuiCol_Text, ImVec4{0.45f, 0.85f, 0.5f, 1.0f});
            }
            const std::string label = e.name + (e.isXPlane ? "   [X-Plane]" : "");
            if (ImGui::Selectable(label.c_str())) {
                next = dir_ / fs::path(std::u8string(e.name.begin(), e.name.end()));
            }
            if (e.isXPlane) {
                ImGui::PopStyleColor();
            }
        }
    }
    ImGui::EndChild();

    if (here) {
        ImGui::TextColored({0.45f, 0.85f, 0.5f, 1.0f}, "This is an X-Plane folder.");
    } else {
        ImGui::TextDisabled("Open an X-Plane folder (marked green), then Select.");
    }
    ImGui::BeginDisabled(!here);
    if (ImGui::Button("Select")) {
        chosen = dir_;
        picked = true;
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (ImGui::Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape)) {
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();

    if (!next.empty()) {
        go(next);
    }
    return picked;
}

} // namespace viewer
