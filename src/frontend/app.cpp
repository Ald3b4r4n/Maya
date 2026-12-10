// Maya - window, input and the game session (main thread)
//
// The game runs on its own thread (runtime::start); this thread owns the window, the
// menu (Dear ImGui), the touch controls and the controller. Input goes to the game as
// host events; the game's frames come back through host::take_frame. While the menu
// is open the game is paused (host::set_paused).
#include "frontend/app.h"
#include "frontend/i18n.h"
#include "frontend/cheats.h"
#include "frontend/keymap.h"
#include "frontend/path_util.h"
#include "imgui.h"
#include "imgui_impl_sdl3.h"
#include "imgui_impl_sdlrenderer3.h"
#include "runtime/game_text.h"
#include "runtime/host_frontend.h"
#include "runtime/runtime.h"
#include "runtime/savestate.h"
#include "x86/cpu.h"
#if defined(__ANDROID__)
#include "frontend/android.h"
#endif
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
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
    {SDL_GAMEPAD_BUTTON_NORTH, ' ', -1},        // Y: Space, the party's subscreens
    {SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, 'Q', -1},   // LB: party member 1
    {SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, 'A', -1},  // RB: party member 2
    {SDL_GAMEPAD_BUTTON_LEFT_STICK, 'Y', -1},      // L3: party member 3
    {SDL_GAMEPAD_BUTTON_RIGHT_STICK, 0x0D, -1},    // R3: Enter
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
    // RT held: the party runs (Shift held)
    static bool run = false;
    const bool rt = app.pad && SDL_GetGamepadAxis(app.pad, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) > 16000;
    if (rt != run) {
        run = rt;
        send_key(0x10, run, 0x2A);
    }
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
    game_check = cfg.game_dir.empty() ? tr("Choose the folder of your Septerra Core installation.") : runtime::check_game_dir(cfg.game_dir);
}

std::string App::state_path(int slot) const {
    std::error_code ec;
    std::filesystem::create_directories(std::filesystem::u8path(base_dir + "states"), ec);
    return base_dir + "states/" + (slot == 0 ? std::string("quick") : "slot" + std::to_string(slot)) + ".mayastate";
}

bool App::state_save(int slot) {
    if (!booted) return false;
    if (!savestate::request(savestate::OP_SAVE, state_path(slot))) return false;
    if (menu_open) set_menu(false);  // it happens at the game's next safe place
    return true;
}

bool App::state_load(int slot) {
    if (!booted) {
        req_boot = true;  // start the game; the load waits until its sound is up
    }
    if (!savestate::request(savestate::OP_LOAD, state_path(slot))) return false;
    if (menu_open && booted) set_menu(false);
    return true;
}

void App::state_poll() {
    savestate::Op op;
    bool ok;
    std::string msg;
    if (!savestate::take_result(op, ok, msg)) return;
    if (ok) show_toast(op == savestate::OP_SAVE ? tr("State saved") : tr("State loaded"));
    else show_toast(std::string(op == savestate::OP_SAVE ? tr("Could not save the state: ") : tr("Could not load the state: ")) + tr(msg.c_str()), 5.0);
}

// Septerra Core 1.04 keeps 1 here while the name box of its save screen takes keys
constexpr uint32_t kNameBoxActive = 0x4af0f8;
constexpr int kNameBoxX = 283, kNameBoxY = 44, kNameBoxW = 176, kNameBoxH = 26;  // in the 640x480 picture

void App::name_entry_poll() {
    // MAYA_OSK: also where there is no screen keyboard (to test this on a PC)
    static const bool forced = std::getenv("MAYA_OSK") != nullptr;
    if (!booted || !(forced || SDL_HasScreenKeyboardSupport())) return;
    const bool active = x86::rd32(kNameBoxActive) != 0;
    const uint32_t clicks = host::clicks();
    const bool tapped = clicks != name_clicks;
    name_clicks = clicks;
    if (!active) {
        if (name_keyboard) {
            SDL_StopTextInput(win);
            name_keyboard = false;
            if (forced) std::fprintf(stderr, "maya: name keyboard closed\n");
        }
        return;
    }
    if (!tapped || menu_open || (name_keyboard && SDL_ScreenKeyboardShown(win))) return;
    int x, y;
    host::mouse_pos(x, y);
    const int m = 12;  // fingers are wide
    if (x < kNameBoxX - m || x > kNameBoxX + kNameBoxW + m || y < kNameBoxY - m || y > kNameBoxY + kNameBoxH + m) return;

    // the box, in window coordinates, so the system keeps it in view
    int ww = 0, wh = 0, ow = 0, oh = 0;
    SDL_GetWindowSize(win, &ww, &wh);
    SDL_GetRenderOutputSize(ren, &ow, &oh);
    const float k = ow > 0 ? float(ww) / float(ow) : 1.0f;
    const SDL_Rect area{int((game_rect.x + kNameBoxX * game_rect.w / 640.0f) * k), int((game_rect.y + kNameBoxY * game_rect.h / 480.0f) * k),
                        int(kNameBoxW * game_rect.w / 640.0f * k), int(kNameBoxH * game_rect.h / 480.0f * k)};
    SDL_SetTextInputArea(win, &area, 0);
    const SDL_PropertiesID props = SDL_CreateProperties();
    SDL_SetNumberProperty(props, SDL_PROP_TEXTINPUT_TYPE_NUMBER, SDL_TEXTINPUT_TYPE_TEXT_NAME);
    SDL_SetNumberProperty(props, SDL_PROP_TEXTINPUT_CAPITALIZATION_NUMBER, SDL_CAPITALIZE_SENTENCES);
    SDL_SetBooleanProperty(props, SDL_PROP_TEXTINPUT_AUTOCORRECT_BOOLEAN, false);
    if (SDL_TextInputActive(win)) SDL_StopTextInput(win);  // hidden with the back key: show it again
    SDL_StartTextInputWithProperties(win, props);
    SDL_DestroyProperties(props);
    name_keyboard = true;
    if (forced) std::fprintf(stderr, "maya: name keyboard opened\n");
}

void App::name_entry_text(const char* utf8) {
    // Plain letters, digits and space reach the game as key presses already (SDL makes them from the
    // keyboard's text). The game reads keys of an English keyboard and its font has no accents: a letter
    // with one goes in without it.
    static const char kLatin1[] = "AAAAAAACEEEEIIIIDNOOOOO OUUUUY saaaaaaaceeeeiiiidnooooo ouuuuy y";  // U+00C0..U+00FF
    for (const unsigned char* p = reinterpret_cast<const unsigned char*>(utf8); *p;) {
        uint32_t cp = *p++;
        if (cp >= 0xC0 && cp < 0xE0 && (*p & 0xC0) == 0x80) cp = ((cp & 0x1F) << 6) | (*p++ & 0x3F);
        else if (cp >= 0x80) {
            while ((*p & 0xC0) == 0x80) p++;  // longer sequences: nothing the game could show
            continue;
        }
        if (cp < 0xC0 || cp > 0xFF) continue;
        const char c = kLatin1[cp - 0xC0];
        if (c == ' ') continue;
        const bool upper = c >= 'A' && c <= 'Z';
        const int vk = upper ? c : c - 'a' + 'A';
        const int sc = pc_scancode(SDL_Scancode(SDL_SCANCODE_A + (vk - 'A')));
        if (upper) send_key(0x10, true, 0x2A);
        send_key(vk, true, sc);
        send_key(vk, false, sc);
        if (upper) send_key(0x10, false, 0x2A);
    }
}

bool App::boot_game() {
    check_game_dir();
    if (!game_check.empty()) {
        boot_error = game_check;
        return false;
    }
    runtime::Options opt;
    opt.game_dir = cfg.game_dir;
    // the game's saves: in its own folder (savedata), or with the launcher in its data folder
    opt.save_dir = data_dir.empty() ? cfg.game_dir : data_dir + "saves/";
    opt.sounds = cfg.sounds;
    opt.point_sounds = cfg.point_sounds;
    opt.run_default = cfg.run_default;
    opt.movies = cfg.movies;
    opt.intro = cfg.intro;
    if (cfg.game_language == LANG_PT || (cfg.game_language == LANG_AUTO && portuguese()))
        opt.text_file = gametext::kBuiltinPtbr;
    cheats::install();
    cheats::apply(cfg);
    std::string err;
    if (!runtime::start(opt, err)) {
        boot_error = tr("Could not start the game: ") + err;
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

void App::set_fullscreen(bool on) {
#if defined(_WIN32)
    // SDL's GPU renderer (Vulkan) stopped for good in its second frame when its window covered
    // the display exactly, full screen or borderless (Radeon RX 580, driver 31.0.21925): the
    // picture stayed black. A borderless window one pixel taller than the display looks the same
    // and runs.
    const char* rn = ren ? SDL_GetRendererName(ren) : nullptr;
    if (rn && std::strcmp(rn, "gpu") == 0) {
        SDL_SetWindowFullscreen(win, false);
        if (on) {
            SDL_Rect b{};
            if (SDL_GetDisplayBounds(SDL_GetDisplayForWindow(win), &b) && b.w > 0 && b.h > 0) {
                SDL_SetWindowBordered(win, false);
                SDL_SetWindowPosition(win, b.x, b.y);
                SDL_SetWindowSize(win, b.w, b.h + 1);
                borderless_full = true;
                return;
            }
        }
        if (borderless_full) SDL_SetWindowBordered(win, true);
        borderless_full = false;
        if (on) SDL_SetWindowFullscreen(win, true);
        return;
    }
#endif
    SDL_SetWindowFullscreen(win, on);
}

void App::apply_window() {
#if !defined(__ANDROID__)
    if (cfg.fullscreen) {
        set_fullscreen(true);
        SDL_SetRenderVSync(ren, cfg.vsync ? 1 : SDL_RENDERER_VSYNC_DISABLED);
        return;
    }
    set_fullscreen(false);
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

// A render-target texture of the given size, made again when the size changes
SDL_Texture* target(App& app, SDL_Texture*& t, int& tw, int& th, int w, int h) {
    if (t && tw == w && th == h) return t;
    if (t) SDL_DestroyTexture(t);
    t = SDL_CreateTexture(app.ren, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_TARGET, w, h);
    tw = w;
    th = h;
    return t;
}

void draw_game(App& app) {
    if (host::take_frame(app.frame.data(), app.frame_seq)) SDL_UpdateTexture(app.tex, nullptr, app.frame.data(), 640 * 2);
    const SDL_FRect dst = app.game_rect;
    const float W = 640.0f, H = 480.0f;
    int filter = app.cfg.filter;
    if (filter_needs_gpu(filter) && !app.gpu.ok()) filter = FILTER_SHARP;
    switch (filter) {
    case FILTER_PIXEL:
    case FILTER_SMOOTH:
        SDL_SetTextureScaleMode(app.tex, filter == FILTER_PIXEL ? SDL_SCALEMODE_NEAREST : SDL_SCALEMODE_LINEAR);
        SDL_RenderTexture(app.ren, app.tex, nullptr, &dst);
        break;
    case FILTER_SHARP: {
        // a whole-multiple nearest-neighbour prescale, then a smooth step to the screen:
        // crisp, without pixels of uneven widths
        const int k = std::clamp(int(std::ceil(std::max(dst.w / W, dst.h / H))), 1, 8);
        SDL_Texture* t = k > 1 ? target(app, app.tex_sharp, app.sharp_w, app.sharp_h, 640 * k, 480 * k) : nullptr;
        if (!t) {
            SDL_SetTextureScaleMode(app.tex, SDL_SCALEMODE_LINEAR);
            SDL_RenderTexture(app.ren, app.tex, nullptr, &dst);
            break;
        }
        SDL_SetTextureScaleMode(app.tex, SDL_SCALEMODE_NEAREST);
        SDL_SetTextureScaleMode(t, SDL_SCALEMODE_LINEAR);
        SDL_SetRenderTarget(app.ren, t);
        SDL_RenderTexture(app.ren, app.tex, nullptr, nullptr);
        SDL_SetRenderTarget(app.ren, nullptr);
        SDL_RenderTexture(app.ren, t, nullptr, &dst);
        break;
    }
    case FILTER_XBR:
    case FILTER_CRT: {
        SDL_GPURenderState* st = filter == FILTER_XBR ? app.gpu.xbr : app.gpu.crt;
        const GpuFilters::Params p{{W, H, W, H}, {dst.w, dst.h, dst.h / H, filter == FILTER_CRT ? app.cfg.crt_mask / 100.0f : 0.0f}};
        app.gpu.set(st, p);
        SDL_SetTextureScaleMode(app.tex, SDL_SCALEMODE_NEAREST);
        SDL_SetGPURenderState(app.ren, st);
        SDL_RenderTexture(app.ren, app.tex, nullptr, &dst);
        SDL_SetGPURenderState(app.ren, nullptr);
        break;
    }
    case FILTER_FSR: {
        // EASU upscales into a texture the size of the picture on screen, RCAS sharpens it
        const int tw = std::max(1, int(dst.w)), th = std::max(1, int(dst.h));
        SDL_Texture* t = target(app, app.tex_fsr, app.fsr_w, app.fsr_h, tw, th);
        if (!t) {
            SDL_RenderTexture(app.ren, app.tex, nullptr, &dst);
            break;
        }
        SDL_SetTextureScaleMode(app.tex, SDL_SCALEMODE_NEAREST);
        SDL_SetTextureScaleMode(t, SDL_SCALEMODE_NEAREST);
        const GpuFilters::Params pe{{W, H, W, H}, {float(tw), float(th), float(th) / H, 0.0f}};
        app.gpu.set(app.gpu.easu, pe);
        SDL_SetRenderTarget(app.ren, t);
        SDL_SetGPURenderState(app.ren, app.gpu.easu);
        SDL_RenderTexture(app.ren, app.tex, nullptr, nullptr);
        SDL_SetGPURenderState(app.ren, nullptr);
        SDL_SetRenderTarget(app.ren, nullptr);
        const float stops = (100 - app.cfg.fsr_sharpness) / 50.0f;  // 100 % -> 0 stops (the strongest)
        const GpuFilters::Params pr{{float(tw), float(th), float(tw), float(th)}, {float(tw), float(th), 1.0f, stops}};
        app.gpu.set(app.gpu.rcas, pr);
        SDL_SetGPURenderState(app.ren, app.gpu.rcas);
        SDL_RenderTexture(app.ren, t, nullptr, &dst);
        SDL_SetGPURenderState(app.ren, nullptr);
        break;
    }
    }
    if (app.menu_open) {
        SDL_SetRenderDrawBlendMode(app.ren, SDL_BLENDMODE_BLEND);
        SDL_SetRenderDrawColor(app.ren, 6, 6, 18, 150);
        SDL_RenderFillRect(app.ren, nullptr);
    }
}

}  // namespace

// ---------------------------------------------------------------- main loop

int run_app(int argc, char* argv[]) {
    // Started by RecompLauncher (recomplauncher.com, docs/DEVELOPERS.md there): everything Maya
    // writes goes in its data folder, and its log too (logs/maya.log, the run before maya-1.log)
    std::string data_dir;
#if !defined(__ANDROID__)
    if (const char* d = std::getenv("RECOMPLAUNCHER_DATA"); d && *d) {
        data_dir = as_dir(d);
        std::error_code ec;
        const auto logs = std::filesystem::u8path(data_dir + "logs");
        std::filesystem::create_directories(logs, ec);
        std::filesystem::create_directories(std::filesystem::u8path(data_dir + "saves"), ec);
        std::filesystem::rename(logs / "maya.log", logs / "maya-1.log", ec);
        std::FILE* log = nullptr;
#if defined(_WIN32)
        log = _wfreopen((logs / "maya.log").wstring().c_str(), L"w", stderr);
#else
        log = std::freopen((logs / "maya.log").string().c_str(), "w", stderr);
#endif
        if (log) std::setvbuf(stderr, nullptr, _IONBF, 0);
    }
#endif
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
    app.launcher = std::getenv("RECOMPLAUNCHER") && std::strcmp(std::getenv("RECOMPLAUNCHER"), "1") == 0;
    app.data_dir = data_dir;
    if (!data_dir.empty()) app.base_dir = data_dir;  // maya.ini and states/ too
#endif
    app.cfg_path = app.base_dir + "maya.ini";
    app.cfg.load(app.cfg_path);
    set_language(app.cfg.language);
    bool play_now = false;
    for (int i = 1; i < argc; i++) {
        std::string a = argv[i];
        if (a.rfind("--game=", 0) == 0) app.cfg.game_dir = as_dir(a.substr(7));
        else if (a == "--play") play_now = true;  // straight into the game, past Maya's home page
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
    app.launcher = android::from_launcher();
    if (!app.launcher) android::update_check(false);  // RecompLauncher brings the updates
#else
    SDL_SetWindowMinimumSize(app.win, 640, 480);
    // RecompLauncher's Big Picture mode (a controller on the couch): full screen
    const char* rl_mode = std::getenv("RECOMPLAUNCHER_MODE");
    const bool start_full = app.cfg.fullscreen || (rl_mode && std::strcmp(rl_mode, "bigpicture") == 0);
    if (const char* ws = std::getenv("MAYA_UI_WINDOW")) {  // dev: "WxH", e.g. a phone screen
        int w = 0, h = 0;
        if (std::sscanf(ws, "%dx%d", &w, &h) == 2 && w > 0 && h > 0) SDL_SetWindowSize(app.win, w, h);
    }
#endif
    // SDL's GPU renderer on Vulkan takes the FSR, xBR and CRT shaders (SPIR-V); otherwise
    // the system's usual renderer, and those filters fall back to Sharp. MAYA_RENDERER=name
    // (e.g. "direct3d11", "opengles2") picks one for testing.
    if (const char* want = std::getenv("MAYA_RENDERER")) app.ren = SDL_CreateRenderer(app.win, want);
    if (!app.ren) {
        SDL_PropertiesID p = SDL_CreateProperties();
        SDL_SetStringProperty(p, SDL_PROP_RENDERER_CREATE_NAME_STRING, "gpu");
        SDL_SetPointerProperty(p, SDL_PROP_RENDERER_CREATE_WINDOW_POINTER, app.win);
        SDL_SetStringProperty(p, SDL_PROP_GPU_DEVICE_CREATE_NAME_STRING, "vulkan");
        app.ren = SDL_CreateRendererWithProperties(p);
        SDL_DestroyProperties(p);
        if (!app.ren) std::fprintf(stderr, "maya: GPU renderer on Vulkan unavailable (%s)\n", SDL_GetError());
    }
    if (!app.ren) app.ren = SDL_CreateRenderer(app.win, nullptr);
    if (!app.ren) { std::fprintf(stderr, "SDL_CreateRenderer failed: %s\n", SDL_GetError()); return 1; }
    {
        const char* rn = SDL_GetRendererName(app.ren);
        if (rn && std::strcmp(rn, "gpu") == 0) {
            if (!app.gpu.init(app.ren, app.gpu_why)) std::fprintf(stderr, "maya: GPU shaders unavailable: %s\n", app.gpu_why.c_str());
        } else {
            app.gpu_why = std::string(tr("needs Vulkan; the renderer here is ")) + (rn ? rn : "?");
        }
        std::fprintf(stderr, "maya: renderer %s%s\n", rn ? rn : "?", app.gpu.ok() ? " with FSR / xBR / CRT" : "");
    }
    SDL_SetRenderVSync(app.ren, app.cfg.vsync ? 1 : SDL_RENDERER_VSYNC_DISABLED);
#if !defined(__ANDROID__)
    // full screen only once the renderer is there: a window made full screen before SDL's GPU
    // renderer (Vulkan) was given to it showed nothing, and Maya stopped there
    if (start_full) app.set_fullscreen(true);
#endif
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
    if (std::getenv("MAYA_PLAY") || play_now) app.req_boot = true;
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
            case SDL_EVENT_TEXT_INPUT:
                if (playing && app.name_keyboard) app.name_entry_text(e.text.text);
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
                    if (app.booted && (e.key.scancode == SDL_SCANCODE_F6 || e.key.scancode == SDL_SCANCODE_F9)) {
                        if (e.key.scancode == SDL_SCANCODE_F6) app.state_save(0);
                        else app.state_load(0);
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
                        app.show_toast(std::string(tr("Controller connected: ")) + (n ? n : "gamepad"));
                    }
                }
                break;
            case SDL_EVENT_GAMEPAD_REMOVED:
                if (app.pad && SDL_GetGamepadID(app.pad) == e.gdevice.which) {
                    SDL_CloseGamepad(app.pad);
                    app.pad = nullptr;
                    app.show_toast(tr("Controller disconnected"));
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
                if (sc.what == "key") { send_key(sc.a, true, sc.b); send_key(sc.a, false, sc.b); }
                if (sc.what == "menu") app.set_menu(!app.menu_open);
                if (sc.what == "kdown") send_key(sc.a, true, sc.b);
                if (sc.what == "kup") send_key(sc.a, false, sc.b);
                if (sc.what == "ch" && sc.a >= 0x80 && sc.a < 0x800) {  // as typed on the phone's keyboard
                    const char u[3] = {char(0xC0 | (sc.a >> 6)), char(0x80 | (sc.a & 0x3F)), 0};
                    app.name_entry_text(u);
                }
                if (sc.what == "money") cheats::set_money(sc.a);
                if (sc.what == "item") cheats::add_item(sc.a, sc.b);
                if (sc.what == "page") app.page = std::clamp(sc.a, 0, PAGE_COUNT - 1);
                if (sc.what == "save") app.state_save(sc.a);
                if (sc.what == "load") app.state_load(sc.a);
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
        app.state_poll();
        app.name_entry_poll();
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
    for (SDL_Texture* t : {app.tex_sharp, app.tex_fsr, app.tex})
        if (t) SDL_DestroyTexture(t);
    app.gpu.shutdown();
    SDL_DestroyRenderer(app.ren);
    SDL_DestroyWindow(app.win);
    SDL_Quit();
    if (app.booted) std::_Exit(0);  // the game thread is still in the game's code
    return 0;
}

}  // namespace maya
