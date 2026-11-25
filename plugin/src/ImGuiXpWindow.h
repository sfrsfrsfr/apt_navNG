#pragma once

// An X-Plane window (XPLMCreateWindowEx) that draws a Dear ImGui frame.
// Each window owns its own ImGui context. Rendering uses X-Plane's
// fixed-function GL state in boxel coordinates; textures are managed by the
// imgui OpenGL2 backend. With input disabled the window is a pure overlay:
// mouse clicks and wheel pass through to whatever is underneath.

#include <XPLMDisplay.h>

#include <filesystem>
#include <string>

struct ImGuiContext;
struct ImDrawData;

namespace aptnav {

struct WindowParams {
    int                   left = 100, top = 600, right = 500, bottom = 300; // global boxels
    bool                  decorated = false;   // X-Plane round-rectangle frame with title and close box
    bool                  acceptInput = false; // false: pure overlay
    std::string           title;
    std::filesystem::path font;                // TTF; empty or missing: ImGui default font
    float                 fontSize = 15.0f;
};

class ImGuiXpWindow {
public:
    explicit ImGuiXpWindow(const WindowParams &params);
    virtual ~ImGuiXpWindow();
    ImGuiXpWindow(const ImGuiXpWindow &) = delete;
    ImGuiXpWindow &operator=(const ImGuiXpWindow &) = delete;

    void setVisible(bool visible);
    bool isVisible() const;
    void setGeometry(int left, int top, int right, int bottom);
    void getGeometry(int &left, int &top, int &right, int &bottom) const;
    XPLMWindowID id() const { return window_; }

protected:
    // Builds the ImGui frame; the window's ImGui context is current and the
    // display size equals the window size.
    virtual void buildUi() = 0;

private:
    static void drawCb(XPLMWindowID, void *ref);
    static int clickCb(XPLMWindowID, int x, int y, XPLMMouseStatus status, void *ref);
    static int rightClickCb(XPLMWindowID, int x, int y, XPLMMouseStatus status, void *ref);
    static int wheelCb(XPLMWindowID, int x, int y, int wheel, int clicks, void *ref);
    static void keyCb(XPLMWindowID, char key, XPLMKeyFlags flags, char vkey, void *ref, int losingFocus);
    static XPLMCursorStatus cursorCb(XPLMWindowID, int x, int y, void *ref);

    void draw();
    int mouseButton(int x, int y, XPLMMouseStatus status, int button);
    void render(ImDrawData *data, int left, int top);

    XPLMWindowID  window_ = nullptr;
    ImGuiContext *ctx_ = nullptr;
    bool          input_ = false;
    float         lastTime_ = 0.0f;
};

} // namespace aptnav
