#include "Log.h"

#include <XPLMUtilities.h>

#include <string>

namespace aptnav::log {

void write(std::string_view msg)
{
    std::string line = "[" APTNAV_PLUGIN_NAME "] ";
    line.append(msg);
    line.push_back('\n');
    XPLMDebugString(line.c_str());
}

} // namespace aptnav::log
