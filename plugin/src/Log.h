#pragma once

#include <string_view>

namespace aptnav::log {

// Writes "[AptNavNG] <msg>\n" to X-Plane's Log.txt. Main thread only.
// (No std::format here: on macOS it requires a newer deployment target.)
void write(std::string_view msg);

} // namespace aptnav::log
