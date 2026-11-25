cmake_minimum_required(VERSION 3.24)

project(AptNavNG
    VERSION 0.1.0
    DESCRIPTION "Airport ground map plugin for X-Plane 12"
    LANGUAGES C CXX)

# ---------------------------------------------------------------------------
# Options
# ---------------------------------------------------------------------------
option(APTNAV_BUILD_PLUGIN "Build the X-Plane plugin (.xpl)"           ON)
option(APTNAV_BUILD_TOOLS  "Build command line tools (aptdat-dump)"    ON)
option(APTNAV_BUILD_VIEWER "Build the desktop map viewer (GLFW + ImGui)" ON)
option(APTNAV_BUILD_TESTS  "Build unit tests (fetches Catch2)"         ON)

# Name of the plugin folder inside X-Plane/Resources/plugins
set(APTNAV_PLUGIN_NAME "AptNavNG" CACHE STRING "Plugin folder / binary name")

# ---------------------------------------------------------------------------
# Global settings
# ---------------------------------------------------------------------------
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

# Plugins must not leak symbols into X-Plane's process
set(CMAKE_CXX_VISIBILITY_PRESET hidden)
set(CMAKE_C_VISIBILITY_PRESET hidden)
set(CMAKE_VISIBILITY_INLINES_HIDDEN ON)

# Static MSVC runtime so the .xpl has no VC++ redistributable dependency
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

if(APPLE AND NOT CMAKE_OSX_ARCHITECTURES)
    set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "" FORCE)
endif()
if(APPLE AND NOT CMAKE_OSX_DEPLOYMENT_TARGET)
    set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "" FORCE)
endif()

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE RelWithDebInfo CACHE STRING "Build type" FORCE)
endif()

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")
include(CompilerWarnings)

configure_file(cmake/Version.h.in "${CMAKE_CURRENT_BINARY_DIR}/generated/aptnav/Version.h" @ONLY)

# ---------------------------------------------------------------------------
# Subprojects
# ---------------------------------------------------------------------------
add_subdirectory(libaptdat)
add_subdirectory(libaptmap)

if(APTNAV_BUILD_PLUGIN)
    include(XPlaneSDK)
    add_subdirectory(plugin)
endif()

if(APTNAV_BUILD_TOOLS)
    add_subdirectory(tools)
endif()

if(APTNAV_BUILD_VIEWER)
    add_subdirectory(viewer)
endif()

if(APTNAV_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
