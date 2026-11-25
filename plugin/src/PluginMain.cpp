// X-Plane plugin entry points. Keep this file thin: forward to a plugin
// object once there is one (window, commands, airport loading).

#include "Log.h"

#include "aptnav/Version.h"

#include <XPLMDefs.h>
#include <XPLMPlugin.h>
#include <XPLMUtilities.h>

#include <cstring>
#include <string>

namespace {

void copyOut(char *dst, const char *src)
{
    // X-Plane provides 256-byte buffers for name/sig/desc
    std::strncpy(dst, src, 255);
    dst[255] = '\0';
}

} // namespace

PLUGIN_API int XPluginStart(char *outName, char *outSig, char *outDesc)
{
    copyOut(outName, APTNAV_PLUGIN_NAME);
    copyOut(outSig, APTNAV_PLUGIN_SIG);
    copyOut(outDesc, "Airport ground map for X-Plane 12");

    XPLMEnableFeature("XPLM_USE_NATIVE_PATHS", 1);
    XPLMEnableFeature("XPLM_USE_NATIVE_WIDGET_WINDOWS", 1);

    aptnav::log::write(std::string("version ") + aptnav::kVersion + " starting");
    // TODO: create commands, menu; start background airport index build.
    return 1;
}

PLUGIN_API void XPluginStop(void)
{
    // TODO: stop worker threads, destroy commands/menu/windows.
    aptnav::log::write("stopped");
}

PLUGIN_API int XPluginEnable(void)
{
    // TODO: register flight loop.
    return 1;
}

PLUGIN_API void XPluginDisable(void)
{
    // TODO: unregister flight loop, save settings.
}

PLUGIN_API void XPluginReceiveMessage(XPLMPluginID from, int msg, void *param)
{
    (void)param;
    if (from != XPLM_PLUGIN_XPLANE) {
        return;
    }
    switch (msg) {
    case XPLM_MSG_PLANE_LOADED:   // param = plane index, 0 = user aircraft
    case XPLM_MSG_AIRPORT_LOADED:
    case XPLM_MSG_SCENERY_LOADED:
        // TODO: react (reload settings, select airport, refresh index).
        break;
    default:
        break;
    }
}
