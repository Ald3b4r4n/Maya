// Maya - window, input and the game session (main thread)
//
// The game runs on its own thread (runtime::start); this thread owns the window, the
// menu (Dear ImGui), the touch controls and the controller. Input goes to the game as
// host events; the game's frames come back through host::take_frame. While the menu
// is open the game is paused (host::set_paused).
#include "frontend/app.h"
#include "frontend/cheats.h"
#include "frontend/keymap.h"
#include "frontend/path_util.h"
#include "imgui.h"
#include "imgui_impl_sdl3.h"
#include "imgui_impl_sdlrenderer3.h"
#include "runtime/host_frontend.h"
#include "runtime/runtime.h"
#if defined(__ANDROID__)
#include "frontend/android.h"
#endif
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <filesystem>

namespace maya {

namespace {

App* g_app = nullptr;

// ---------------------------------------------------------------- requests from the game thread

std::atomic<int> g_warp_x{-1}, g_warp_y{-1};

void cursor_from_game(int what, int a, int b) {
    if (what == host::CURSOR_WARP) {
        g_warp_x = a;
        g_warp_y = b;
    }
}

int message_from_game(const char* text, const char* caption, uint32_t type) {
    // Errors of the game (missing files and the like): shown over the window
    const SDL_MessageBoxButtonData ok{SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT, 1, "OK"};
    SDL_MessageBoxData d{};
    d.flags = (type & 0x10) ? SDL_MESSAGEBOX_ERROR : SDL_MESSAGEBOX_INFORMATION;
    d.window = nullptr;  // any thread: no parent
    d.title = caption;
    d.message = text;
    d.numbuttons = 1;
    d.buttons = &ok;
    int pressed = 1;
    SDL_ShowMessageBox(&d, &pressed);
    return 1;
}

// ---------------------------------------------------------------- input to the game

void send_mouse_move(int x, int y) {
    host::Event e;
    e.type = host::EV_MOUSE_MOVE;
    e.x = std::clamp(x, 0, host::kGameW - 1);
    e.y = std::clamp(y, 0, host::kGameH - 1);
    host::push_event(e);
}

void send_button(int button, bool down) {
    host::Event e;
    e.type = host::EV_MOUSE_BUTTON;
    host::mouse_pos(e.x, e.y);
    e.button = button;
    e.down = down;
    host::push_event(e);
}

void send_key(int vkey, bool down, int scancode = 0) {
    host::Event e;
    e.type = host::EV_KEY;
    e.vkey = vkey;
    e.scancode = scancode;
    e.down = down;
    host::push_event(e);
}

bool window_to_game(const App& app, float wx, float wy, int& gx, int& gy) {
    const SDL_FRect& r = app.game_rect;
    if (r.w <= 0 || r.h <= 0) return false;
    gx = int((wx - r.x) * host::kGameW / r.w);
    gy = int((wy - r.y) * host::kGameH / r.h);
    const bool in = gx >= 0 && gy >= 0 && gx < host::kGameW && gy < host::kGameH;
    gx = std::clamp(gx, 0, host::kGameW - 1);
    gy = std::clamp(gy, 0, host::kGameH - 1);
    return in;
}

// Controller: what each button does in the game
struct PadMap { SDL_GamepadButton b; int vkey; int mouse; };
const PadMap kPadMap[] = {
    {SDL_GAMEPAD_BUTTON_SOUTH, 0, 0},           // A: left click
    {SDL_GAMEPAD_BUTTON_EAST, 0, 1},            // B: right click
    {SDL_GAMEPAD_BUTTON_WEST, 0x1B, -1},        // X: Esc
    {SDL_GAMEPAD_BUTTON_NORTH, 0x0D, -1},       // Y: Enter
    {SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, 'Q', -1},   // LB: party member 1
    {SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, 'A', -1},  // RB: party member 2
    {SDL_GAMEPAD_BUTTON_LEFT_STICK, 'Y', -1},      // L3: party member 3
    {SDL_GAMEPAD_BUTTON_RIGHT_STICK, 'Z', -1},     // R3: run / form party
    {SDL_GAMEPAD_BUTTON_DPAD_UP, 'W', -1},      // skill
    {SDL_GAMEPAD_BUTTON_DPAD_RIGHT, 'E', -1},   // card
    {SDL_GAMEPAD_BUTTON_DPAD_DOWN, 'R', -1},    // item
    {SDL_GAMEPAD_BUTTON_DPAD_LEFT, 'T', -1},    // equip
    {SDL_GAMEPAD_BUTTON_START, 'X', -1},        // the game's options
};

void pad_button(App& app, SDL_GamepadButton b, bool down) {
    for (const PadMap& m : kPadMap) {
        if (m.b != b) continue;
        if (m.mouse >= 0) send_button(m.mouse, down);
        else send_key(m.vkey, down);
    }
    (void)app;
}

// Sticks move the pointer; the left trigger slows it down, for precise clicks
void pad_pointer(App& app, float dt) {
    if (!app.pad) return;
    auto axis = [&](SDL_GamepadAxis a) {
        float v = SDL_GetGamepadAxis(app.pad, a) / 32767.0f;
        const float dz = app.cfg.deadzone / 100.0f;
        if (std::fabs(v) < dz) return 0.0f;
        v = (std::fabs(v) - dz) / (1.0f - dz) * (v < 0 ? -1.0f : 1.0f);
        return v * std::fabs(v);  // finer near the centre
    };
    float x = axis(SDL_GAMEPAD_AXIS_LEFTX) + axis(SDL_GAMEPAD_AXIS_RIGHTX);
    float y = axis(SDL_GAMEPAD_AXIS_LEFTY) + axis(SDL_GAMEPAD_AXIS_RIGHTY);
    if (x == 0 && y == 0) return;
    float speed = 520.0f * app.cfg.pointer_speed / 100.0f;
    if (SDL_GetGamepadAxis(app.pad, SDL_GAMEPAD_AXIS_LEFT_TRIGGER) > 16000) speed *= 0.35f;
    if (SDL_GetGamepadAxis(app.pad, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) > 16000) speed *= 1.8f;
    app.pad_x += x * speed * dt;
    app.pad_y += y * speed * dt;
    const int dx = int(app.pad_x), dy = int(app.pad_y);
    if (dx == 0 && dy == 0) return;
    app.pad_x -= dx;
    app.pad_y -= dy;
    int mx, my;
    host::mouse_pos(mx, my);
    send_mouse_move(mx + dx, my + dy);
    app.touch.used = false;
}

#if defined(__ANDROID__)
bool SDLCALL lifecycle_watch(void* ud, SDL_Event* e) {
    auto* app = static_cast<App*>(ud);
    if (e->type == SDL_EVENT_WILL_ENTER_BACKGROUND || e->type == SDL_EVENT_TERMINATING) {
        app->touch.clear();
        app->touch_menu.cancel();
        if (app->booted) app->set_menu(true);
        app->save_cfg();
    }
    return true;
}
#endif

std::string exe_dir() {
    const char* b = SDL_GetBasePath();
    return b ? as_dir(b) : std::string("./");
}

std::string now_text() {
    std::time_t t = std::time(nullptr);
    char buf[64];
    std::strftime(buf, sizeof(buf), "%Y-%m-%d %H:%M", std::localtime(&t));
    return buf;
}

}  // namespace

// ---------------------------------------------------------------- App

void App::show_toast(const std::string& msg, double seconds) {
    toast = msg;
    toast_until = SDL_GetTicksNS() + Uint64(seconds * 1e9);
}

void App::check_game_dir() {
    if (checked_dir == cfg.game_dir) return;
    checked_dir = cfg.game_dir;
    game_check = cfg.game_dir.empty() ? "Choose the folder of your Septerra Core installation." : runtime::check_game_dir(cfg.game_dir);
}

bool App::boot_game() {
    check_game_dir();
    if (!game_check.empty()) {
        boot_error = game_check;
        return false;
    }
    runtime::Options opt;
    opt.game_dir = cfg.game_dir;
    opt.save_dir = cfg.game_dir;
    opt.sounds = cfg.sounds;
    opt.point_sounds = cfg.point_sounds;
    opt.run_default = cfg.run_default;
    opt.movies = cfg.movies;
    opt.intro = cfg.intro;
    cheats::install();
    cheats::apply(cfg);
    std::string err;
    if (!runtime::start(opt, err)) {
        boot_error = "Could not start the game: " + err;
        return false;
    }
    boot_error.clear();
    booted = true;
    session_start = SDL_GetTicksNS();
    play_seconds = 0;
    apply_audio();
    set_menu(false);
    cfg.last_played = now_text();
    save_cfg();
    return true;
}

void App::set_menu(bool open) {
    if (!booted) { menu_open = true; host::set_paused(false); return; }
    if (open == menu_open) return;
    menu_open = open;
    touch.clear();
    touch_menu.cancel();
    if (open) page = PAGE_HOME;
    host::set_paused(open);
    if (!open) cheats::apply(cfg);
}

void App::apply_window() {
#if !defined(__ANDROID__)
    if (cfg.fullscreen) {
        SDL_SetWindowFullscreen(win, true);
        return;
    }
    SDL_SetWindowFullscreen(win, false);
    SDL_SetWindowSize(win, 640 * cfg.window_scale, 480 * cfg.window_scale);
    SDL_SetWindowPosition(win, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);
#endif
    SDL_SetRenderVSync(ren, cfg.vsync ? 1 : SDL_RENDERER_VSYNC_DISABLED);
}

void App::apply_audio() { host::set_volume(cfg.volume / 100.0f, cfg.volume / 100.0f); }

void App::open_folder_dialog() {
#if defined(__ANDROID__)
    browser_open = true;
    if (browse_dir.empty()) browse_dir = cfg.game_dir.empty() ? android::storage_root() : cfg.game_dir;
#else
    {
        std::lock_guard<std::mutex> lk(dialog_mtx);
        if (dialog_open) return;
        dialog_open = true;
        dialog_done = false;
        dialog_result.clear();
    }
    SDL_ShowOpenFolderDialog(
        [](void* ud, const char* const* list, int) {
            App* app = static_cast<App*>(ud);
            std::lock_guard<std::mutex> lk(app->dialog_mtx);
            app->dialog_result = list && list[0] ? list[0] : "";
            app->dialog_done = true;
        },
        this, win, cfg.game_dir.empty() ? nullptr : cfg.game_dir.c_str(), false);
#endif
}

// ---------------------------------------------------------------- picture

namespace {

void layout(App& app) {
    int ww = 0, wh = 0;
    SDL_GetWindowSize(app.win, &ww, &wh);
    SDL_Rect sr{0, 0, ww, wh};
    if (app.touch_ui) SDL_GetWindowSafeArea(app.win, &sr);
    app.safe = {float(sr.x), float(sr.y), float(sr.w), float(sr.h)};
    // the picture: 4:3 in the middle of the safe area (or stretched to it)
    SDL_FRect area = app.safe;
    SDL_FRect r = area;
    if (app.cfg.aspect == ASPECT_4_3) {
        const float k = std::min(area.w / 640.0f, area.h / 480.0f);
        r.w = 640.0f * k;
        r.h = 480.0f * k;
        r.x = area.x + (area.w - r.w) * 0.5f;
        r.y = area.y + (area.h - r.h) * 0.5f;
    }
    app.game_rect = r;
    if (app.touch_ui) {
        float density = SDL_GetWindowDisplayScale(app.win);
        if (density <= 0) density = 1.0f;
        app.touch.layout({0, 0, float(ww), float(wh)}, app.safe, r, app.cfg, density);
    }
}

void draw_game(App& app) {
    if (host::take_frame(app.frame.data(), app.frame_seq)) SDL_UpdateTexture(app.tex, nullptr, app.frame.data(), 640 * 2);
    SDL_SetTextureScaleMode(app.tex, app.cfg.filter == FILTER_PIXEL ? SDL_SCALEMODE_NEAREST : SDL_SCALEMODE_LINEAR);
    SDL_FRect r = app.game_rect;
    if (app.cfg.filter == FILTER_SHARP && app.cfg.aspect == ASPECT_4_3) {
        // sharp: the largest whole multiple, then a smooth step to the window
        const float k = std::floor(std::min(r.w / 640.0f, r.h / 480.0f));
        (void)k;  // SDL scales with bilinear filtering; the texture is already crisp at 2x and up
    }
    SDL_RenderTexture(app.ren, app.tex, nullptr, &r);
    if (app.menu_open) {
        SDL_SetRenderDrawBlendMode(app.ren, SDL_BLENDMODE_BLEND);
        SDL_SetRenderDrawColor(app.ren, 6, 6, 18, 150);
        SDL_RenderFillRect(app.ren, nullptr);
    }
}

}  // namespace

// ---------------------------------------------------------------- main loop

int run_app(int argc, char* argv[]) {
    SDL_SetAppMetadata("Maya", MAYA_VERSION, "io.github.ald3b4r4n.maya");
#if defined(__ANDROID__)
    SDL_SetHint(SDL_HINT_ORIENTATIONS, "LandscapeLeft LandscapeRight");
    SDL_SetHint(SDL_HINT_ANDROID_TRAP_BACK_BUTTON, "1");
    const bool touch_ui = true, touch_sim = false;
#else
    const bool touch_sim = std::getenv("MAYA_TOUCH_SIM") != nullptr;
    const bool touch_ui = touch_sim;
    if (touch_sim) SDL_SetHint(SDL_HINT_MOUSE_TOUCH_EVENTS, "1");
#endif
    if (touch_ui) SDL_SetHint(SDL_HINT_TOUCH_MOUSE_EVENTS, "0");
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_GAMEPAD)) {
        std::fprintf(stderr, "SDL_Init failed: %s\n", SDL_GetError());
        return 1;
    }
    App app;
    g_app = &app;
    app.touch_ui = touch_ui;
    app.touch_sim = touch_sim;
#if defined(__ANDROID__)
    SDL_AddEventWatch(lifecycle_watch, &app);
    app.base_dir = as_dir(android::files_dir());
#else
    app.base_dir = exe_dir();
#endif
    app.cfg_path = app.base_dir + "maya.ini";
    app.cfg.load(app.cfg_path);
    for (int i = 1; i < argc; i++) {
        std::string a = argv[i];
        if (a.rfind("--game=", 0) == 0) app.cfg.game_dir = as_dir(a.substr(7));
    }
    if (!app.cfg.game_dir.empty()) app.cfg.game_dir = as_dir(app.cfg.game_dir);
    host::set_message_box(message_from_game);
    host::set_cursor_fn(cursor_from_game);
    app.frame.assign(640 * 480, 0);

    const std::string title = std::string("Maya ") + MAYA_VERSION;
    app.win = SDL_CreateWindow(title.c_str(), 640 * app.cfg.window_scale, 480 * app.cfg.window_scale,
                               SDL_WINDOW_RESIZABLE);
    if (!app.win) { std::fprintf(stderr, "SDL_CreateWindow failed: %s\n", SDL_GetError()); return 1; }
#if defined(__ANDROID__)
    SDL_SetWindowFullscreen(app.win, true);
    android::update_check(false);
#else
    SDL_SetWindowMinimumSize(app.win, 640, 480);
    if (app.cfg.fullscreen) SDL_SetWindowFullscreen(app.win, true);
    if (const char* ws = std::getenv("MAYA_UI_WINDOW")) {  // dev: "WxH", e.g. a phone screen
        int w = 0, h = 0;
        if (std::sscanf(ws, "%dx%d", &w, &h) == 2 && w > 0 && h > 0) SDL_SetWindowSize(app.win, w, h);
    }
#endif
    app.ren = SDL_CreateRenderer(app.win, nullptr);
    if (!app.ren) { std::fprintf(stderr, "SDL_CreateRenderer failed: %s\n", SDL_GetError()); return 1; }
    SDL_SetRenderVSync(app.ren, app.cfg.vsync ? 1 : SDL_RENDERER_VSYNC_DISABLED);
    app.tex = SDL_CreateTexture(app.ren, SDL_PIXELFORMAT_RGB565, SDL_TEXTUREACCESS_STREAMING, 640, 480);
    app.ui_init();
    ImGui_ImplSDL3_InitForSDLRenderer(app.win, app.ren);
    ImGui_ImplSDLRenderer3_Init(app.ren);
    app.check_game_dir();

    // Development hooks: MAYA_PLAY=1 starts the game at once; MAYA_INPUT scripts the
    // game's mouse and keys ("ms:click:x:y,ms:rclick:x:y,ms:key:VK,ms:move:x:y");
    // MAYA_SHOT=<prefix> saves the game picture every 2 s, MAYA_UI_SHOT=<prefix> the
    // whole window; MAYA_UI_PAGE=n opens a page; MAYA_EXIT_AT=s quits after s seconds.
    struct Scripted { Uint64 t; std::string what; int a, b; };
    std::vector<Scripted> script;
    if (const char* in = std::getenv("MAYA_INPUT")) {
        std::string spec = in;
        for (size_t p = 0; p < spec.size();) {
            size_t q = spec.find(',', p);
            if (q == std::string::npos) q = spec.size();
            const std::string item = spec.substr(p, q - p);
            Scripted sc{0, "", 0, 0};
            char what[16] = {};
            unsigned long long t = 0;
            if (std::sscanf(item.c_str(), "%llu:%15[a-z]:%d:%d", &t, what, &sc.a, &sc.b) >= 2) {
                sc.t = t;
                sc.what = what;
                script.push_back(sc);
            }
            p = q + 1;
        }
    }
    size_t script_pos = 0;
    const char* shot = std::getenv("MAYA_SHOT");
    const char* ui_shot = std::getenv("MAYA_UI_SHOT");
    const int exit_at = std::getenv("MAYA_EXIT_AT") ? std::atoi(std::getenv("MAYA_EXIT_AT")) : -1;
    if (const char* pg = std::getenv("MAYA_UI_PAGE")) app.page = std::clamp(std::atoi(pg), 0, PAGE_COUNT - 1);
    if (std::getenv("MAYA_PLAY")) app.req_boot = true;
    int shot_n = 0;
    const Uint64 t_start = SDL_GetTicks();
    // MAYA_SHOT_MS: capture interval (default 2000); MAYA_SHOT_FROM: first capture, in ms after start
    const Uint64 shot_ms = std::getenv("MAYA_SHOT_MS") ? std::max(16, std::atoi(std::getenv("MAYA_SHOT_MS"))) : 2000;
    Uint64 next_shot = t_start + (std::getenv("MAYA_SHOT_FROM") ? std::atoi(std::getenv("MAYA_SHOT_FROM")) : shot_ms), game_t0 = 0;
    Uint64 fps_t0 = SDL_GetTicksNS();
    uint64_t fps_seq = 0;
    Uint64 last = SDL_GetTicksNS();

    while (app.running) {
        const Uint64 now_ns = SDL_GetTicksNS();
        const float dt = float(now_ns - last) / 1e9f;
        last = now_ns;
        layout(app);

        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            const bool playing = app.booted && !app.menu_open;
            if (e.type == SDL_EVENT_MOUSE_WHEEL && e.wheel.y != 0.0f && !playing && app.touch_menu.wheel(e.wheel.y, 48.0f * app.ui_scale))
                continue;
            const bool sim_mouse = app.touch_sim && (e.type == SDL_EVENT_MOUSE_BUTTON_DOWN || e.type == SDL_EVENT_MOUSE_BUTTON_UP ||
                                                     e.type == SDL_EVENT_MOUSE_MOTION);
            if (!sim_mouse && !playing) ImGui_ImplSDL3_ProcessEvent(&e);
            else if (!sim_mouse) {
                // ImGui still needs to know about focus and size while playing
                if (e.type >= SDL_EVENT_WINDOW_FIRST && e.type <= SDL_EVENT_WINDOW_LAST) ImGui_ImplSDL3_ProcessEvent(&e);
            }
            switch (e.type) {
            case SDL_EVENT_QUIT: app.running = false; break;
            case SDL_EVENT_FINGER_DOWN:
            case SDL_EVENT_FINGER_MOTION:
            case SDL_EVENT_FINGER_UP:
            case SDL_EVENT_FINGER_CANCELED: {
                if (!app.touch_ui) break;
                int ww = 0, wh = 0;
                SDL_GetWindowSize(app.win, &ww, &wh);
                const Uint32 type = e.type == SDL_EVENT_FINGER_CANCELED ? SDL_EVENT_FINGER_UP : e.type;
                if (playing) {
                    // finger positions are 0..1 of the window: the touch layout is in pixels
                    app.touch.finger(e.tfinger, type, app.cfg);
                } else {
                    app.touch_menu.finger(e.tfinger, type, float(ww), float(wh), SDL_GetWindowDisplayScale(app.win));
                }
                break;
            }
            case SDL_EVENT_MOUSE_MOTION:
                if (playing && !sim_mouse) {
                    const float px = e.motion.x, py = e.motion.y;
                    int gx, gy;
                    window_to_game(app, px, py, gx, gy);
                    send_mouse_move(gx, gy);
                }
                break;
            case SDL_EVENT_MOUSE_BUTTON_DOWN:
            case SDL_EVENT_MOUSE_BUTTON_UP:
                if (playing && !sim_mouse) {
                    const float px = e.button.x, py = e.button.y;
                    int gx, gy;
                    window_to_game(app, px, py, gx, gy);
                    send_mouse_move(gx, gy);
                    const int b = e.button.button == SDL_BUTTON_LEFT ? 0 : e.button.button == SDL_BUTTON_RIGHT ? 1 : 2;
                    send_button(b, e.type == SDL_EVENT_MOUSE_BUTTON_DOWN);
                }
                break;
            case SDL_EVENT_KEY_DOWN:
            case SDL_EVENT_KEY_UP: {
                const bool down = e.type == SDL_EVENT_KEY_DOWN;
                if (down && !e.key.repeat) {
                    if (e.key.scancode == SDL_SCANCODE_AC_BACK) {
                        if (app.browser_open) app.browser_open = false;
                        else if (app.booted) app.set_menu(!app.menu_open);
                        else if (app.page != PAGE_HOME) app.page = PAGE_HOME;
                        break;
                    }
                    if (e.key.scancode == SDL_SCANCODE_F11 || (e.key.scancode == SDL_SCANCODE_RETURN && (e.key.mod & SDL_KMOD_ALT))) {
                        app.cfg.fullscreen = !app.cfg.fullscreen;
                        app.req_window = true;
                        break;
                    }
                    if (e.key.scancode == SDL_SCANCODE_F10) {
                        app.set_menu(!app.menu_open);
                        break;
                    }
                }
                if (playing && !e.key.repeat) {
                    const int vk = vkey_from_scancode(e.key.scancode);
                    if (vk) send_key(vk, down, pc_scancode(e.key.scancode));
                }
                break;
            }
            case SDL_EVENT_GAMEPAD_ADDED:
                if (!app.pad) {
                    app.pad = SDL_OpenGamepad(e.gdevice.which);
                    if (app.pad) {
                        const char* n = SDL_GetGamepadName(app.pad);
                        app.show_toast(std::string("Controller connected: ") + (n ? n : "gamepad"));
                    }
                }
                break;
            case SDL_EVENT_GAMEPAD_REMOVED:
                if (app.pad && SDL_GetGamepadID(app.pad) == e.gdevice.which) {
                    SDL_CloseGamepad(app.pad);
                    app.pad = nullptr;
                    app.show_toast("Controller disconnected");
                    if (app.booted) app.set_menu(true);
                }
                break;
            case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
            case SDL_EVENT_GAMEPAD_BUTTON_UP: {
                const bool down = e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN;
                app.touch.used = false;
                if (e.gbutton.button == SDL_GAMEPAD_BUTTON_BACK || e.gbutton.button == SDL_GAMEPAD_BUTTON_GUIDE) {
                    if (down) app.set_menu(!app.menu_open);
                    break;
                }
                if (playing) pad_button(app, SDL_GamepadButton(e.gbutton.button), down);
                break;
            }
            case SDL_EVENT_WINDOW_FOCUS_LOST:
            case SDL_EVENT_WINDOW_MINIMIZED:
            case SDL_EVENT_DID_ENTER_FOREGROUND:
                app.touch.clear();
                app.touch_menu.cancel();
                if (app.booted) host::clear_input();
                break;
            default: break;
            }
        }

        // Scripted input (tests)
        if (app.booted) {
            if (!game_t0) game_t0 = SDL_GetTicks();
            while (script_pos < script.size() && SDL_GetTicks() - game_t0 >= script[script_pos].t) {
                const Scripted& sc = script[script_pos++];
                if (sc.what == "move" || sc.what == "click" || sc.what == "rclick") send_mouse_move(sc.a, sc.b);
                if (sc.what == "click" || sc.what == "rclick") {
                    send_button(sc.what == "click" ? 0 : 1, true);
                    send_button(sc.what == "click" ? 0 : 1, false);
                }
                if (sc.what == "key") { send_key(sc.a, true); send_key(sc.a, false); }
                if (sc.what == "menu") app.set_menu(!app.menu_open);
                std::fprintf(stderr, "maya: input %s %d %d\n", sc.what.c_str(), sc.a, sc.b);
            }
        }

        // The game moved the pointer (SetCursorPos): follow it with the system pointer
        if (int wx = g_warp_x.exchange(-1); wx >= 0) {
            const int wy = g_warp_y.exchange(-1);
            if (app.booted && !app.menu_open && !app.touch_ui) {
                SDL_WarpMouseInWindow(app.win, app.game_rect.x + (wx + 0.5f) * app.game_rect.w / 640.0f,
                                      app.game_rect.y + (wy + 0.5f) * app.game_rect.h / 480.0f);
            }
        }

        // Touch controls and controller
        if (app.touch.take_menu()) app.set_menu(true);
        if (app.touch.take_haptic() && app.cfg.haptics) {
#if defined(__ANDROID__)
            android::haptic_tick();
#endif
        }
        if (app.booted && !app.menu_open) {
            app.touch.frame(dt, app.cfg);
            pad_pointer(app, dt);
        }

        // Requests from the menu
        {
            std::lock_guard<std::mutex> lk(app.dialog_mtx);
            if (app.dialog_done) {
                app.dialog_done = app.dialog_open = false;
                if (!app.dialog_result.empty()) {
                    app.cfg.game_dir = as_dir(app.dialog_result);
                    app.save_cfg();
                    app.boot_error.clear();
                    app.check_game_dir();
                }
            }
        }
        if (app.req_window) {
            app.req_window = false;
            app.apply_window();
            app.save_cfg();
        }
        if (app.req_boot) {
            app.req_boot = false;
            if (!app.booted) app.boot_game();
        }
        if (app.req_exit) app.running = false;
        if (app.booted && !runtime::running()) {
            // The game ended (Quit Game in its menu)
            app.running = false;
        }

        // Picture and menu
        SDL_SetRenderDrawColor(app.ren, 0, 0, 0, 255);
        SDL_RenderClear(app.ren);
        if (app.booted) draw_game(app);
        ImGui_ImplSDLRenderer3_NewFrame();
        ImGui_ImplSDL3_NewFrame();
        ImGui::NewFrame();
        app.touch_menu.frame(ImGui::GetIO().DeltaTime);
        app.ui_frame();
        ImGui::Render();
        ImGui_ImplSDLRenderer3_RenderDrawData(ImGui::GetDrawData(), app.ren);

        // Development captures
        if ((shot || ui_shot) && SDL_GetTicks() >= next_shot) {
            next_shot += shot_ms;
            char path[600];
            if (shot && app.booted) {
                std::snprintf(path, sizeof path, "%s%04d.bmp", shot, shot_n);
                SDL_Surface* s = SDL_CreateSurfaceFrom(640, 480, SDL_PIXELFORMAT_RGB565, app.frame.data(), 640 * 2);
                SDL_SaveBMP(s, path);
                SDL_DestroySurface(s);
            }
            if (ui_shot) {
                if (SDL_Surface* sf = SDL_RenderReadPixels(app.ren, nullptr)) {
                    std::snprintf(path, sizeof path, "%s%02d.bmp", ui_shot, shot_n);
                    SDL_SaveBMP(sf, path);
                    SDL_DestroySurface(sf);
                }
            }
            std::fprintf(stderr, "maya: %s frame=%llu\n", runtime::debug_status().c_str(), (unsigned long long)app.frame_seq);
            shot_n++;
        }
        if (exit_at >= 0 && SDL_GetTicks() - t_start >= Uint64(exit_at) * 1000) app.running = false;
        SDL_RenderPresent(app.ren);
        if (!app.cfg.vsync) SDL_Delay(4);

        // Statistics
        const Uint64 n2 = SDL_GetTicksNS();
        if (app.booted && !app.menu_open) app.play_seconds += double(n2 - now_ns) / 1e9;
        if (n2 - fps_t0 >= 1000000000ull) {
            if (!app.menu_open) app.fps = double(app.frame_seq - fps_seq) * 1e9 / double(n2 - fps_t0);
            fps_seq = app.frame_seq;
            fps_t0 = n2;
        }
    }

    // Leaving: the game thread cannot be unwound from here; keep the settings and go
    if (app.booted) {
        app.cfg.last_seconds = int(app.play_seconds);
        app.cfg.total_seconds += int(app.play_seconds);
    }
    app.save_cfg();
    host::set_quitting();
    if (app.pad) SDL_CloseGamepad(app.pad);
    ImGui_ImplSDLRenderer3_Shutdown();
    ImGui_ImplSDL3_Shutdown();
    app.ui_shutdown();
    SDL_DestroyRenderer(app.ren);
    SDL_DestroyWindow(app.win);
    SDL_Quit();
    if (app.booted) std::_Exit(0);  // the game thread is still in the game's code
    return 0;
}

}  // namespace maya
