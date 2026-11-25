# Third-party dependencies, pinned by version and SHA256.
#   earcut.hpp (ISC)   polygon triangulation       -> target earcut
#   Dear ImGui (MIT)   UI + map drawing            -> target imgui
#   GLFW (zlib)        viewer window (system first) -> target glfw

include(FetchContent)

# Linux: link classic libGL.so.1 (not GLVND's libOpenGL.so.0); that is what
# X-Plane plugins conventionally use and it always resolves to X-Plane's context.
set(OpenGL_GL_PREFERENCE LEGACY)

function(aptnav_add_earcut)
    if(TARGET earcut)
        return()
    endif()
    FetchContent_Declare(earcut
        URL https://github.com/mapbox/earcut.hpp/archive/refs/tags/v2.2.4.tar.gz
        URL_HASH SHA256=fcfa6a47a52d4c94dc960bdb747f17e077609235517b0bb5ce8097d6b747695a
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE
        SOURCE_SUBDIR do-not-add)          # header only; skip its CMakeLists (tests, benchmarks)
    FetchContent_MakeAvailable(earcut)
    add_library(earcut INTERFACE)
    target_include_directories(earcut SYSTEM INTERFACE "${earcut_SOURCE_DIR}/include")
endfunction()

function(aptnav_add_imgui)
    if(TARGET imgui)
        return()
    endif()
    FetchContent_Declare(imgui
        URL https://github.com/ocornut/imgui/archive/refs/tags/v1.92.5.tar.gz
        URL_HASH SHA256=0eb50fe9aeba1a51f96b5843c7f630a32ed2e9362d693c61b87e4fa870cf826d
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
    FetchContent_MakeAvailable(imgui)      # no CMakeLists in imgui -> populate only
    set(IMGUI_DIR "${imgui_SOURCE_DIR}" PARENT_SCOPE)

    add_library(imgui STATIC
        "${imgui_SOURCE_DIR}/imgui.cpp"
        "${imgui_SOURCE_DIR}/imgui_draw.cpp"
        "${imgui_SOURCE_DIR}/imgui_tables.cpp"
        "${imgui_SOURCE_DIR}/imgui_widgets.cpp")
    target_include_directories(imgui SYSTEM PUBLIC
        "${imgui_SOURCE_DIR}"
        "${PROJECT_SOURCE_DIR}/cmake/imgui")   # imconfig_aptnav.h
    # 32-bit draw indices: airport meshes can exceed 64K vertices
    target_compile_definitions(imgui PUBLIC IMGUI_USER_CONFIG="imconfig_aptnav.h")
    target_compile_features(imgui PUBLIC cxx_std_20)
endfunction()

# OpenGL2 backend for the X-Plane plugin: only its texture upload is used
# (drawing goes through X-Plane's GL state, see plugin/src/ImGuiXpWindow.cpp).
function(aptnav_add_imgui_opengl2)
    if(TARGET imgui_opengl2)
        return()
    endif()
    aptnav_add_imgui()
    find_package(OpenGL REQUIRED)
    get_target_property(_imgui_src imgui SOURCES)
    list(GET _imgui_src 0 _first)
    get_filename_component(_imgui_dir "${_first}" DIRECTORY)
    add_library(imgui_opengl2 STATIC "${_imgui_dir}/backends/imgui_impl_opengl2.cpp")
    target_include_directories(imgui_opengl2 SYSTEM PUBLIC "${_imgui_dir}/backends")
    target_link_libraries(imgui_opengl2 PUBLIC imgui OpenGL::GL)
endfunction()

# Backends for the desktop viewer (GLFW + OpenGL 3)
function(aptnav_add_imgui_glfw_gl3)
    if(TARGET imgui_glfw_gl3)
        return()
    endif()
    aptnav_add_imgui()
    find_package(OpenGL REQUIRED)

    find_package(glfw3 3.3 QUIET)
    if(NOT glfw3_FOUND)
        set(GLFW_BUILD_DOCS OFF CACHE BOOL "" FORCE)
        set(GLFW_BUILD_TESTS OFF CACHE BOOL "" FORCE)
        set(GLFW_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
        set(GLFW_INSTALL OFF CACHE BOOL "" FORCE)
        FetchContent_Declare(glfw
            URL https://github.com/glfw/glfw/releases/download/3.4/glfw-3.4.zip
            URL_HASH SHA256=b5ec004b2712fd08e8861dc271428f048775200a2df719ccf575143ba749a3e9
            DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
        FetchContent_MakeAvailable(glfw)
        message(STATUS "GLFW: building 3.4 from source")
    else()
        message(STATUS "GLFW: system ${glfw3_VERSION}")
    endif()

    get_target_property(_imgui_src imgui SOURCES)
    list(GET _imgui_src 0 _first)
    get_filename_component(_imgui_dir "${_first}" DIRECTORY)

    add_library(imgui_glfw_gl3 STATIC
        "${_imgui_dir}/backends/imgui_impl_glfw.cpp"
        "${_imgui_dir}/backends/imgui_impl_opengl3.cpp")
    target_include_directories(imgui_glfw_gl3 SYSTEM PUBLIC "${_imgui_dir}/backends")
    target_link_libraries(imgui_glfw_gl3 PUBLIC imgui glfw OpenGL::GL)
endfunction()
