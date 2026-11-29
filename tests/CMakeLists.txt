# Unit tests for libaptdat and libaptmap (Catch2 v3: system package if present, else fetched).

find_package(Catch2 3 QUIET)
if(NOT Catch2_FOUND)
    include(FetchContent)
    FetchContent_Declare(Catch2
        GIT_REPOSITORY https://github.com/catchorg/Catch2.git
        GIT_TAG        v3.7.1
        GIT_SHALLOW    TRUE)
    FetchContent_MakeAvailable(Catch2)
    list(APPEND CMAKE_MODULE_PATH "${catch2_SOURCE_DIR}/extras")
endif()
include(Catch)

add_executable(aptnav_tests
    test_airport_index.cpp
    test_airport_locator.cpp
    test_aptdat_parser.cpp
    test_geometry.cpp
    test_hover.cpp
    test_label_layout.cpp
    test_map_geometry.cpp
    test_scenery_packs.cpp
    test_settings.cpp
    test_taxi_router.cpp
    test_text_utils.cpp
    test_xplane_installs.cpp
    # SDK-free plugin code under test
    "${PROJECT_SOURCE_DIR}/plugin/src/Settings.cpp"
    "${PROJECT_SOURCE_DIR}/viewer/src/ViewerPrefs.cpp"
)
# libaptdat/src: white-box tests of internal helpers (LineReader.h, Fields.h)
target_include_directories(aptnav_tests PRIVATE
    "${PROJECT_SOURCE_DIR}/libaptdat/src"
    "${PROJECT_SOURCE_DIR}/plugin/src"
    "${PROJECT_SOURCE_DIR}/viewer/src")
target_link_libraries(aptnav_tests PRIVATE AptNav::aptdat AptNav::aptmap Catch2::Catch2WithMain AptNav::warnings)
target_compile_definitions(aptnav_tests PRIVATE
    APTNAV_TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data")

catch_discover_tests(aptnav_tests)

# Plugin harness (needs the plugin, GLFW from the viewer setup and a display)
if(UNIX AND NOT APPLE AND APTNAV_BUILD_PLUGIN AND APTNAV_BUILD_VIEWER)
    add_subdirectory(xplm_harness)
endif()
