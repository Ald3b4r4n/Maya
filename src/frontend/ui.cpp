// Maya - the menu: Home, Cheats, Controls, Settings, About (Dear ImGui)
// Adapted from ThunderMan's launcher (same author, same look).
#include "frontend/app.h"
#include "frontend/cheats.h"
#include "frontend/i18n.h"
#include "frontend/path_util.h"
#include "runtime/savestate.h"
#include "imgui.h"
#include "imgui_internal.h"
#if defined(__ANDROID__)
#include "frontend/android.h"
#endif
#include <algorithm>
#include <cctype>
#include <cfloat>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <vector>

#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_JPEG
#define STBI_NO_STDIO
#define STBI_NO_THREAD_LOCALS
#include "stb_image.h"
#include "frontend/res/maya_art.h"

namespace maya {

namespace {

// ---------------------------------------------------------------- palette
// Night glass: near-black navy behind, translucent violet panels with lit
// violet-to-blue rims, white type, and a violet-to-blue gradient for what matters.
constexpr ImU32 rgba(int r, int g, int b, int a = 255) { return IM_COL32(r, g, b, a); }
const ImVec4 kText{0.95f, 0.95f, 1.00f, 1.0f};
const ImVec4 kMuted{0.60f, 0.62f, 0.80f, 1.0f};
const ImVec4 kAccent{0.74f, 0.65f, 1.00f, 1.0f};
const ImVec4 kCyan{0.47f, 0.76f, 1.00f, 1.0f};
const ImVec4 kDanger{1.00f, 0.46f, 0.52f, 1.0f};
const ImVec4 kGood{0.46f, 0.90f, 0.64f, 1.0f};
const ImU32 kSidebar = rgba(13, 12, 30, 240);
const ImU32 kContent = rgba(9, 9, 22);
const ImU32 kPanel = rgba(30, 27, 64, 215);
const ImU32 kPanelHi = rgba(46, 40, 98, 235);
const ImU32 kLine = rgba(70, 62, 130, 150);
const ImU32 kRim = rgba(126, 108, 255, 95);    // lit glass edge
const ImU32 kAccentU = rgba(176, 150, 255);     // violet
const ImU32 kViolet = rgba(138, 90, 255);       // gradient start
const ImU32 kBlue = rgba(62, 126, 255);         // gradient end
const ImU32 kSelCard = rgba(48, 36, 104, 235);  // a card that is on, or current


const char* const kPageNames[PAGE_COUNT] = {"Home", "Save states", "Cheats", "Controls", "Settings", "About"};


ImVec4 col4(ImU32 c) { return ImGui::ColorConvertU32ToFloat4(c); }
ImU32 ui_col(ImU32 c) { return ImGui::GetColorU32(c); }  // with the style alpha (disabled items fade)

// Rounded rectangle filled with a gradient from c0 (at a) to c1, along `dir`
// ((1,0) across, (0,1) down, (1,1) diagonal). `alpha` scales the whole fill.
void fill_gradient(ImDrawList* dl, ImVec2 a, ImVec2 b, ImU32 c0, ImU32 c1, float round, ImVec2 dir = ImVec2(1, 0),
                   float alpha = 1.0f) {
    const int v0 = dl->VtxBuffer.Size;
    dl->AddRectFilled(a, b, ui_col(IM_COL32(255, 255, 255, int(255 * std::clamp(alpha, 0.0f, 1.0f)))), round);
    ImGui::ShadeVertsLinearColorGradientKeepAlpha(dl, v0, dl->VtxBuffer.Size, a,
                                                  ImVec2(a.x + (b.x - a.x) * dir.x, a.y + (b.y - a.y) * dir.y), c0, c1);
}

// Soft halo around a rounded rectangle.
void glow(ImDrawList* dl, ImVec2 a, ImVec2 b, float round, float spread, int r, int g, int bl, int alpha) {
    for (int i = 6; i >= 1; i--) {
        const float e = spread * i / 6.0f;
        dl->AddRectFilled(ImVec2(a.x - e, a.y - e), ImVec2(b.x + e, b.y + e), ui_col(rgba(r, g, bl, alpha / 6)), round + e);
    }
}

void apply_theme(float scale) {
    ImGuiStyle& st = ImGui::GetStyle();
    st = ImGuiStyle();
    st.WindowRounding = 0;
    st.ChildRounding = 14;
    st.FrameRounding = 10;
    st.PopupRounding = 14;
    st.GrabRounding = 10;
    st.TabRounding = 8;
    st.ScrollbarRounding = 10;
    st.WindowBorderSize = 0;
    st.ChildBorderSize = 1;
    st.PopupBorderSize = 1;
    st.FrameBorderSize = 1;
    st.WindowPadding = ImVec2(0, 0);
    st.FramePadding = ImVec2(14, 9);
    st.ItemSpacing = ImVec2(10, 10);
    st.ItemInnerSpacing = ImVec2(8, 6);
    st.ScrollbarSize = 10;
    st.GrabMinSize = 18;
    ImVec4* c = st.Colors;
    c[ImGuiCol_Text] = kText;
    c[ImGuiCol_TextDisabled] = kMuted;
    c[ImGuiCol_WindowBg] = col4(kContent);
    c[ImGuiCol_ChildBg] = ImVec4(0, 0, 0, 0);
    c[ImGuiCol_PopupBg] = col4(rgba(20, 18, 46, 250));
    c[ImGuiCol_Border] = col4(kRim);
    c[ImGuiCol_FrameBg] = col4(rgba(24, 22, 54, 230));
    c[ImGuiCol_FrameBgHovered] = col4(rgba(38, 34, 82, 240));
    c[ImGuiCol_FrameBgActive] = col4(rgba(52, 44, 112, 250));
    c[ImGuiCol_Button] = col4(rgba(36, 32, 78, 235));
    c[ImGuiCol_ButtonHovered] = col4(rgba(54, 46, 116, 245));
    c[ImGuiCol_ButtonActive] = col4(rgba(92, 70, 190, 255));
    c[ImGuiCol_Header] = col4(rgba(36, 32, 78, 235));
    c[ImGuiCol_HeaderHovered] = col4(rgba(54, 46, 116, 245));
    c[ImGuiCol_HeaderActive] = col4(rgba(92, 70, 190, 255));
    c[ImGuiCol_CheckMark] = kAccent;
    c[ImGuiCol_SliderGrab] = col4(rgba(150, 122, 255));
    c[ImGuiCol_SliderGrabActive] = kCyan;
    c[ImGuiCol_Separator] = col4(kLine);
    c[ImGuiCol_ScrollbarBg] = ImVec4(0, 0, 0, 0);
    c[ImGuiCol_ScrollbarGrab] = col4(rgba(80, 70, 150, 200));
    c[ImGuiCol_ScrollbarGrabHovered] = col4(rgba(110, 96, 200, 220));
    c[ImGuiCol_ScrollbarGrabActive] = col4(rgba(140, 120, 240, 240));
    c[ImGuiCol_TableHeaderBg] = col4(rgba(30, 27, 64, 215));
    c[ImGuiCol_TableBorderLight] = col4(kLine);
    c[ImGuiCol_TableBorderStrong] = col4(kLine);
    c[ImGuiCol_TableRowBgAlt] = ImVec4(1, 1, 1, 0.03f);
    c[ImGuiCol_NavCursor] = kCyan;
    c[ImGuiCol_TextSelectedBg] = ImVec4(0.55f, 0.45f, 1.0f, 0.35f);
    c[ImGuiCol_ModalWindowDimBg] = ImVec4(0.02f, 0.02f, 0.07f, 0.65f);
    st.ScaleAllSizes(scale);
    st.FontSizeBase = 17.0f;
    st.FontScaleMain = scale;
}

// ---------------------------------------------------------------- widgets

void section_title(App& app, const char* text, const char* sub = nullptr) {
    const float s = app.ui_scale;
    ImGui::Dummy(ImVec2(0, 8 * s));
    ImGui::PushFont(app.font_bold, 14.0f);
    ImGui::PushStyleColor(ImGuiCol_Text, kAccent);
    ImGui::TextUnformatted(text);
    ImGui::PopStyleColor();
    ImGui::PopFont();
    if (sub) {
        ImGui::PushStyleColor(ImGuiCol_Text, kMuted);
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextUnformatted(sub);
        ImGui::PopTextWrapPos();
        ImGui::PopStyleColor();
    }
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float w = ImGui::GetContentRegionAvail().x, h = std::max(1.0f, 1.5f * s);
    ImGui::GetWindowDrawList()->AddRectFilledMultiColor(p, ImVec2(p.x + w, p.y + h), rgba(150, 118, 255, 200), rgba(70, 130, 255, 0),
                                                        rgba(70, 130, 255, 0), rgba(150, 118, 255, 200));
    ImGui::Dummy(ImVec2(0, 4 * s));
}

// Equal-width segmented control. Returns true when the value changed.
bool segmented(const char* id, const char* const* labels, int count, int* value, float width = 0) {
    ImGui::PushID(id);
    const float avail = width > 0 ? width : ImGui::GetContentRegionAvail().x;
    const float sp = 6.0f * ImGui::GetStyle().FontScaleMain;
    const float bw = (avail - sp * (count - 1)) / count, h = ImGui::GetFrameHeight();
    const float round = ImGui::GetStyle().FrameRounding;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    bool changed = false;
    for (int i = 0; i < count; i++) {
        if (i) ImGui::SameLine(0, sp);
        ImGui::PushID(i);
        const ImVec2 p = ImGui::GetCursorScreenPos(), q(p.x + bw, p.y + h);
        const bool sel = *value == i;
        if (ImGui::InvisibleButton("seg", ImVec2(bw, h)) && !sel) { *value = i; changed = true; }
        const bool hov = ImGui::IsItemHovered(), held = ImGui::IsItemActive();
        if (sel) {
            fill_gradient(dl, p, q, kViolet, kBlue, round);
            dl->AddRect(p, q, ui_col(rgba(206, 192, 255, 150)), round, 1.0f);
        } else {
            dl->AddRectFilled(p, q, ui_col(held ? rgba(62, 52, 134, 245) : hov ? kPanelHi : kPanel), round);
            dl->AddRect(p, q, ui_col(kRim), round, 1.0f);
        }
        const ImVec2 ts = ImGui::CalcTextSize(labels[i]);
        ImGui::PushClipRect(p, q, true);
        dl->AddText(ImVec2(p.x + std::max((bw - ts.x) * 0.5f, 4.0f), p.y + (h - ts.y) * 0.5f),
                    ui_col(sel ? rgba(255, 255, 255) : rgba(206, 208, 236)), labels[i]);
        ImGui::PopClipRect();
        ImGui::PopID();
    }
    ImGui::PopID();
    return changed;
}

// Pill-shaped on/off switch.
bool toggle(const char* id, bool* v) {
    const float h = ImGui::GetFrameHeight() * 0.78f, w = h * 1.9f;
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float yoff = (ImGui::GetFrameHeight() - h) * 0.5f;
    bool changed = false;
    if (ImGui::InvisibleButton(id, ImVec2(w, ImGui::GetFrameHeight()))) { *v = !*v; changed = true; }
    const bool hov = ImGui::IsItemHovered() || ImGui::IsItemFocused();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 a(p.x, p.y + yoff), b(p.x + w, p.y + yoff + h);
    if (*v) {
        glow(dl, a, b, h * 0.5f, h * 0.18f, 130, 100, 255, 90);
        fill_gradient(dl, a, b, kViolet, kBlue, h * 0.5f);
    } else {
        dl->AddRectFilled(a, b, ui_col(hov ? kPanelHi : rgba(26, 24, 58, 235)), h * 0.5f);
        dl->AddRect(a, b, ui_col(kRim), h * 0.5f, 1.0f);
    }
    const float r = h * 0.5f - 3.0f;
    const float cx = *v ? b.x - h * 0.5f : a.x + h * 0.5f;
    dl->AddCircleFilled(ImVec2(cx, a.y + h * 0.5f + 1.5f), r, ui_col(rgba(0, 0, 0, 90)));
    dl->AddCircleFilled(ImVec2(cx, a.y + h * 0.5f), r, ui_col(*v ? rgba(255, 255, 255) : rgba(160, 164, 200)));
    return changed;
}

// Two-column "label / description ... control" settings row.
bool begin_rows(const char* id) {
    if (!ImGui::BeginTable(id, 2, ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_PadOuterX)) return false;
    ImGui::TableSetupColumn("label", ImGuiTableColumnFlags_WidthStretch, 1.0f);
    ImGui::TableSetupColumn("control", ImGuiTableColumnFlags_WidthStretch, 1.15f);
    return true;
}
void row(const char* label, const char* desc = nullptr) {
    ImGui::TableNextRow();
    ImGui::TableSetColumnIndex(0);
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(label);
    if (desc) {
        ImGui::PushStyleColor(ImGuiCol_Text, kMuted);
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextUnformatted(desc);
        ImGui::PopTextWrapPos();
        ImGui::PopStyleColor();
    }
    ImGui::TableSetColumnIndex(1);
    ImGui::SetNextItemWidth(-FLT_MIN);
}

void muted(const char* fmt, ...) IM_FMTARGS(1);
void muted(const char* fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    ImGui::PushStyleColor(ImGuiCol_Text, kMuted);
    ImGui::TextV(fmt, ap);
    ImGui::PopStyleColor();
    va_end(ap);
}

// Small rounded status label with a coloured dot.
void chip(App& app, const char* text, ImU32 dot) {
    const float s = app.ui_scale;
    ImGui::PushFont(app.font_body, 14.0f);
    const ImVec2 ts = ImGui::CalcTextSize(text);
    const float px = 11 * s, py = 5 * s, dr = 3.5f * s;
    const ImVec2 size(ts.x + px * 2 + dr * 3, ts.y + py * 2);
    const ImVec2 p = ImGui::GetCursorScreenPos(), q(p.x + size.x, p.y + size.y);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(p, q, rgba(26, 24, 60, 215), size.y * 0.5f);
    dl->AddRect(p, q, kRim, size.y * 0.5f, 1.0f);
    dl->AddCircleFilled(ImVec2(p.x + px + dr, p.y + size.y * 0.5f), dr * 1.9f, (dot & ~IM_COL32_A_MASK) | (40u << IM_COL32_A_SHIFT));
    dl->AddCircleFilled(ImVec2(p.x + px + dr, p.y + size.y * 0.5f), dr, dot);
    dl->AddText(ImVec2(p.x + px + dr * 3.2f, p.y + py), rgba(222, 224, 246), text);
    ImGui::Dummy(size);
    ImGui::PopFont();
}

// Glass card: a translucent panel with a lit rim; its height follows the content.
void card_begin(App& app, const char* id, bool on = false) {
    const float s = app.ui_scale;
    ImGui::PushStyleColor(ImGuiCol_ChildBg, col4(on ? kSelCard : kPanel));
    ImGui::PushStyleColor(ImGuiCol_Border, col4(on ? rgba(170, 146, 255, 170) : kRim));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(18 * s, 14 * s));
    ImGui::BeginChild(id, ImVec2(0, 0), ImGuiChildFlags_AutoResizeY | ImGuiChildFlags_AlwaysUseWindowPadding | ImGuiChildFlags_Borders);
}
void card_end() {
    ImGui::EndChild();
    ImGui::PopStyleVar();
    ImGui::PopStyleColor(2);
}
void card_label(App& app, const char* text) {
    ImGui::PushFont(app.font_bold, 13.0f);
    ImGui::PushStyleColor(ImGuiCol_Text, kAccent);
    ImGui::TextUnformatted(text);
    ImGui::PopStyleColor();
    ImGui::PopFont();
}

// The art of Maya (art/maya.jpg, 600 x 800 inside the program), made a texture once
SDL_Texture* g_art = nullptr;
float g_art_aspect = 0.75f;

void load_art(SDL_Renderer* ren) {
    static bool tried = false;
    if (tried || !ren) return;
    tried = true;
    int w = 0, h = 0, n = 0;
    unsigned char* px = stbi_load_from_memory(res::maya_art_jpg, int(sizeof(res::maya_art_jpg)), &w, &h, &n, 4);
    if (!px) return;
    g_art = SDL_CreateTexture(ren, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STATIC, w, h);
    if (g_art) {
        SDL_UpdateTexture(g_art, nullptr, px, w * 4);
        SDL_SetTextureBlendMode(g_art, SDL_BLENDMODE_BLEND);
        SDL_SetTextureScaleMode(g_art, SDL_SCALEMODE_LINEAR);
        g_art_aspect = float(w) / float(h);
    }
    stbi_image_free(px);
}

ImTextureID art_id() { return ImTextureID(intptr_t(g_art)); }

// Maya at the right of the window, her left edge fading into the backdrop
void draw_art(ImDrawList* dl, ImVec2 a, ImVec2 b) {
    if (!g_art) return;
    const float h = b.y - a.y, w = std::min(h * g_art_aspect, (b.x - a.x) * 0.62f);
    // the picture keeps its shape: crop its sides when the space is narrow
    const float vis = w / (h * g_art_aspect), u0 = 0.5f - vis * 0.5f + (1.0f - vis) * 0.2f, u1 = u0 + vis;
    const ImVec2 p(b.x - w, a.y);
    // a grid of quads whose alpha falls to 0 at the left and bottom edges
    const int nx = 8, ny = 8;
    auto alpha = [&](float fx, float fy) {
        const float l = std::clamp(fx / 0.45f, 0.0f, 1.0f), d = std::clamp((1.0f - fy) / 0.22f, 0.0f, 1.0f);
        const float k = l * l * (3 - 2 * l) * (d * d * (3 - 2 * d));
        return rgba(255, 255, 255, int(235 * k));
    };
    dl->PushTexture(art_id());
    dl->PrimReserve(nx * ny * 6, (nx + 1) * (ny + 1));
    const ImDrawIdx base = ImDrawIdx(dl->_VtxCurrentIdx);
    for (int j = 0; j <= ny; j++)
        for (int i = 0; i <= nx; i++) {
            const float fx = float(i) / nx, fy = float(j) / ny;
            dl->PrimWriteVtx(ImVec2(p.x + w * fx, p.y + h * fy), ImVec2(u0 + (u1 - u0) * fx, fy), alpha(fx, fy));
        }
    for (int j = 0; j < ny; j++)
        for (int i = 0; i < nx; i++) {
            const ImDrawIdx v = ImDrawIdx(base + j * (nx + 1) + i);
            dl->PrimWriteIdx(v); dl->PrimWriteIdx(ImDrawIdx(v + 1)); dl->PrimWriteIdx(ImDrawIdx(v + nx + 2));
            dl->PrimWriteIdx(v); dl->PrimWriteIdx(ImDrawIdx(v + nx + 2)); dl->PrimWriteIdx(ImDrawIdx(v + nx + 1));
        }
    dl->PopTexture();
}

// The Maya mark: her face on a rounded tile with a violet rim.
void draw_logo(ImDrawList* dl, ImVec2 p, float s) {
    const ImVec2 q(p.x + s, p.y + s);
    const float round = s * 0.26f;
    glow(dl, p, q, round, s * 0.22f, 130, 96, 255, 110);
    if (g_art) {
        // the face in art/maya.jpg: (300, 175) - (540, 415) of 864 x 1152
        dl->AddImageRounded(art_id(), p, q, ImVec2(300 / 864.0f, 175 / 1152.0f), ImVec2(540 / 864.0f, 415 / 1152.0f),
                            rgba(255, 255, 255), round);
        dl->AddRect(p, q, rgba(170, 130, 255, 230), round, std::max(1.2f, s * 0.035f));
        return;
    }
    fill_gradient(dl, p, q, rgba(156, 96, 255), rgba(52, 120, 255), round, ImVec2(1, 1));
    dl->AddRectFilled(ImVec2(p.x + s * 0.08f, p.y + s * 0.06f), ImVec2(q.x - s * 0.08f, p.y + s * 0.46f), rgba(255, 255, 255, 30), round * 0.8f);
    dl->AddRect(p, q, rgba(220, 210, 255, 120), round, 1.2f);
    const ImVec2 c(p.x + s * 0.5f, p.y + s * 0.5f);
    // the shell: a tilted ellipse, its back half behind the core
    auto ring = [&](bool front) {
        const int n = 40;
        ImVec2 pts[n + 1];
        int k = 0;
        for (int i = 0; i <= n; i++) {
            const float a = (front ? 0.0f : 3.14159265f) + 3.14159265f * i / n;
            const float x = std::cos(a) * s * 0.40f, y = std::sin(a) * s * 0.13f;
            const float ca = std::cos(-0.42f), sa = std::sin(-0.42f);
            pts[k++] = ImVec2(c.x + x * ca - y * sa, c.y + x * sa + y * ca);
        }
        dl->AddPolyline(pts, k, rgba(255, 255, 255, front ? 235 : 120), std::max(1.2f, s * 0.05f));
    };
    ring(false);
    dl->AddCircleFilled(c, s * 0.21f, rgba(255, 255, 255, 245), 32);
    dl->AddCircleFilled(ImVec2(c.x - s * 0.05f, c.y - s * 0.05f), s * 0.08f, rgba(206, 220, 255, 255), 24);
    ring(true);
}
// Page icons for the sidebar, drawn with lines so they stay sharp at any size.
void draw_page_icon(ImDrawList* dl, int page, ImVec2 c, float r, ImU32 col) {
    const float t = std::max(1.4f, r * 0.16f);
    auto P = [&](float x, float y) { return ImVec2(c.x + x * r, c.y + y * r); };
    switch (page) {
    case PAGE_HOME:
        dl->PathLineTo(P(-1.0f, -0.02f)); dl->PathLineTo(P(0.0f, -0.95f)); dl->PathLineTo(P(1.0f, -0.02f));
        dl->PathStroke(col, t);
        dl->PathLineTo(P(-0.68f, -0.32f)); dl->PathLineTo(P(-0.68f, 0.88f)); dl->PathLineTo(P(0.68f, 0.88f)); dl->PathLineTo(P(0.68f, -0.32f));
        dl->PathStroke(col, t);
        dl->AddRectFilled(P(-0.2f, 0.28f), P(0.2f, 0.88f), col, r * 0.06f);
        break;
    case PAGE_STATES:  // a floppy disk
        dl->PathLineTo(P(-0.85f, -0.85f)); dl->PathLineTo(P(0.5f, -0.85f)); dl->PathLineTo(P(0.85f, -0.5f));
        dl->PathLineTo(P(0.85f, 0.85f)); dl->PathLineTo(P(-0.85f, 0.85f));
        dl->PathStroke(col, t, ImDrawFlags_Closed);
        dl->AddRectFilled(P(-0.45f, -0.85f), P(0.35f, -0.35f), col, r * 0.05f);
        dl->AddRect(P(-0.5f, 0.15f), P(0.5f, 0.85f), col, r * 0.05f, t);
        break;
    case PAGE_CHEATS: {
        const ImVec2 star[] = {P(0.0f, -1.0f), P(0.22f, -0.22f), P(1.0f, 0.0f), P(0.22f, 0.22f),
                               P(0.0f, 1.0f),  P(-0.22f, 0.22f), P(-1.0f, 0.0f), P(-0.22f, -0.22f)};
        dl->AddConcavePolyFilled(star, 8, col);
        dl->AddCircleFilled(P(0.72f, -0.72f), r * 0.14f, col);
        break;
    }
    case PAGE_CONTROLS:  // a controller
        dl->AddRect(P(-1.0f, -0.52f), P(1.0f, 0.62f), col, r * 0.5f, t);
        dl->AddLine(P(-0.72f, 0.05f), P(-0.28f, 0.05f), col, t);
        dl->AddLine(P(-0.5f, -0.17f), P(-0.5f, 0.27f), col, t);
        dl->AddCircleFilled(P(0.42f, -0.04f), r * 0.12f, col);
        dl->AddCircleFilled(P(0.66f, 0.2f), r * 0.12f, col);
        break;
    case PAGE_SETTINGS:  // a gear
        for (int i = 0; i < 8; i++) {
            const float a = i * 3.14159265f / 4.0f;
            dl->AddLine(P(std::cos(a) * 0.55f, std::sin(a) * 0.55f), P(std::cos(a) * 0.98f, std::sin(a) * 0.98f), col, t * 2.0f);
        }
        dl->AddCircle(c, r * 0.6f, col, 32, t * 1.6f);
        dl->AddCircle(c, r * 0.22f, col, 16, t);
        break;
    case PAGE_ABOUT:  // "i" in a circle
        dl->AddCircle(c, r * 0.95f, col, 32, t);
        dl->AddCircleFilled(P(0.0f, -0.45f), t * 0.95f, col);
        dl->AddLine(P(0.0f, -0.12f), P(0.0f, 0.55f), col, t * 1.2f);
        break;
    default: break;
    }
}
// ---------------------------------------------------------------- backdrop
// Procedural launcher background: a night sky, and the Core with the world's
// shells turning slowly around it.

uint32_t hash32(uint32_t x) {
    x ^= x >> 16; x *= 0x7FEB352Du;
    x ^= x >> 15; x *= 0x846CA68Bu;
    x ^= x >> 16;
    return x;
}
float frand(uint32_t seed) { return float(hash32(seed) & 0xFFFFFF) / float(0x1000000); }

void draw_backdrop(ImDrawList* dl, ImVec2 a, ImVec2 b, double t) {
    const float w = b.x - a.x, h = b.y - a.y, ft = float(t);
    dl->AddRectFilledMultiColor(a, b, rgba(8, 8, 22), rgba(10, 10, 30), rgba(26, 14, 56), rgba(12, 12, 38));
    auto halo = [&](float cx, float cy, float r, int cr, int cg, int cb, int alpha) {
        for (int i = 14; i >= 1; i--) dl->AddCircleFilled(ImVec2(cx, cy), r * i / 14.0f, rgba(cr, cg, cb, alpha), 64);
    };
    halo(a.x + w * (0.28f + 0.06f * std::cos(ft * 0.09f)), a.y + h * (0.30f + 0.04f * std::sin(ft * 0.12f)), h * 0.55f, 40, 110, 255, 6);

    for (uint32_t i = 0; i < 90; i++) {
        const float x = a.x + frand(i * 3 + 1) * w, y = a.y + frand(i * 3 + 2) * h;
        const float tw = 0.5f + 0.5f * std::sin(ft * (0.6f + frand(i * 7) * 1.8f) + float(i));
        dl->AddCircleFilled(ImVec2(x, y), 0.6f + frand(i * 11) * 1.2f, rgba(220, 225, 255, int(30 + 140 * tw)));
    }

    // The Core, low on the right, and the seven shells of the world turning around it
    const ImVec2 c(a.x + w * 0.86f, a.y + h * 0.16f);
    const float r0 = h * 0.07f;
    halo(c.x, c.y, h * 0.55f, 120, 80, 255, 9);
    halo(c.x, c.y, h * 0.22f, 150, 190, 255, 14);
    for (int k = 0; k < 7; k++) {
        const float rx = r0 * (2.0f + k * 1.15f), ry = rx * 0.34f;
        const float tilt = -0.30f + 0.04f * std::sin(ft * 0.05f + k);
        const float spin = ft * (0.10f - k * 0.011f) + k * 0.9f;
        const int n = 96;
        ImVec2 pts[n];
        for (int i = 0; i < n; i++) {
            const float ang = 6.2831853f * i / n;
            const float x = std::cos(ang) * rx, y = std::sin(ang) * ry;
            pts[i] = ImVec2(c.x + x * std::cos(tilt) - y * std::sin(tilt), c.y + x * std::sin(tilt) + y * std::cos(tilt));
        }
        dl->AddPolyline(pts, n, rgba(150, 128, 255, 70 - k * 6), 1.2f, ImDrawFlags_Closed);
        // a lit fragment of each shell (a continent riding it)
        const float ang = spin;
        const float x = std::cos(ang) * rx, y = std::sin(ang) * ry;
        const ImVec2 p(c.x + x * std::cos(tilt) - y * std::sin(tilt), c.y + x * std::sin(tilt) + y * std::cos(tilt));
        dl->AddCircleFilled(p, 2.2f + k * 0.3f, rgba(200, 186, 255, 150));
    }
    dl->AddCircleFilled(c, r0, rgba(236, 240, 255, 235), 48);
    dl->AddCircleFilled(c, r0 * 0.7f, rgba(255, 255, 255, 255), 48);
}

std::string now_stamp() {
    std::time_t t = std::time(nullptr);
    char buf[32];
    std::strftime(buf, sizeof(buf), "%Y%m%d-%H%M%S", std::localtime(&t));
    return buf;
}

// ---------------------------------------------------------------- pages

// Large rounded button; the primary one is lit with the violet-to-blue gradient.
bool big_button(App& app, const char* label, bool primary, ImVec2 size, bool play_icon = false) {
    const float s = app.ui_scale;
    const ImVec2 p0 = ImGui::GetCursorScreenPos();
    const bool pressed = ImGui::InvisibleButton(label, size);
    const bool hov = ImGui::IsItemHovered() || ImGui::IsItemFocused(), held = ImGui::IsItemActive();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float round = std::min(size.y * 0.5f, 22 * s), sink = held ? 2 * s : 0.0f;
    const ImVec2 p(p0.x, p0.y + sink), q(p0.x + size.x, p0.y + size.y + sink);
    if (primary) {
        const float pulse = 0.5f + 0.5f * std::sin(float(ImGui::GetTime()) * 2.2f);
        glow(dl, ImVec2(p.x, p.y + 4 * s), ImVec2(q.x, q.y + 4 * s), round, 16 * s, 120, 90, 255, int((hov ? 120 : 80) + 30 * pulse));
        fill_gradient(dl, p, q, held ? rgba(112, 70, 230) : rgba(144, 94, 255), held ? rgba(46, 98, 230) : rgba(62, 128, 255), round);
        dl->AddRectFilled(ImVec2(p.x + round * 0.5f, p.y + size.y * 0.07f), ImVec2(q.x - round * 0.5f, p.y + size.y * 0.46f),
                          ui_col(rgba(255, 255, 255, hov ? 30 : 18)), round * 0.8f);
        dl->AddRect(p, q, ui_col(rgba(214, 200, 255, 150)), round, 1.2f * s);
    } else {
        dl->AddRectFilled(p, q, ui_col(held ? rgba(62, 52, 132, 245) : hov ? kPanelHi : kPanel), round);
        dl->AddRect(p, q, ui_col(hov ? rgba(150, 130, 255, 170) : kRim), round, 1.2f * s);
    }
    ImGui::PushFont(app.font_title, primary && size.y >= 60 * s ? 27.0f : 18.0f);
    const ImVec2 ts = ImGui::CalcTextSize(label);
    float tx = p.x + (size.x - ts.x) * 0.5f;
    const float ty = p.y + (size.y - ts.y) * 0.5f;
    if (play_icon) {
        const float ic = ts.y * 0.5f, cy = p.y + size.y * 0.5f;
        tx += ic * 0.75f;
        const float ix = tx - ic * 1.6f;
        dl->AddTriangleFilled(ImVec2(ix, cy - ic * 0.62f), ImVec2(ix + ic * 1.0f, cy), ImVec2(ix, cy + ic * 0.62f), ui_col(rgba(255, 255, 255)));
    }
    dl->AddText(ImVec2(tx + 1, ty + 2), ui_col(rgba(20, 10, 60, primary ? 90 : 0)), label);
    dl->AddText(ImVec2(tx, ty), ui_col(rgba(255, 255, 255)), label);
    ImGui::PopFont();
    return pressed;
}
// ---------------------------------------------------------------- updates
// In-app updates on Android (Updater.java finds, downloads and installs a newer
// APK from the GitHub releases). On the desktop, MAYA_UPDATE_FAKE stands in for the
// updater's status to look at these screens: "state|version|progress|message|notes",
// with \n in the notes written as \\n.

enum { UPD_IDLE, UPD_CHECKING, UPD_CURRENT, UPD_AVAILABLE, UPD_DOWNLOADING, UPD_INSTALLING, UPD_ERROR };

struct UpdateView {
    int state = UPD_IDLE;
    std::string version, message, notes;
    int progress = 0;  // download, 0..1000; -1 when the size is unknown
};

bool updates_supported() {
#if defined(__ANDROID__)
    return true;
#else
    return std::getenv("MAYA_UPDATE_FAKE") != nullptr;
#endif
}

// The updater's state, read a few times a second.
const UpdateView& update_view() {
    static UpdateView v;
    static double next = -1.0;
    const double now = ImGui::GetTime();
    if (now < next) return v;
    next = now + 0.2;
    std::string raw;
    char sep = '\n';
#if defined(__ANDROID__)
    raw = android::update_status();
#else
    if (const char* f = std::getenv("MAYA_UPDATE_FAKE")) raw = f;
    sep = '|';
#endif
    std::string field[5];
    size_t at = 0;
    for (int i = 0; i < 5; i++) {
        const size_t e = i < 4 ? raw.find(sep, at) : std::string::npos;
        field[i] = raw.substr(at, e == std::string::npos ? std::string::npos : e - at);
        if (e == std::string::npos) break;
        at = e + 1;
    }
    if (sep != '\n')
        for (size_t p; (p = field[4].find("\\n")) != std::string::npos;) field[4].replace(p, 2, "\n");
    v.state = std::atoi(field[0].c_str());
    v.version = field[1];
    v.progress = std::atoi(field[2].c_str());
    v.message = field[3];
    v.notes = field[4];
    return v;
}

void update_check(bool manual) {
#if defined(__ANDROID__)
    android::update_check(manual);
#else
    (void)manual;
#endif
}

void update_install() {
#if defined(__ANDROID__)
    android::update_install();
#endif
}

// Cuts a UTF-8 string to about n bytes, on a character boundary.
std::string clip(std::string t, size_t n) {
    if (t.size() <= n) return t;
    while (n > 0 && (static_cast<unsigned char>(t[n]) & 0xC0) == 0x80) n--;
    t.resize(n);
    while (!t.empty() && t.back() == ' ') t.pop_back();
    return t + "...";
}

// The release notes (a CHANGELOG section in Markdown), shortened: the summary
// line and the first few top-level points.
void update_notes(const std::string& body, std::string* lead, std::vector<std::string>* items, size_t max_items) {
    lead->clear();
    items->clear();
    bool in_sub = false;
    size_t at = 0;
    while (at <= body.size()) {
        size_t e = body.find('\n', at);
        if (e == std::string::npos) e = body.size();
        std::string line = body.substr(at, e - at);
        at = e + 1;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        for (size_t p; (p = line.find("**")) != std::string::npos;) line.erase(p, 2);
        line.erase(std::remove(line.begin(), line.end(), '`'), line.end());
        size_t ind = 0;
        while (ind < line.size() && line[ind] == ' ') ind++;
        const std::string t = line.substr(ind);
        if (t.empty() || t[0] == '#') continue;
        const bool bullet = t.size() > 1 && (t[0] == '-' || t[0] == '*') && t[1] == ' ';
        if (bullet && ind == 0) {
            in_sub = false;
            if (items->size() >= max_items) break;
            items->push_back(t.substr(2));
        } else if (bullet) {
            in_sub = true;  // details of a point: left out
        } else if (ind > 0) {
            if (!in_sub && !items->empty()) items->back() += " " + t;
        } else if (items->empty()) {
            *lead += (lead->empty() ? "" : " ") + t;
        }
    }
    for (std::string& it : *items) it = clip(it, 150);
    *lead = clip(*lead, 200);
}

void update_notes_view(const UpdateView& u, size_t max_items) {
    std::string lead;
    std::vector<std::string> items;
    update_notes(u.notes, &lead, &items, max_items);
    ImGui::PushTextWrapPos(0.0f);
    if (!lead.empty()) ImGui::TextUnformatted(lead.c_str());
    ImGui::PushStyleColor(ImGuiCol_Text, kMuted);
    for (const std::string& it : items) {
        ImGui::Bullet();
        ImGui::TextUnformatted(it.c_str());
    }
    ImGui::PopStyleColor();
    ImGui::PopTextWrapPos();
}

// Download progress: a rounded track filled with the violet-to-blue gradient.
void update_progress(App& app, const UpdateView& u) {
    const float s = app.ui_scale;
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const ImVec2 size(ImGui::GetContentRegionAvail().x, 12 * s);
    const ImVec2 q(p.x + size.x, p.y + size.y);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float r = size.y * 0.5f;
    dl->AddRectFilled(p, q, rgba(16, 14, 40, 230), r);
    float x0 = p.x, x1;
    if (u.progress >= 0) {
        x1 = p.x + size.x * std::clamp(u.progress / 1000.0f, 0.0f, 1.0f);
    } else {  // size unknown: a segment sweeping across
        const float t = float(std::fmod(ImGui::GetTime() * 0.7, 1.0));
        x0 = p.x + (size.x * 1.3f) * t - size.x * 0.3f;
        x1 = x0 + size.x * 0.3f;
        x0 = std::max(x0, p.x);
        x1 = std::min(x1, q.x);
    }
    if (x1 - x0 > 2 * r) fill_gradient(dl, ImVec2(x0, p.y), ImVec2(x1, q.y), rgba(144, 94, 255), rgba(62, 128, 255), r);
    dl->AddRect(p, q, kRim, r, 1.0f);
    ImGui::Dummy(size);
    char buf[64];
    if (u.progress >= 0) std::snprintf(buf, sizeof(buf), tr("Downloading  %d%%"), u.progress / 10);
    else std::snprintf(buf, sizeof(buf), tr("Downloading..."));
    muted("%s", buf);
}

// What can be done now: install, follow the download, or read why it failed.
void update_actions(App& app, const UpdateView& u, bool* later) {
    const float s = app.ui_scale;
    const bool fresh_msg = u.message.empty() || u.message == "Version " + u.version + " is available.";
    switch (u.state) {
    case UPD_DOWNLOADING:
        update_progress(app, u);
        break;
    case UPD_INSTALLING:
        ImGui::PushStyleColor(ImGuiCol_Text, kAccent);
        ImGui::TextUnformatted(tr("Waiting for the installer: confirm the update on the Android screen."));
        ImGui::PopStyleColor();
        break;
    case UPD_AVAILABLE:
    case UPD_ERROR: {
        if (!fresh_msg) {
            ImGui::PushStyleColor(ImGuiCol_Text, u.state == UPD_ERROR ? kDanger : kAccent);
            ImGui::PushTextWrapPos(0.0f);
            ImGui::TextUnformatted(u.message.c_str());
            ImGui::PopTextWrapPos();
            ImGui::PopStyleColor();
        }
        const float bw = std::min(300 * s, ImGui::GetContentRegionAvail().x);
        if (big_button(app, u.state == UPD_ERROR ? tr("Try again") : tr("Download and install"), true,
                       ImVec2(bw, ImGui::GetFrameHeight() * 1.35f)))
            update_install();
        if (later) {
            ImGui::SameLine(0, 12 * s);
            if (big_button(app, tr("Later"), false, ImVec2(std::min(130 * s, ImGui::GetContentRegionAvail().x), ImGui::GetFrameHeight() * 1.35f)))
                *later = true;
        }
        break;
    }
    default:
        break;
    }
}

// Home: a card when a newer version is out.
void update_banner(App& app) {
    if (!updates_supported()) return;
    const UpdateView& u = update_view();
    static std::string dismissed;  // "Later": hidden until the next start
    const bool show = !u.version.empty() && dismissed != u.version &&
                      (u.state == UPD_AVAILABLE || u.state == UPD_DOWNLOADING || u.state == UPD_INSTALLING || u.state == UPD_ERROR);
    if (!show) return;
    const float s = app.ui_scale;
    card_begin(app, "update", true);
    card_label(app, tr("UPDATE AVAILABLE"));
    ImGui::PushFont(app.font_bold, 20.0f);
    ImGui::Text("Maya %s", u.version.c_str());
    ImGui::PopFont();
    ImGui::SameLine(0, 10 * s);
    ImGui::SetCursorPosY(ImGui::GetCursorPosY() + 3 * s);  // on the title's baseline
    muted(tr("you have %s"), MAYA_VERSION);
    update_notes_view(u, 3);
    ImGui::Dummy(ImVec2(0, 2 * s));
    bool later = false;
    update_actions(app, u, &later);
    if (later) dismissed = u.version;
    card_end();
    ImGui::Dummy(ImVec2(0, 2 * s));
}

// About: check by hand and see where things stand.
void update_panel(App& app) {
    if (!updates_supported()) return;
    const UpdateView& u = update_view();
    const float s = app.ui_scale;
    card_begin(app, "updates");
    card_label(app, tr("UPDATES"));
    if (app.launcher) {  // it installs every release itself; two updaters would fight
        muted(tr("Maya %s. RecompLauncher keeps Maya up to date."), MAYA_VERSION);
        card_end();
        ImGui::Dummy(ImVec2(0, 2 * s));
        return;
    }
    switch (u.state) {
    case UPD_IDLE: muted(tr("Maya %s. Looks for a new version on GitHub at start."), MAYA_VERSION); break;
    case UPD_CHECKING: muted(tr("Checking for updates...")); break;
    case UPD_CURRENT:
        ImGui::PushStyleColor(ImGuiCol_Text, kGood);
        ImGui::Text(tr("Maya %s is the latest version."), MAYA_VERSION);
        ImGui::PopStyleColor();
        break;
    default:
        if (!u.version.empty()) {
            ImGui::PushFont(app.font_bold, 18.0f);
            ImGui::Text(tr("Version %s is available"), u.version.c_str());
            ImGui::PopFont();
            update_notes_view(u, 4);
        }
        break;
    }
    if (u.version.empty() && u.state == UPD_ERROR) {
        ImGui::PushStyleColor(ImGuiCol_Text, kDanger);
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextUnformatted(u.message.c_str());
        ImGui::PopTextWrapPos();
        ImGui::PopStyleColor();
    } else {
        update_actions(app, u, nullptr);
    }
    ImGui::Dummy(ImVec2(0, 2 * s));
    const bool busy = u.state == UPD_CHECKING || u.state == UPD_DOWNLOADING || u.state == UPD_INSTALLING;
    ImGui::BeginDisabled(busy);
    if (ImGui::Button(u.state == UPD_CHECKING ? tr("Checking...") : tr("Check for updates"))) update_check(true);
    ImGui::EndDisabled();
    card_end();
    ImGui::Dummy(ImVec2(0, 2 * s));
}
// ---------------------------------------------------------------- pages

std::string fmt_duration(int secs) {
    char buf[32];
    if (secs >= 3600) std::snprintf(buf, sizeof(buf), tr("%d h %02d min"), secs / 3600, (secs / 60) % 60);
    else if (secs >= 60) std::snprintf(buf, sizeof(buf), tr("%d min"), secs / 60);
    else std::snprintf(buf, sizeof(buf), tr("%d s"), secs);
    return buf;
}

void page_home(App& app) {
    Config& c = app.cfg;
    const float s = app.ui_scale;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    app.check_game_dir();
    const bool ready = app.game_check.empty();

    // Title, white fading to lavender
    ImGui::PushFont(app.font_title, 54.0f);
    {
        const ImVec2 p = ImGui::GetCursorScreenPos();
        const char* t = "Septerra Core";
        const ImVec2 ts = ImGui::CalcTextSize(t);
        const int v0 = dl->VtxBuffer.Size;
        dl->AddText(p, IM_COL32_WHITE, t);
        ImGui::ShadeVertsLinearColorGradientKeepAlpha(dl, v0, dl->VtxBuffer.Size, p, ImVec2(p.x, p.y + ts.y), rgba(255, 255, 255),
                                                      rgba(180, 156, 255));
        ImGui::Dummy(ts);
    }
    ImGui::PopFont();
    muted(tr("Legacy of the Creator  \xC2\xB7  Windows version 1.04  \xC2\xB7  your own copy"));
    ImGui::Dummy(ImVec2(0, 2 * s));

    // Status chips
    const int ch = cheats::count(c);
    const char* pad = app.pad ? SDL_GetGamepadName(app.pad) : nullptr;
    char buf[96];
    chip(app, pad ? pad : app.touch_ui ? tr("Touch controls") : tr("Mouse and keyboard"), pad ? rgba(90, 222, 150) : rgba(176, 150, 255));
    ImGui::SameLine(0, 8 * s);
    std::snprintf(buf, sizeof(buf), ch == 1 ? tr("%d cheat on") : tr("%d cheats on"), ch);
    chip(app, buf, ch ? rgba(255, 196, 80) : rgba(110, 112, 150));
    ImGui::SameLine(0, 8 * s);
    std::snprintf(buf, sizeof(buf), "Maya %s", MAYA_VERSION);
    chip(app, buf, rgba(150, 120, 255));
    ImGui::Dummy(ImVec2(0, 6 * s));

    update_banner(app);

    // Game folder
    card_begin(app, "game");
    {
        const float x0 = ImGui::GetCursorPosX(), full = ImGui::GetContentRegionAvail().x;
        const float bw = std::min(220 * s, full * 0.4f);
        card_label(app, tr("GAME FOLDER"));
        ImGui::PushFont(app.font_bold, 19.0f);
        ImGui::PushStyleColor(ImGuiCol_Text, ready ? kText : kDanger);
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(ready ? tr("Septerra Core 1.04 found") : c.game_dir.empty() ? tr("No folder chosen") : tr("Not usable"));
        ImGui::PopStyleColor();
        ImGui::PopFont();
        ImGui::SameLine(x0 + full - bw);
        ImGui::BeginDisabled(app.booted);
        if (ImGui::Button(app.dialog_open ? tr("Choosing...") : tr("Choose folder..."), ImVec2(bw, 0))) app.open_folder_dialog();
        ImGui::EndDisabled();
        ImGui::PushTextWrapPos(x0 + full - bw - 16 * s);
        ImGui::PushStyleColor(ImGuiCol_Text, kMuted);
        if (!c.game_dir.empty()) ImGui::TextUnformatted(c.game_dir.c_str());
        if (!ready) ImGui::TextUnformatted(app.game_check.c_str());
        if (c.game_dir.empty() || !ready)
            ImGui::TextUnformatted(tr("The folder where your Septerra Core is installed (the GOG.com version): septerra.exe and its "
                                   ".db files. Maya runs that program; nothing leaves this device."));
        ImGui::PopStyleColor();
        ImGui::PopTextWrapPos();
        if (!app.boot_error.empty()) {
            ImGui::PushStyleColor(ImGuiCol_Text, kDanger);
            ImGui::TextWrapped("%s", app.boot_error.c_str());
            ImGui::PopStyleColor();
        }
    }
    card_end();
    ImGui::Dummy(ImVec2(0, 2 * s));

    // Last session
    card_begin(app, "last");
    card_label(app, tr("LAST SESSION"));
    if (!c.last_played.empty()) {
        ImGui::TextUnformatted(c.last_played.c_str());
        ImGui::SameLine();
        muted(tr("\xC2\xB7  %s  \xC2\xB7  %s in all"), fmt_duration(c.last_seconds).c_str(), fmt_duration(c.total_seconds).c_str());
    } else {
        muted(tr("First run: choose the game folder, then press Play. Your saves stay in the game folder."));
    }
    if (app.booted) {
        ImGui::PushStyleColor(ImGuiCol_Text, kAccent);
        ImGui::Text(tr("Playing for %s  \xC2\xB7  %.0f frames a second"), fmt_duration(int(app.play_seconds)).c_str(), app.fps);
        ImGui::PopStyleColor();
    }
    card_end();

    section_title(app, tr("PICTURE"), tr("Applied immediately. More in Settings."));
    const char* const kFilters[FILTER_COUNT] = {tr("Pixel"), tr("Smooth"), tr("Sharp"), "FSR", "xBR", "CRT"};
    if (segmented("filter", kFilters, FILTER_COUNT, &c.filter)) app.save_cfg();
    if (!app.touch_ui)
        muted(tr("F10 or the controller's View button: this menu  \xC2\xB7  F11: full screen"));

    // Action buttons, bottom right
    const ImVec2 play_size(270 * s, 74 * s);
    const ImVec2 avail = ImGui::GetContentRegionAvail();
    const float bottom_y = ImGui::GetCursorPosY() + std::max(avail.y - play_size.y - 30 * s, 16 * s);
    ImGui::SetCursorPosY(bottom_y);
    const float gap = 14 * s, right = 18 * s;
    if (app.booted) {
        const ImVec2 small(180 * s, play_size.y);
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + avail.x - play_size.x - small.x - gap - right);
        if (big_button(app, "Exit Maya", false, small)) ImGui::OpenPopup("exit?");
        ImGui::SameLine(0, gap);
        const bool resume = big_button(app, tr("RESUME"), true, play_size, true);
        if (ImGui::IsWindowAppearing()) ImGui::SetItemDefaultFocus();
        if (resume) app.set_menu(false);
        if (ImGui::BeginPopupModal("exit?", nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoTitleBar)) {
            ImGui::PushFont(app.font_bold, 18.0f);
            ImGui::TextUnformatted(tr("Exit Maya?"));
            ImGui::PopFont();
            muted(tr("Progress since your last save in the game is lost."));
            ImGui::Dummy(ImVec2(0, 6 * s));
            if (big_button(app, tr("Exit"), true, ImVec2(150 * s, ImGui::GetFrameHeight() * 1.3f))) app.req_exit = true;
            ImGui::SameLine(0, 10 * s);
            if (big_button(app, tr("Cancel"), false, ImVec2(150 * s, ImGui::GetFrameHeight() * 1.3f))) ImGui::CloseCurrentPopup();
            ImGui::EndPopup();
        }
    } else {
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + avail.x - play_size.x - right);
        ImGui::BeginDisabled(!ready);
        const bool play = big_button(app, tr("PLAY"), true, play_size, true);
        ImGui::EndDisabled();
        if (ImGui::IsWindowAppearing()) ImGui::SetItemDefaultFocus();
        if (play) app.req_boot = true;
    }
}

void cheat_card(App& app, const char* id, const char* title, const char* desc, bool* v) {
    const float s = app.ui_scale;
    card_begin(app, id, *v);
    const float x0 = ImGui::GetCursorPosX(), full = ImGui::GetContentRegionAvail().x;
    const float tw = ImGui::GetFrameHeight() * 0.78f * 1.9f;
    ImGui::PushFont(app.font_bold, 18.0f);
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(title);
    ImGui::PopFont();
    ImGui::SameLine(x0 + full - tw);
    if (toggle(id, v)) {
        app.save_cfg();
        cheats::apply(app.cfg);
    }
    ImGui::PushTextWrapPos(x0 + full - tw - 16 * s);
    muted("%s", desc);
    ImGui::PopTextWrapPos();
    card_end();
    ImGui::Dummy(ImVec2(0, 2 * s));
}

// ---------------------------------------------------------------- save states
struct SlotView {
    bool used = false;
    savestate::Info info;
    SDL_Texture* tex = nullptr;
    std::filesystem::file_time_type stamp{};
};
SlotView g_slots[App::kStateSlots];
double g_slots_read = -10;

void refresh_slots(App& app) {
    if (ImGui::GetTime() - g_slots_read < 1.5 && !savestate::pending()) return;
    g_slots_read = ImGui::GetTime();
    for (int i = 0; i < App::kStateSlots; i++) {
        SlotView& v = g_slots[i];
        const std::string path = app.state_path(i);
        std::error_code ec;
        const auto stamp = std::filesystem::last_write_time(std::filesystem::u8path(path), ec);
        if (ec) {
            if (v.tex) SDL_DestroyTexture(v.tex);
            v = SlotView{};
            continue;
        }
        if (v.used && stamp == v.stamp) continue;
        savestate::Info info;
        if (!savestate::read_info(path, info)) continue;  // being written
        v.used = true;
        v.stamp = stamp;
        v.info = std::move(info);
        if (v.tex) SDL_DestroyTexture(v.tex);
        v.tex = nullptr;
        if (v.info.thumb.size() == size_t(savestate::kThumbW * savestate::kThumbH) && app.ren) {
            v.tex = SDL_CreateTexture(app.ren, SDL_PIXELFORMAT_RGB565, SDL_TEXTUREACCESS_STATIC, savestate::kThumbW, savestate::kThumbH);
            if (v.tex) {
                SDL_UpdateTexture(v.tex, nullptr, v.info.thumb.data(), savestate::kThumbW * 2);
                SDL_SetTextureScaleMode(v.tex, SDL_SCALEMODE_LINEAR);
            }
        }
    }
}

void page_states(App& app) {
    const float s = app.ui_scale;
    refresh_slots(app);
    section_title(app, tr("SAVE STATES"),
                  app.touch_ui ? tr("The whole game at one moment, saved or loaded in a second, anywhere: in battle, in a dialogue, on the map.")
                               : tr("The whole game at one moment, saved or loaded in a second, anywhere. In the game: F6 saves the quick slot, F9 loads it."));
    if (!app.booted) {
        ImGui::PushTextWrapPos(0.0f);
        muted("%s", tr("Loading a state starts the game first."));
        ImGui::PopTextWrapPos();
    }
    const bool busy = savestate::pending();
    const float full = ImGui::GetContentRegionAvail().x, gap = 12 * s;
    const int cols = full > 760 * s ? 3 : 2;
    const float cw = (full - gap * (cols - 1)) / cols;
    for (int i = 0; i < App::kStateSlots; i++) {
        SlotView& v = g_slots[i];
        if (i % cols) ImGui::SameLine(0, gap);
        ImGui::PushID(i);
        ImGui::BeginGroup();
        ImGui::PushStyleColor(ImGuiCol_ChildBg, col4(kPanel));
        ImGui::PushStyleColor(ImGuiCol_Border, col4(kRim));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(10 * s, 10 * s));
        ImGui::BeginChild("slot", ImVec2(cw, 0), ImGuiChildFlags_AutoResizeY | ImGuiChildFlags_AlwaysUseWindowPadding | ImGuiChildFlags_Borders);
        const float iw = ImGui::GetContentRegionAvail().x, ih = iw * 0.75f;
        const ImVec2 p = ImGui::GetCursorScreenPos(), q(p.x + iw, p.y + ih);
        ImDrawList* dl = ImGui::GetWindowDrawList();
        if (v.tex) dl->AddImageRounded(ImTextureID(intptr_t(v.tex)), p, q, ImVec2(0, 0), ImVec2(1, 1), rgba(255, 255, 255), 8 * s);
        else dl->AddRectFilled(p, q, rgba(14, 13, 34, 230), 8 * s);
        dl->AddRect(p, q, kRim, 8 * s, 1.0f);
        ImGui::Dummy(ImVec2(iw, ih));
        ImGui::PushFont(app.font_bold, 16.0f);
        char title[48];
        if (i == 0) std::snprintf(title, sizeof(title), "%s", tr("Quick slot"));
        else std::snprintf(title, sizeof(title), tr("Slot %d"), i);
        ImGui::TextUnformatted(title);
        ImGui::PopFont();
        if (v.used) {
            char when[64] = "";
            const std::time_t t = std::time_t(v.info.saved_at);
            if (const std::tm* tm = std::localtime(&t)) std::strftime(when, sizeof(when), "%d/%m/%Y  %H:%M", tm);
            muted("%s", when);
        } else {
            muted("%s", tr("Empty"));
        }
        const float bw = (iw - 8 * s) * 0.5f, bh = ImGui::GetFrameHeight() * 1.2f;
        ImGui::BeginDisabled(!app.booted || busy);
        if (big_button(app, tr("Save"), false, ImVec2(bw, bh))) app.state_save(i);
        ImGui::EndDisabled();
        ImGui::SameLine(0, 8 * s);
        ImGui::BeginDisabled(!v.used || busy);
        if (big_button(app, tr("Load"), true, ImVec2(bw, bh))) app.state_load(i);
        ImGui::EndDisabled();
        ImGui::EndChild();
        ImGui::PopStyleVar();
        ImGui::PopStyleColor(2);
        ImGui::EndGroup();
        ImGui::PopID();
        if (i % cols == cols - 1) ImGui::Dummy(ImVec2(0, gap - ImGui::GetStyle().ItemSpacing.y));
    }
    ImGui::PushTextWrapPos(0.0f);
    muted("%s", tr("States belong to this version of Maya and this septerra.exe; keep saving in the game too, for the long run."));
    ImGui::PopTextWrapPos();
}

bool small_button(App& app, const char* label, float w = 0) {
    const float s = app.ui_scale;
    const ImVec2 ts = ImGui::CalcTextSize(label);
    return big_button(app, label, false, ImVec2(w > 0 ? w : ts.x + 28 * s, ImGui::GetFrameHeight() * 1.1f));
}

void money_card(App& app) {
    const float s = app.ui_scale;
    static int edit = -1;
    const int now = cheats::money();
    if (edit < 0 && now >= 0) edit = now;
    card_begin(app, "money", app.cfg.cheat_infinite_money);
    const float x0 = ImGui::GetCursorPosX(), full = ImGui::GetContentRegionAvail().x;
    const float tw = ImGui::GetFrameHeight() * 0.78f * 1.9f;
    ImGui::PushFont(app.font_bold, 18.0f);
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(tr("Money"));
    ImGui::PopFont();
    ImGui::SameLine();
    ImGui::PushFont(app.font_title, 22.0f);
    if (now >= 0) ImGui::Text("%d", now);
    else ImGui::TextUnformatted("-");
    ImGui::PopFont();
    ImGui::SameLine(x0 + full - tw);
    if (toggle("money_inf", &app.cfg.cheat_infinite_money)) {
        app.save_cfg();
        cheats::apply(app.cfg);
    }
    ImGui::PushTextWrapPos(x0 + full - tw - 16 * s);
    muted("%s", tr("Infinite: the money never goes down. Shopping is free."));
    ImGui::PopTextWrapPos();
    ImGui::BeginDisabled(now < 0);
    ImGui::SetNextItemWidth(150 * s);
    ImGui::InputInt("##money_edit", &edit, 0, 0);
    if (edit >= 0) edit = std::clamp(edit, 0, cheats::kMaxMoney);
    ImGui::SameLine();
    if (small_button(app, tr("Set"))) cheats::set_money(std::max(edit, 0));
    ImGui::SameLine();
    if (small_button(app, "+1000")) cheats::set_money(now + 1000);
    ImGui::SameLine();
    if (small_button(app, "+10000")) cheats::set_money(now + 10000);
    ImGui::SameLine();
    if (small_button(app, tr("Max"))) cheats::set_money(cheats::kMaxMoney);
    ImGui::EndDisabled();
    card_end();
    ImGui::Dummy(ImVec2(0, 2 * s));
}

void items_card(App& app) {
    const float s = app.ui_scale;
    static int kind = cheats::K_CONSUMABLE;
    static char filter[48] = "";
    const char* kinds[cheats::K_KINDS] = {tr("Consumables"), tr("Accessories"), tr("Armor"), tr("Footwear"), tr("Engines"),
                                          tr("Gun modules"), tr("Blades"), tr("Knives"), tr("Wrenches")};
    const std::vector<cheats::Item> list = cheats::items();
    card_begin(app, "items");
    if (list.empty()) {
        ImGui::PushTextWrapPos(0.0f);
        muted("%s", tr("Start or load a game to add items."));
        ImGui::PopTextWrapPos();
        card_end();
        return;
    }
    ImGui::SetNextItemWidth(220 * s);
    ImGui::Combo("##kind", &kind, kinds, cheats::K_KINDS);
    ImGui::SameLine();
    ImGui::SetNextItemWidth(-FLT_MIN);
    ImGui::InputTextWithHint("##filter", tr("Search"), filter, sizeof(filter));
    std::string f = filter;
    for (char& ch : f) ch = char(std::tolower((unsigned char)ch));
    const float bw = ImGui::GetFrameHeight() * 1.5f;
    if (ImGui::BeginTable("items_t", 3, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp)) {
        ImGui::TableSetupColumn("name", ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableSetupColumn("count", ImGuiTableColumnFlags_WidthFixed, 48 * s);
        ImGui::TableSetupColumn("add", ImGuiTableColumnFlags_WidthFixed, bw * 4 + ImGui::GetStyle().ItemSpacing.x * 3 + 6 * s);
        for (const cheats::Item& it : list) {
            if (f.empty() ? it.kind != kind : [&] {
                    std::string n = it.name;
                    for (char& ch : n) ch = char(std::tolower((unsigned char)ch));
                    return n.find(f) == std::string::npos;
                }())
                continue;
            ImGui::PushID(it.index);
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);
            ImGui::AlignTextToFramePadding();
            ImGui::TextUnformatted(it.name.c_str());
            if (!it.about.empty()) {
                ImGui::PushTextWrapPos(0.0f);
                muted("%s", it.about.c_str());
                ImGui::PopTextWrapPos();
            }
            ImGui::TableSetColumnIndex(1);
            ImGui::AlignTextToFramePadding();
            ImGui::Text("x%d", it.count);
            ImGui::TableSetColumnIndex(2);
            if (small_button(app, "-1", bw)) cheats::add_item(it.index, -1);
            ImGui::SameLine();
            if (small_button(app, "+1", bw)) cheats::add_item(it.index, 1);
            ImGui::SameLine();
            if (small_button(app, "+10", bw)) cheats::add_item(it.index, 10);
            ImGui::SameLine();
            if (small_button(app, "99", bw)) cheats::add_item(it.index, 99);
            ImGui::PopID();
        }
        ImGui::EndTable();
    }
    card_end();
}

void page_cheats(App& app) {
    Config& c = app.cfg;
    section_title(app, tr("BATTLE"), tr("On or off at any time, also in the middle of a fight."));
    cheat_card(app, "hp", tr("Infinite hit points"),
               tr("The party's hit points are always full. A character who falls in one blow still falls: revive them as usual."),
               &c.cheat_infinite_hp);
    cheat_card(app, "core", tr("Full core charge"),
               tr("The party's core gauge is always full in battle: every character can act at once, with level 3 skills."),
               &c.cheat_full_core);
    cheat_card(app, "status", tr("Enemy status"), tr("Shows the enemies' hit points and state over their heads."), &c.cheat_enemy_status);
    cheat_card(app, "sight", tr("Enemy line of sight"), tr("Shows where the enemies are looking: sneak past them, or pick your fights."),
               &c.cheat_enemy_sight);
    section_title(app, tr("MONEY AND ITEMS"), tr("Only things the shops and battles give: the story's own items and the Fate Cards are left out, so the story cannot break."));
    money_card(app);
    cheat_card(app, "keep", tr("Consumables never run out"), tr("Bread, roots, potions, runes and the like stay at the count they had."),
               &c.cheat_keep_items);
    items_card(app);
    section_title(app, tr("PICTURE"));
    cheat_card(app, "hide", tr("Hide text"), tr("No dialogue boxes on screen: for clean screenshots. Remember to turn it off."),
               &c.cheat_hide_text);
    cheat_card(app, "fps", tr("Game frame counter"), tr("The game's own frames-per-second counter."), &c.cheat_fps);
    ImGui::PushTextWrapPos(0.0f);
    muted(tr("The switches change the game only while they are on. Money and items you add stay, also in your saves."));
    ImGui::PopTextWrapPos();
}

void touch_settings(App& app) {
    Config& c = app.cfg;
    bool dirty = false;
    section_title(app, tr("TOUCH"), tr("How a finger plays the mouse. The buttons beside the picture are the game's keys."));
    if (begin_rows("touch")) {
        row(tr("Show touch controls"), tr("Off hides the buttons, for a controller."));
        dirty |= toggle("##touch", &c.touch_controls);
        row(tr("Pointer"), tr("Direct: tap where to click, hold for a right click, drag to walk. Trackpad: slide to move the pointer, "
            "tap to click, two fingers for a right click."));
        const char* const kModes[TOUCH_MODE_COUNT] = {tr("Direct"), tr("Trackpad")};
        dirty |= segmented("tmode", kModes, TOUCH_MODE_COUNT, &c.touch_mode);
        row(tr("Right click hold"), tr("How long to hold for a right click (Direct)."));
        dirty |= ImGui::SliderInt("##lp", &c.long_press_ms, 250, 1200, "%d ms");
        row(tr("Pointer speed"), tr("Trackpad and controller sticks."));
        dirty |= ImGui::SliderInt("##ps", &c.pointer_speed, 25, 300, "%d%%");
        row(tr("Button size"));
        dirty |= ImGui::SliderInt("##tsize", &c.touch_size, 60, 160, "%d%%");
        row(tr("Opacity"));
        dirty |= ImGui::SliderInt("##topa", &c.touch_opacity, 20, 100, "%d%%");
        row(tr("Vibration"), tr("A short click on each button and right click."));
        dirty |= toggle("##thap", &c.haptics);
        ImGui::EndTable();
    }
    if (dirty) app.save_cfg();
}

void key_table(const char* id, const char* const (*rows)[2], int n) {
    if (!ImGui::BeginTable(id, 2, ImGuiTableFlags_RowBg | ImGuiTableFlags_PadOuterX | ImGuiTableFlags_SizingStretchProp)) return;
    ImGui::TableSetupColumn("a", ImGuiTableColumnFlags_WidthStretch, 0.8f);
    ImGui::TableSetupColumn("b", ImGuiTableColumnFlags_WidthStretch, 1.2f);
    for (int i = 0; i < n; i++) {
        ImGui::TableNextRow();
        ImGui::TableSetColumnIndex(0);
        ImGui::PushStyleColor(ImGuiCol_Text, kAccent);
        ImGui::TextUnformatted(rows[i][0]);
        ImGui::PopStyleColor();
        ImGui::TableSetColumnIndex(1);
        ImGui::TextUnformatted(rows[i][1]);
    }
    ImGui::EndTable();
}

void page_controls(App& app) {
    Config& c = app.cfg;
    if (app.touch_ui) touch_settings(app);
    section_title(app, tr("CONTROLLER"), tr("Xbox layout; other controllers by position. The sticks move the pointer."));
    const char* const kPad[][2] = {
        {tr("Left / right stick"), tr("Move the pointer (LT held: slow and precise, RT held: fast)")},
        {"RT", tr("Held: the party runs")},
        {"A", tr("Left click (select, walk, talk)")},
        {"B", tr("Right click (look, cancel)")},
        {"X", tr("Esc (skip, back)")},
        {"Y", tr("Party subscreens: stats, skills, cards, items, equipment (Space)")},
        {tr("LB / RB / L3"), tr("Party members 1 / 2 / 3 (Q / A / Y)")},
        {tr("D-pad"), tr("In the subscreens and in battle: Skill / Card / Item / Equip (W / E / R / T)")},
        {"R3", tr("Enter")},
        {"Start", tr("The game's options (X)")},
        {"View", tr("This menu")},
    };
    key_table("pad", kPad, int(sizeof(kPad) / sizeof(kPad[0])));
    if (begin_rows("padopt")) {
        row(tr("Stick dead zone"));
        if (ImGui::SliderInt("##dz", &c.deadzone, 5, 60, "%d%%")) app.save_cfg();
        if (!app.touch_ui) {
            row(tr("Pointer speed"));
            if (ImGui::SliderInt("##ps2", &c.pointer_speed, 25, 300, "%d%%")) app.save_cfg();
        }
        ImGui::EndTable();
    }
    section_title(app, tr("KEYBOARD AND MOUSE"), tr("As in the original game (septerra.ini in the game folder lists its keys)."));
    const char* const kKeys[][2] = {
        {tr("Left click"), tr("Select, walk, talk, attack")},
        {tr("Right click"), tr("Look at, cancel")},
        {"Q / A / Y", tr("Party members 1 / 2 / 3")},
        {tr("Space"), tr("Party subscreens (stats, skills, cards, items, equipment)")},
        {"W / E / R / T", tr("In the subscreens and in battle: Skill / Card / Item / Equip")},
        {"Tab", tr("Explore / map")},
        {"Z", tr("Flee from battle, form the party")},
        {"U / X", tr("Exit / the game's options (save, load)")},
        {tr("Shift (held)"), tr("Run")},
        {"Esc", tr("Skip, back")},
        {"F6 / F9", tr("Save / load the quick state")},
        {"F10", tr("This menu (the game pauses)")},
        {tr("F11, Alt+Enter"), tr("Full screen")},
    };
    key_table("keys", kKeys, int(sizeof(kKeys) / sizeof(kKeys[0])));
}

void page_settings(App& app) {
    Config& c = app.cfg;
    bool dirty = false;
    section_title(app, tr("LANGUAGE"));
    if (begin_rows("lang")) {
        row(tr("Menu language"), tr("Maya's menus and buttons."));
        const char* const kLangs[LANG_COUNT] = {tr("System"), "English", "Portugu\xC3\xAAs"};
        if (segmented("lang", kLangs, LANG_COUNT, &c.language)) {
            set_language(c.language);
            dirty = true;
        }
        row(tr("Game text"), tr("The game's dialogue, menus and items. Next start."));
        const char* const kGameLangs[LANG_COUNT] = {tr("Same as menu"), "English", "Portugu\xC3\xAAs"};
        dirty |= segmented("glang", kGameLangs, LANG_COUNT, &c.game_language);
        ImGui::EndTable();
    }
    section_title(app, tr("PICTURE"));
    if (begin_rows("pic")) {
        row(tr("Filter"), tr("Pixel: sharp pixels. Smooth: softened. Sharp: crisp, without uneven pixels. "
                             "FSR: AMD FidelityFX Super Resolution, up to the screen's resolution (HD, Full HD and more). "
                             "xBR: smooth edges. CRT: an old monitor's scanlines."));
        const char* const kFilters[FILTER_COUNT] = {tr("Pixel"), tr("Smooth"), tr("Sharp"), "FSR", "xBR", "CRT"};
        dirty |= segmented("filter2", kFilters, FILTER_COUNT, &c.filter);
        if (filter_needs_gpu(c.filter) && !app.gpu.ok()) {
            ImGui::TableSetColumnIndex(0);
            muted(tr("Not available on this device: %s. Sharp is used instead."), app.gpu_why.c_str());
            ImGui::TableSetColumnIndex(1);
        }
        if (c.filter == FILTER_FSR) {
            row(tr("FSR sharpness"));
            dirty |= ImGui::SliderInt("##fsrs", &c.fsr_sharpness, 0, 100, "%d%%");
        }
        if (c.filter == FILTER_CRT) {
            row(tr("CRT strength"));
            dirty |= ImGui::SliderInt("##crtm", &c.crt_mask, 0, 100, "%d%%");
        }
        row(tr("Shape"), tr("4:3 as the game was made, or the whole screen."));
        const char* const kAspects[ASPECT_COUNT] = {"4:3", tr("Stretch")};
        dirty |= segmented("aspect", kAspects, ASPECT_COUNT, &c.aspect);
#if !defined(__ANDROID__)
        row(tr("Full screen"), tr("F11 or Alt+Enter also switch it."));
        if (toggle("##fs", &c.fullscreen)) app.req_window = true;
        row(tr("Window size"), tr("640 x 480 times this, when not in full screen."));
        const char* const kScales[] = {"1x", "2x", "3x", "4x"};
        int sc = std::clamp(c.window_scale, 1, 4) - 1;
        if (segmented("scale", kScales, 4, &sc)) {
            c.window_scale = sc + 1;
            app.req_window = true;
        }
#endif
        row(tr("V-Sync"), tr("Smooth motion; off lowers the delay a little."));
        if (toggle("##vs", &c.vsync)) app.req_window = true;
        row(tr("Frame counter"), tr("Maya's frames per second, top left."));
        dirty |= toggle("##fps", &c.show_fps);
        ImGui::EndTable();
    }
    section_title(app, tr("SOUND"));
    if (begin_rows("snd")) {
        row(tr("Volume"));
        if (ImGui::SliderInt("##vol", &c.volume, 0, 100, "%d%%")) {
            app.apply_audio();
            dirty = true;
        }
        row(tr("Sound effects"), tr("Takes effect at the next start of the game."));
        dirty |= toggle("##sfx", &c.sounds);
        row(tr("Ambient sounds"), tr("Sounds placed in the scenes (water, machines...). Next start."));
        dirty |= toggle("##pts", &c.point_sounds);
        ImGui::EndTable();
    }
    section_title(app, tr("GAME"));
    if (begin_rows("game")) {
        row(tr("Run by default"), tr("The party runs instead of walking. Next start."));
        dirty |= toggle("##run", &c.run_default);
        row(tr("Movies"), tr("The game's movies. A key, a click or a tap skips one. Next start."));
        dirty |= toggle("##mov", &c.movies);
        row(tr("Opening movies"), tr("The logos and the opening movie when the game starts. Next start."));
        dirty |= toggle("##intro", &c.intro);
        ImGui::EndTable();
    }
    if (dirty) app.save_cfg();
}

void link_row(App& app, const char* label, const char* host, const char* url) {
    const float s = app.ui_scale;
    ImGui::PushID(url);
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const ImVec2 size(ImGui::GetContentRegionAvail().x, ImGui::GetFrameHeight() * 1.25f);
    if (ImGui::InvisibleButton("link", size)) SDL_OpenURL(url);
    const bool hov = ImGui::IsItemHovered() || ImGui::IsItemFocused();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 q(p.x + size.x, p.y + size.y);
    dl->AddRectFilled(p, q, hov ? rgba(50, 44, 108, 220) : rgba(24, 22, 54, 200), 10 * s);
    dl->AddRect(p, q, kRim, 10 * s, 1.0f);
    const float ty = p.y + (size.y - ImGui::GetTextLineHeight()) * 0.5f;
    dl->AddText(ImVec2(p.x + 14 * s, ty), rgba(240, 240, 255), label);
    const ImVec2 hs = ImGui::CalcTextSize(host);
    const float ax = q.x - 16 * s, ay = p.y + size.y * 0.5f, a = 4.5f * s;
    dl->AddText(ImVec2(ax - 12 * s - hs.x, ty), hov ? rgba(190, 172, 255) : rgba(150, 154, 198), host);
    dl->AddLine(ImVec2(ax - a, ay - a), ImVec2(ax, ay), rgba(190, 172, 255), 1.6f * s);
    dl->AddLine(ImVec2(ax, ay), ImVec2(ax - a, ay + a), rgba(190, 172, 255), 1.6f * s);
    ImGui::PopID();
}

void page_about(App& app) {
    const float s = app.ui_scale;
    const float full = ImGui::GetContentRegionAvail().x;

    // App: a lit gradient card with the mark, version and links
    {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const ImVec2 p = ImGui::GetCursorScreenPos();
        const float h = 178 * s, round = 18 * s;
        const ImVec2 q(p.x + full, p.y + h);
        glow(dl, p, q, round, 12 * s, 120, 90, 255, 60);
        fill_gradient(dl, p, q, rgba(110, 64, 230), rgba(40, 96, 220), round, ImVec2(1, 1));
        dl->AddRect(p, q, rgba(214, 200, 255, 110), round, 1.0f);
        draw_logo(dl, ImVec2(p.x + 22 * s, p.y + 22 * s), 56 * s);
        ImGui::PushFont(app.font_title, 26.0f);
        dl->AddText(ImVec2(p.x + 94 * s, p.y + 22 * s), rgba(255, 255, 255), "Maya");
        ImGui::PopFont();
        char ver[96];
        std::snprintf(ver, sizeof(ver), tr("version %s  \xC2\xB7  Septerra Core (Windows 1.04) on Android and Windows"), MAYA_VERSION);
        ImGui::PushFont(app.font_body, 14.0f);
        dl->AddText(ImVec2(p.x + 94 * s, p.y + 56 * s), rgba(230, 226, 255, 220), ver);
        ImGui::PopFont();
        ImGui::SetCursorScreenPos(ImVec2(p.x + 22 * s, p.y + 92 * s));
        ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + full - 44 * s);
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1, 1, 1, 0.94f));
        ImGui::TextUnformatted(tr("Free and open source. Runs your own copy of Septerra Core on Android and Windows: "
                               "the original program, unchanged, on Maya's own x86 interpreter. Everything stays on your device."));
        ImGui::PopStyleColor();
        ImGui::PopTextWrapPos();
        ImGui::SetCursorScreenPos(ImVec2(p.x + 22 * s, q.y - ImGui::GetFrameHeight() - 16 * s));
        ImGui::PushStyleColor(ImGuiCol_Button, col4(rgba(255, 255, 255, 40)));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, col4(rgba(255, 255, 255, 70)));
        ImGui::PushStyleColor(ImGuiCol_Border, col4(rgba(255, 255, 255, 90)));
        if (ImGui::Button("Source code")) SDL_OpenURL(kRepoUrl);
        ImGui::SameLine(0, 10 * s);
        if (ImGui::Button("All versions")) SDL_OpenURL(kReleasesUrl);
        ImGui::PopStyleColor(3);
        ImGui::SetCursorScreenPos(ImVec2(p.x, q.y + 12 * s));
        ImGui::Dummy(ImVec2(full, 0));
    }

    update_panel(app);

    // Developer
    card_begin(app, "dev");
    {
        card_label(app, tr("DEVELOPER"));
        ImGui::Dummy(ImVec2(0, 2 * s));
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const ImVec2 p = ImGui::GetCursorScreenPos();
        const float d = 56 * s;
        const ImVec2 c(p.x + d * 0.5f, p.y + d * 0.5f);
        for (int i = 5; i >= 1; i--) dl->AddCircleFilled(c, d * 0.5f + i * 2.0f * s, rgba(130, 96, 255, 14), 48);
        const int v0 = dl->VtxBuffer.Size;
        dl->AddCircleFilled(c, d * 0.5f, IM_COL32_WHITE, 48);
        ImGui::ShadeVertsLinearColorGradientKeepAlpha(dl, v0, dl->VtxBuffer.Size, p, ImVec2(p.x + d, p.y + d), rgba(156, 96, 255),
                                                      rgba(52, 120, 255));
        ImGui::PushFont(app.font_title, 22.0f);
        const ImVec2 ts = ImGui::CalcTextSize("AR");
        dl->AddText(ImVec2(c.x - ts.x * 0.5f, c.y - ts.y * 0.5f), rgba(255, 255, 255), "AR");
        ImGui::PopFont();
        ImGui::Dummy(ImVec2(d, d));
        ImGui::SameLine(0, 14 * s);
        ImGui::BeginGroup();
        ImGui::Dummy(ImVec2(0, 4 * s));
        ImGui::PushFont(app.font_bold, 20.0f);
        ImGui::TextUnformatted("Ant\xC3\xB4nio Rafael");
        ImGui::PopFont();
        muted(tr("Full Stack Developer"));
        ImGui::EndGroup();
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextUnformatted(tr("Full Stack developer focused on React, Node, Kotlin and SQL/NoSQL databases. Founder of "
                               "AR Software Development, a software house that builds polished web systems, mobile apps, "
                               "automations and MVPs."));
        ImGui::PopTextWrapPos();
        ImGui::Dummy(ImVec2(0, 2 * s));
        link_row(app, tr("Portfolio"), "antoniorafael.com.br", kPortfolioUrl);
        link_row(app, tr("AR Software Development"), "arsoftwaredevelopment.com.br", kCompanyUrl);
        ImGui::Dummy(ImVec2(0, 2 * s));
        if (big_button(app, tr("I want an app like this"), true, ImVec2(ImGui::GetContentRegionAvail().x, ImGui::GetFrameHeight() * 1.35f)))
            SDL_OpenURL(kCompanyUrl);
        ImGui::Dummy(ImVec2(0, 4 * s));
    }
    card_end();
    ImGui::Dummy(ImVec2(0, 2 * s));

    // Credits
    card_begin(app, "credits");
    card_label(app, tr("BUILT ON"));
    ImGui::PushTextWrapPos(0.0f);
    muted(tr("The Windows functions the game calls come from SR-Septerra by Roman Pauer (MIT). Also SDL 3 (zlib), "
          "Dear ImGui (MIT), minimp3 (CC0), AMD FSR 1 (MIT) and xBR (MIT). See THIRD_PARTY_NOTICES in the source."));
    ImGui::PopTextWrapPos();
    card_end();
    ImGui::Dummy(ImVec2(0, 2 * s));

    // Responsible use
    card_begin(app, "legal");
    card_label(app, tr("RESPONSIBLE USE"));
    ImGui::PushTextWrapPos(0.0f);
    muted(tr("Maya is an independent project, not affiliated with Valkyrie Studios, TopWare Interactive or GOG.com. It contains "
          "no game code or data: play only your own copy of Septerra Core. Septerra Core is a trademark of its owners."));
    ImGui::PopTextWrapPos();
    card_end();

    // Footer: Made with a heart in Brazil
    {
        ImGui::Dummy(ImVec2(0, 8 * s));
        const char* a = tr("Made with");
        const char* b = tr("in Brazil");
        const ImVec2 sa = ImGui::CalcTextSize(a), sb = ImGui::CalcTextSize(b);
        const float hw = sa.y * 0.8f, gap = 6 * s, total = sa.x + gap + hw + gap + sb.x;
        const ImVec2 p(ImGui::GetCursorScreenPos().x + (full - total) * 0.5f, ImGui::GetCursorScreenPos().y);
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const ImU32 mc = ImGui::GetColorU32(kMuted);
        dl->AddText(p, mc, a);
        const float hx = p.x + sa.x + gap, hy = p.y + sa.y * 0.18f, r = hw * 0.27f;
        const ImU32 heart = rgba(255, 92, 140);
        dl->AddCircleFilled(ImVec2(hx + r, hy + r), r, heart, 16);
        dl->AddCircleFilled(ImVec2(hx + hw - r, hy + r), r, heart, 16);
        dl->AddTriangleFilled(ImVec2(hx + 0.02f * hw, hy + r * 1.25f), ImVec2(hx + hw * 0.98f, hy + r * 1.25f), ImVec2(hx + hw * 0.5f, hy + hw * 0.92f), heart);
        dl->AddText(ImVec2(hx + hw + gap, p.y), mc, b);
        ImGui::Dummy(ImVec2(full, sa.y));
    }
}

void nav_item(App& app, int page) {
    const float s = app.ui_scale;
    const bool sel = app.page == page;
    ImGui::PushID(page);
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const ImVec2 size(ImGui::GetContentRegionAvail().x, 41 * s);
    if (ImGui::InvisibleButton("nav", size)) {
        app.page = page;
        app.browser_open = false;
    }
    const bool hov = ImGui::IsItemHovered() || ImGui::IsItemFocused();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 q(p.x + size.x, p.y + size.y);
    const float round = 12 * s;
    if (sel) {
        glow(dl, p, q, round, 8 * s, 120, 90, 255, 50);
        fill_gradient(dl, p, q, kViolet, kBlue, round, ImVec2(1, 0), 0.38f);
        dl->AddRect(p, q, rgba(170, 146, 255, 130), round, 1.0f);
        dl->AddRectFilled(ImVec2(p.x + 5 * s, p.y + 12 * s), ImVec2(p.x + 8 * s, q.y - 12 * s), rgba(225, 216, 255), 2 * s);
    } else if (hov) {
        dl->AddRectFilled(p, q, rgba(40, 36, 86, 170), round);
    }
    const ImU32 col = sel ? rgba(255, 255, 255) : hov ? rgba(226, 228, 250) : rgba(150, 154, 198);
    draw_page_icon(dl, page, ImVec2(p.x + 31 * s, p.y + size.y * 0.5f), 9.0f * s, col);
    ImGui::PushFont(app.font_bold, 15.5f);
    const ImVec2 ts = ImGui::CalcTextSize(tr(kPageNames[page]));
    dl->AddText(ImVec2(p.x + 54 * s, p.y + (size.y - ts.y) * 0.5f), col, tr(kPageNames[page]));
    ImGui::PopFont();
    ImGui::PopID();
}

#if defined(__ANDROID__)
bool has_exe(const std::string& dir) {
    std::error_code ec;
    for (std::filesystem::directory_iterator it(u8_to_path(dir), std::filesystem::directory_options::skip_permission_denied, ec), end;
         !ec && it != end; it.increment(ec)) {
        std::string n = path_to_u8(it->path().filename());
        for (char& ch : n) ch = char(std::tolower((unsigned char)ch));
        if (n == "septerra.exe") return true;
    }
    return false;
}

// Built-in folder browser: Android has no desktop folder dialog that gives a real path.
void folder_browser(App& app) {
    namespace fs = std::filesystem;
    const float s = app.ui_scale;
    static Uint64 access_checked = 0;
    static bool access = false;
    static std::string listed;
    static std::vector<std::string> entries;
    static bool here_ok = false;
    const Uint64 now = SDL_GetTicksNS();
    if (now - access_checked > 1000000000ull || access_checked == 0) {
        const bool before = access;
        access = android::has_file_access();
        access_checked = now;
        if (access != before) listed.clear();
    }

    section_title(app, tr("CHOOSE THE GAME FOLDER"), tr("The folder with septerra.exe and the .db files of your Septerra Core (copy it from "
                                                 "your PC, from the GOG.com installation)."));
    if (!access) {
        ImGui::PushStyleColor(ImGuiCol_Text, kAccent);
        ImGui::TextWrapped(tr("Maya needs permission to read files to open the game folder in your storage."));
        ImGui::PopStyleColor();
        if (ImGui::Button(tr("Allow access to files"), ImVec2(360 * s, 0))) android::request_file_access();
        muted(tr("Turn on \"Allow access to manage all files\" for Maya, then come back."));
        ImGui::Dummy(ImVec2(0, 8 * s));
    }
    const std::string root = android::storage_root();
    if (ImGui::Button(tr("Up"), ImVec2(110 * s, 0))) {
        const fs::path parent = u8_to_path(app.browse_dir).parent_path();
        if (!parent.empty()) app.browse_dir = path_to_u8(parent);
    }
    ImGui::SameLine();
    if (ImGui::Button(tr("Storage"), ImVec2(150 * s, 0))) app.browse_dir = root;
    ImGui::SameLine();
    if (ImGui::Button(tr("Download"), ImVec2(160 * s, 0))) app.browse_dir = root + "/Download";
    ImGui::SameLine();
    if (ImGui::Button(tr("Cancel"), ImVec2(140 * s, 0))) app.browser_open = false;
    muted("%s", app.browse_dir.c_str());

    if (listed != app.browse_dir) {
        listed = app.browse_dir;
        entries.clear();
        std::error_code ec;
        for (fs::directory_iterator it(u8_to_path(listed), fs::directory_options::skip_permission_denied, ec), end; !ec && it != end;
             it.increment(ec)) {
            const std::string name = path_to_u8(it->path().filename());
            if (name.empty() || name[0] == '.') continue;
            std::error_code e2;
            if (it->is_directory(e2)) entries.push_back(name);
        }
        std::sort(entries.begin(), entries.end(), [](std::string x, std::string y) {
            for (char& ch : x) ch = char(std::tolower((unsigned char)ch));
            for (char& ch : y) ch = char(std::tolower((unsigned char)ch));
            return x < y;
        });
        here_ok = has_exe(listed);
    }
    if (here_ok) {
        if (big_button(app, tr("Use this folder"), true, ImVec2(std::min(360 * s, ImGui::GetContentRegionAvail().x), ImGui::GetFrameHeight() * 1.4f))) {
            std::lock_guard<std::mutex> lk(app.dialog_mtx);
            app.dialog_result = app.browse_dir;
            app.dialog_done = true;
            app.browser_open = false;
        }
    } else {
        muted(tr("No septerra.exe here: open the game's folder."));
    }
    ImGui::BeginChild("files", ImVec2(0, 0), ImGuiChildFlags_Borders);
    if (entries.empty()) muted(access ? tr("No folders here.") : tr("Nothing to show yet."));
    const float row_h = ImGui::GetFrameHeight() * 1.5f;
    for (const std::string& name : entries) {
        const std::string label = "[ ]  " + name;
        if (ImGui::Selectable(label.c_str(), false, 0, ImVec2(0, row_h)))
            app.browse_dir = path_to_u8(u8_to_path(app.browse_dir) / u8_to_path(name));
    }
    ImGui::EndChild();
}
#endif

void draw_menu(App& app) {
    const float s = app.ui_scale;
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    ImVec2 wp = vp->Pos, ws = vp->Size;
    if (app.touch_ui && app.safe.w > 0 && app.safe.h > 0) {
        wp = ImVec2(vp->Pos.x + app.safe.x, vp->Pos.y + app.safe.y);
        ws = ImVec2(app.safe.w, app.safe.h);
    }
    const ImVec2 va = vp->Pos, vb(vp->Pos.x + vp->Size.x, vp->Pos.y + vp->Size.y);
    const double t = ImGui::GetTime();
    ImDrawList* bg = ImGui::GetBackgroundDrawList();
    const float side_w = 236 * s;

    if (app.booted) {
        bg->AddRectFilled(va, vb, rgba(6, 6, 18, 150));
    } else {
        draw_backdrop(bg, ImVec2(wp.x + side_w, va.y), vb, t);
        draw_art(bg, ImVec2(wp.x + side_w, va.y), vb);
        if (app.page != PAGE_HOME) bg->AddRectFilled(ImVec2(wp.x + side_w, va.y), vb, rgba(9, 9, 22, 200));
        else
            bg->AddRectFilledMultiColor(ImVec2(wp.x + side_w, va.y), ImVec2(vb.x, va.y + vp->Size.y * 0.6f), rgba(9, 9, 22, 225),
                                        rgba(9, 9, 22, 60), rgba(9, 9, 22, 0), rgba(9, 9, 22, 0));
    }
    bg->AddRectFilled(va, ImVec2(wp.x + side_w, vb.y), app.booted ? rgba(12, 11, 28, 236) : kSidebar);
    bg->AddRectFilledMultiColor(ImVec2(wp.x + side_w - 1, va.y), ImVec2(wp.x + side_w + 1, vb.y), rgba(150, 120, 255, 30),
                                rgba(150, 120, 255, 30), rgba(80, 130, 255, 150), rgba(80, 130, 255, 150));

    ImGui::SetNextWindowPos(wp);
    ImGui::SetNextWindowSize(ws);
    ImGui::SetNextWindowBgAlpha(0.0f);
    ImGui::Begin("##menu", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                                        ImGuiWindowFlags_NoBringToFrontOnFocus);

    // Sidebar
    ImGui::SetCursorPos(ImVec2(0, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(14 * s, 18 * s));
    ImGui::BeginChild("sidebar", ImVec2(side_w, ws.y), ImGuiChildFlags_AlwaysUseWindowPadding, ImGuiWindowFlags_NoScrollbar);
    {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const ImVec2 p = ImGui::GetCursorScreenPos();
        draw_logo(dl, ImVec2(p.x + 4 * s, p.y), 42 * s);
        ImGui::PushFont(app.font_title, 20.0f);
        dl->AddText(ImVec2(p.x + 58 * s, p.y + 1 * s), rgba(255, 255, 255), "Maya");
        ImGui::PopFont();
        ImGui::PushFont(app.font_body, 13.0f);
        dl->AddText(ImVec2(p.x + 58 * s, p.y + 25 * s), rgba(160, 156, 214), "Septerra Core");
        ImGui::PopFont();
        ImGui::Dummy(ImVec2(0, 58 * s));
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 4 * s));
        for (int pg = 0; pg < PAGE_COUNT; pg++) nav_item(app, pg);
        ImGui::PopStyleVar();

        const float fy = ImGui::GetWindowHeight() - 78 * s;
        if (ImGui::GetCursorPosY() < fy) ImGui::SetCursorPosY(fy);
        const char* pn = app.pad ? SDL_GetGamepadName(app.pad) : nullptr;
        const ImVec2 f = ImGui::GetCursorScreenPos();
        dl->AddCircleFilled(ImVec2(f.x + 6 * s, f.y + 11 * s), 4 * s, pn ? rgba(90, 222, 150) : rgba(176, 150, 255));
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + 18 * s);
        ImGui::PushFont(app.font_bold, 14.5f);
        ImGui::TextUnformatted(pn ? tr("Controller ready") : app.touch_ui ? tr("Touch controls") : tr("Mouse and keyboard"));
        ImGui::PopFont();
        ImGui::PushFont(app.font_body, 12.5f);
        if (app.touch_ui) {
            muted("%s", pn ? pn : tr("Pair a Bluetooth controller any time"));
            muted("v%s  \xC2\xB7  %s", MAYA_VERSION, app.booted ? tr("Back: return to game") : tr("Back / Menu: menu in game"));
        } else {
            muted("%s", pn ? pn : tr("Connect a controller any time"));
            muted("v%s  \xC2\xB7  %s", MAYA_VERSION, app.booted ? tr("F10 / View: back to game") : tr("F10 / View: menu in game"));
        }
        ImGui::PopFont();
    }
    ImGui::EndChild();
    ImGui::PopStyleVar();

    // Header + page
    ImGui::SetCursorPos(ImVec2(side_w, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(36 * s, 0));
    ImGui::BeginChild("content", ImVec2(ws.x - side_w, ws.y), ImGuiChildFlags_AlwaysUseWindowPadding);
    {
        ImGui::Dummy(ImVec2(0, 12 * s));
        ImGui::PushFont(app.font_title, 22.0f);
        ImGui::TextUnformatted(app.browser_open ? tr("Game folder") : tr(kPageNames[app.page]));
        ImGui::PopFont();
        ImGui::SameLine(0, 18 * s);
        ImGui::PushFont(app.font_body, 13.0f);
        ImGui::SetCursorPosY(ImGui::GetCursorPosY() + 9 * s);
        muted("%s", app.booted ? tr("paused") : app.game_check.empty() ? tr("ready") : tr("no game folder"));
        ImGui::PopFont();
        const ImVec2 lp = ImGui::GetCursorScreenPos();
        const float lw = ImGui::GetContentRegionAvail().x + 36 * s;
        ImGui::GetWindowDrawList()->AddRectFilledMultiColor(ImVec2(lp.x - 36 * s, lp.y), ImVec2(lp.x + lw, lp.y + 1), rgba(150, 118, 255, 150),
                                                            rgba(70, 130, 255, 20), rgba(70, 130, 255, 20), rgba(150, 118, 255, 150));
        ImGui::Dummy(ImVec2(0, 12 * s));

        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
        ImGui::BeginChild("page", ImVec2(0, 0), 0, 0);
#if defined(__ANDROID__)
        if (app.browser_open) { folder_browser(app); } else
#endif
        switch (app.page) {
        case PAGE_HOME: page_home(app); break;
        case PAGE_STATES: page_states(app); break;
        case PAGE_CHEATS: page_cheats(app); break;
        case PAGE_CONTROLS: page_controls(app); break;
        case PAGE_SETTINGS: page_settings(app); break;
        case PAGE_ABOUT: page_about(app); break;
        }
        ImGui::Dummy(ImVec2(0, 20 * s));
        ImGui::EndChild();
        ImGui::PopStyleVar();
    }
    ImGui::EndChild();
    ImGui::PopStyleVar();

    if (ImGui::IsKeyPressed(ImGuiKey_GamepadL1, false)) app.page = (app.page + PAGE_COUNT - 1) % PAGE_COUNT;
    if (ImGui::IsKeyPressed(ImGuiKey_GamepadR1, false)) app.page = (app.page + 1) % PAGE_COUNT;
    ImGui::End();
}

}  // namespace

// ---------------------------------------------------------------- App UI entry points

void App::ui_init() {
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.LogFilename = nullptr;
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard | ImGuiConfigFlags_NavEnableGamepad;

    // System fonts, not bundled: Segoe UI on Windows, Roboto (or Noto / Droid Sans) on Android.
    std::string fonts;
#if defined(__ANDROID__)
    fonts = "/system/fonts/";
#else
    if (const char* windir = std::getenv("WINDIR")) fonts = std::string(windir) + "\\Fonts\\";
#endif
    auto load_one = [&](const char* file, float size) -> ImFont* {
        if (fonts.empty()) return nullptr;
        std::error_code ec;
        const std::string p = fonts + file;
        if (!std::filesystem::exists(p, ec)) return nullptr;
        return io.Fonts->AddFontFromFileTTF(p.c_str(), size);
    };
    auto load = [&](std::initializer_list<const char*> files, float size) -> ImFont* {
        for (const char* f : files)
            if (ImFont* font = load_one(f, size)) return font;
        return nullptr;
    };
#if defined(__ANDROID__)
    font_body = load({"Roboto-Regular.ttf", "NotoSans-Regular.ttf", "DroidSans.ttf"}, 17.0f);
    font_bold = load({"Roboto-Medium.ttf", "Roboto-Bold.ttf", "NotoSans-Bold.ttf", "DroidSans-Bold.ttf"}, 17.0f);
    font_title = load({"Roboto-Black.ttf", "Roboto-Bold.ttf", "NotoSans-Bold.ttf", "DroidSans-Bold.ttf"}, 40.0f);
#else
    font_body = load({"segoeui.ttf"}, 17.0f);
    font_bold = load({"seguisb.ttf", "segoeuib.ttf"}, 17.0f);
    font_title = load({"seguibl.ttf", "segoeuib.ttf"}, 40.0f);
#endif
    if (!font_body) font_body = io.Fonts->AddFontDefault();
    if (!font_bold) font_bold = font_body;
    if (!font_title) font_title = font_bold;
    io.FontDefault = font_body;
    ImGui::GetStyle().FontSizeBase = 17.0f;
}

void App::ui_shutdown() {
    if (g_art) SDL_DestroyTexture(g_art);
    g_art = nullptr;
    ImGui::DestroyContext();
}

void App::ui_frame() {
    load_art(ren);
    int ww = 0, wh = 0;
    SDL_GetWindowSize(win, &ww, &wh);
#if defined(__ANDROID__)
    ui_scale = std::clamp(std::min(ww / 860.0f, wh / 560.0f), 0.7f, 3.2f);
#else
    ui_scale = std::clamp(std::min(ww / 1000.0f, wh / 680.0f), 0.7f, 2.6f);
#endif
    if (std::fabs(ui_scale - ui_scale_applied) > 0.01f) {
        apply_theme(ui_scale);
        ui_scale_applied = ui_scale;
    }

    // The game draws its own pointer: hide the system one over the game
    static bool cursor_shown = true;
    const bool want_cursor = menu_open || !booted;
    if (want_cursor != cursor_shown) {
        if (want_cursor) SDL_ShowCursor(); else SDL_HideCursor();
        cursor_shown = want_cursor;
    }

    if (updates_supported()) {
        static std::string announced;
        const UpdateView& u = update_view();
        if (u.state == UPD_AVAILABLE && !u.version.empty() && u.version != announced) {
            announced = u.version;
            show_toast("Maya " + u.version + tr(" is available: Home > Download and install"), 6.0);
        }
    }
    ImDrawList* fg = ImGui::GetForegroundDrawList();
    if (menu_open || !booted) draw_menu(*this);
    const bool hud = touch_ui && booted && !menu_open && touch_visible();
    if (hud) touch.draw(fg, font_bold, cfg, ImGui::GetIO().DeltaTime);
    if (booted && !menu_open && cfg.show_fps) {
        char buf[48];
        std::snprintf(buf, sizeof(buf), "%.0f FPS", fps);
        const float fs = 18.0f * ui_scale;
        const ImVec2 p(game_rect.x + 10 * ui_scale, game_rect.y + 8 * ui_scale);
        fg->AddText(font_bold, fs, ImVec2(p.x + 1, p.y + 1), rgba(0, 0, 0, 200), buf);
        fg->AddText(font_bold, fs, p, kAccentU, buf);
    }
    if (!toast.empty() && SDL_GetTicksNS() < toast_until) {
        const float fs = 16.0f * ui_scale;
        const ImVec2 ts = font_body->CalcTextSizeA(fs, FLT_MAX, 0.0f, toast.c_str());
        const ImVec2 pad(18 * ui_scale, 10 * ui_scale);
        const float y = wh - ts.y - 2 * pad.y - 24 * ui_scale;
        const ImVec2 a((ww - ts.x) * 0.5f - pad.x, y);
        const ImVec2 b(a.x + ts.x + 2 * pad.x, a.y + ts.y + 2 * pad.y);
        fg->AddRectFilled(a, b, rgba(20, 18, 46, 240), (b.y - a.y) * 0.5f);
        fg->AddRect(a, b, rgba(150, 126, 255, 140), (b.y - a.y) * 0.5f, 1.0f);
        fg->AddText(font_body, fs, ImVec2(a.x + pad.x, a.y + pad.y), rgba(236, 236, 252), toast.c_str());
    }
}

}  // namespace maya
