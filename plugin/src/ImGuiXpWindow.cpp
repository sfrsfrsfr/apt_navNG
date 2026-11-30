#include "ImGuiXpWindow.h"

#include "Gl.h"

#include <imgui.h>
#include <imgui_internal.h> // ClearActiveID
#include <imgui_impl_opengl2.h>

#include <XPLMGraphics.h>
#include <XPLMProcessing.h>
#include <XPLMUtilities.h>

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstddef>
#include <numbers>

namespace aptnav {

namespace {

// Maps global boxel coordinates to window pixels using the GL matrices that
// X-Plane set up for the draw callback (needed for glScissor).
struct BoxelToPixel {
    GLfloat mv[16]{}, pr[16]{};
    GLint   vp[4]{};

    BoxelToPixel()
    {
        glGetFloatv(GL_MODELVIEW_MATRIX, mv);
        glGetFloatv(GL_PROJECTION_MATRIX, pr);
        glGetIntegerv(GL_VIEWPORT, vp);
    }

    ImVec2 operator()(float x, float y) const
    {
        const float ex = mv[0] * x + mv[4] * y + mv[12];
        const float ey = mv[1] * x + mv[5] * y + mv[13];
        const float ez = mv[2] * x + mv[6] * y + mv[14];
        const float ew = mv[3] * x + mv[7] * y + mv[15];
        const float cx = pr[0] * ex + pr[4] * ey + pr[8] * ez + pr[12] * ew;
        const float cy = pr[1] * ex + pr[5] * ey + pr[9] * ez + pr[13] * ew;
        const float cw = pr[3] * ex + pr[7] * ey + pr[11] * ez + pr[15] * ew;
        const float w = cw != 0.0f ? cw : 1.0f;
        return {static_cast<float>(vp[0]) + (cx / w + 1.0f) * 0.5f * static_cast<float>(vp[2]),
                static_cast<float>(vp[1]) + (cy / w + 1.0f) * 0.5f * static_cast<float>(vp[3])};
    }
};

ImGuiKey mapVirtualKey(unsigned char vk)
{
    switch (vk) {
    case XPLM_VK_BACK:   return ImGuiKey_Backspace;
    case XPLM_VK_TAB:    return ImGuiKey_Tab;
    case XPLM_VK_RETURN: return ImGuiKey_Enter;
    case XPLM_VK_ENTER:  return ImGuiKey_KeypadEnter;
    case XPLM_VK_ESCAPE: return ImGuiKey_Escape;
    case XPLM_VK_LEFT:   return ImGuiKey_LeftArrow;
    case XPLM_VK_RIGHT:  return ImGuiKey_RightArrow;
    case XPLM_VK_UP:     return ImGuiKey_UpArrow;
    case XPLM_VK_DOWN:   return ImGuiKey_DownArrow;
    case XPLM_VK_DELETE: return ImGuiKey_Delete;
    case XPLM_VK_HOME:   return ImGuiKey_Home;
    case XPLM_VK_END:    return ImGuiKey_End;
    default:             return ImGuiKey_None;
    }
}

} // namespace

ImGuiXpWindow::ImGuiXpWindow(const WindowParams &p) : input_(p.acceptInput)
{
    ImGuiContext *previous = ImGui::GetCurrentContext();
    ctx_ = ImGui::CreateContext();
    ImGui::SetCurrentContext(ctx_);

    ImGuiIO &io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.LogFilename = nullptr;
    io.BackendPlatformName = "aptnav_xplm";
    ImGui::StyleColorsDark();

    std::error_code ec;
    if (!p.font.empty() && std::filesystem::exists(p.font, ec) &&
        io.Fonts->AddFontFromFileTTF(p.font.string().c_str(), p.fontSize)) {
        // loaded
    } else {
        io.Fonts->AddFontDefault();
    }
    ImGui::GetStyle().FontSizeBase = p.fontSize;
    ImGui_ImplOpenGL2_Init();

    XPLMCreateWindow_t params{};
    params.structSize = sizeof(params);
    params.left = p.left;
    params.top = p.top;
    params.right = p.right;
    params.bottom = p.bottom;
    params.visible = 0;
    params.drawWindowFunc = drawCb;
    params.handleMouseClickFunc = clickCb;
    params.handleRightClickFunc = rightClickCb;
    params.handleMouseWheelFunc = wheelCb;
    params.handleKeyFunc = keyCb;
    params.handleCursorFunc = cursorCb;
    params.refcon = this;
    params.decorateAsFloatingWindow = p.decorated ? xplm_WindowDecorationRoundRectangle : xplm_WindowDecorationNone;
    params.layer = xplm_WindowLayerFloatingWindows;
    window_ = XPLMCreateWindowEx(&params);
    if (p.decorated) {
        XPLMSetWindowPositioningMode(window_, xplm_WindowPositionFree, -1);
        XPLMSetWindowTitle(window_, p.title.c_str());
    }

    ImGui::SetCurrentContext(previous);
}

ImGuiXpWindow::~ImGuiXpWindow()
{
    if (window_) {
        if (XPLMHasKeyboardFocus(window_)) {
            XPLMTakeKeyboardFocus(nullptr);
        }
        XPLMDestroyWindow(window_);
    }
    ImGuiContext *previous = ImGui::GetCurrentContext();
    ImGui::SetCurrentContext(ctx_);
    ImGui_ImplOpenGL2_Shutdown();   // deletes the font texture
    ImGui::DestroyContext(ctx_);
    ImGui::SetCurrentContext(previous == ctx_ ? nullptr : previous);
}

void ImGuiXpWindow::setVisible(bool visible)
{
    XPLMSetWindowIsVisible(window_, visible ? 1 : 0);
    if (visible) {
        XPLMBringWindowToFront(window_);
    } else if (XPLMHasKeyboardFocus(window_)) {
        XPLMTakeKeyboardFocus(nullptr);
    }
}

bool ImGuiXpWindow::isVisible() const
{
    return XPLMGetWindowIsVisible(window_) != 0;
}

void ImGuiXpWindow::setGeometry(int left, int top, int right, int bottom)
{
    XPLMSetWindowGeometry(window_, left, top, right, bottom);
}

void ImGuiXpWindow::getGeometry(int &left, int &top, int &right, int &bottom) const
{
    XPLMGetWindowGeometry(window_, &left, &top, &right, &bottom);
}

// --- callbacks -------------------------------------------------------------

void ImGuiXpWindow::drawCb(XPLMWindowID, void *ref)
{
    static_cast<ImGuiXpWindow *>(ref)->draw();
}

int ImGuiXpWindow::clickCb(XPLMWindowID, int x, int y, XPLMMouseStatus status, void *ref)
{
    return static_cast<ImGuiXpWindow *>(ref)->mouseButton(x, y, status, 0);
}

int ImGuiXpWindow::rightClickCb(XPLMWindowID, int x, int y, XPLMMouseStatus status, void *ref)
{
    return static_cast<ImGuiXpWindow *>(ref)->mouseButton(x, y, status, 1);
}

int ImGuiXpWindow::wheelCb(XPLMWindowID, int, int, int wheel, int clicks, void *ref)
{
    auto *self = static_cast<ImGuiXpWindow *>(ref);
    if (!self->input_) {
        return 0; // pass through
    }
    ImGui::SetCurrentContext(self->ctx_);
    const auto c = static_cast<float>(clicks);
    ImGui::GetIO().AddMouseWheelEvent(wheel == 1 ? c : 0.0f, wheel == 0 ? c : 0.0f);
    return 1;
}

void ImGuiXpWindow::keyCb(XPLMWindowID, char key, XPLMKeyFlags flags, char vkey, void *ref, int losingFocus)
{
    auto *self = static_cast<ImGuiXpWindow *>(ref);
    if (!self->input_) {
        return;
    }
    ImGuiContext *previous = ImGui::GetCurrentContext();
    ImGui::SetCurrentContext(self->ctx_);
    ImGuiIO &io = ImGui::GetIO();
    if (losingFocus) {
        // Someone else (e.g. X-Plane's own UI) takes the keys: release held
        // keys and end text input, so this window does not take the focus back
        io.AddFocusEvent(false);
        self->focusLost_ = true;
        ImGui::SetCurrentContext(previous);
        return;
    }
    const bool down = (flags & xplm_DownFlag) != 0;
    const bool up = (flags & xplm_UpFlag) != 0;
    io.AddKeyEvent(ImGuiMod_Shift, (flags & xplm_ShiftFlag) != 0);
    io.AddKeyEvent(ImGuiMod_Ctrl, (flags & xplm_ControlFlag) != 0);
    io.AddKeyEvent(ImGuiMod_Alt, (flags & xplm_OptionAltFlag) != 0);

    const ImGuiKey k = mapVirtualKey(static_cast<unsigned char>(vkey));
    if (k != ImGuiKey_None && (down || up)) {
        io.AddKeyEvent(k, down);
    }
    const auto ch = static_cast<unsigned char>(key);
    if (down && k == ImGuiKey_None && ch >= 32 && ch != 127) {
        io.AddInputCharacter(ch);
    }
    ImGui::SetCurrentContext(previous);
}

XPLMCursorStatus ImGuiXpWindow::cursorCb(XPLMWindowID, int x, int y, void *ref)
{
    // X-Plane asks only the topmost window under the mouse
    auto *self = static_cast<ImGuiXpWindow *>(ref);
    self->cursorSeen_ = true;
    self->cursorTime_ = XPLMGetElapsedTime();
    self->cursorX_ = x;
    self->cursorY_ = y;
    return xplm_CursorDefault;
}

bool ImGuiXpWindow::mousePosition(float &x, float &y) const
{
    int l, t, r, b, mx, my;
    XPLMGetWindowGeometry(window_, &l, &t, &r, &b);
    XPLMGetMouseLocationGlobal(&mx, &my);
    if (mx < l || mx >= r || my <= b || my > t) {
        return false;
    }
    if (cursorSeen_) {
        // Over this window if X-Plane reported it here recently, or the mouse
        // has not moved since (the callback may only come on movement)
        const bool recent = XPLMGetElapsedTime() - cursorTime_ < 0.25f;
        if (!recent && (mx != cursorX_ || my != cursorY_)) {
            return false;
        }
    }
    x = static_cast<float>(mx - l);
    y = static_cast<float>(t - my);
    return true;
}

int ImGuiXpWindow::mouseButton(int x, int y, XPLMMouseStatus status, int button)
{
    if (!input_) {
        return 0; // pure overlay: the click goes to whatever is below
    }
    int l, t, r, b;
    XPLMGetWindowGeometry(window_, &l, &t, &r, &b);
    ImGui::SetCurrentContext(ctx_);
    ImGuiIO &io = ImGui::GetIO();
    io.AddMousePosEvent(static_cast<float>(x - l), static_cast<float>(t - y));
    if (status == xplm_MouseDown) {
        io.AddMouseButtonEvent(button, true);
    } else if (status == xplm_MouseUp) {
        io.AddMouseButtonEvent(button, false);
    }
    return 1;
}

// --- frame -----------------------------------------------------------------

void ImGuiXpWindow::draw()
{
    int l, t, r, b;
    XPLMGetWindowGeometry(window_, &l, &t, &r, &b);
    if (r <= l || t <= b) {
        return;
    }

    ImGuiContext *previous = ImGui::GetCurrentContext();
    ImGui::SetCurrentContext(ctx_);
    ImGuiIO &io = ImGui::GetIO();
    io.DisplaySize = {static_cast<float>(r - l), static_cast<float>(t - b)};
    const float now = XPLMGetElapsedTime();
    io.DeltaTime = std::max(now - lastTime_, 1.0f / 1000.0f);
    lastTime_ = now;

    if (input_) {
        int mx, my;
        XPLMGetMouseLocationGlobal(&mx, &my);
        io.AddMousePosEvent(static_cast<float>(mx - l), static_cast<float>(t - my));
    } else {
        io.AddMousePosEvent(-FLT_MAX, -FLT_MAX);
    }

    ImGui::NewFrame();
    if (focusLost_) {
        focusLost_ = false;
        ImGui::ClearActiveID(); // the text field loses its edit state (click it to type again)
    }
    fitHeight_ = 0.0f;
    buildUi();
    ImGui::Render();
    render(ImGui::GetDrawData(), l, t);
    applyFitHeight(l, t, r, b);

    if (input_) {
        // Keyboard focus only while a text field wants it, so the sim keeps its
        // keys otherwise. As of this frame (io.WantTextInput is the previous
        // one's: a field just ended by focusLost_ would take the focus back)
        const bool wantsText = ImGui::GetCurrentContext()->WantTextInputNextFrame == 1;
        const bool hasFocus = XPLMHasKeyboardFocus(window_) != 0;
        if (wantsText && !hasFocus) {
            XPLMTakeKeyboardFocus(window_);
        } else if (!wantsText && hasFocus) {
            XPLMTakeKeyboardFocus(nullptr);
        }
    }
    ImGui::SetCurrentContext(previous);
}

void ImGuiXpWindow::setResizingLimits(int minWidth, int minHeight, int maxWidth, int maxHeight)
{
    minWidth_ = minWidth;
    minHeight_ = minHeight;
    maxWidth_ = maxWidth;
    maxHeight_ = maxHeight;
    constexpr int kNoMax = 100000;
    const int maxW = maxWidth_ > 0 ? maxWidth_ : kNoMax;
    if (limitHeight_ > 0) {
        XPLMSetWindowResizingLimits(window_, minWidth_, limitHeight_, maxW, limitHeight_);
    } else {
        XPLMSetWindowResizingLimits(window_, minWidth_, minHeight_, maxW, maxHeight_ > 0 ? maxHeight_ : kNoMax);
    }
}

void ImGuiXpWindow::fitHeightToContent()
{
    // The cursor is one item spacing below the last item (content coordinates,
    // independent of scrolling); add the bottom padding.
    const ImGuiStyle &style = ImGui::GetStyle();
    fitHeight_ = ImGui::GetCursorPosY() - style.ItemSpacing.y + style.WindowPadding.y;
}

void ImGuiXpWindow::applyFitHeight(int left, int top, int right, int bottom)
{
    if (fitHeight_ <= 0.0f) {
        return;
    }
    int sl, st, sr, sb;
    XPLMGetScreenBoundsGlobal(&sl, &st, &sr, &sb);
    constexpr int kMargin = 40; // keeps X-Plane's title bar (above the top edge) on screen
    const int maxH = std::max(1, st - sb - 2 * kMargin);
    const int h = std::clamp(static_cast<int>(std::ceil(fitHeight_)), 1, maxH); // taller content scrolls

    // Pin the vertical resizing limits first: X-Plane clamps geometry to them
    if (h != limitHeight_) {
        limitHeight_ = h;
        XPLMSetWindowResizingLimits(window_, minWidth_, h, maxWidth_ > 0 ? maxWidth_ : 100000, h);
    }
    if (h != top - bottom) {
        int newTop = fitted_ ? top : (top + bottom + h) / 2;
        newTop = std::max(std::min(newTop, st - kMargin), sb + kMargin + h); // stay on screen
        XPLMSetWindowGeometry(window_, left, newTop, right, newTop - h);
    }
    fitted_ = true;
}

void ImGuiXpWindow::render(ImDrawData *data, int left, int top)
{
    if (!data) {
        return;
    }
    // Texture create/update/destroy requests (font atlas)
    if (data->Textures) {
        for (ImTextureData *tex : *data->Textures) {
            if (tex->Status != ImTextureStatus_OK) {
                ImGui_ImplOpenGL2_UpdateTexture(tex);
            }
        }
    }
    if (data->CmdListsCount == 0) {
        return;
    }

    // fog, tex units, lighting, alpha test, alpha blend, depth test, depth write
    XPLMSetGraphicsState(0, 1, 0, 0, 1, 0, 0);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

    const BoxelToPixel toPixel;
    const GLboolean scissorWasOn = glIsEnabled(GL_SCISSOR_TEST);
    GLint oldScissor[4];
    glGetIntegerv(GL_SCISSOR_BOX, oldScissor);
    glEnable(GL_SCISSOR_TEST);

    // X-Plane may leave back-face culling on. ImGui triangles have no defined
    // winding (earcut output follows the scenery ring direction, and the y flip
    // below reverses everything), so culling would drop parts of the map.
    const GLboolean cullWasOn = glIsEnabled(GL_CULL_FACE);
    glDisable(GL_CULL_FACE);
    GLint oldPolygonMode[2];
    glGetIntegerv(GL_POLYGON_MODE, oldPolygonMode);
    glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);

    glPushMatrix();
    // ImGui: origin top-left, y down -> boxels: origin bottom-left, y up
    glTranslatef(static_cast<GLfloat>(left), static_cast<GLfloat>(top), 0.0f);
    glScalef(1.0f, -1.0f, 1.0f);

    const auto fl = static_cast<float>(left), ft = static_cast<float>(top);
    // Window-local rectangle (ImGui coordinates, y down) -> glScissor in pixels
    auto scissor = [&](float x0, float y0, float x1, float y1) {
        const ImVec2 p0 = toPixel(fl + x0, ft - y1);
        const ImVec2 p1 = toPixel(fl + x1, ft - y0);
        glScissor(static_cast<GLint>(std::floor(std::min(p0.x, p1.x))),
                  static_cast<GLint>(std::floor(std::min(p0.y, p1.y))),
                  static_cast<GLsizei>(std::ceil(std::abs(p1.x - p0.x))),
                  static_cast<GLsizei>(std::ceil(std::abs(p1.y - p0.y))));
    };

    glEnableClientState(GL_VERTEX_ARRAY);
    scissor(0, 0, data->DisplaySize.x, data->DisplaySize.y);
    const bool masked = beginCornerMask(data->DisplaySize.x, data->DisplaySize.y);
    glEnableClientState(GL_TEXTURE_COORD_ARRAY);
    glEnableClientState(GL_COLOR_ARRAY);

    for (const ImDrawList *list : data->CmdLists) {
        const ImDrawVert *vtx = list->VtxBuffer.Data;
        const ImDrawIdx *idx = list->IdxBuffer.Data;
        for (const ImDrawCmd &cmd : list->CmdBuffer) {
            if (cmd.UserCallback) {
                if (cmd.UserCallback != ImDrawCallback_ResetRenderState) {
                    cmd.UserCallback(list, &cmd);
                }
                continue;
            }
            if (cmd.ClipRect.z <= cmd.ClipRect.x || cmd.ClipRect.w <= cmd.ClipRect.y) {
                continue;
            }
            scissor(cmd.ClipRect.x, cmd.ClipRect.y, cmd.ClipRect.z, cmd.ClipRect.w);

            const ImDrawVert *v = vtx + cmd.VtxOffset;
            glVertexPointer(2, GL_FLOAT, sizeof(ImDrawVert), reinterpret_cast<const char *>(v) + offsetof(ImDrawVert, pos));
            glTexCoordPointer(2, GL_FLOAT, sizeof(ImDrawVert), reinterpret_cast<const char *>(v) + offsetof(ImDrawVert, uv));
            glColorPointer(4, GL_UNSIGNED_BYTE, sizeof(ImDrawVert), reinterpret_cast<const char *>(v) + offsetof(ImDrawVert, col));

            XPLMBindTexture2d(static_cast<int>(cmd.GetTexID()), 0);
            static_assert(sizeof(ImDrawIdx) == 4, "imconfig_aptnav.h: 32-bit indices expected");
            glDrawElements(GL_TRIANGLES, static_cast<GLsizei>(cmd.ElemCount), GL_UNSIGNED_INT, idx + cmd.IdxOffset);
        }
    }

    if (masked) {
        endCornerMask();
    }
    glDisableClientState(GL_COLOR_ARRAY);
    glDisableClientState(GL_TEXTURE_COORD_ARRAY);
    glDisableClientState(GL_VERTEX_ARRAY);
    glPopMatrix();

    glPolygonMode(GL_FRONT, static_cast<GLenum>(oldPolygonMode[0]));
    glPolygonMode(GL_BACK, static_cast<GLenum>(oldPolygonMode[1]));
    if (cullWasOn) {
        glEnable(GL_CULL_FACE);
    }
    glScissor(oldScissor[0], oldScissor[1], oldScissor[2], oldScissor[3]);
    if (!scissorWasOn) {
        glDisable(GL_SCISSOR_TEST);
    }
}

// --- rounded corners ---------------------------------------------------------

// Called with the window's matrices set (ImGui coordinates, y down), the
// scissor on the whole window and only GL_VERTEX_ARRAY enabled.
bool ImGuiXpWindow::beginCornerMask(float width, float height)
{
    const float r = std::min({cornerRadius_, width * 0.5f, height * 0.5f});
    if (r < 0.5f) {
        return false;
    }
    GLint bits = 0;
    glGetIntegerv(GL_STENCIL_BITS, &bits);
    if (bits <= 0) {
        if (!noStencilLogged_) {
            noStencilLogged_ = true;
            XPLMDebugString("[AptNavNG] no stencil buffer: window corners are not clipped\n");
        }
        return false;
    }

    StencilState &s = savedStencil_;
    s.enabled = glIsEnabled(GL_STENCIL_TEST);
    glGetBooleanv(GL_COLOR_WRITEMASK, s.colorMask);
    glGetIntegerv(GL_STENCIL_FUNC, &s.func);
    glGetIntegerv(GL_STENCIL_REF, &s.ref);
    glGetIntegerv(GL_STENCIL_VALUE_MASK, &s.valueMask);
    glGetIntegerv(GL_STENCIL_FAIL, &s.fail);
    glGetIntegerv(GL_STENCIL_PASS_DEPTH_FAIL, &s.zFail);
    glGetIntegerv(GL_STENCIL_PASS_DEPTH_PASS, &s.zPass);
    glGetIntegerv(GL_STENCIL_WRITEMASK, &s.writeMask);
    glGetIntegerv(GL_STENCIL_CLEAR_VALUE, &s.clear);

    // Clear the stencil inside the window (the scissor limits the clear)
    glStencilMask(0xFF);
    glClearStencil(0);
    glClear(GL_STENCIL_BUFFER_BIT);

    // Rounded rectangle as a triangle fan around the centre -> stencil 1
    constexpr int kMaxPoints = 4 * 25 + 2;
    GLfloat pts[2 * kMaxPoints];
    int n = 0;
    auto add = [&](float x, float y) {
        pts[2 * n] = x;
        pts[2 * n + 1] = y;
        ++n;
    };
    add(width * 0.5f, height * 0.5f);
    const int seg = std::clamp(static_cast<int>(r / 2.0f), 4, 24);
    const float cx[] = {r, width - r, width - r, r}, cy[] = {r, r, height - r, height - r};
    for (int c = 0; c < 4; ++c) {               // top-left, top-right, bottom-right, bottom-left
        const float a0 = std::numbers::pi_v<float> * (1.0f + 0.5f * static_cast<float>(c));
        for (int i = 0; i <= seg; ++i) {
            const float a = a0 + std::numbers::pi_v<float> * 0.5f * static_cast<float>(i) / static_cast<float>(seg);
            add(cx[c] + r * std::cos(a), cy[c] + r * std::sin(a));
        }
    }
    add(pts[2], pts[3]);                        // close the fan

    glEnable(GL_STENCIL_TEST);
    glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
    glStencilFunc(GL_ALWAYS, 1, 0xFF);
    glStencilOp(GL_KEEP, GL_KEEP, GL_REPLACE);
    glVertexPointer(2, GL_FLOAT, 0, pts);
    glDrawArrays(GL_TRIANGLE_FAN, 0, n);

    // Draw the frame only where the stencil is 1, leave the stencil alone
    glColorMask(s.colorMask[0], s.colorMask[1], s.colorMask[2], s.colorMask[3]);
    glStencilFunc(GL_EQUAL, 1, 0xFF);
    glStencilOp(GL_KEEP, GL_KEEP, GL_KEEP);
    glStencilMask(0);
    return true;
}

void ImGuiXpWindow::endCornerMask()
{
    const StencilState &s = savedStencil_;
    glStencilFunc(static_cast<GLenum>(s.func), s.ref, static_cast<GLuint>(s.valueMask));
    glStencilOp(static_cast<GLenum>(s.fail), static_cast<GLenum>(s.zFail), static_cast<GLenum>(s.zPass));
    glStencilMask(static_cast<GLuint>(s.writeMask));
    glClearStencil(s.clear);
    if (!s.enabled) {
        glDisable(GL_STENCIL_TEST);
    }
}

} // namespace aptnav
