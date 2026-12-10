// Maya - finger and mouse-wheel scrolling for the menu (Dear ImGui)
#include "frontend/touch_menu.h"
#include "imgui.h"
#include "imgui_internal.h"
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace maya {

namespace {

constexpr Uint64 kLongPressNs = 350000000ull;
constexpr Uint64 kFlickWindowNs = 100000000ull;  // a flick's speed: the last 0.1 s of the swipe
constexpr Uint64 kHeldStillNs = 60000000ull;     // finger resting this long before lifting: no fling
constexpr float kFriction = 5.5f;                // fling slow-down, 1/s (distance = speed / friction)
constexpr float kMaxFling = 2.4f;                // fling speed limit, window heights per second
constexpr float kMinFling = 0.8f;                // slower than this (window heights per second): no fling
constexpr float kWheelGlide = 16.0f;             // wheel: share of the rest covered per second (exp)

// The window a vertical swipe should scroll: the one under the finger, or the
// nearest parent that can scroll.
ImGuiWindow* scrollable_under_mouse() {
    ImGuiContext& g = *GImGui;
    for (ImGuiWindow* w = g.HoveredWindow; w; w = w->ParentWindow) {
        if (w->ScrollMax.y > 0.0f && !(w->Flags & ImGuiWindowFlags_NoScrollWithMouse)) return w;
        if (!(w->Flags & ImGuiWindowFlags_ChildWindow)) break;
    }
    return nullptr;
}

// Scrolls window `id` by `dy` pixels (positive = content goes down). Returns the
// distance it really moved: less at either end of the list.
float scroll_window(unsigned id, float dy) {
    ImGuiWindow* w = ImGui::FindWindowByID(id);
    if (!w) return 0.0f;
    // A SetScrollY from an earlier frame may not be applied yet: start from it.
    const float cur = w->ScrollTarget.y < FLT_MAX ? w->ScrollTarget.y : w->Scroll.y;
    const float y = std::clamp(cur - dy, 0.0f, w->ScrollMax.y);
    ImGui::SetScrollY(w, y);
    return cur - y;
}

}  // namespace

void TouchMenu::press_at_start() {
    ImGuiIO& io = ImGui::GetIO();
    io.AddMouseSourceEvent(ImGuiMouseSource_TouchScreen);
    io.AddMousePosEvent(sx_, sy_);
    io.AddMouseButtonEvent(ImGuiMouseButton_Left, true);
    if (x_ != sx_ || y_ != sy_) io.AddMousePosEvent(x_, y_);
    mode_ = kDrag;
}

// Called once ImGui knows which window is under the finger (it is hovered from
// the moment the finger comes down): a vertical move over something that
// scrolls scrolls it, anything else drags the item under the finger.
void TouchMenu::decide() {
    ImGuiWindow* w = std::fabs(y_ - sy_) >= std::fabs(x_ - sx_) ? scrollable_under_mouse() : nullptr;
    if (w) {
        mode_ = kScroll;
        target_ = w->ID;
        scroll_ += y_ - sy_;  // catch up with the slop: the list stays under the finger
    } else {
        press_at_start();
    }
}

// Speed of the finger over the last moments of the swipe, px/s. Averaging over
// a time window (not event to event) keeps bursts of touch events, which can
// arrive a fraction of a millisecond apart, from making wild speeds.
float TouchMenu::flick_velocity(Uint64 now) const {
    if (sample_n_ < 2) return 0.0f;
    const Sample& last = samples_[(sample_n_ - 1) % kSamples];
    if (now - last.t > kHeldStillNs) return 0.0f;  // stopped before lifting
    const Sample* old = &last;
    for (int i = sample_n_ - 2; i >= 0 && i >= sample_n_ - kSamples; i--) {
        const Sample& s = samples_[i % kSamples];
        if (last.t - s.t > kFlickWindowNs) break;
        old = &s;
    }
    const double dt = double(last.t - old->t) / 1e9;
    if (dt < 0.012) return 0.0f;  // too short to tell
    const float v = float((last.y - old->y) / dt);
    const float vmax = kMaxFling * wh_;
    return std::clamp(v, -vmax, vmax);
}

void TouchMenu::finger(const SDL_TouchFingerEvent& f, Uint32 type, float ww, float wh, float density) {
    ImGuiIO& io = ImGui::GetIO();
    const float x = f.x * ww, y = f.y * wh;
    const Uint64 now = SDL_GetTicksNS();
    if (type == SDL_EVENT_FINGER_DOWN) {
        if (down_) return;  // one finger drives the menu; the others are ignored
        // A finger on a list that is still gliding just stops it.
        stopped_fling_ = target_ != 0 && velocity_ != 0.0f;
        down_ = true;
        id_ = f.fingerID;
        mode_ = kPending;
        moved_ = false;
        sx_ = x_ = x;
        sy_ = y_ = y;
        wh_ = wh;
        t0_ = last_t_ = now;
        velocity_ = 0;
        scroll_ = 0;
        target_ = 0;
        wheel_left_ = 0;
        samples_[0] = {now, y};
        sample_n_ = 1;
        slop_ = 10.0f * std::max(1.0f, density);
        // Hover first, so the item under the finger is known when the press comes
        io.AddMouseSourceEvent(ImGuiMouseSource_TouchScreen);
        io.AddMousePosEvent(x, y);
        return;
    }
    if (!down_ || f.fingerID != id_) return;

    if (type == SDL_EVENT_FINGER_MOTION) {
        const float dy = y - y_;
        x_ = x;
        y_ = y;
        last_t_ = now;
        samples_[sample_n_ % kSamples] = {now, y};
        sample_n_++;
        if (mode_ == kPending) {
            if (std::hypot(x - sx_, y - sy_) > slop_) moved_ = true;  // decided in frame()
            return;
        }
        if (mode_ == kScroll) scroll_ += dy;  // the list follows the finger one to one
        else if (mode_ == kDrag) io.AddMousePosEvent(x, y);
        return;
    }

    // Up or cancelled
    const bool cancelled = type == SDL_EVENT_FINGER_CANCELED;
    if (mode_ == kPending && moved_ && !cancelled) decide();  // a flick faster than a frame
    if (mode_ == kPending && !cancelled && !stopped_fling_) {
        // A tap: press and release where the finger came down
        io.AddMouseSourceEvent(ImGuiMouseSource_TouchScreen);
        io.AddMousePosEvent(sx_, sy_);
        io.AddMouseButtonEvent(ImGuiMouseButton_Left, true);
        io.AddMouseButtonEvent(ImGuiMouseButton_Left, false);
    } else if (mode_ == kDrag) {
        if (cancelled) io.AddMousePosEvent(-FLT_MAX, -FLT_MAX);  // release away from the item
        io.AddMouseButtonEvent(ImGuiMouseButton_Left, false);
    }
    velocity_ = mode_ == kScroll && !cancelled ? flick_velocity(now) : 0.0f;
    if (std::fabs(velocity_) < kMinFling * wh_) velocity_ = 0;  // a slow drag stops where the finger left it
    // No hover highlight left behind after the finger is gone
    io.AddMousePosEvent(-FLT_MAX, -FLT_MAX);
    down_ = false;
    stopped_fling_ = false;
}

bool TouchMenu::wheel(float notches, float step_px) {
    if (down_ || !GImGui) return false;
    ImGuiWindow* w = scrollable_under_mouse();  // hovered in the frame before
    if (!w) return false;
    if (w->ID != wheel_target_) {
        wheel_target_ = w->ID;
        wheel_left_ = 0;
    }
    // Turning back cancels what is left of the other way.
    const float add = notches * step_px;
    if ((add > 0) != (wheel_left_ > 0)) wheel_left_ = 0;
    wheel_left_ = std::clamp(wheel_left_ + add, -6 * step_px, 6 * step_px);
    target_ = 0;  // a gliding fling stops
    velocity_ = 0;
    return true;
}

void TouchMenu::frame(float dt) {
    dt = std::clamp(dt, 0.0f, 0.1f);
    if (down_ && mode_ == kPending) {
        if (moved_) decide();
        else if (SDL_GetTicksNS() - t0_ > kLongPressNs) press_at_start();  // long press: drag in place
    }

    // Mouse wheel glide
    if (wheel_target_ && wheel_left_ != 0.0f) {
        float move = wheel_left_ * (1.0f - std::exp(-dt * kWheelGlide));
        if (std::fabs(wheel_left_) < 1.0f || std::fabs(move) < 0.5f) move = wheel_left_;
        const float moved = scroll_window(wheel_target_, move);
        wheel_left_ = std::fabs(moved) + 0.01f < std::fabs(move) ? 0.0f : wheel_left_ - move;  // the end: stop
        if (wheel_left_ == 0.0f) wheel_target_ = 0;
    }

    if (!target_) return;
    if (!down_ && mode_ == kScroll) {
        scroll_ += velocity_ * dt;  // momentum
        velocity_ *= std::exp(-dt * kFriction);
        if (std::fabs(velocity_) < 25.0f) velocity_ = 0;
    }
    if (scroll_ != 0.0f) {
        const float moved = scroll_window(target_, scroll_);
        if (std::fabs(moved) + 0.01f < std::fabs(scroll_)) velocity_ = 0;  // hit the end
        scroll_ = 0;
    }
    if (!down_ && velocity_ == 0.0f) {
        target_ = 0;
        mode_ = kPending;
    }
}

void TouchMenu::log_scroll(int loop) {
    for (ImGuiWindow* w : GImGui->Windows)
        if (w->WasActive && w->ScrollMax.y > 0.0f) std::fprintf(stderr, "scroll %d %s %.1f / %.1f\n", loop, w->Name, w->Scroll.y, w->ScrollMax.y);
}

void TouchMenu::cancel() {
    if (down_ && mode_ == kDrag) ImGui::GetIO().AddMouseButtonEvent(ImGuiMouseButton_Left, false);
    down_ = false;
    target_ = 0;
    velocity_ = 0;
    scroll_ = 0;
    wheel_target_ = 0;
    wheel_left_ = 0;
}

}  // namespace maya
