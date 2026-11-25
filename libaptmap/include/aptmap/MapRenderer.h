#pragma once

// Draws MapGeometry into a Dear ImGui draw list. Used by the desktop viewer
// and (later) the X-Plane plugin window, so it must not depend on GLFW/GL.

#include "aptmap/Camera.h"
#include "aptmap/MapGeometry.h"

#include <imgui.h>

#include <optional>

namespace aptmap {

struct MapLayers {
    bool boundary = true;
    bool pavements = true;
    bool runways = true;
    bool lines = true;
    bool taxiNetwork = false;
    bool runwayLabels = true;
    bool taxiwayLabels = true;
    bool startups = true;
    bool startupLabels = true;
};

struct MapStyle {
    ImU32 background, boundary;
    ImU32 hard, soft, water, transparentOutline;
    ImU32 runway, runwaySoft, runwayWater, runwayMarking;
    ImU32 centreline, edge, runwayHold, otherHold, white, otherLine;
    ImU32 taxiEdge, taxiEdgeRunway, taxiEdgeActive;
    ImU32 startup, aircraft;
    ImU32 labelBackground, labelText, runwayLabelText, startupLabelText;

    static MapStyle dark();
};

// Aircraft symbol (optional): position in local metres and true heading.
struct AircraftMarker {
    Vec2  pos;
    float headingDeg = 0.0f;
    float lengthM = 30.0f;
};

struct DrawStats {
    int labelsDrawn = 0;
    int labelsHidden = 0;   // dropped because they would overlap others
};

// origin/size: viewport rectangle in screen pixels. font/fontSize: label font
// (nullptr/0 = current ImGui font and size).
DrawStats drawMap(ImDrawList &dl, const MapGeometry &geometry, const Camera &camera, ImVec2 origin, ImVec2 size,
                  const MapLayers &layers, const MapStyle &style,
                  const std::optional<AircraftMarker> &aircraft = std::nullopt, ImFont *font = nullptr,
                  float fontSize = 0.0f);

// Scale bar in the bottom-left corner of the viewport.
void drawScaleBar(ImDrawList &dl, const Camera &camera, ImVec2 origin, ImVec2 size, const MapStyle &style);

} // namespace aptmap
