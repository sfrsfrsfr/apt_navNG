# xplm-harness: runs the real plugin binary outside X-Plane (Linux only).
# The executable exports stub XPLM functions (ENABLE_EXPORTS) which the
# dlopen'ed .xpl resolves at load time, like it does against X-Plane.
#
#   build/debug/tests/xplm_harness/xplm-harness [--preview FILE.png] \
#       build/debug/AptNavNG/lin_x64/AptNavNG.xpl "$HOME/X-Plane 12" /tmp/aptnav-harness [48.3537 11.7861 80]

set(OpenGL_GL_PREFERENCE LEGACY)
find_package(OpenGL REQUIRED)
if(NOT TARGET glfw)   # system GLFW (imported targets are directory scoped)
    find_package(glfw3 3.3 REQUIRED)
endif()

add_executable(xplm-harness main.cpp)
# Export the stubs: the project default is hidden visibility
set_target_properties(xplm-harness PROPERTIES
    ENABLE_EXPORTS ON
    CXX_VISIBILITY_PRESET default
    VISIBILITY_INLINES_HIDDEN OFF)
target_link_libraries(xplm-harness PRIVATE XPlane::XPLM glfw OpenGL::GL ${CMAKE_DL_LIBS})
add_dependencies(xplm-harness aptnav_plugin)
