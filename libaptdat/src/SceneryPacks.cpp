#include "aptdat/SceneryPacks.h"

namespace aptdat {

std::vector<SceneryPack> readSceneryPacks(const std::filesystem::path &xplaneRoot)
{
    (void)xplaneRoot;
    // TODO: parse "Custom Scenery/scenery_packs.ini":
    //   SCENERY_PACK <path>/            enabled pack (path relative to X-Plane root or absolute)
    //   SCENERY_PACK_DISABLED <path>/   skip
    //   SCENERY_PACK *GLOBAL_AIRPORTS*  position of "Global Scenery/Global Airports"
    return {};
}

} // namespace aptdat
