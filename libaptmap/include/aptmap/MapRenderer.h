#pragma once

// Draws MapGeometry into a Dear ImGui draw list. Used by the desktop viewer
// and (later) the X-Plane plugin window, so it must not depend on GLFW/GL.

#include "aptmap/MapSymbols.h"
#include "aptmap/Camera.h"
#include "aptmap/Destination.h"
#include "aptmap/MapGeometry.h"
#include "aptmap/MapLayers.h"

#include <imgui.h>

#include <optional>
#include <span>
#include <string>

namespace aptmap {

struct MapStyle {
    ImU32 background, boundary;
    ImU32 hard, soft, water, transparentOutline;
    ImU32 runway, runwaySoft, runwayWater, runwayMarking;
    ImU32 runwayShoulder;  // paved runway shoulders
    ImU32 centreline, edge, runwayHold, otherHold, white, otherLine;
    ImU32 lineRed, lineOrange, lineBlue, lineGreen;  // coloured painted lines (apt.dat 30-42, 80-92)
    ImU32 taxiEdge, taxiEdgeRunway, taxiEdgeActive;
    ImU32 edgeLightBlue, edgeLightRed;               // taxiway edge lights
    ImU32 startup;                                   // parking positions without operation type
    ImU32 startupGA, startupAirline, startupCargo, startupMilitary;
    ImU32 parkingLabelBackground;                    // parking hover label (text in the type colour)
    ImU32 aircraft, aircraftShade, aircraftOutline;  // user aircraft: lit half, shaded half, edge
    ImU32 traffic, trafficShade, trafficOutline;     // other aircraft, same symbol
    ImU32 trafficAir, trafficAirShade;               // other aircraft in the air (lighter)
    ImU32 route, routeOutline;                       // planned taxi route
    ImU32 labelBackground, labelText, runwayLabelText;  // parking names use parkingColour()
    ImU32 compassNorth, compassNorthShade, compassSouth;  // north indicator needle
    float cornerRadius = 0.0f;  // background rounding in px (clipping the map to it is up to the caller)

    static MapStyle dark();     // desktop viewer
    static MapStyle overlay();  // in-sim window: opaque black background, opaque surfaces and labels

    // Copy with alpha set from two opacities (0..1): `background` for the map
    // background; `surfaces` for pavements, runways, helipads and label backgrounds.
    MapStyle withOpacity(float background, float surfaces) const;
};

struct DrawStats {
    int labelsDrawn = 0;
    int labelsHidden = 0;   // dropped because they would overlap others
};

// origin/size: viewport rectangle in screen pixels. font/fontSize: label font
// (nullptr/0 = current ImGui font and size).
DrawStats drawMap(ImDrawList &dl, const MapGeometry &geometry, const Camera &camera, ImVec2 origin, ImVec2 size,
                  const MapLayers &layers, const MapStyle &style,
                  const std::optional<AircraftMarker> &aircraft = std::nullopt,
                  std::span<const AircraftMarker> traffic = {}, std::span<const Vec2> route = {},
                  std::span<const Vec2> openTaxiway = {}, ImFont *font = nullptr, float fontSize = 0.0f);

// Colour of a parking position symbol (by operation type).
ImU32 parkingColour(const MapStyle &style, ParkingUse use);
// Route end point marker: a ring in `colour` with `name` above it, at any zoom.
void drawDestinationMarker(ImDrawList &dl, const MapStyle &style, ImVec2 at, const std::string &name, ImU32 colour,
                           ImVec2 origin, ImVec2 size);

// Colour of a route end point: its parking colour, white for a runway end. Requires d.valid(g).
ImU32 destinationColour(const MapStyle &style, const MapGeometry &g, const Destination &d);

// Hover label (text may have several lines) centred above a symbol of
// `symbolPx` at screen point `at` (below it if there is no room), kept inside
// the viewport, with an `outline` border. Colours (alpha forced opaque).
struct HoverLabelColours {
    ImU32 text, background, outline;
};
void drawHoverLabel(ImDrawList &dl, const std::string &text, ImVec2 at, float symbolPx,
                    const HoverLabelColours &colours, ImVec2 origin, ImVec2 size);

// Scale bar in the bottom-left corner of the viewport.
void drawScaleBar(ImDrawList &dl, const Camera &camera, ImVec2 origin, ImVec2 size, const MapStyle &style);

// North indicator in the top-right corner of the viewport: a needle on a
// round label-coloured disk, pointing to true north (follows the camera's
// heading up), with an "N" at its tip. Sized from the current ImGui font.
void drawNorthArrow(ImDrawList &dl, const Camera &camera, ImVec2 origin, ImVec2 size, const MapStyle &style);

} // namespace aptmap
