#pragma once

// Other aircraft (AI and multiplayer) from X-Plane's TCAS target datarefs
// (sim/cockpit2/tcas/targets/...). Slot 0 is the user aircraft; slots 1..63
// are other aircraft. Traffic plugins that override TCAS may leave gaps, so
// every slot is checked and a slot counts as active if its mode-S id is set.

#include "MapWindow.h"

#include <XPLMDataAccess.h>

#include <array>
#include <vector>

namespace aptnav {

class Traffic {
public:
    static constexpr int kSlots = 64;

    Traffic();

    // Above this height over the airport a target counts as airborne, even if
    // its weight-on-wheels flag still says "on ground" (some traffic sources
    // never clear it after take-off).
    static constexpr double kMaxGroundHeightM = 50.0;

    // Fills `out` with all active targets (with mode-S id, callsign and type
    // where the traffic source sets them). onGround: weight on wheels set and
    // at most kMaxGroundHeightM above `groundElevationM` (the airport
    // elevation; NaN = no height check); otherwise it is in the air. Main
    // thread only; cheap enough for every frame.
    void read(std::vector<AircraftState> &out, double groundElevationM);

private:
    XPLMDataRef numRef_ = nullptr;      // tcas_num_acf (includes the user aircraft)
    XPLMDataRef modeSRef_ = nullptr;    // int[64]
    XPLMDataRef wowRef_ = nullptr;      // int[64] weight on wheels
    XPLMDataRef psiRef_ = nullptr;      // float[64] true heading
    std::array<XPLMDataRef, kSlots> latRef_{}; // double, per slot (index 0 unused)
    std::array<XPLMDataRef, kSlots> lonRef_{};
    std::array<XPLMDataRef, kSlots> eleRef_{}; // metres above sea level

    XPLMDataRef flightIdRef_ = nullptr; // byte[64 * 8] callsigns
    XPLMDataRef icaoTypeRef_ = nullptr; // byte[64 * 8] ICAO aircraft types
    static constexpr int kNameBytes = 8;

    std::array<int, kSlots>   modeS_{};
    std::array<char, kSlots * kNameBytes> flightId_{};
    std::array<char, kSlots * kNameBytes> icaoType_{};
    std::array<int, kSlots>   wow_{};
    std::array<float, kSlots> psi_{};
};

} // namespace aptnav
