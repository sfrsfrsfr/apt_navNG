// xplm-harness: loads the real AptNavNG .xpl outside X-Plane, provides the
// XPLM functions it imports (on top of a real OpenGL compatibility context)
// and runs a scripted session, saving screenshots. Linux only.
//
//   xplm-harness [--preview FILE.png] <plugin.xpl> <X-Plane root> <work dir> [<lat> <lon> <heading>]
//
// Test mode (default) checks: start/enable, background indexing, airport
// detection, map rendering, snap commands, settings window (height fits
// the content as sections open and close), auto-close
// when airborne out of range, auto show after landing, traffic and parking hover labels,
// taxi route window (parking list, selection marked on the map),
// settings saved on stop.
//
// --preview FILE.png: only opens the settings window (default settings) and
// saves it as a PNG, then exits.
//
// The aircraft position defaults to EDDM (48.3537 11.7861, heading 80).

#include <XPLMDataAccess.h>
#include <XPLMDisplay.h>
#include <XPLMGraphics.h>
#include <XPLMMenus.h>
#include <XPLMPlugin.h>
#include <XPLMProcessing.h>
#include <XPLMUtilities.h>

#include <GLFW/glfw3.h>
#include <dlfcn.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <memory>
#include <string>
#include <thread>
#include <vector>

namespace fs = std::filesystem;

namespace {

constexpr int kTaxiRunwayRowY = 181;  // window-local y of runway 08L in the list (checked by screenshot)
constexpr int kTaxiParkingRowY = 281; // parking 581, first of the GA group
constexpr int kTaxiManualY = 125;     // manual route entry field
constexpr int kTaxiPlanButtonY = 102; // "Plan route" button; "Clear route" next to it at x 124
constexpr int kTaxiClearRouteX = 124;
constexpr int kScreenW = 1600, kScreenH = 1000;

std::string g_root, g_work;
const auto g_t0 = std::chrono::steady_clock::now();
std::vector<std::string> g_log;

struct Window {
    XPLMCreateWindow_t p{};
    int  l = 0, t = 0, r = 0, b = 0;
    bool visible = false;
};
std::vector<std::unique_ptr<Window>> g_windows;
void *g_keyFocus = nullptr;
Window g_simUiWindow; // stands for X-Plane's own UI holding the keyboard focus

struct Loop {
    XPLMCreateFlightLoop_t p{};
    double next = -1; // < 0: not scheduled
    int    counter = 0;
};
std::vector<std::unique_ptr<Loop>> g_loops;

struct Cmd {
    std::string name;
    struct H {
        XPLMCommandCallback_f cb;
        int before;
        void *ref;
    };
    std::vector<H> handlers;
};
std::map<std::string, std::unique_ptr<Cmd>> g_cmds;

struct DataRef {
    double              value = 0;
    std::vector<double> array; // array datarefs (int[] / float[])
};
std::map<std::string, std::unique_ptr<DataRef>> g_refs;

// Array reads like X-Plane: out == nullptr returns the array size; otherwise
// copies up to `max` values from `offset` and returns how many were copied.
template <typename T>
int getArray(XPLMDataRef r, T *out, int offset, int max)
{
    const auto &a = static_cast<DataRef *>(r)->array;
    if (!out) {
        return static_cast<int>(a.size());
    }
    int n = 0;
    for (int i = offset; i < static_cast<int>(a.size()) && n < max; ++i, ++n) {
        out[n] = static_cast<T>(a[static_cast<std::size_t>(i)]);
    }
    return n;
}

struct MenuItem {
    std::string name;
    std::string command;
    bool        checked = false;
};
std::vector<std::string> g_pluginsMenuEntries; // items added to the Plugins menu itself
std::vector<MenuItem>    g_menuItems;          // items of the plugin's submenu

double now()
{
    return std::chrono::duration<double>(std::chrono::steady_clock::now() - g_t0).count();
}

DataRef &ref(const std::string &name)
{
    auto &p = g_refs[name];
    if (!p) {
        p = std::make_unique<DataRef>();
    }
    return *p;
}

} // namespace

// ---------------------------------------------------------------------------
// XPLM stubs (exported from this executable, resolved by the .xpl)
// ---------------------------------------------------------------------------
extern "C" {

XPLM_API void XPLMDebugString(const char *s)
{
    std::string line(s);
    if (!line.empty() && line.back() == '\n') {
        line.pop_back();
    }
    std::printf("  [log] %s\n", line.c_str());
    g_log.push_back(line);
}
XPLM_API void XPLMEnableFeature(const char *, int) {}
XPLM_API void XPLMGetSystemPath(char *out) { std::snprintf(out, 512, "%s/", g_root.c_str()); }
XPLM_API void XPLMGetPrefsPath(char *out) { std::snprintf(out, 512, "%s/Set X-Plane.prf", g_work.c_str()); }
XPLM_API float XPLMGetElapsedTime(void) { return static_cast<float>(now()); }

XPLM_API XPLMDataRef XPLMFindDataRef(const char *name) { return &ref(name); }
XPLM_API double XPLMGetDatad(XPLMDataRef r) { return static_cast<DataRef *>(r)->value; }
XPLM_API float XPLMGetDataf(XPLMDataRef r) { return static_cast<float>(static_cast<DataRef *>(r)->value); }
XPLM_API int XPLMGetDatai(XPLMDataRef r) { return static_cast<int>(static_cast<DataRef *>(r)->value); }

XPLM_API int XPLMGetDatavi(XPLMDataRef r, int *out, int offset, int max) { return getArray(r, out, offset, max); }
XPLM_API int XPLMGetDatavf(XPLMDataRef r, float *out, int offset, int max) { return getArray(r, out, offset, max); }
XPLM_API int XPLMGetDatab(XPLMDataRef r, void *out, int offset, int max)
{
    return getArray(r, static_cast<char *>(out), offset, max);
}

XPLM_API XPLMCommandRef XPLMCreateCommand(const char *name, const char *)
{
    auto &c = g_cmds[name];
    if (!c) {
        c = std::make_unique<Cmd>();
        c->name = name;
    }
    return c.get();
}
XPLM_API void XPLMRegisterCommandHandler(XPLMCommandRef c, XPLMCommandCallback_f cb, int before, void *ref)
{
    static_cast<Cmd *>(c)->handlers.push_back({cb, before, ref});
}
XPLM_API void XPLMUnregisterCommandHandler(XPLMCommandRef c, XPLMCommandCallback_f cb, int before, void *ref)
{
    auto &h = static_cast<Cmd *>(c)->handlers;
    std::erase_if(h, [&](const Cmd::H &x) { return x.cb == cb && x.before == before && x.ref == ref; });
}

XPLM_API XPLMMenuID XPLMFindPluginsMenu(void) { return reinterpret_cast<XPLMMenuID>(1); }
XPLM_API int XPLMAppendMenuItem(XPLMMenuID menu, const char *name, void *, int)
{
    if (menu == XPLMFindPluginsMenu()) {
        g_pluginsMenuEntries.push_back(name);
        return static_cast<int>(g_pluginsMenuEntries.size()) - 1;
    }
    return -1;
}
XPLM_API int XPLMAppendMenuItemWithCommand(XPLMMenuID, const char *name, XPLMCommandRef cmd)
{
    g_menuItems.push_back({name, static_cast<Cmd *>(cmd)->name, false});
    return static_cast<int>(g_menuItems.size()) - 1;
}
XPLM_API XPLMMenuID XPLMCreateMenu(const char *, XPLMMenuID, int, XPLMMenuHandler_f, void *)
{
    return reinterpret_cast<XPLMMenuID>(2);
}
XPLM_API void XPLMCheckMenuItem(XPLMMenuID, int item, XPLMMenuCheck check)
{
    if (item >= 0 && item < static_cast<int>(g_menuItems.size())) {
        g_menuItems[static_cast<std::size_t>(item)].checked = check == xplm_Menu_Checked;
    }
}
XPLM_API void XPLMDestroyMenu(XPLMMenuID) {}
XPLM_API void XPLMRemoveMenuItem(XPLMMenuID, int) {}

XPLM_API XPLMFlightLoopID XPLMCreateFlightLoop(XPLMCreateFlightLoop_t *p)
{
    auto l = std::make_unique<Loop>();
    l->p = *p;
    g_loops.push_back(std::move(l));
    return g_loops.back().get();
}
XPLM_API void XPLMDestroyFlightLoop(XPLMFlightLoopID id)
{
    std::erase_if(g_loops, [&](const auto &l) { return l.get() == id; });
}
XPLM_API void XPLMScheduleFlightLoop(XPLMFlightLoopID id, float interval, int)
{
    auto *l = static_cast<Loop *>(id);
    l->next = interval == 0.0f ? -1.0 : now() + (interval > 0 ? interval : 0.0);
}

XPLM_API XPLMWindowID XPLMCreateWindowEx(XPLMCreateWindow_t *p)
{
    auto w = std::make_unique<Window>();
    w->p = *p;
    w->l = p->left;
    w->t = p->top;
    w->r = p->right;
    w->b = p->bottom;
    w->visible = p->visible != 0;
    g_windows.push_back(std::move(w));
    return g_windows.back().get();
}
XPLM_API void XPLMDestroyWindow(XPLMWindowID id)
{
    std::erase_if(g_windows, [&](const auto &w) { return w.get() == id; });
}
XPLM_API void XPLMGetWindowGeometry(XPLMWindowID id, int *l, int *t, int *r, int *b)
{
    auto *w = static_cast<Window *>(id);
    if (l) *l = w->l;
    if (t) *t = w->t;
    if (r) *r = w->r;
    if (b) *b = w->b;
}
XPLM_API void XPLMSetWindowGeometry(XPLMWindowID id, int l, int t, int r, int b)
{
    auto *w = static_cast<Window *>(id);
    w->l = l;
    w->t = t;
    w->r = r;
    w->b = b;
}
XPLM_API int XPLMGetWindowIsVisible(XPLMWindowID id) { return static_cast<Window *>(id)->visible ? 1 : 0; }
XPLM_API void XPLMSetWindowIsVisible(XPLMWindowID id, int v) { static_cast<Window *>(id)->visible = v != 0; }
XPLM_API void XPLMBringWindowToFront(XPLMWindowID) {}
XPLM_API void XPLMSetWindowPositioningMode(XPLMWindowID, XPLMWindowPositioningMode, int) {}
XPLM_API void XPLMSetWindowResizingLimits(XPLMWindowID, int, int, int, int) {}
XPLM_API void XPLMSetWindowTitle(XPLMWindowID, const char *) {}
XPLM_API void XPLMTakeKeyboardFocus(XPLMWindowID id) { g_keyFocus = id; }
XPLM_API int XPLMHasKeyboardFocus(XPLMWindowID id) { return g_keyFocus == id ? 1 : 0; }
XPLM_API void XPLMGetScreenBoundsGlobal(int *l, int *t, int *r, int *b)
{
    *l = 0;
    *t = kScreenH;
    *r = kScreenW;
    *b = 0;
}
int g_mouseX = -10000, g_mouseY = -10000; // global boxels
XPLM_API void XPLMGetMouseLocationGlobal(int *x, int *y)
{
    *x = g_mouseX;
    *y = g_mouseY;
}

XPLM_API void XPLMSetGraphicsState(int fog, int tex, int light, int alphaTest, int blend, int depthTest, int depthWrite)
{
    (fog ? glEnable : glDisable)(GL_FOG);
    (tex ? glEnable : glDisable)(GL_TEXTURE_2D);
    (light ? glEnable : glDisable)(GL_LIGHTING);
    (alphaTest ? glEnable : glDisable)(GL_ALPHA_TEST);
    (blend ? glEnable : glDisable)(GL_BLEND);
    (depthTest ? glEnable : glDisable)(GL_DEPTH_TEST);
    glDepthMask(depthWrite ? GL_TRUE : GL_FALSE);
}
XPLM_API void XPLMBindTexture2d(int tex, int) { glBindTexture(GL_TEXTURE_2D, static_cast<GLuint>(tex)); }

} // extern "C"

// ---------------------------------------------------------------------------
// Harness driver
// ---------------------------------------------------------------------------
namespace {

void runLoops()
{
    const double t = now();
    for (std::size_t i = 0; i < g_loops.size(); ++i) {
        Loop &l = *g_loops[i];
        if (l.next >= 0 && t >= l.next) {
            const float r = l.p.callbackFunc(0.05f, 0.05f, ++l.counter, l.p.refcon);
            l.next = r == 0.0f ? -1.0 : t + (r > 0 ? r : 0.0);
        }
    }
}

void command(const std::string &name, XPLMCommandPhase phase)
{
    auto it = g_cmds.find(name);
    if (it == g_cmds.end()) {
        std::printf("  !! unknown command %s\n", name.c_str());
        return;
    }
    for (const auto &h : it->second->handlers) {
        h.cb(it->second.get(), phase, h.ref);
    }
}

void press(const std::string &name)
{
    command(name, xplm_CommandBegin);
    command(name, xplm_CommandEnd);
}

// Renders all visible windows like X-Plane: ortho projection in boxels (= pixels here).
void drawFrame(GLFWwindow *win)
{
    int fbw, fbh;
    glfwGetFramebufferSize(win, &fbw, &fbh);
    glViewport(0, 0, fbw, fbh);
    glDisable(GL_SCISSOR_TEST);
    glClearColor(0.45f, 0.62f, 0.85f, 1.0f); // "sky" so window opacity is visible
    glClear(GL_COLOR_BUFFER_BIT);
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    glOrtho(0, kScreenW, 0, kScreenH, -1, 1);
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
    // X-Plane leaves back-face culling on when it calls plugin draw callbacks;
    // plugins must not depend on triangle winding.
    glEnable(GL_CULL_FACE);
    glCullFace(GL_BACK);
    for (std::size_t i = 0; i < g_windows.size(); ++i) {
        Window &w = *g_windows[i];
        if (w.visible && w.p.drawWindowFunc) {
            w.p.drawWindowFunc(&w, w.p.refcon);
        }
    }
}

// Back buffer as RGB rows, bottom row first
std::vector<unsigned char> readPixels(GLFWwindow *win, int &w, int &h)
{
    glfwGetFramebufferSize(win, &w, &h);
    std::vector<unsigned char> px(static_cast<std::size_t>(w) * static_cast<std::size_t>(h) * 3);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadBuffer(GL_BACK);
    glReadPixels(0, 0, w, h, GL_RGB, GL_UNSIGNED_BYTE, px.data());
    return px;
}

std::size_t differingPixels(const std::vector<unsigned char> &a, const std::vector<unsigned char> &b)
{
    std::size_t n = 0;
    for (std::size_t i = 0; i + 2 < a.size() && i + 2 < b.size(); i += 3) {
        n += (a[i] != b[i] || a[i + 1] != b[i + 1] || a[i + 2] != b[i + 2]) ? 1 : 0;
    }
    return n;
}

// Minimal PNG writer: 8-bit RGB, zlib "stored" (uncompressed) blocks, so no
// compression library is needed. `rgb` is top row first.
bool writePng(const std::string &file, int w, int h, const std::vector<unsigned char> &rgb)
{
    static std::uint32_t crcTable[256];
    static bool tableReady = false;
    if (!tableReady) {
        for (std::uint32_t n = 0; n < 256; ++n) {
            std::uint32_t c = n;
            for (int k = 0; k < 8; ++k) {
                c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
            }
            crcTable[n] = c;
        }
        tableReady = true;
    }
    auto be32 = [](std::vector<unsigned char> &v, std::uint32_t x) {
        for (int s = 24; s >= 0; s -= 8) {
            v.push_back(static_cast<unsigned char>(x >> s));
        }
    };
    std::ofstream out(file, std::ios::binary);
    if (!out) {
        return false;
    }
    auto chunk = [&](const char *type, const std::vector<unsigned char> &data) {
        std::vector<unsigned char> buf;
        be32(buf, static_cast<std::uint32_t>(data.size()));
        buf.insert(buf.end(), type, type + 4);
        buf.insert(buf.end(), data.begin(), data.end());
        std::uint32_t crc = 0xFFFFFFFFu;
        for (std::size_t i = 4; i < buf.size(); ++i) {
            crc = crcTable[(crc ^ buf[i]) & 0xFF] ^ (crc >> 8);
        }
        be32(buf, crc ^ 0xFFFFFFFFu);
        out.write(reinterpret_cast<const char *>(buf.data()), static_cast<std::streamsize>(buf.size()));
    };

    out.write("\x89PNG\r\n\x1a\n", 8);
    std::vector<unsigned char> ihdr;
    be32(ihdr, static_cast<std::uint32_t>(w));
    be32(ihdr, static_cast<std::uint32_t>(h));
    ihdr.insert(ihdr.end(), {8, 2, 0, 0, 0}); // 8 bit, RGB, deflate, no filter, no interlace
    chunk("IHDR", ihdr);

    // Raw scanlines with filter byte 0
    std::vector<unsigned char> raw;
    const auto row = static_cast<std::size_t>(w) * 3;
    raw.reserve((row + 1) * static_cast<std::size_t>(h));
    for (int y = 0; y < h; ++y) {
        raw.push_back(0);
        const auto *p = rgb.data() + static_cast<std::size_t>(y) * row;
        raw.insert(raw.end(), p, p + row);
    }
    // zlib stream of stored blocks + Adler-32
    std::vector<unsigned char> z{0x78, 0x01};
    for (std::size_t pos = 0; pos < raw.size() || raw.empty();) {
        const std::size_t n = std::min<std::size_t>(65535, raw.size() - pos);
        const bool last = pos + n == raw.size();
        z.push_back(last ? 1 : 0);
        z.push_back(static_cast<unsigned char>(n & 0xFF));
        z.push_back(static_cast<unsigned char>(n >> 8));
        z.push_back(static_cast<unsigned char>(~n & 0xFF));
        z.push_back(static_cast<unsigned char>((~n >> 8) & 0xFF));
        z.insert(z.end(), raw.begin() + static_cast<std::ptrdiff_t>(pos),
                 raw.begin() + static_cast<std::ptrdiff_t>(pos + n));
        pos += n;
        if (last) {
            break;
        }
    }
    std::uint32_t a = 1, b = 0;
    for (unsigned char c : raw) {
        a = (a + c) % 65521;
        b = (b + a) % 65521;
    }
    be32(z, (b << 16) | a);
    chunk("IDAT", z);
    chunk("IEND", {});
    return static_cast<bool>(out);
}

// Saves the given X-Plane window (global boxel geometry = harness pixels) as PNG.
bool saveWindowPng(GLFWwindow *win, const Window &w, const std::string &file)
{
    int fw, fh;
    const auto px = readPixels(win, fw, fh); // bottom row first
    const int x0 = std::max(0, w.l), x1 = std::min(fw, w.r);
    const int y0 = std::max(0, w.b), y1 = std::min(fh, w.t);
    if (x1 <= x0 || y1 <= y0) {
        return false;
    }
    const int cw = x1 - x0, ch = y1 - y0;
    std::vector<unsigned char> out(static_cast<std::size_t>(cw) * static_cast<std::size_t>(ch) * 3);
    for (int y = 0; y < ch; ++y) {
        const int srcRow = y1 - 1 - y; // top row of the window first
        std::memcpy(out.data() + static_cast<std::size_t>(y) * static_cast<std::size_t>(cw) * 3,
                    px.data() + (static_cast<std::size_t>(srcRow) * static_cast<std::size_t>(fw) + static_cast<std::size_t>(x0)) * 3,
                    static_cast<std::size_t>(cw) * 3);
    }
    return writePng(file, cw, ch, out);
}

// Left click at a window-local point (x right, y down from the top-left
// corner): hover frame, mouse down, frame, mouse up, frame; then the mouse leaves.
void clickWindow(GLFWwindow *win, Window &w, int x, int y)
{
    g_mouseX = w.l + x;
    g_mouseY = w.t - y;
    drawFrame(win);
    w.p.handleMouseClickFunc(&w, g_mouseX, g_mouseY, xplm_MouseDown, w.p.refcon);
    drawFrame(win);
    w.p.handleMouseClickFunc(&w, g_mouseX, g_mouseY, xplm_MouseUp, w.p.refcon);
    drawFrame(win);
    g_mouseX = g_mouseY = -10000;
    drawFrame(win);
}

// Types `text` (character keys, one frame each). Like X-Plane, the keys go
// to the window with keyboard focus only (none: to the sim, i.e. lost).
// Returns false if any key went nowhere.
bool typeText(GLFWwindow *win, const std::string &text)
{
    bool all = true;
    for (const char c : text) {
        auto *w = static_cast<Window *>(g_keyFocus);
        if (w && w != &g_simUiWindow) {
            w->p.handleKeyFunc(w, c, xplm_DownFlag, 0, w->p.refcon, 0);
            w->p.handleKeyFunc(w, c, xplm_UpFlag, 0, w->p.refcon, 0);
        } else {
            all = false;
        }
        drawFrame(win);
    }
    return all;
}

// X-Plane's own UI (e.g. the flight configuration used to relocate) takes the
// keyboard focus: the window that had it is told it is losing it.
void simUiTakesFocus()
{
    auto *w = static_cast<Window *>(g_keyFocus);
    if (w && w != &g_simUiWindow) {
        w->p.handleKeyFunc(w, 0, 0, 0, w->p.refcon, 1);
    }
    g_keyFocus = &g_simUiWindow;
}

bool screenshot(GLFWwindow *win, const std::string &file)
{
    int w, h;
    const auto px = readPixels(win, w, h);
    std::ofstream out(file, std::ios::binary);
    out << "P6\n" << w << " " << h << "\n255\n";
    for (int y = h - 1; y >= 0; --y) {
        out.write(reinterpret_cast<const char *>(px.data()) + static_cast<std::ptrdiff_t>(y) * w * 3, w * 3);
    }
    std::printf("  screenshot %s\n", file.c_str());
    return static_cast<bool>(out);
}

const Window *mapWindow()
{
    return g_windows.empty() ? nullptr : g_windows[0].get(); // created first
}

int failures = 0;
void expect(bool ok, const std::string &what)
{
    std::printf("%s %s\n", ok ? "PASS" : "FAIL", what.c_str());
    failures += ok ? 0 : 1;
}

} // namespace

int main(int argc, char **argv)
{
    std::string preview;
    std::vector<std::string> pos;
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--preview") == 0 && i + 1 < argc) {
            preview = argv[++i];
        } else {
            pos.emplace_back(argv[i]);
        }
    }
    if (pos.size() != 3 && pos.size() != 6) {
        std::fprintf(stderr,
                     "usage: %s [--preview FILE.png] <plugin.xpl> <X-Plane root> <work dir> [<lat> <lon> <heading>]\n",
                     argv[0]);
        return 2;
    }
    const std::string pluginPath = pos[0];
    g_root = pos[1];
    g_work = pos[2];
    fs::create_directories(g_work);
    fs::remove(fs::path(g_work) / "AptNavNG.ini"); // always start from default settings
    ref("sim/flightmodel/position/latitude").value = pos.size() == 6 ? std::atof(pos[3].c_str()) : 48.3537;
    ref("sim/flightmodel/position/longitude").value = pos.size() == 6 ? std::atof(pos[4].c_str()) : 11.7861;
    ref("sim/flightmodel/position/true_psi").value = pos.size() == 6 ? std::atof(pos[5].c_str()) : 80.0;
    ref("sim/flightmodel/failures/onground_any").value = 1;

    if (!glfwInit()) {
        return 1;
    }
    glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE); // default hints: compatibility profile
    GLFWwindow *win = glfwCreateWindow(kScreenW, kScreenH, "xplm-harness", nullptr, nullptr);
    if (!win) {
        return 1;
    }
    glfwMakeContextCurrent(win);

    void *lib = dlopen(pluginPath.c_str(), RTLD_NOW | RTLD_LOCAL);
    if (!lib) {
        std::fprintf(stderr, "dlopen: %s\n", dlerror());
        return 1;
    }
    using StartFn = int (*)(char *, char *, char *);
    using VoidFn = void (*)();
    using EnableFn = int (*)();
    auto start = reinterpret_cast<StartFn>(dlsym(lib, "XPluginStart"));
    auto stop = reinterpret_cast<VoidFn>(dlsym(lib, "XPluginStop"));
    auto enable = reinterpret_cast<EnableFn>(dlsym(lib, "XPluginEnable"));
    auto disable = reinterpret_cast<VoidFn>(dlsym(lib, "XPluginDisable"));
    using MessageFn = void (*)(XPLMPluginID, int, void *);
    auto receiveMessage = reinterpret_cast<MessageFn>(dlsym(lib, "XPluginReceiveMessage"));

    char name[256] = {}, sig[256] = {}, desc[256] = {};
    const int started = start(name, sig, desc);
    expect(started == 1, std::string("XPluginStart (") + name + ", " + sig + ")");
    expect(enable() == 1, "XPluginEnable");

    if (!preview.empty()) {
        // Preview mode: settings window only, with default settings
        bool ok = g_windows.size() == 3;
        if (ok) {
            press("aptnavng/settings");
            drawFrame(win);
            drawFrame(win); // the font texture is uploaded during the first frame
            ok = g_windows[1]->visible && saveWindowPng(win, *g_windows[1], preview);
        }
        std::printf("%s %s\n", ok ? "preview written:" : "preview FAILED:", preview.c_str());
        disable();
        stop();
        dlclose(lib);
        glfwDestroyWindow(win);
        glfwTerminate();
        return ok ? 0 : 1;
    }

    expect(g_windows.size() == 3, "three windows created (map, settings, taxi route)");
    expect(g_cmds.size() == 13, "13 commands created (" + std::to_string(g_cmds.size()) + ")");
    expect(g_pluginsMenuEntries.size() == 1 && g_pluginsMenuEntries[0] == "AptNavNG",
           "Plugins menu entry 'AptNavNG'");
    expect(g_menuItems.size() == 4 && g_menuItems[0].name == "Show airport map" &&
               g_menuItems[0].command == "aptnavng/toggle_map" && g_menuItems[1].name == "Enlarged map" &&
               g_menuItems[1].command == "aptnavng/toggle_size" && g_menuItems[2].name == "Taxi Route" &&
               g_menuItems[2].command == "aptnavng/taxi_route" && g_menuItems[3].name == "Settings..." &&
               g_menuItems[3].command == "aptnavng/settings",
           "submenu: 'Show airport map', 'Enlarged map', 'Taxi Route', 'Settings...' with their commands");
    expect(g_menuItems.size() == 4 && !g_menuItems[0].checked && !g_menuItems[1].checked && !g_menuItems[2].checked &&
               !g_menuItems[3].checked,
           "all unchecked at start");

    // Wait for indexing + airport detection
    auto loaded = [] {
        for (const auto &l : g_log) {
            if (l.find("airport ") != std::string::npos && l.find(" loaded in ") != std::string::npos) {
                return true;
            }
        }
        return false;
    };
    const double deadline = now() + 60.0;
    while (!loaded() && now() < deadline) {
        runLoops();
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    expect(loaded(), "airport detected and loaded");

    press("aptnavng/toggle_map");
    expect(mapWindow()->visible, "toggle_map shows the map");
    expect(g_menuItems[0].checked, "'Show airport map' checked while the map is shown");
    drawFrame(win);
    drawFrame(win); // second frame: font texture uploaded on the first
    screenshot(win, g_work + "/1_map.ppm");

    // Rounded corners (fixed radius 12 px): the corner pixel shows the sky,
    // the middle of the left edge the map; the stencil state is restored.
    {
        int w, h;
        const auto px = readPixels(win, w, h);
        auto at = [&](int x, int y) {
            const std::size_t i = (static_cast<std::size_t>(y) * static_cast<std::size_t>(w) + static_cast<std::size_t>(x)) * 3;
            return std::array<int, 3>{px[i], px[i + 1], px[i + 2]};
        };
        const Window &m = *mapWindow();
        const auto outside = at(m.r + 5, (m.t + m.b) / 2);
        expect(at(m.l + 1, m.b + 1) == outside && at(m.r - 2, m.t - 2) == outside, "window corners are rounded (clipped)");
        expect(at(m.l + 1, (m.t + m.b) / 2) != outside, "window edge between the corners is drawn");
        expect(glIsEnabled(GL_STENCIL_TEST) == GL_FALSE, "stencil test switched off again after drawing");
    }

    // The aircraft must move on the map every frame, without waiting for the
    // once-per-second flight loop (no runLoops() between the two frames).
    {
        int w, h;
        const auto before = readPixels(win, w, h);
        auto &lat = ref("sim/flightmodel/position/latitude").value;
        auto &hdg = ref("sim/flightmodel/position/true_psi").value;
        const double lat0 = lat, hdg0 = hdg;
        lat += 0.002; // ~220 m north, still inside the airport
        hdg += 90.0;
        drawFrame(win);
        const auto after = readPixels(win, w, h);
        const std::size_t changed = differingPixels(before, after);
        expect(changed > 50, "aircraft moves on the map every frame (" + std::to_string(changed) + " pixels changed)");
        lat = lat0;
        hdg = hdg0;
        drawFrame(win);
    }

    // Other aircraft (TCAS targets): on the ground and in the air in their own
    // colours, inactive slots (mode-S id 0) are ignored, gaps between slots are fine.
    {
        const double ownLat = ref("sim/flightmodel/position/latitude").value;
        const double ownLon = ref("sim/flightmodel/position/longitude").value;
        auto &num = ref("sim/cockpit2/tcas/indicators/tcas_num_acf").value;
        auto &modeS = ref("sim/cockpit2/tcas/targets/modeS_id").array;
        auto &wow = ref("sim/cockpit2/tcas/targets/position/weight_on_wheels").array;
        auto &psi = ref("sim/cockpit2/tcas/targets/position/psi").array;
        modeS.assign(64, 0);
        wow.assign(64, 0);
        psi.assign(64, 0);
        auto place = [](int slot, double lat, double lon) {
            ::ref("sim/cockpit2/tcas/targets/position/double/plane" + std::to_string(slot) + "_lat").value = lat;
            ::ref("sim/cockpit2/tcas/targets/position/double/plane" + std::to_string(slot) + "_lon").value = lon;
        };
        int w, h;
        num = 1; // only the user aircraft
        drawFrame(win);
        const auto none = readPixels(win, w, h);

        num = 2; // slot 1: on the ground, ~800 m east of the user aircraft
        modeS[1] = 0xABC123;
        wow[1] = 1;
        psi[1] = 270;
        place(1, ownLat, ownLon + 0.011);
        drawFrame(win);
        const auto ground = readPixels(win, w, h);
        expect(differingPixels(none, ground) > 50, "multiplayer aircraft on the ground is drawn (" +
                                                       std::to_string(differingPixels(none, ground)) + " pixels)");
        screenshot(win, g_work + "/3_traffic.ppm");

        // Hover label: the mouse rests on the aircraft (centre of the pixels
        // its symbol changed) for the 1 s delay
        {
            auto &flightId = ref("sim/cockpit2/tcas/targets/flight_id").array;
            auto &icaoType = ref("sim/cockpit2/tcas/targets/icao_type").array;
            flightId.assign(64 * 8, 0);
            icaoType.assign(64 * 8, 0);
            const std::string callsign = "DLH4AB", type = "A320";
            for (std::size_t i = 0; i < callsign.size(); ++i) flightId[8 + i] = callsign[i];
            for (std::size_t i = 0; i < type.size(); ++i) icaoType[8 + i] = type[i];

            double sx = 0, sy = 0;
            std::size_t n = 0;
            for (int y = 0; y < h; ++y) {
                for (int x = 0; x < w; ++x) {
                    const std::size_t i = (static_cast<std::size_t>(y) * static_cast<std::size_t>(w) + static_cast<std::size_t>(x)) * 3;
                    if (none[i] != ground[i] || none[i + 1] != ground[i + 1] || none[i + 2] != ground[i + 2]) {
                        sx += x;
                        sy += y;
                        ++n;
                    }
                }
            }
            // framebuffer (bottom row first) -> global boxels
            g_mouseX = static_cast<int>(sx / static_cast<double>(n) * kScreenW / w);
            g_mouseY = static_cast<int>(sy / static_cast<double>(n) * kScreenH / h);
            drawFrame(win);
            expect(differingPixels(ground, readPixels(win, w, h)) == 0, "no traffic label right after the mouse arrives");
            const double until = now() + 0.6;
            while (now() < until) {
                drawFrame(win);
                std::this_thread::sleep_for(std::chrono::milliseconds(20));
            }
            drawFrame(win);
            expect(differingPixels(ground, readPixels(win, w, h)) == 0, "no traffic label after 0.6 s");
            const double until2 = now() + 0.6;
            while (now() < until2) {
                drawFrame(win);
                std::this_thread::sleep_for(std::chrono::milliseconds(20));
            }
            drawFrame(win);
            const std::size_t labelPixels = differingPixels(ground, readPixels(win, w, h));
            expect(labelPixels > 200, "traffic label after resting 1 s on the aircraft (" + std::to_string(labelPixels) + " pixels)");
            screenshot(win, g_work + "/3b_traffic_hover.ppm");
            g_mouseX = g_mouseY = -10000;
            drawFrame(win);
            expect(differingPixels(ground, readPixels(win, w, h)) == 0, "traffic label gone when the mouse leaves");
        }

        // In the air: drawn in the lighter "in the air" colours instead of the
        // ground ones (lit halves: ground 90,165,255 / air 160,220,255; a 14 px
        // symbol at this scale has about 10 pixels of its lit colour)
        auto countColour = [&](const std::vector<unsigned char> &px, int r, int g, int b) {
            std::size_t n = 0;
            for (std::size_t i = 0; i + 2 < px.size(); i += 3) {
                n += (px[i] == r && px[i + 1] == g && px[i + 2] == b) ? 1 : 0;
            }
            return n;
        };
        expect(countColour(ground, 90, 165, 255) > 3 && countColour(ground, 160, 220, 255) == 0,
               "aircraft on the ground in the ground colours");
        wow[1] = 0; // airborne
        drawFrame(win);
        auto air = readPixels(win, w, h);
        expect(countColour(air, 160, 220, 255) > 3 && countColour(air, 90, 165, 255) == 0,
               "airborne multiplayer aircraft drawn in the air colours");
        screenshot(win, g_work + "/3a_traffic_air.ppm");

        // Some traffic sources keep weight_on_wheels set after take-off:
        // far above the airport the aircraft counts as in the air anyway.
        wow[1] = 1;
        auto &ele1 = ::ref("sim/cockpit2/tcas/targets/position/double/plane1_ele").value;
        ele1 = 3000.0; // metres MSL, far above any airport
        drawFrame(win);
        air = readPixels(win, w, h);
        expect(countColour(air, 160, 220, 255) > 3 && countColour(air, 90, 165, 255) == 0,
               "climbing aircraft with a stuck on-ground flag drawn in the air colours");
        ele1 = 0.0;

        wow[1] = 1;
        modeS[1] = 0; // inactive slot
        drawFrame(win);
        expect(differingPixels(none, readPixels(win, w, h)) == 0, "inactive TCAS slot is not drawn");

        modeS[5] = 0xDEF456; // gap: slots 1-4 unused, slot 5 active
        wow[5] = 1;
        psi[5] = 90;
        place(5, ownLat - 0.004, ownLon);
        drawFrame(win);
        expect(differingPixels(none, readPixels(win, w, h)) > 50, "TCAS target after a gap in the slots is drawn");

        num = 1; // back to no traffic for the rest of the run
        drawFrame(win);
    }

    press("aptnavng/snap_bottom_right");
    expect(mapWindow()->r == kScreenW - 20 && mapWindow()->b == 20, "snap_bottom_right with 20 px margin");
    press("aptnavng/snap_top_middle");
    expect(mapWindow()->t == kScreenH - 20 && (mapWindow()->l + mapWindow()->r) / 2 == kScreenW / 2,
           "snap_top_middle: top edge, horizontally centred");
    press("aptnavng/snap_middle_right");
    expect(mapWindow()->r == kScreenW - 20 && std::abs((mapWindow()->t + mapWindow()->b) / 2 - kScreenH / 2) <= 1,
           "snap_middle_right: right edge, vertically centred");
    press("aptnavng/snap_bottom_middle");
    expect(mapWindow()->b == 20 && (mapWindow()->l + mapWindow()->r) / 2 == kScreenW / 2,
           "snap_bottom_middle: bottom edge, horizontally centred");
    press("aptnavng/snap_top_left");
    expect(mapWindow()->l == 20 && mapWindow()->t == kScreenH - 20, "snap_top_left with 20 px margin");

    // Enlarged map: sized for readable taxiway labels (EDDM: capped at 80 % of
    // the screen), normal aspect ratio, same corner, whole airport; back to normal
    {
        const auto *m = mapWindow();
        const int l0 = m->l, t0 = m->t, w0 = m->r - m->l, h0 = m->t - m->b;
        press("aptnavng/toggle_size");
        const int w1 = m->r - m->l, h1 = m->t - m->b;
        expect(w1 > w0 && h1 > h0 && w1 <= kScreenW * 8 / 10 + 1 && h1 <= kScreenH * 8 / 10 + 1,
               "toggle_size enlarges the window, at most 80 % of the screen (" + std::to_string(w1) + "x" +
                   std::to_string(h1) + ")");
        expect(std::abs(static_cast<double>(w1) / h1 - static_cast<double>(w0) / h0) < 0.01,
               "enlarged window keeps the aspect ratio");
        expect(m->l == l0 && m->t == t0, "enlarged window at the same top-left corner");
        expect(g_menuItems[1].checked, "'Enlarged map' checked while enlarged");
        drawFrame(win);
        drawFrame(win);
        screenshot(win, g_work + "/1b_enlarged.ppm");
        press("aptnavng/snap_bottom_right");
        expect(m->r == kScreenW - 20 && m->b == 20, "snap while enlarged: enlarged window at the edge with margin");
        press("aptnavng/toggle_size");
        expect(m->r - m->l == w0 && m->t - m->b == h0 && m->r == kScreenW - 20 && m->b == 20,
               "toggle_size back to normal: original size, same snap position");
        expect(!g_menuItems[1].checked, "'Enlarged map' unchecked when normal");
        press("aptnavng/snap_top_left");
    }

    press("aptnavng/settings");
    expect(g_windows[1]->visible, "settings command opens the settings window");
    expect(!g_menuItems[3].checked, "'Settings...' never has a checkmark");
    drawFrame(win);
    drawFrame(win);
    screenshot(win, g_work + "/2_settings.ppm");
    {
        // Height fits the content: sections collapsed, then all three opened
        Window &sw = *g_windows[1];
        const int w0 = sw.r - sw.l, h0 = sw.t - sw.b, top0 = sw.t;
        expect(h0 > 150 && h0 < 400, "settings height fits the collapsed content (" + std::to_string(h0) + " px)");
        // Headers "Map window", "Transparency", "Layers" (14 px font: rows 24 px apart);
        // bottom one first so the others do not move
        for (int y : {210, 186, 162}) {
            clickWindow(win, sw, 60, y);
        }
        drawFrame(win);
        const int h1 = sw.t - sw.b;
        expect(h1 > h0 + 300, "settings grows when the sections open (" + std::to_string(h1) + " px)");
        const int top1 = sw.t;
        expect(top1 == std::max(top0, 40 + h1) && sw.r - sw.l == w0,
               "settings keeps its width and its top edge (unless moved up to stay on screen) while growing");
        expect(h1 <= kScreenH - 80 && sw.b >= 40, "settings stays on screen");
        screenshot(win, g_work + "/2b_settings_open.ppm");
        {
            // Dragging "Snap margin" moves the snapped window at once (normal and enlarged).
            // Rows from the "Map window" header: 3 rows of snap buttons, then the margin
            const auto *m = mapWindow();
            const int marginY = 162 + 24 * 4 + 6;
            auto dragMargin = [&](int x) { // another x each time: no double-click
                g_mouseX = sw.l + x;
                g_mouseY = sw.t - marginY;
                drawFrame(win);
                sw.p.handleMouseClickFunc(&sw, g_mouseX, g_mouseY, xplm_MouseDown, sw.p.refcon);
                drawFrame(win);
                g_mouseX += 40;
                sw.p.handleMouseClickFunc(&sw, g_mouseX, g_mouseY, xplm_MouseDrag, sw.p.refcon);
                drawFrame(win);
                drawFrame(win);
                const int l = m->l, t = m->t; // still dragging
                sw.p.handleMouseClickFunc(&sw, g_mouseX, g_mouseY, xplm_MouseUp, sw.p.refcon);
                drawFrame(win);
                g_mouseX = g_mouseY = -10000;
                drawFrame(win);
                return std::pair(l, t);
            };
            const int mw = m->r - m->l;
            const auto [l1, t1] = dragMargin(250);
            expect(l1 > 20 && kScreenH - t1 == l1 && m->l == l1 && m->r - m->l == mw,
                   "snap margin change moves the top-left window at once (margin " + std::to_string(l1) + ")");
            press("aptnavng/snap_bottom_right");
            expect(m->b == l1 && kScreenW - m->r == l1, "snap uses the changed margin");
            press("aptnavng/toggle_size");
            dragMargin(300);
            expect(m->b > l1 && kScreenW - m->r == m->b, "snap margin change moves the enlarged window too");
            press("aptnavng/toggle_size");
            press("aptnavng/snap_top_left");
        }
        clickWindow(win, sw, 60, 162); // closing "Map window" shrinks it again
        drawFrame(win);
        expect(sw.t - sw.b < h1 && sw.t == top1, "settings shrinks from the bottom when a section closes");
    }
    press("aptnavng/settings");
    expect(!g_windows[1]->visible, "settings command closes the settings window");

    {
        // Taxi Route window: runway ends, then parking positions by operation
        // type; a click selects one (the map marks it), "Plan route" plans a
        // route there from the aircraft and draws it
        Window &tw = *g_windows[2];
        int w, h;
        drawFrame(win);
        const auto before = readPixels(win, w, h);
        press("aptnavng/taxi_route");
        expect(tw.visible, "taxi_route opens the Taxi Route window");
        {
            const auto *m = mapWindow();
            const auto enlarged = [] { return g_menuItems[1].checked != 0; };
            expect(enlarged() && m->visible, "taxi_route shows the enlarged map");
            tw.visible = false; // X-Plane's close box
            runLoops();
            expect(!enlarged() && m->visible, "closing the Taxi Route window (close box): normal map");
            press("aptnavng/toggle_map");
            press("aptnavng/taxi_route");
            expect(enlarged() && m->visible, "taxi_route with a hidden map shows the enlarged map");
            press("aptnavng/taxi_route");
            expect(!enlarged() && m->visible, "then closing it: normal map");
            press("aptnavng/toggle_size");
            press("aptnavng/taxi_route");
            press("aptnavng/taxi_route");
            expect(enlarged(), "a map enlarged before the Taxi Route window opened stays enlarged");
            press("aptnavng/toggle_size");
            press("aptnavng/taxi_route");
            press("aptnavng/toggle_map");
            press("aptnavng/taxi_route");
            expect(!enlarged() && !m->visible, "a map hidden meanwhile stays hidden");
            press("aptnavng/toggle_map");
            press("aptnavng/taxi_route"); // open for the tests below
        }
        drawFrame(win);
        drawFrame(win);
        screenshot(win, g_work + "/4_taxi_route.ppm");
        auto routePixels = [](const std::vector<unsigned char> &px) { // route colour 255,40,200
            std::size_t n = 0;
            for (std::size_t i = 0; i + 2 < px.size(); i += 3) {
                n += (px[i] == 255 && px[i + 1] == 40 && px[i + 2] == 200) ? 1 : 0;
            }
            return n;
        };
        auto logged = [](const std::string &text) {
            return std::any_of(g_log.begin(), g_log.end(), [&](const std::string &l) {
                return l.find(text) != std::string::npos && l.find(" m") != std::string::npos;
            });
        };
        // Plans with the aircraft on taxiway E1 / C3 (taxi node 519): the
        // harness position (between the terminals) is 333 m from the nearest
        // connected taxiway
        auto &lat = ref("sim/flightmodel/position/latitude").value;
        auto &lon = ref("sim/flightmodel/position/longitude").value;
        auto planFromTaxiway = [&] {
            const double lat0 = lat, lon0 = lon;
            lat = 48.3535740;
            lon = 11.7815940;
            clickWindow(win, tw, 40, kTaxiPlanButtonY); // "Plan route"
            lat = lat0;
            lon = lon0;
            drawFrame(win);
        };

        // Aircraft size from the TCAS wake data (slot 0 = user aircraft)
        auto &span = ref("sim/cockpit2/tcas/targets/wake/wing_span_m").array;
        span.assign(64, 0.0);
        span[0] = 35.8; // A320: class C

        // To a runway: 08L (first row of the "Runway" group)
        clickWindow(win, tw, 80, kTaxiRunwayRowY);
        drawFrame(win);
        expect(routePixels(readPixels(win, w, h)) == 0, "no route before 'Plan route'");
        planFromTaxiway();
        screenshot(win, g_work + "/4a_route_runway.ppm");
        expect(routePixels(readPixels(win, w, h)) > 200 && logged("route to RWY 08L (class C): "),
               "'Plan route' to runway 08L draws the route (aircraft class C)");

        // "Clear route" removes it (and the summary, so the list is back in place)
        clickWindow(win, tw, kTaxiClearRouteX, kTaxiPlanButtonY);
        drawFrame(win);
        expect(routePixels(readPixels(win, w, h)) == 0, "'Clear route' removes the route");

        // Manual route, planned as it is typed: taxiways (the last one drawn
        // whole), then the destination
        {
            const double lat0 = lat, lon0 = lon;
            lat = 48.3535740; // on E1 / C3, as planFromTaxiway
            lon = 11.7815940;
            clickWindow(win, tw, 200, kTaxiManualY);
            expect(typeText(win, "E1, C1, N1, N"), "manual route: the entry field takes the keyboard focus");
            drawFrame(win); // the map is drawn before the taxi route window: one frame behind
            const std::size_t preview = routePixels(readPixels(win, w, h));
            screenshot(win, g_work + "/4a_manual_preview.ppm");
            expect(preview > 500, "manual route: typed taxiways drawn, N whole (" + std::to_string(preview) + " pixels)");
            typeText(win, ", 08l");
            lat = lat0;
            lon = lon0;
        }
        drawFrame(win);
        screenshot(win, g_work + "/4a_manual_route.ppm");
        expect(routePixels(readPixels(win, w, h)) > 200 && logged("route to RWY 08L (manual, via E1, C1, N1, N) (class C): "),
               "manual route 'E1, C1, N1, N, 08l' to runway 08L");
        clickWindow(win, tw, kTaxiClearRouteX, kTaxiPlanButtonY); // "Clear route" also empties the entry
        drawFrame(win);
        expect(routePixels(readPixels(win, w, h)) == 0, "'Clear route' removes the manual route");

        // To a parking position: 581 (first row of the "GA" group)
        clickWindow(win, tw, 80, kTaxiParkingRowY);
        drawFrame(win);
        {
            // 3 km south of the airport: farther than 300 m from every taxiway and taxi line
            const double lat0 = lat, lon0 = lon;
            lat = 48.3260;
            lon = 11.7861;
            clickWindow(win, tw, 40, kTaxiPlanButtonY); // "Plan route"
            lat = lat0;
            lon = lon0;
        }
        drawFrame(win);
        expect(routePixels(readPixels(win, w, h)) == 0 &&
                   std::any_of(g_log.begin(), g_log.end(),
                               [](const std::string &l) { return l.find("route to 581 (class C): The aircraft is too far") != std::string::npos; }),
               "no route when the aircraft is too far from the taxiways");
        span[0] = 64.8; // B777-300ER: class E; stand 581 is class C
        planFromTaxiway();
        span[0] = 0.0;
        screenshot(win, g_work + "/4a_taxi_route_planned.ppm");
        const std::size_t routed = routePixels(readPixels(win, w, h));
        expect(routed > 200 && logged("route to 581 (class E): "),
               "'Plan route' to parking 581 draws the route (" + std::to_string(routed) + " pixels)");
        expect(logged("581 is for aircraft up to class C; this aircraft is class E."),
               "warning: stand 581 is too small for a class E aircraft");
        press("aptnavng/taxi_route");
        expect(!tw.visible, "taxi_route closes the Taxi Route window");
        drawFrame(win);
        const std::size_t marked = differingPixels(before, readPixels(win, w, h));
        expect(marked > 100, "destination and route shown on the map (" + std::to_string(marked) + " pixels)");
        screenshot(win, g_work + "/4b_destination.ppm");
    }

    {
        // Parking hover label. Symbols are drawn below 4 m/px only: switch to
        // "Follow aircraft" (1 m/px) with a click in the settings window, rest
        // the mouse on a pixel of a parking symbol (one of its colours) for the 1 s
        // delay, then switch back to "Whole airport".
        Window &sw = *g_windows[1];
        const auto *m = mapWindow();
        press("aptnavng/settings");
        drawFrame(win);
        drawFrame(win);
        clickWindow(win, sw, 140, 89); // "Follow aircraft" radio button
        press("aptnavng/settings");
        drawFrame(win);
        drawFrame(win);
        int w, h;
        const auto base = readPixels(win, w, h); // bottom row first
        int px = -1, py = -1;
        for (int y = std::max(0, m->b + 40); y < std::min(h, m->t - 40) && px < 0; ++y) {
            for (int x = std::max(0, m->l + 40); x < std::min(w, m->r - 40); ++x) {
                const std::size_t i = (static_cast<std::size_t>(y) * static_cast<std::size_t>(w) + static_cast<std::size_t>(x)) * 3;
                // Parking symbol colours (by operation type: none, airline, cargo, GA)
                static const int colours[][3] = {{120, 220, 255}, {100, 225, 120}, {240, 110, 220}, {175, 150, 255}};
                bool parking = false;
                for (const auto &c : colours) {
                    parking |= std::abs(base[i] - c[0]) < 4 && std::abs(base[i + 1] - c[1]) < 4 &&
                               std::abs(base[i + 2] - c[2]) < 4;
                }
                if (parking) {
                    px = x;
                    py = y;
                    break;
                }
            }
        }
        expect(px >= 0, "parking symbol found in follow mode");
        if (px >= 0) {
            g_mouseX = px * kScreenW / w;
            g_mouseY = py * kScreenH / h;
            drawFrame(win);
            expect(differingPixels(base, readPixels(win, w, h)) == 0, "no parking label right after the mouse arrives");
            const double until = now() + 1.2;
            while (now() < until) {
                drawFrame(win);
                std::this_thread::sleep_for(std::chrono::milliseconds(20));
            }
            drawFrame(win);
            const std::size_t labelPixels = differingPixels(base, readPixels(win, w, h));
            expect(labelPixels > 200, "parking label after resting 1 s on a parking position (" +
                                          std::to_string(labelPixels) + " pixels)");
            screenshot(win, g_work + "/2c_parking_hover.ppm");
            g_mouseX = g_mouseY = -10000;
            drawFrame(win);
            expect(differingPixels(base, readPixels(win, w, h)) == 0, "parking label gone when the mouse leaves");
        }
        press("aptnavng/settings");
        drawFrame(win);
        drawFrame(win);
        clickWindow(win, sw, 20, 89); // "Whole airport" radio button
        press("aptnavng/settings");
    }

    // Fly away with the enlarged map: airborne and out of range -> auto-close
    const int normalW = mapWindow()->r - mapWindow()->l, normalH = mapWindow()->t - mapWindow()->b;
    press("aptnavng/toggle_size");
    expect(g_menuItems[1].checked && mapWindow()->r - mapWindow()->l > normalW, "enlarged before departure");
    const double homeLat = ref("sim/flightmodel/position/latitude").value;
    const double homeLon = ref("sim/flightmodel/position/longitude").value;
    ref("sim/flightmodel/failures/onground_any").value = 0;
    ref("sim/flightmodel/position/latitude").value = 35.0; // mid Atlantic: no airport anywhere near
    ref("sim/flightmodel/position/longitude").value = -40.0;
    const double flyDeadline = now() + 20.0;
    while (mapWindow()->visible && now() < flyDeadline) {
        runLoops();
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    expect(!mapWindow()->visible, "map closes when leaving the airport airborne");
    expect(!g_menuItems[0].checked, "'Show airport map' unchecked after auto-close");

    // Land at EDDM again (airborne long enough) -> auto show
    const double airborneUntil = now() + 6.0;
    while (now() < airborneUntil) {
        runLoops();
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    ref("sim/flightmodel/position/latitude").value = homeLat;
    ref("sim/flightmodel/position/longitude").value = homeLon;
    ref("sim/flightmodel/failures/onground_any").value = 1;
    const double landDeadline = now() + 20.0;
    while (!mapWindow()->visible && now() < landDeadline) {
        runLoops();
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    expect(mapWindow()->visible, "map shows automatically after landing");
    expect(g_menuItems[0].checked, "'Show airport map' checked after auto show");
    expect(mapWindow()->r - mapWindow()->l == normalW && mapWindow()->t - mapWindow()->b == normalH &&
               !g_menuItems[1].checked,
           "auto show (default size: normal) opens the normal map, although it was enlarged when it closed");

    {
        // Relocation in the sim (new airport, same aircraft): the Taxi Route
        // window lists the new airport and "Plan route" works there. Before,
        // a manual route is typed at EDDM and left in the field (it keeps the
        // keyboard focus), then X-Plane's UI takes the focus to relocate.
        Window &tw = *g_windows[2];
        press("aptnavng/taxi_route");
        drawFrame(win);
        clickWindow(win, tw, 200, kTaxiManualY);
        expect(typeText(win, "581"), "before relocating: manual route typed at EDDM");
        simUiTakesFocus();
        drawFrame(win);
        drawFrame(win);
        expect(g_keyFocus == &g_simUiWindow, "the taxi route window leaves the keyboard focus to X-Plane's UI");
        ref("sim/flightmodel/position/latitude").value = 48.6898;  // EDDS
        ref("sim/flightmodel/position/longitude").value = 9.2220;
        ref("sim/flightmodel/failures/onground_any").value = 1;
        receiveMessage(XPLM_PLUGIN_XPLANE, XPLM_MSG_AIRPORT_LOADED, nullptr);
        auto loadedEdds = [] {
            return std::any_of(g_log.begin(), g_log.end(),
                               [](const std::string &l) { return l.find("airport EDDS loaded") != std::string::npos; });
        };
        const double deadline = now() + 20.0;
        while (!loadedEdds() && now() < deadline) {
            runLoops();
            drawFrame(win);
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
        }
        expect(loadedEdds(), "relocation: EDDS loaded");
        if (g_keyFocus == &g_simUiWindow) {
            g_keyFocus = nullptr; // X-Plane's UI closed: keys to the sim again
        }
        drawFrame(win);
        drawFrame(win);
        screenshot(win, g_work + "/5_relocated_taxi_route.ppm");
        clickWindow(win, tw, 80, kTaxiRunwayRowY); // first runway end of EDDS
        drawFrame(win);
        clickWindow(win, tw, 40, kTaxiPlanButtonY); // "Plan route"
        drawFrame(win);
        screenshot(win, g_work + "/5a_relocated_planned.ppm");
        const bool planned = std::any_of(g_log.begin(), g_log.end(),
                                         [](const std::string &l) { return l.find("EDDS: route to RWY") != std::string::npos; });
        expect(planned, "relocation: 'Plan route' works at the new airport");
        // A manual route can be typed at the new airport too
        clickWindow(win, tw, 200, kTaxiManualY);
        const bool typed = typeText(win, "rwy 25");
        drawFrame(win);
        expect(typed && std::any_of(g_log.begin(), g_log.end(),
                                    [](const std::string &l) { return l.find("EDDS: route to RWY 25 (manual") != std::string::npos; }),
               "relocation: a manual route can be typed at the new airport");
        press("aptnavng/taxi_route");
    }

    disable();
    stop();
    expect(fs::exists(fs::path(g_work) / "AptNavNG.ini"), "settings saved on stop");
    dlclose(lib);
    glfwDestroyWindow(win);
    glfwTerminate();

    std::printf("%s (%d failure%s)\n", failures ? "FAILED" : "OK", failures, failures == 1 ? "" : "s");
    return failures ? 1 : 0;
}
