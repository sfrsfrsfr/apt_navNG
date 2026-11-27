# Desktop airport map viewer: develop map rendering without starting X-Plane.

include(ThirdParty)
aptnav_add_imgui_glfw_gl3()

add_executable(aptnav-viewer
    src/FolderBrowser.cpp
    src/main.cpp
    src/ViewerApp.cpp
    src/ViewerPrefs.cpp
)
target_link_libraries(aptnav-viewer PRIVATE
    AptNav::aptdat
    AptNav::aptmap
    AptNav::aptmap_imgui
    imgui_glfw_gl3
    AptNav::warnings)

if(WIN32)
    set_target_properties(aptnav-viewer PROPERTIES WIN32_EXECUTABLE FALSE)
endif()
