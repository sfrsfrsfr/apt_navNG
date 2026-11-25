# Command line tools for working on libaptdat without starting X-Plane.

add_executable(aptdat-dump aptdat_dump/main.cpp)
target_link_libraries(aptdat-dump PRIVATE AptNav::aptdat AptNav::warnings)

# TODO: desktop map viewer (GLFW + Dear ImGui) sharing the plugin's renderer.
