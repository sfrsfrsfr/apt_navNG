# libaptmap: airport map geometry (aptmap, no UI dependency) and the
# Dear ImGui map renderer (aptmap_imgui, shared by viewer and plugin).

include(ThirdParty)
aptnav_add_earcut()

add_library(aptmap STATIC
    src/MapSymbols.cpp
    src/AirportLocator.cpp
    src/Camera.cpp
    src/LabelLayout.cpp
    src/MapGeometry.cpp
    src/Projection.cpp
    src/TaxiRouter.cpp
)
add_library(AptNav::aptmap ALIAS aptmap)
target_include_directories(aptmap PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_link_libraries(aptmap
    PUBLIC  AptNav::aptdat
    PRIVATE earcut AptNav::warnings)

if(APTNAV_BUILD_VIEWER OR APTNAV_BUILD_PLUGIN)
    aptnav_add_imgui()
    add_library(aptmap_imgui STATIC src/MapRenderer.cpp src/RouteSummary.cpp)
    add_library(AptNav::aptmap_imgui ALIAS aptmap_imgui)
    target_link_libraries(aptmap_imgui
        PUBLIC  AptNav::aptmap imgui
        PRIVATE AptNav::warnings)
endif()
