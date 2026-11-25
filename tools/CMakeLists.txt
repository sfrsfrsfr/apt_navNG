# Command line tools for working on libaptdat without starting X-Plane.

add_executable(aptdat-dump aptdat_dump/main.cpp)
target_link_libraries(aptdat-dump PRIVATE AptNav::aptdat AptNav::warnings)

# Map drawing benchmark (needs the ImGui map renderer: viewer or plugin enabled)
if(TARGET aptmap_imgui)
    add_executable(map-bench map_bench/main.cpp)
    target_link_libraries(map-bench PRIVATE AptNav::aptdat AptNav::aptmap AptNav::aptmap_imgui AptNav::warnings)
endif()
