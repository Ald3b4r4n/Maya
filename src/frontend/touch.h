// Maya - touch controls (Android)
//
// Septerra Core is played with the mouse. A finger plays the mouse:
//  - Direct (default): the pointer goes where the finger is. A tap is a left click, a
//    long press or a second finger is a right click, and a drag holds the left button
//    (walking follows the finger).
//  - Trackpad: the screen moves the pointer like a laptop trackpad; a tap clicks where
//    the pointer is, a two-finger tap is a right click, press-and-hold then drag holds
//    the left button.
// Buttons beside the picture (in the side bars of a wide screen) give the game's
// keyboard: Esc, the three party members, Skill, Card, Item, Equip, Run and Options,
// plus Maya's menu and a right-click switch for the next tap.
#pragma once
#include "frontend/config.h"
#include <SDL3/SDL.h>
#include <map>
#include <string>

struct ImDrawList;
struct ImFont;

namespace maya {

class TouchControls {
public:
    // `win`: the window, `safe`: the part clear of cutouts, `picture`: where the game is
    // drawn (all in window pixels). `density`: pixels per point.
    void layout(const SDL_FRect& win, const SDL_FRect& safe, const SDL_FRect& picture, const Config& c, float density);
    void finger(const SDL_TouchFingerEvent& f, Uint32 type, const Config& c);
    void frame(float dt, const Config& c);  // long presses
    void draw(ImDrawList* dl, ImFont* font, const Config& c, float dt);
    void clear();                     // lift every finger (menu opened, app paused)

    bool take_menu() { return take(menu_tap_); }
    bool take_haptic() { return take(haptic_); }
    bool used = false;                // touched since the last controller input

private:
    struct Button {
        const char* label;
        const char* sub;   // the key, small under the label
        int vkey;          // 0: special
        int special;       // 1 = menu, 2 = right-click switch, 3 = run switch (Shift held)
        SDL_FRect r{};
        float anim = 0;
        bool held = false;
    };
    enum Role { kNone, kButton, kPointer };
    struct Finger {
        Role role = kNone;
        int button = -1;
        float x0 = 0, y0 = 0, x = 0, y = 0;
        Uint64 t0 = 0;
        bool moved = false, dragging = false, done = false;
        int gx0 = 0, gy0 = 0;  // trackpad: pointer when the finger came down
    };

    static bool take(bool& f) { const bool t = f; f = false; return t; }
    int button_at(float x, float y) const;
    void to_game(float x, float y, int& gx, int& gy) const;
    void pointer_to(int gx, int gy);
    void mouse(int button, bool down);
    void click(int button);
    void key(int vkey, bool down);

    SDL_FRect win_{}, picture_{};
    float density_ = 1.0f;
    float slop_ = 12.0f;
    // Labels go through tr(); the keys are the game's (septerra.ini, [HotKeys]).
    Button buttons_[16] = {
        {"MENU", "", 0, 1},       {"ESC", "Esc", 0x1B, 0},   {"R-CLICK", "next tap", 0, 2},
        {"1", "Q", 'Q', 0},       {"2", "A", 'A', 0},        {"3", "Y", 'Y', 0},
        {"SKILL", "W", 'W', 0},   {"CARD", "E", 'E', 0},     {"ITEM", "R", 'R', 0},
        {"EQUIP", "T", 'T', 0},   {"FLEE", "Z", 'Z', 0},     {"OPTIONS", "X", 'X', 0},
        {"ENTER", "", 0x0D, 0},
        {"PARTY", "Space", ' ', 0},  // the subscreens: stats, skills, cards, items, equipment
        {"MAP", "Tab", 0x09, 0},     // explore / map
        {"RUN", "Shift", 0, 3},      // the party runs while Shift is held: on / off
    };
    static constexpr int kButtons = 16;
    bool run_lock_ = false;
    std::map<SDL_FingerID, Finger> fingers_;
    bool rclick_next_ = false;
    bool menu_tap_ = false, haptic_ = false;
    bool left_held_ = false;
    // pointer marker (where the last touch put the pointer), fades out
    float marker_x_ = 0, marker_y_ = 0, marker_t_ = 0;
};

}  // namespace maya
