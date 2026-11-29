# X-Plane plugin: airport map overlay window, settings window, commands.

set(APTNAV_PLUGIN_SIG "aptnavng.plugin" CACHE STRING "Unique X-Plane plugin signature")

include(ThirdParty)
aptnav_add_imgui_opengl2()

add_library(aptnav_plugin MODULE
    src/Command.cpp
    src/ImGuiXpWindow.cpp
    src/Log.cpp
    src/MapWindow.cpp
    src/Plugin.cpp
    src/PluginMain.cpp
    src/Settings.cpp
    src/SettingsWindow.cpp
    src/TaxiRouteWindow.cpp
    src/Traffic.cpp
)

target_include_directories(aptnav_plugin PRIVATE src)
target_compile_definitions(aptnav_plugin PRIVATE
    APTNAV_PLUGIN_NAME="${APTNAV_PLUGIN_NAME}"
    APTNAV_PLUGIN_SIG="${APTNAV_PLUGIN_SIG}")

target_link_libraries(aptnav_plugin PRIVATE
    AptNav::aptdat
    AptNav::aptmap
    AptNav::aptmap_imgui
    imgui_opengl2
    XPlane::XPLM
    XPlane::XPWidgets
    AptNav::warnings)

# X-Plane fat plugin layout: <name>/{lin,win,mac}_x64/<name>.xpl
if(WIN32)
    set(_xpl_platform win_x64)
elseif(APPLE)
    set(_xpl_platform mac_x64)
else()
    set(_xpl_platform lin_x64)
endif()

set(_xpl_out "${PROJECT_BINARY_DIR}/${APTNAV_PLUGIN_NAME}/${_xpl_platform}")
set_target_properties(aptnav_plugin PROPERTIES
    OUTPUT_NAME "${APTNAV_PLUGIN_NAME}"
    PREFIX ""
    SUFFIX ".xpl"
    LIBRARY_OUTPUT_DIRECTORY "${_xpl_out}"
    RUNTIME_OUTPUT_DIRECTORY "${_xpl_out}")
foreach(_cfg Debug Release RelWithDebInfo MinSizeRel)
    string(TOUPPER ${_cfg} _CFG)
    set_target_properties(aptnav_plugin PROPERTIES
        LIBRARY_OUTPUT_DIRECTORY_${_CFG} "${_xpl_out}"
        RUNTIME_OUTPUT_DIRECTORY_${_CFG} "${_xpl_out}")
endforeach()

if(UNIX AND NOT APPLE)
    # Don't depend on the user's libstdc++ version; keep X-Plane's symbols out.
    target_link_options(aptnav_plugin PRIVATE
        -static-libstdc++ -static-libgcc -Wl,--exclude-libs,ALL)
endif()

# cmake --install <build> --prefix "<X-Plane>/Resources/plugins"
install(TARGETS aptnav_plugin
    LIBRARY DESTINATION "${APTNAV_PLUGIN_NAME}/${_xpl_platform}"
    RUNTIME DESTINATION "${APTNAV_PLUGIN_NAME}/${_xpl_platform}")
