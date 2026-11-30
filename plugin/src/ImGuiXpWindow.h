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
    // Round the window: everything drawn is clipped to a rounded rectangle
    // (stencil mask) with this radius in px; 0 = square.
    void setCornerRadius(float radius) { cornerRadius_ = radius; }
    // Size limits for the user dragging the window edges (boxels). A window
    // that fits its height to the content keeps only the width limits.
    void setResizingLimits(int minWidth, int minHeight, int maxWidth, int maxHeight);

protected:
    // Builds the ImGui frame; the window's ImGui context is current and the
    // display size equals the window size.
    virtual void buildUi() = 0;
    // Call in buildUi inside Begin/End after the last item: the window height
    // follows the content (from the next frame on), at most the screen height;
    // the user can then only change the width.
    void fitHeightToContent();
    // Mouse position in window pixels (x right, y down from the top-left
    // corner) if the mouse is over this window; works without accepting input.
    // Once X-Plane has reported the cursor over this window, a covering window
    // (where X-Plane reports it elsewhere) counts as not over.
    bool mousePosition(float &x, float &y) const;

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
    // Stencil mask for the rounded corners: false (nothing changed) when the
    // radius is 0 or the framebuffer has no stencil bits.
    bool beginCornerMask(float width, float height);
    void endCornerMask();
    // Applies the height requested by fitHeightToContent; geometry as read at the frame start.
    void applyFitHeight(int left, int top, int right, int bottom);

    XPLMWindowID  window_ = nullptr;
    ImGuiContext *ctx_ = nullptr;
    bool          input_ = false;
    bool          focusLost_ = false; // X-Plane took the keyboard focus: end text input next frame
    float         lastTime_ = 0.0f;
    float         cornerRadius_ = 0.0f;
    bool          noStencilLogged_ = false;
    int           minWidth_ = 0, minHeight_ = 0, maxWidth_ = 0, maxHeight_ = 0; // 0 = not set
    float         fitHeight_ = 0.0f; // content height requested this frame; 0 = none
    int           limitHeight_ = 0;  // height the resizing limits are pinned to
    bool          fitted_ = false;   // first fit keeps the window centre, later ones the top
    bool          cursorSeen_ = false; // X-Plane has called the cursor callback for this window
    float         cursorTime_ = -1.0f; // last cursor callback (elapsed time) and its position
    int           cursorX_ = 0, cursorY_ = 0;
    struct StencilState {          // GL state changed by the corner mask (GLboolean / GLint)
        unsigned char enabled = 0, colorMask[4]{};
        int           func = 0, ref = 0, valueMask = 0, fail = 0, zFail = 0, zPass = 0, writeMask = 0, clear = 0;
    } savedStencil_;
};

} // namespace aptnav
