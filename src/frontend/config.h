// Maya - user settings (maya.ini next to the program; on Android in the app's folder)
#pragma once
#include <string>

namespace maya {

enum Filter : int { FILTER_PIXEL, FILTER_SMOOTH, FILTER_SHARP, FILTER_COUNT };
enum Aspect : int { ASPECT_4_3, ASPECT_STRETCH, ASPECT_COUNT };
// How a finger drives the game's mouse pointer
enum TouchMode : int {
    TOUCH_DIRECT,    // the pointer goes where the finger is: tap = click, hold = right click
    TOUCH_TRACKPAD,  // the screen is a trackpad: drag moves the pointer, tap = click
    TOUCH_MODE_COUNT
};

struct Config {
    // Game
    std::string game_dir;       // folder with septerra.exe (UTF-8, ends with a separator)
    bool sounds = true;
    bool point_sounds = true;   // ambient sounds placed in the scene
    bool run_default = false;   // characters run instead of walking
    bool movies = true;         // the game's movies
    bool intro = true;          // the movies at start (logos, opening)

    // Display
    bool fullscreen = false;
    int window_scale = 2;       // window = 640x480 * scale
    bool vsync = true;
    int filter = FILTER_SHARP;
    int aspect = ASPECT_4_3;
    bool show_fps = false;

    // Audio
    int volume = 100;           // 0..100 %

    // Cheats
    bool cheat_enemy_status = false;  // the enemies' hit points over their heads
    bool cheat_enemy_sight = false;   // where the enemies look (stealth)
    bool cheat_full_core = false;     // the party's core always fully charged in combat
    bool cheat_hide_text = false;     // no text boxes (screenshots)
    bool cheat_fps = false;           // the game's own frame counter

    // Touch (Android)
    bool touch_controls = true;
    int touch_mode = TOUCH_DIRECT;
    int touch_size = 100;       // % of the default button size
    int touch_opacity = 70;     // %
    int pointer_speed = 100;    // trackpad and controller stick, %
    bool haptics = true;
    int long_press_ms = 450;    // hold this long for a right click (direct mode)

    // Controller
    int deadzone = 20;          // %

    // Last session (shown on Home)
    std::string last_played;    // date and time
    int last_seconds = 0;
    int total_seconds = 0;

    void load(const std::string& path);
    void save(const std::string& path) const;
};

}  // namespace maya
