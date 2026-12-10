// Maya - touch controls
#include "frontend/touch.h"
#include "frontend/i18n.h"
#include "imgui.h"
#include "runtime/host_frontend.h"
#include <algorithm>
#include <cmath>

namespace maya {

namespace {
constexpr ImU32 rgba(int r, int g, int b, int a = 255) { return IM_COL32(r, g, b, a); }
bool inside(const SDL_FRect& r, float x, float y, float grow = 0) {
    return x >= r.x - grow && x < r.x + r.w + grow && y >= r.y - grow && y < r.y + r.h + grow;
}
}  // namespace

void TouchControls::layout(const SDL_FRect& win, const SDL_FRect& safe, const SDL_FRect& picture, const Config& c, float density) {
    win_ = win;
    picture_ = picture;
    density_ = density;
    slop_ = 10.0f * density;
    const float scale = c.touch_size / 100.0f;
    // Side bars: left of the picture holds Menu / Esc / R-click / Enter, right holds the game keys (3 x 3)
    const float left_w = std::max(0.0f, picture.x - safe.x);
    const float right_w = std::max(0.0f, safe.x + safe.w - (picture.x + picture.w));
    const float h = safe.h;
    float bs = std::min(h * 0.16f, 86.0f * density) * scale;  // button size
    const float gap = bs * 0.14f;

    // Right: 3 columns x 3 rows of game keys, at the bottom of the bar (thumb reach)
    float cw = bs;
    if (right_w > 0) cw = std::min(bs, (right_w - gap * 4) / 3.0f);
    cw = std::max(cw, 40.0f * density * scale * 0.8f);
    const float gx0 = right_w >= cw * 3 + gap * 4 ? picture.x + picture.w + (right_w - (cw * 3 + gap * 2)) * 0.5f
                                                   : safe.x + safe.w - (cw * 3 + gap * 3);
    const float gy0 = safe.y + h - (cw * 3 + gap * 3);
    for (int i = 0; i < 9; i++) {
        const int col = i % 3, row = i / 3;
        buttons_[3 + i].r = {gx0 + col * (cw + gap), gy0 + row * (cw + gap), cw, cw};
    }
    // Party (Space) and Enter above the grid, as wide as it together
    const float half = (cw * 3 + gap) * 0.5f;
    buttons_[13].r = {gx0, gy0 - gap - cw * 0.7f, half, cw * 0.7f};
    buttons_[12].r = {gx0 + half + gap, gy0 - gap - cw * 0.7f, half, cw * 0.7f};

    // Left: Menu at the top, Esc and R-click at the bottom
    float lw = bs * 1.25f;
    if (left_w > 0) lw = std::min(lw, left_w - gap * 2);
    lw = std::max(lw, 48.0f * density * scale * 0.8f);
    const float lx = left_w >= lw + gap * 2 ? safe.x + (left_w - lw) * 0.5f : safe.x + gap;
    const float lh = lw * 0.62f;
    buttons_[0].r = {lx, safe.y + gap, lw, lh};
    buttons_[14].r = {lx, safe.y + gap * 2 + lh, lw, lh};
    buttons_[15].r = {lx, safe.y + gap * 3 + lh * 2, lw, lh};
    buttons_[1].r = {lx, safe.y + h - gap - lh * 2 - gap, lw, lh};
    buttons_[2].r = {lx, safe.y + h - gap - lh, lw, lh};
}

int TouchControls::button_at(float x, float y) const {
    for (int i = 0; i < kButtons; i++)
        if (inside(buttons_[i].r, x, y, 4 * density_)) return i;
    return -1;
}

void TouchControls::to_game(float x, float y, int& gx, int& gy) const {
    gx = int((x - picture_.x) * host::kGameW / std::max(1.0f, picture_.w));
    gy = int((y - picture_.y) * host::kGameH / std::max(1.0f, picture_.h));
    gx = std::clamp(gx, 0, host::kGameW - 1);
    gy = std::clamp(gy, 0, host::kGameH - 1);
}

void TouchControls::pointer_to(int gx, int gy) {
    host::Event e;
    e.type = host::EV_MOUSE_MOVE;
    e.x = gx;
    e.y = gy;
    host::push_event(e);
    marker_x_ = picture_.x + (gx + 0.5f) * picture_.w / host::kGameW;
    marker_y_ = picture_.y + (gy + 0.5f) * picture_.h / host::kGameH;
    marker_t_ = 1.0f;
}

void TouchControls::mouse(int button, bool down) {
    host::Event e;
    e.type = host::EV_MOUSE_BUTTON;
    host::mouse_pos(e.x, e.y);
    e.button = button;
    e.down = down;
    host::push_event(e);
    if (button == 0) left_held_ = down;
}

void TouchControls::click(int button) {
    if (button == 0 && rclick_next_) {
        button = 1;
        rclick_next_ = false;
    }
    mouse(button, true);
    mouse(button, false);
    if (button == 1) haptic_ = true;
}

void TouchControls::key(int vkey, bool down) {
    host::Event e;
    e.type = host::EV_KEY;
    e.vkey = vkey;
    e.down = down;
    host::push_event(e);
}

void TouchControls::finger(const SDL_TouchFingerEvent& f, Uint32 type, const Config& c) {
    used = true;
    const float x = f.x * win_.w, y = f.y * win_.h;
    const Uint64 now = SDL_GetTicks();
    if (type == SDL_EVENT_FINGER_DOWN) {
        Finger fg;
        fg.x0 = fg.x = x;
        fg.y0 = fg.y = y;
        fg.t0 = now;
        const int b = button_at(x, y);
        if (b >= 0) {
            fg.role = kButton;
            fg.button = b;
            Button& bt = buttons_[b];
            bt.held = true;
            bt.anim = 1.0f;
            haptic_ = true;
            if (bt.special == 1) menu_tap_ = true;
            else if (bt.special == 2) rclick_next_ = !rclick_next_;
            else if (bt.special == 3) {
                run_lock_ = !run_lock_;
                key(0x10, run_lock_);  // VK_SHIFT
            }
            else key(bt.vkey, true);
            fingers_[f.fingerID] = fg;
            return;
        }
        // A second finger while the first is still a tap: right click
        for (auto& [id, o] : fingers_) {
            if (o.role == kPointer && !o.done && !o.dragging && !o.moved) {
                o.done = true;
                mouse(1, true);
                mouse(1, false);
                haptic_ = true;
                fg.role = kNone;
                fingers_[f.fingerID] = fg;
                return;
            }
        }
        fg.role = kPointer;
        if (c.touch_mode == TOUCH_DIRECT) {
            to_game(x, y, fg.gx0, fg.gy0);
            pointer_to(fg.gx0, fg.gy0);
        } else {
            host::mouse_pos(fg.gx0, fg.gy0);
        }
        fingers_[f.fingerID] = fg;
        return;
    }
    auto it = fingers_.find(f.fingerID);
    if (it == fingers_.end()) return;
    Finger& fg = it->second;
    if (type == SDL_EVENT_FINGER_MOTION) {
        fg.x = x;
        fg.y = y;
        if (fg.role != kPointer || fg.done) return;
        if (!fg.moved && std::hypot(x - fg.x0, y - fg.y0) > slop_) fg.moved = true;
        if (c.touch_mode == TOUCH_DIRECT) {
            int gx, gy;
            to_game(x, y, gx, gy);
            if (fg.moved && !fg.dragging) {
                // a drag: hold the left button where the finger came down, then follow it
                fg.dragging = true;
                mouse(0, true);
            }
            if (fg.moved) pointer_to(gx, gy);
        } else if (fg.moved) {
            const float k = (c.pointer_speed / 100.0f) * host::kGameW / std::max(1.0f, picture_.w) * 1.6f;
            pointer_to(fg.gx0 + int((x - fg.x0) * k), fg.gy0 + int((y - fg.y0) * k));
        }
        return;
    }
    // up
    if (fg.role == kButton && fg.button >= 0) {
        Button& bt = buttons_[fg.button];
        bt.held = false;
        if (bt.vkey) key(bt.vkey, false);
    } else if (fg.role == kPointer && !fg.done) {
        if (fg.dragging || left_held_) {
            mouse(0, false);
        } else if (!fg.moved) {
            if (c.touch_mode == TOUCH_DIRECT) pointer_to(fg.gx0, fg.gy0);
            click(0);
        }
    }
    fingers_.erase(it);
}

void TouchControls::frame(float dt, const Config& c) {
    const Uint64 now = SDL_GetTicks();
    for (auto& [id, fg] : fingers_) {
        if (fg.role != kPointer || fg.done || fg.moved || fg.dragging) continue;
        if (now - fg.t0 >= (Uint64)c.long_press_ms) {
            if (c.touch_mode == TOUCH_DIRECT) {
                fg.done = true;  // long press: right click
                mouse(1, true);
                mouse(1, false);
                haptic_ = true;
            } else {
                fg.dragging = true;  // trackpad: press and hold, then drag with the button down
                fg.moved = true;
                mouse(0, true);
                haptic_ = true;
            }
        }
    }
    for (Button& b : buttons_) b.anim = std::max(0.0f, b.anim - dt * 4.0f);
    marker_t_ = std::max(0.0f, marker_t_ - dt * 1.5f);
}

void TouchControls::clear() {
    for (auto& [id, fg] : fingers_) {
        if (fg.role == kButton && fg.button >= 0 && buttons_[fg.button].vkey) key(buttons_[fg.button].vkey, false);
    }
    if (left_held_) mouse(0, false);
    if (run_lock_) key(0x10, false);
    run_lock_ = false;
    for (Button& b : buttons_) b.held = false;
    fingers_.clear();
}

void TouchControls::draw(ImDrawList* dl, ImFont* font, const Config& c, float) {
    const float op = c.touch_opacity / 100.0f;
    for (int i = 0; i < kButtons; i++) {
        const Button& b = buttons_[i];
        const ImVec2 a(b.r.x, b.r.y), z(b.r.x + b.r.w, b.r.y + b.r.h);
        const bool lit = b.held || (b.special == 2 && rclick_next_) || (b.special == 3 && run_lock_);
        const float round = std::min(b.r.w, b.r.h) * 0.28f;
        const int fill = int((lit ? 210 : 120) * op);
        dl->AddRectFilled(a, z, lit ? rgba(110, 80, 240, fill) : rgba(20, 18, 46, fill), round);
        if (b.anim > 0) dl->AddRectFilled(a, z, rgba(170, 150, 255, int(90 * b.anim * op)), round);
        dl->AddRect(a, z, rgba(170, 150, 255, int(200 * op)), round, 1.5f * density_);
        const char* label = tr(b.label);
        const char* sub = tr(b.sub);
        float fs = std::min(b.r.h * (sub[0] ? 0.30f : 0.36f), b.r.w * 0.26f);
        ImVec2 ts = font->CalcTextSizeA(fs, FLT_MAX, 0.0f, label);
        if (ts.x > b.r.w * 0.88f) {  // long words: smaller
            fs *= b.r.w * 0.88f / ts.x;
            ts = font->CalcTextSizeA(fs, FLT_MAX, 0.0f, label);
        }
        const float ty = sub[0] ? b.r.y + b.r.h * 0.5f - ts.y * 0.85f : b.r.y + (b.r.h - ts.y) * 0.5f;
        dl->AddText(font, fs, ImVec2(b.r.x + (b.r.w - ts.x) * 0.5f, ty), rgba(240, 240, 255, int(255 * std::max(op, 0.5f))), label);
        if (sub[0]) {
            const float ss = fs * 0.62f;
            const ImVec2 s2 = font->CalcTextSizeA(ss, FLT_MAX, 0.0f, sub);
            dl->AddText(font, ss, ImVec2(b.r.x + (b.r.w - s2.x) * 0.5f, ty + ts.y * 1.05f), rgba(190, 186, 230, int(230 * std::max(op, 0.5f))), sub);
        }
    }
    if (marker_t_ > 0 && c.touch_mode == TOUCH_DIRECT) {
        dl->AddCircle(ImVec2(marker_x_, marker_y_), 18 * density_ * (1.4f - 0.4f * marker_t_), rgba(200, 180, 255, int(160 * marker_t_)), 32, 2.0f * density_);
    }
}

}  // namespace maya
