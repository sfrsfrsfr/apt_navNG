// X-Plane plugin entry points. Everything else lives in Plugin.

#include "Log.h"
#include "Plugin.h"

#include "aptnav/Version.h"

#include <XPLMDefs.h>
#include <XPLMPlugin.h>
#include <XPLMUtilities.h>

#include <cstring>
#include <exception>
#include <memory>
#include <string>

namespace {

std::unique_ptr<aptnav::Plugin> g_plugin;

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
    try {
        g_plugin = std::make_unique<aptnav::Plugin>();
    } catch (const std::exception &e) {
        aptnav::log::write(std::string("start failed: ") + e.what());
        return 0;
    }
    return 1;
}

PLUGIN_API void XPluginStop(void)
{
    g_plugin.reset();
    aptnav::log::write("stopped");
}

PLUGIN_API int XPluginEnable(void)
{
    if (g_plugin) {
        g_plugin->enable();
    }
    return 1;
}

PLUGIN_API void XPluginDisable(void)
{
    if (g_plugin) {
        g_plugin->disable();
    }
}

PLUGIN_API void XPluginReceiveMessage(XPLMPluginID from, int msg, void *param)
{
    if (from == XPLM_PLUGIN_XPLANE && g_plugin) {
        g_plugin->receiveMessage(msg, param);
    }
}
