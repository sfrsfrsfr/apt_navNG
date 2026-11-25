// map-bench <X-Plane root> <ICAO>... [--size WxH]
// Measures the per-frame cost of drawing the airport map (aptmap::drawMap)
// without a GPU: CPU time, vertices and the data that would be sent to the
// GPU each frame. Use it to compare rendering changes.

#include "aptdat/AirportIndex.h"
#include "aptdat/AptDatParser.h"
#include "aptdat/SceneryPacks.h"
#include "aptmap/MapGeometry.h"
#include "aptmap/MapRenderer.h"

#include <imgui.h>

#include <chrono>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <string>
#include <vector>

namespace {

using Clock = std::chrono::steady_clock;

struct Mode {
    const char *name;
    bool        follow;
    double      metresPerPixel;
    bool        headingUp;
};

} // namespace

int main(int argc, char **argv)
{
    if (argc < 3) {
        std::fprintf(stderr, "usage: %s <X-Plane root> <ICAO>... [--size WxH]\n", argv[0]);
        return 2;
    }
    const std::filesystem::path root = argv[1];
    float width = 800, height = 576;
    std::vector<std::string> airports;
    for (int i = 2; i < argc; ++i) {
        if (std::strcmp(argv[i], "--size") == 0 && i + 1 < argc) {
            std::sscanf(argv[++i], "%fx%f", &width, &height);
        } else {
            airports.emplace_back(argv[i]);
        }
    }

    aptdat::AirportIndex index;
    index.build(aptdat::readSceneryPacks(root));

    ImGui::CreateContext();
    ImGuiIO &io = ImGui::GetIO();
    const auto font = root / "Resources" / "fonts" / "DejaVuSans.ttf";
    if (!std::filesystem::exists(font) || !io.Fonts->AddFontFromFileTTF(font.string().c_str(), 14.0f)) {
        io.Fonts->AddFontDefault();
    }
    ImGui::GetStyle().FontSizeBase = 14.0f;
    io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures; // textures are never uploaded here
    io.DisplaySize = {width, height};
    io.DeltaTime = 1.0f / 40.0f;
    io.IniFilename = nullptr;

    std::printf("%-5s %-32s %9s %9s %9s %9s %7s\n", "apt", "view", "ms/frame", "vertices", "indices", "MB/frame",
                "labels");
    const aptmap::Vec2 vsize{width, height};
    for (const auto &ident : airports) {
        const auto *e = index.find(ident);
        if (!e) {
            std::fprintf(stderr, "%s: not found\n", ident.c_str());
            continue;
        }
        const auto apt = aptdat::parseAirport(index.files()[e->fileIndex], e->offset);
        if (!apt) {
            continue;
        }
        const auto t0 = Clock::now();
        const auto geo = aptmap::buildMapGeometry(*apt);
        const double buildMs = std::chrono::duration<double, std::milli>(Clock::now() - t0).count();
        const auto style = aptmap::MapStyle::overlay().withOpacity(0.1f, 0.6f);
        const aptmap::MapLayers layers;
        // Aircraft at the airport reference point, turning slowly
        const aptmap::Vec2 aircraftPos = geo.projection.toLocal(apt->hasReference ? apt->reference : aptdat::LatLon{});

        for (const Mode m : {Mode{"whole airport, north up", false, 0.0, false},
                             Mode{"follow 0.69 m/px, heading up", true, 0.69, true},
                             Mode{"follow 0.2 m/px, heading up", true, 0.2, true}}) {
            aptmap::Camera cam;
            constexpr int kWarmup = 20, kFrames = 200;
            double total = 0;
            int vtx = 0, idx = 0, labels = 0;
            for (int f = 0; f < kWarmup + kFrames; ++f) {
                ImGui::NewFrame();
                const auto heading = static_cast<float>(f % 360);
                const aptmap::AircraftMarker aircraft{aircraftPos, heading, 30.0f};
                if (m.follow) {
                    cam.centre = aircraft.pos;
                    cam.metresPerPixel = m.metresPerPixel;
                    cam.headingUpDeg = m.headingUp ? heading : 0.0;
                } else {
                    cam.fit(geo.bounds, vsize, 0.03);
                }
                const auto t1 = Clock::now();
                const auto stats = aptmap::drawMap(*ImGui::GetBackgroundDrawList(), geo, cam, {0, 0}, {width, height},
                                                   layers, style, aircraft);
                const double ms = std::chrono::duration<double, std::milli>(Clock::now() - t1).count();
                ImGui::Render();
                if (f >= kWarmup) {
                    total += ms;
                }
                vtx = ImGui::GetDrawData()->TotalVtxCount;
                idx = ImGui::GetDrawData()->TotalIdxCount;
                labels = stats.labelsDrawn;
            }
            const double mb = (vtx * static_cast<double>(sizeof(ImDrawVert)) + idx * static_cast<double>(sizeof(ImDrawIdx))) / 1e6;
            std::printf("%-5s %-32s %9.2f %9d %9d %9.1f %7d\n", ident.c_str(), m.name, total / kFrames, vtx, idx, mb,
                        labels);
        }
        std::printf("%-5s (geometry built in %.0f ms)\n", ident.c_str(), buildMs);
    }
    ImGui::DestroyContext();
    return 0;
}
