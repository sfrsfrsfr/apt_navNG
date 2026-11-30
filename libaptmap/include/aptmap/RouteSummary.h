#pragma once

// Dear ImGui text block describing a planned taxi route (or why there is
// none): taxiways along it, length, source, size check, warnings. Shared by
// the plugin's Taxi Route window and the viewer.

#include "aptmap/TaxiRouter.h"

namespace aptmap {

void drawRouteSummary(const TaxiRoute &route);

} // namespace aptmap
