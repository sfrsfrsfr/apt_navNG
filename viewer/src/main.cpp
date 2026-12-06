// aptnav-viewer: desktop airport map viewer (GLFW + OpenGL 3 + Dear ImGui).
//
//   aptnav-viewer [options] [ICAO]
//     --root DIR          X-Plane folder (default: the folder last chosen in the viewer,
//                         else $APTNAV_XPLANE_ROOT, else ~/X-Plane 12)
//     --heading DEG       true heading at the top of the map (default 0 = north up)
//     --mpp M             initial zoom in metres per pixel (default: fit airport)
//     --taxi-network      show the taxi routing network
//     --size WxH          window size (default 1400x900)
//     --screenshot FILE   render once the airport is shown, save FILE (.ppm) and exit
//     --route FROM,TO[,C] plan a taxi route once the airport is shown (runway end or
//                         parking position names, optional aircraft size class A-F)
//     --manual FROM:VIA[:C] plan a manual route once the airport is shown: from a
//                         runway end / parking position along VIA ("E1, N, 08L":
//                         taxiways, then the destination), optional size class
//     --start LAT,LON[,HDG] route start anywhere, with the aircraft's true heading;
//                         FROM "start" in --route / --manual uses it
//     --mouse X,Y         with --screenshot: the mouse rests at window point X,Y
//                         (hover labels); the screenshot waits for the hover delay

#include "ViewerApp.h"
#include "ViewerPrefs.h"

#include <imgui.h>
#include <imgui_impl_glfw.h>
#include <imgui_impl_opengl3.h>

#if defined(__APPLE__)
#define GLFW_INCLUDE_GLCOREARB
#endif
#include <GLFW/glfw3.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace {

struct Args {
    viewer::ViewerOptions view;
    int                   width = 1400;
    int                   height = 900;
    std::string           screenshot;
    float                 mouseX = -1.0f, mouseY = -1.0f; // simulated mouse for screenshots; < 0 = none
};

fs::path defaultRoot()
{
    if (auto remembered = viewer::rememberedXPlaneRoot()) {
        return *remembered; // chosen in the side panel last time
    }
    if (const char *env = std::getenv("APTNAV_XPLANE_ROOT"); env && *env) {
        return env;
    }
#if defined(_WIN32)
    const char *home = std::getenv("USERPROFILE");
#else
    const char *home = std::getenv("HOME");
#endif
    return fs::path(home ? home : ".") / "X-Plane 12";
}

bool parseArgs(int argc, char **argv, Args &args)
{
    args.view.xplaneRoot = defaultRoot();
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        auto value = [&]() -> const char * { return i + 1 < argc ? argv[++i] : nullptr; };
        if (a == "--root") {
            const char *v = value();
            if (!v) return false;
            args.view.xplaneRoot = v;
        } else if (a == "--heading") {
            const char *v = value();
            if (!v) return false;
            args.view.headingUpDeg = std::atof(v);
        } else if (a == "--mpp") {
            const char *v = value();
            if (!v) return false;
            args.view.metresPerPixel = std::atof(v);
        } else if (a == "--taxi-network") {
            args.view.taxiNetwork = true;
        } else if (a == "--size") {
            const char *v = value();
            if (!v || std::sscanf(v, "%dx%d", &args.width, &args.height) != 2) return false;
        } else if (a == "--screenshot") {
            const char *v = value();
            if (!v) return false;
            args.screenshot = v;
            args.view.usePrefs = false; // reproducible: default layers, nothing written
        } else if (a == "--route") {
            const char *v = value();
            if (!v) return false;
            args.view.route = v;
        } else if (a == "--manual") {
            const char *v = value();
            if (!v) return false;
            args.view.manualRoute = v;
        } else if (a == "--start") {
            const char *v = value();
            if (!v) return false;
            args.view.start = v;
        } else if (a == "--mouse") {
            const char *v = value();
            if (!v || std::sscanf(v, "%f,%f", &args.mouseX, &args.mouseY) != 2) return false;
        } else if (a == "-h" || a == "--help" || a.starts_with("--")) {
            return false;
        } else {
            args.view.airport = a;
        }
    }
    return args.width > 0 && args.height > 0;
}

// Reads the back buffer and writes a binary PPM (top row first).
bool saveScreenshot(const std::string &file, int w, int h)
{
    std::vector<unsigned char> pixels(static_cast<std::size_t>(w) * static_cast<std::size_t>(h) * 3);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadBuffer(GL_BACK);
    glReadPixels(0, 0, w, h, GL_RGB, GL_UNSIGNED_BYTE, pixels.data());

    std::ofstream out(file, std::ios::binary);
    if (!out) {
        return false;
    }
    out << "P6\n" << w << " " << h << "\n255\n";
    const auto row = static_cast<std::streamsize>(w) * 3;
    for (int y = h - 1; y >= 0; --y) {
        out.write(reinterpret_cast<const char *>(pixels.data() + static_cast<std::size_t>(y) * static_cast<std::size_t>(row)), row);
    }
    return static_cast<bool>(out);
}

void loadFont(float dpiScale)
{
    ImGuiIO &io = ImGui::GetIO();
    const char *candidates[] = {
        "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
        "/usr/share/fonts/TTF/DejaVuSans.ttf",
        "/usr/share/fonts/dejavu/DejaVuSans.ttf",
        "C:\\Windows\\Fonts\\segoeui.ttf",
        "/System/Library/Fonts/SFNS.ttf",
        "/Library/Fonts/Arial Unicode.ttf",
    };
    bool loaded = false;
    for (const char *path : candidates) {
        std::error_code ec;
        if (fs::exists(path, ec) && io.Fonts->AddFontFromFileTTF(path, 15.0f)) {
            loaded = true;
            break;
        }
    }
    if (!loaded) {
        io.Fonts->AddFontDefault();
    }
    ImGuiStyle &style = ImGui::GetStyle();
    style.FontSizeBase = 15.0f;
    style.FontScaleDpi = dpiScale;
    style.ScaleAllSizes(dpiScale);
}

} // namespace

int main(int argc, char **argv)
{
    Args args;
    if (!parseArgs(argc, argv, args)) {
        std::cerr << "usage: aptnav-viewer [--root DIR] [--heading DEG] [--mpp M] [--taxi-network]\n"
                     "                     [--size WxH] [--route FROM,TO[,CLASS]] [--manual FROM:VIA[:CLASS]]\n"
                     "                     [--start LAT,LON[,HDG]] [--screenshot FILE.ppm [--mouse X,Y]] [ICAO]\n";
        return 2;
    }

    glfwSetErrorCallback([](int code, const char *msg) { std::cerr << "GLFW error " << code << ": " << msg << "\n"; });
    if (!glfwInit()) {
        return 1;
    }

    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GLFW_TRUE);
    glfwWindowHint(GLFW_SAMPLES, 4);
    if (!args.screenshot.empty()) {
        glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
    }

    GLFWwindow *window = glfwCreateWindow(args.width, args.height, "AptNavNG Viewer", nullptr, nullptr);
    if (!window) {
        glfwTerminate();
        return 1;
    }
    glfwMakeContextCurrent(window);
    glfwSwapInterval(1);

    float xscale = 1.0f, yscale = 1.0f;
    glfwGetWindowContentScale(window, &xscale, &yscale);

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGui::GetIO().IniFilename = nullptr; // no imgui.ini next to the binary
    ImGui::StyleColorsDark();
    loadFont(xscale);
    ImGui_ImplGlfw_InitForOpenGL(window, true);
    ImGui_ImplOpenGL3_Init("#version 330 core");

    int exitCode = 0;
    {
        viewer::ViewerApp app(args.view);
        int settledFrames = 0;
        double settledAt = 0.0;

        while (!glfwWindowShouldClose(window)) {
            if (args.screenshot.empty()) {
                glfwWaitEventsTimeout(0.25); // idle-friendly; input wakes us immediately
            } else {
                glfwPollEvents();
            }

            ImGui_ImplOpenGL3_NewFrame();
            ImGui_ImplGlfw_NewFrame();
            if (args.mouseX >= 0.0f && !args.screenshot.empty()) {
                ImGui::GetIO().AddMousePosEvent(args.mouseX, args.mouseY);
            }
            ImGui::NewFrame();
            app.frame();
            ImGui::Render();

            int fbw = 0, fbh = 0;
            glfwGetFramebufferSize(window, &fbw, &fbh);
            glViewport(0, 0, fbw, fbh);
            glClearColor(0.07f, 0.09f, 0.12f, 1.0f);
            glClear(GL_COLOR_BUFFER_BIT);
            ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());

            // With a simulated mouse, also wait past the 1 s hover delay
            if (app.settled() && settledFrames++ == 0) {
                settledAt = glfwGetTime();
            }
            const bool waited = args.mouseX < 0.0f || glfwGetTime() - settledAt >= 1.3;
            if (!args.screenshot.empty() && settledFrames >= 3 && waited) {
                if (!app.error().empty()) {
                    std::cerr << app.error() << "\n";
                    exitCode = 1;
                }
                if (!saveScreenshot(args.screenshot, fbw, fbh)) {
                    std::cerr << "could not write " << args.screenshot << "\n";
                    exitCode = 1;
                }
                break;
            }
            glfwSwapBuffers(window);
        }
    }

    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplGlfw_Shutdown();
    ImGui::DestroyContext();
    glfwDestroyWindow(window);
    glfwTerminate();
    return exitCode;
}
