# libaptdat: pure C++ (no X-Plane SDK). Scenery discovery, airport index,
# apt.dat / earth_nav.dat parsing and geometry. Used by plugin, tools and tests.

add_library(aptdat STATIC
    src/Airport.cpp
    src/AirportIndex.cpp
    src/AptDatParser.cpp
    src/SceneryPacks.cpp
    src/XPlaneInstalls.cpp
)
add_library(AptNav::aptdat ALIAS aptdat)

target_include_directories(aptdat
    PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}/include"
        "${PROJECT_BINARY_DIR}/generated"
    PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/src")

target_compile_features(aptdat PUBLIC cxx_std_20)
target_link_libraries(aptdat PRIVATE AptNav::warnings)
