#include "Traffic.h"

#include <cmath>
#include <string>

namespace aptnav {

namespace {

// Fixed-size, possibly not NUL-terminated name field; trailing spaces dropped.
std::string nameField(const char *bytes, std::size_t size)
{
    std::size_t n = 0;
    while (n < size && bytes[n] != '\0') {
        ++n;
    }
    while (n > 0 && bytes[n - 1] == ' ') {
        --n;
    }
    return {bytes, n};
}

} // namespace

Traffic::Traffic()
{
    numRef_ = XPLMFindDataRef("sim/cockpit2/tcas/indicators/tcas_num_acf");
    modeSRef_ = XPLMFindDataRef("sim/cockpit2/tcas/targets/modeS_id");
    wowRef_ = XPLMFindDataRef("sim/cockpit2/tcas/targets/position/weight_on_wheels");
    psiRef_ = XPLMFindDataRef("sim/cockpit2/tcas/targets/position/psi");
    flightIdRef_ = XPLMFindDataRef("sim/cockpit2/tcas/targets/flight_id");
    icaoTypeRef_ = XPLMFindDataRef("sim/cockpit2/tcas/targets/icao_type");
    // Full precision positions (the float lat/lon arrays are only good to about a metre)
    for (int i = 1; i < kSlots; ++i) {
        const std::string base = "sim/cockpit2/tcas/targets/position/double/plane" + std::to_string(i);
        latRef_[static_cast<std::size_t>(i)] = XPLMFindDataRef((base + "_lat").c_str());
        lonRef_[static_cast<std::size_t>(i)] = XPLMFindDataRef((base + "_lon").c_str());
        eleRef_[static_cast<std::size_t>(i)] = XPLMFindDataRef((base + "_ele").c_str());
    }
}

void Traffic::read(std::vector<AircraftState> &out, double groundElevationM)
{
    out.clear();
    if (!numRef_ || !modeSRef_ || !wowRef_ || !psiRef_ || XPLMGetDatai(numRef_) <= 1) {
        return; // no TCAS datarefs (old X-Plane) or no other aircraft
    }
    XPLMGetDatavi(modeSRef_, modeS_.data(), 0, kSlots);
    XPLMGetDatavi(wowRef_, wow_.data(), 0, kSlots);
    XPLMGetDatavf(psiRef_, psi_.data(), 0, kSlots);
    flightId_.fill('\0');
    icaoType_.fill('\0');
    if (flightIdRef_) {
        XPLMGetDatab(flightIdRef_, flightId_.data(), 0, static_cast<int>(flightId_.size()));
    }
    if (icaoTypeRef_) {
        XPLMGetDatab(icaoTypeRef_, icaoType_.data(), 0, static_cast<int>(icaoType_.size()));
    }

    for (std::size_t i = 1; i < kSlots; ++i) {
        if (modeS_[i] == 0 || !latRef_[i] || !lonRef_[i]) {
            continue; // unused slot or dataref missing
        }
        // On the ground: weight on wheels, and not climbing away with a stuck flag
        const bool high = !std::isnan(groundElevationM) && eleRef_[i] &&
                          XPLMGetDatad(eleRef_[i]) - groundElevationM > kMaxGroundHeightM;
        AircraftState a;
        a.position = {XPLMGetDatad(latRef_[i]), XPLMGetDatad(lonRef_[i])};
        a.headingDeg = psi_[i];
        a.onGround = wow_[i] != 0 && !high;
        a.modeS = modeS_[i];
        a.callsign = nameField(&flightId_[i * kNameBytes], kNameBytes);
        a.icaoType = nameField(&icaoType_[i * kNameBytes], kNameBytes);
        if (a.position.lat == 0.0 && a.position.lon == 0.0) {
            continue; // slot without a position yet
        }
        out.push_back(a);
    }
}

} // namespace aptnav
