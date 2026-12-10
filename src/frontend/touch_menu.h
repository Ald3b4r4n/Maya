// Maya - finger and mouse-wheel scrolling for the menu (Dear ImGui)
//
// ImGui is made for a mouse. This turns one finger into what a touch screen
// user expects: a tap is a click, a vertical swipe moves the list under the
// finger exactly with it (and a flick carries on a little, slowing down), and a
// sideways drag or a long press drags what is under the finger (sliders, the
// map). SDL's own touch-to-mouse events are turned off; this is the only path
// from fingers to the menu.
//
// It also scrolls the menu for the mouse wheel: a fixed distance per notch,
// glided over a few frames instead of ImGui's large instant jumps.
#pragma once
#include <SDL3/SDL.h>

namespace maya {

class TouchMenu {
public:
    // A finger event while the menu is on screen; `ww`, `wh`: window size.
    void finger(const SDL_TouchFingerEvent& f, Uint32 type, float ww, float wh, float density);
    // A mouse wheel turn (notches, positive = away from the user) before ImGui
    // sees it. Returns false when nothing under the mouse scrolls: then ImGui
    // gets the wheel as usual.
    bool wheel(float notches, float step_px);
    // Once per frame, after ImGui::NewFrame(): long press, scrolling and momentum.
    void frame(float dt);
    void cancel();               // forget the finger (menu closed, app paused)
    bool active() const { return down_; }
    static void log_scroll(int loop);  // research aid: prints the scrolled windows' positions

private:
    enum Mode { kPending, kScroll, kDrag };
    void press_at_start();
    void decide();               // the finger moved: scroll or drag?
    float flick_velocity(Uint64 now) const;

    bool down_ = false;
    SDL_FingerID id_ = 0;
    Mode mode_ = kPending;
    bool moved_ = false;         // went past the tap slop while pending
    bool stopped_fling_ = false; // this touch stopped a moving list: not a tap
    float sx_ = 0, sy_ = 0;      // where the finger came down
    float x_ = 0, y_ = 0;        // where it is now
    float slop_ = 12;            // movement that still counts as a tap
    float wh_ = 720;             // window height, for the fling speed limit
    Uint64 t0_ = 0, last_t_ = 0;
    unsigned target_ = 0;        // ImGuiID of the window being scrolled
    float scroll_ = 0;           // pixels to scroll at the next frame
    float velocity_ = 0;         // px/s, for momentum after the finger lifts

    // Recent finger positions, for the speed of a flick
    static constexpr int kSamples = 16;
    struct Sample { Uint64 t; float y; };
    Sample samples_[kSamples] = {};
    int sample_n_ = 0;

    // Mouse wheel: distance still to glide, and the window it scrolls
    unsigned wheel_target_ = 0;
    float wheel_left_ = 0;
};

}  // namespace maya
