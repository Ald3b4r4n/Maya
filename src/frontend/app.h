// Maya - the application: window, menu, input and the game session
#pragma once
#include "frontend/config.h"
#include "frontend/gpu_filters.h"
#include "frontend/touch.h"
#include "frontend/touch_menu.h"
#include <SDL3/SDL.h>
#include <cstdint>
#include <mutex>
#include <string>
#include <vector>

struct ImFont;

namespace maya {

int run_app(int argc, char* argv[]);

enum Page : int { PAGE_HOME, PAGE_STATES, PAGE_CHEATS, PAGE_CONTROLS, PAGE_SETTINGS, PAGE_ABOUT, PAGE_COUNT };

constexpr const char* kRepoUrl = "https://github.com/Ald3b4r4n/Maya";
constexpr const char* kReleasesUrl = "https://github.com/Ald3b4r4n/Maya/releases";
constexpr const char* kPortfolioUrl = "https://antoniorafael.com.br";
constexpr const char* kCompanyUrl = "https://arsoftwaredevelopment.com.br";

struct App {
    Config cfg;
    std::string base_dir;   // folder of Maya.exe (UTF-8, ends with a separator), or the data folder below
    std::string data_dir;   // RecompLauncher's data folder for this game (RECOMPLAUNCHER_DATA), or ""
    bool launcher = false;  // RecompLauncher started Maya: it installs the updates
    std::string cfg_path;

    SDL_Window* win = nullptr;
    SDL_Renderer* ren = nullptr;
    SDL_Texture* tex = nullptr;      // the game picture, 640x480 RGB565
    SDL_Texture* tex_sharp = nullptr;  // Sharp: the picture at a whole multiple
    SDL_Texture* tex_fsr = nullptr;    // FSR: EASU's output, the size of the picture on screen
    int sharp_w = 0, sharp_h = 0, fsr_w = 0, fsr_h = 0;
    GpuFilters gpu;                  // FSR, xBR, CRT (SDL's GPU renderer on Vulkan only)
    std::string gpu_why;             // why they are not available
    std::vector<uint16_t> frame;
    uint64_t frame_seq = 0;
    SDL_Gamepad* pad = nullptr;
    float pad_x = 0, pad_y = 0;      // pointer motion still to apply (sub-pixel)

    // State
    bool running = true;
    bool booted = false;             // the game was started
    bool menu_open = true;
    int page = PAGE_HOME;
    float ui_scale = 1.0f, ui_scale_applied = 0.0f;
    SDL_FRect game_rect{0, 0, 0, 0}; // where the picture is drawn (window pixels)
    bool req_boot = false, req_exit = false, req_window = false;
    std::string boot_error;
    std::string game_check;          // what is wrong with the chosen folder ("" = fine)
    std::string checked_dir;

    // Folder picker (the dialog callback runs on another thread)
    std::mutex dialog_mtx;
    std::string dialog_result;
    bool dialog_open = false, dialog_done = false;
    bool browser_open = false;       // Android: the built-in folder browser
    std::string browse_dir;

    // Touch
    bool touch_ui = false;           // fingers drive the menu and the on-screen controls
    bool touch_sim = false;          // desktop: the mouse plays a finger (MAYA_TOUCH_SIM=1)
    TouchControls touch;
    TouchMenu touch_menu;
    SDL_FRect safe{};
    bool touch_visible() const { return touch_ui && cfg.touch_controls; }

    // Session
    Uint64 session_start = 0;
    double play_seconds = 0;
    double fps = 0;

    // Messages
    std::string toast;
    Uint64 toast_until = 0;

    ImFont* font_body = nullptr;
    ImFont* font_bold = nullptr;
    ImFont* font_title = nullptr;

    void show_toast(const std::string& msg, double seconds = 3.0);
    void check_game_dir();
    bool boot_game();
    void open_folder_dialog();
    void set_menu(bool open);
    void apply_window();
    void apply_audio();
    void set_fullscreen(bool on);
    bool borderless_full = false;   // full screen as a borderless window (see set_fullscreen)
    void save_cfg() { cfg.save(cfg_path); }

    // Save states (runtime/savestate.h): slot 0 is the quick one (F6 / F9)
    static constexpr int kStateSlots = 6;
    std::string state_path(int slot) const;
    bool state_save(int slot);
    bool state_load(int slot);      // also before the game started: it starts it
    int state_load_pending = -1;    // a load asked for before the game started
    void state_poll();              // the outcome, as a toast

    // The phone's keyboard for the name of a save made on the game's own save screen
    bool name_keyboard = false;     // opened by name_entry_poll
    uint32_t name_clicks = 0;
    void name_entry_poll();         // every frame: open it on a tap on the name box, close it when the screen goes
    void name_entry_text(const char* utf8);  // typed letters with accents, sent without them

    // UI (ui.cpp)
    void ui_init();
    void ui_shutdown();
    void ui_frame();
};

}  // namespace maya
