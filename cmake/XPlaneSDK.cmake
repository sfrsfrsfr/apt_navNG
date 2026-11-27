# Locates (or downloads) the X-Plane SDK and provides two interface targets:
#   XPlane::XPLM       headers, platform/API defines, link library
#   XPlane::XPWidgets  same for XPWidgets
#
# Configure with one of:
#   -DXPLANE_SDK_DIR=/path/to/SDK              extracted SDK (contains CHeaders/)
#   -DXPLANE_SDK_URL=/path/to/XPSDK430.zip     local zip (no network needed)
#   (nothing)                                  downloads the default zip below

set(XPLANE_SDK_DIR "" CACHE PATH "Extracted X-Plane SDK folder (contains CHeaders/)")
set(XPLANE_SDK_URL
    "https://developer.x-plane.com/wp-content/plugins/code-sample-generation/sdk_zip_files/XPSDK430.zip"
    CACHE STRING "URL or local path of the X-Plane SDK zip")
set(XPLANE_SDK_SHA256
    "b9875ab27b593927b4f9b3e0ddfffe7401ee5dce6d86b50aea0da65f70ff7816"
    CACHE STRING "SHA256 of the SDK zip (empty = no check)")

# Highest XPLM API level the plugin may use. 400 = X-Plane 12.0.
# Raising it requires users to run a newer X-Plane 12.
set(XPLANE_XPLM_API 410 CACHE STRING "Highest XPLM API level (e.g. 400, 410, 420, 430)")

if(NOT XPLANE_SDK_DIR)
    include(FetchContent)
    if(XPLANE_SDK_SHA256)
        set(_xpsdk_hash URL_HASH SHA256=${XPLANE_SDK_SHA256})
    endif()
    FetchContent_Declare(xplane_sdk
        URL ${XPLANE_SDK_URL}
        ${_xpsdk_hash}
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
    FetchContent_MakeAvailable(xplane_sdk)   # no CMakeLists in SDK -> populate only
    set(XPLANE_SDK_DIR "${xplane_sdk_SOURCE_DIR}" CACHE PATH "" FORCE)
endif()

if(NOT EXISTS "${XPLANE_SDK_DIR}/CHeaders/XPLM/XPLMPlugin.h")
    message(FATAL_ERROR "X-Plane SDK not found in '${XPLANE_SDK_DIR}' (expected CHeaders/XPLM/XPLMPlugin.h)")
endif()
message(STATUS "X-Plane SDK: ${XPLANE_SDK_DIR} (XPLM API ${XPLANE_XPLM_API})")

# XPLM200 ... XPLM<api>
set(_xplm_defs)
foreach(_lvl 200 210 300 301 302 303 400 410 420 430)
    if(_lvl LESS_EQUAL XPLANE_XPLM_API)
        list(APPEND _xplm_defs XPLM${_lvl}=1)
    endif()
endforeach()

if(WIN32)
    # XPLMDefs.h includes <windows.h>: without NOMINMAX its min/max macros
    # break std::min / std::max in every file that includes an SDK header first
    set(_xp_platform IBM=1 APL=0 LIN=0 NOMINMAX WIN32_LEAN_AND_MEAN)
elseif(APPLE)
    set(_xp_platform IBM=0 APL=1 LIN=0)
else()
    set(_xp_platform IBM=0 APL=0 LIN=1)
endif()

foreach(_lib XPLM XPWidgets)
    add_library(xplane_${_lib} INTERFACE)
    add_library(XPlane::${_lib} ALIAS xplane_${_lib})
    # SYSTEM: don't report warnings from SDK headers
    target_include_directories(xplane_${_lib} SYSTEM INTERFACE
        "${XPLANE_SDK_DIR}/CHeaders/XPLM"
        "${XPLANE_SDK_DIR}/CHeaders/Widgets")
    target_compile_definitions(xplane_${_lib} INTERFACE ${_xplm_defs} ${_xp_platform})

    if(WIN32)
        target_link_libraries(xplane_${_lib} INTERFACE "${XPLANE_SDK_DIR}/Libraries/Win/${_lib}_64.lib")
    elseif(APPLE)
        target_link_libraries(xplane_${_lib} INTERFACE "${XPLANE_SDK_DIR}/Libraries/Mac/${_lib}.framework")
    endif()
    # Linux: symbols are resolved by X-Plane at load time, nothing to link.
endforeach()

target_link_libraries(xplane_XPWidgets INTERFACE xplane_XPLM)
