#include "Traffic.h"

#include <cmath>
#include <string>

namespace aptnav {

Traffic::Traffic()
{
    numRef_ = XPLMFindDataRef("sim/cockpit2/tcas/indicators/tcas_num_acf");
    modeSRef_ = XPLMFindDataRef("sim/cockpit2/tcas/targets/modeS_id");
    wowRef_ = XPLMFindDataRef("sim/cockpit2/tcas/targets/position/weight_on_wheels");
    psiRef_ = XPLMFindDataRef("sim/cockpit2/tcas/targets/position/psi");
    // Full precision positions (the float lat/lon arrays are only good to about a metre)
    for (int i = 1; i < kSlots; ++i) {
        const std::string base = "sim/cockpit2/tcas/targets/position/double/plane" + std::to_string(i);
        latRef_[static_cast<std::size_t>(i)] = XPLMFindDataRef((base + "_lat").c_str());
        lonRef_[static_cast<std::size_t>(i)] = XPLMFindDataRef((base + "_lon").c_str());
        eleRef_[static_cast<std::size_t>(i)] = XPLMFindDataRef((base + "_ele").c_str());
    }
}

void Traffic::readOnGround(std::vector<AircraftState> &out, double groundElevationM)
{
    out.clear();
    if (!numRef_ || !modeSRef_ || !wowRef_ || !psiRef_ || XPLMGetDatai(numRef_) <= 1) {
        return; // no TCAS datarefs (old X-Plane) or no other aircraft
    }
    XPLMGetDatavi(modeSRef_, modeS_.data(), 0, kSlots);
    XPLMGetDatavi(wowRef_, wow_.data(), 0, kSlots);
    XPLMGetDatavf(psiRef_, psi_.data(), 0, kSlots);

    for (std::size_t i = 1; i < kSlots; ++i) {
        if (modeS_[i] == 0 || wow_[i] == 0 || !latRef_[i] || !lonRef_[i]) {
            continue; // unused slot, airborne, or dataref missing
        }
        if (!std::isnan(groundElevationM) && eleRef_[i] &&
            XPLMGetDatad(eleRef_[i]) - groundElevationM > kMaxGroundHeightM) {
            continue; // climbing away although the on-ground flag is still set
        }
        AircraftState a;
        a.position = {XPLMGetDatad(latRef_[i]), XPLMGetDatad(lonRef_[i])};
        a.headingDeg = psi_[i];
        a.onGround = true;
        if (a.position.lat == 0.0 && a.position.lon == 0.0) {
            continue; // slot without a position yet
        }
        out.push_back(a);
    }
}

} // namespace aptnav
