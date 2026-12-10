// Maya - the host side shared by the game thread and the frontend: input queue, the
// presented frame, the game clock and pause.
#include "runtime/host.h"
#include "runtime/host_frontend.h"
#include "runtime/runtime.h"
#include "sdl2_audio_compat.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <deque>
#include <mutex>
#include <thread>
#include <vector>

namespace host {

namespace {

std::mutex g_ev_mtx;
std::condition_variable g_ev_cv;
std::deque<Event> g_events;
std::atomic<int> g_mouse_x{320}, g_mouse_y{240};
std::atomic<uint8_t> g_keys[256];

// clock
using clk = std::chrono::steady_clock;
clk::time_point g_start = clk::now();  // moved by set_ticks_ms (save states)
std::mutex g_pause_mtx;
std::condition_variable g_pause_cv;
bool g_paused = false;
std::atomic<bool> g_paused_flag{false};
std::atomic<bool> g_quitting{false};
clk::duration g_paused_total{0};
clk::time_point g_pause_began;

// frame
std::mutex g_frame_mtx;
std::vector<uint16_t> g_frame(kGameW * kGameH);
uint64_t g_frame_seq = 0;

std::atomic<float> g_sound_vol{1.0f}, g_music_vol{1.0f};
std::string g_game_dir, g_save_dir;

MessageBoxFn g_msgbox = nullptr;
FrameHook g_frame_hook = nullptr;
CursorFn g_cursor_fn = nullptr;

clk::duration game_elapsed() {
    std::lock_guard<std::mutex> lk(g_pause_mtx);
    clk::time_point now = g_paused ? g_pause_began : clk::now();
    return now - g_start - g_paused_total;
}

}  // namespace

// ---------------------------------------------------------------- video
void present(const uint16_t* pixels, int pitch, int w, int h) {
    std::lock_guard<std::mutex> lk(g_frame_mtx);
    int cw = w < kGameW ? w : kGameW, ch = h < kGameH ? h : kGameH;
    for (int y = 0; y < ch; y++)
        std::memcpy(&g_frame[(size_t)y * kGameW], reinterpret_cast<const uint8_t*>(pixels) + (size_t)y * pitch, (size_t)cw * 2);
    g_frame_seq++;
}

void present_movie_frame(const uint16_t* pixels, int pitch, int w, int h, int x, int y) {
    std::lock_guard<std::mutex> lk(g_frame_mtx);
    for (int j = 0; j < h; j++) {
        int dy = y + j;
        if (dy < 0 || dy >= kGameH) continue;
        for (int i = 0; i < w; i++) {
            int dx = x + i;
            if (dx < 0 || dx >= kGameW) continue;
            g_frame[(size_t)dy * kGameW + dx] = reinterpret_cast<const uint16_t*>(reinterpret_cast<const uint8_t*>(pixels) + (size_t)j * pitch)[i];
        }
    }
    g_frame_seq++;
}

bool take_frame(uint16_t* dst, uint64_t& seq) {
    std::lock_guard<std::mutex> lk(g_frame_mtx);
    if (g_frame_seq == seq) return false;
    std::memcpy(dst, g_frame.data(), g_frame.size() * 2);
    seq = g_frame_seq;
    return true;
}

// ---------------------------------------------------------------- input
std::atomic<uint32_t> g_clicks{0};
const int kButtonVk[3] = {1, 2, 4};  // VK_LBUTTON, VK_RBUTTON, VK_MBUTTON

// The game reads all waiting messages, then plays a frame: a press and its release read
// together (a tap, a touch button, a quick click) would leave no trace in that frame.
// So a release reaches the game at least kMinHold after its press did.
constexpr auto kMinHold = std::chrono::milliseconds(100);
std::chrono::steady_clock::time_point g_pressed_at[256];

int vk_of(const Event& e) {
    if (e.type == EV_MOUSE_BUTTON) return (e.button >= 0 && e.button < 3) ? kButtonVk[e.button] : 0;
    if (e.type == EV_KEY) return (e.vkey > 0 && e.vkey < 256) ? e.vkey : 0;
    return 0;
}
uint32_t clicks() { return g_clicks; }

void push_event(const Event& e) {
    if (e.type == EV_MOUSE_MOVE || e.type == EV_MOUSE_BUTTON) {
        g_mouse_x = e.x < 0 ? 0 : e.x >= kGameW ? kGameW - 1 : e.x;
        g_mouse_y = e.y < 0 ? 0 : e.y >= kGameH ? kGameH - 1 : e.y;
    }
    // a press shows in the key state at once, a release when the game reads it (pop_event)
    if (e.type == EV_MOUSE_BUTTON && e.down) {
        if (e.button >= 0 && e.button < 3) g_keys[kButtonVk[e.button]] = 1;
        g_clicks++;
    }
    if (e.type == EV_KEY && e.down && e.vkey > 0 && e.vkey < 256) g_keys[e.vkey] = 1;
    {
        std::lock_guard<std::mutex> lk(g_ev_mtx);
        // coalesce mouse moves so a slow game does not fall behind the pointer
        if (e.type == EV_MOUSE_MOVE && !g_events.empty() && g_events.back().type == EV_MOUSE_MOVE) g_events.back() = e;
        else g_events.push_back(e);
        if (g_events.size() > 512) g_events.pop_front();
    }
    g_ev_cv.notify_all();
}

bool pop_event(Event& e, bool remove, bool wait) {
    std::unique_lock<std::mutex> lk(g_ev_mtx);
    for (;;) {
        if (!g_events.empty()) {
            const Event& f = g_events.front();
            const int vk = vk_of(f);
            const auto now = std::chrono::steady_clock::now();
            if (vk && !f.down && now - g_pressed_at[vk] < kMinHold) {
                // too soon after its press: hold it (and what follows) back a little
                if (!wait || g_quitting) return false;
                g_ev_cv.wait_for(lk, kMinHold - (now - g_pressed_at[vk]));
                continue;
            }
            e = f;
            if (remove) {
                g_events.pop_front();
                if (vk) {
                    if (e.down) g_pressed_at[vk] = now;
                    else g_keys[vk] = 0;
                }
            }
            return true;
        }
        if (!wait || g_quitting) return false;
        g_ev_cv.wait_for(lk, std::chrono::milliseconds(20));
        lk.unlock();
        checkpoint();
        lk.lock();
    }
}

void mouse_pos(int& x, int& y) { x = g_mouse_x; y = g_mouse_y; }
void warp_pointer(int x, int y) {
    g_mouse_x = x < 0 ? 0 : x >= kGameW ? kGameW - 1 : x;
    g_mouse_y = y < 0 ? 0 : y >= kGameH ? kGameH - 1 : y;
}
bool key_down(int vkey) { return vkey > 0 && vkey < 256 && g_keys[vkey]; }

void clear_input() {
    for (auto& k : g_keys) k = 0;
}

// ---------------------------------------------------------------- time and pause
uint32_t ticks_ms() { return (uint32_t)std::chrono::duration_cast<std::chrono::milliseconds>(game_elapsed()).count(); }
uint64_t ticks_us() { return (uint64_t)std::chrono::duration_cast<std::chrono::microseconds>(game_elapsed()).count(); }

std::atomic<bool> g_wake{false};

void checkpoint() {
    if (!g_paused_flag.load(std::memory_order_relaxed)) return;
    std::unique_lock<std::mutex> lk(g_pause_mtx);
    g_pause_cv.wait(lk, [] { return !g_paused || g_quitting || g_wake.load(); });
}

void wake_paused(bool on) {
    {
        std::lock_guard<std::mutex> lk(g_pause_mtx);
        g_wake = on;
    }
    g_pause_cv.notify_all();
}

void set_ticks_ms(uint64_t ms) {
    std::lock_guard<std::mutex> lk(g_pause_mtx);
    const clk::time_point now = g_paused ? g_pause_began : clk::now();
    g_start = now - g_paused_total - std::chrono::milliseconds(ms);
}

void copy_frame(std::vector<uint16_t>& out) {
    std::lock_guard<std::mutex> lk(g_frame_mtx);
    out = g_frame;
}

void clear_events() {
    std::lock_guard<std::mutex> lk(g_ev_mtx);
    g_events.clear();
}

bool paused() { return g_paused_flag; }

void set_paused(bool p) {
    {
        std::lock_guard<std::mutex> lk(g_pause_mtx);
        if (p == g_paused) return;
        if (p) g_pause_began = clk::now();
        else g_paused_total += clk::now() - g_pause_began;
        g_paused = p;
        g_paused_flag = p;
    }
    Compat_AudioSetPaused(p ? 1 : 0);
    if (!p) clear_input();
    g_pause_cv.notify_all();
}

bool quitting() { return g_quitting; }

void set_quitting() {
    g_quitting = true;
    g_pause_cv.notify_all();
    g_ev_cv.notify_all();
}

// ---------------------------------------------------------------- sound
float sound_volume() { return g_sound_vol; }
float music_volume() { return g_music_vol; }
void set_volume(float sound, float music) {
    g_sound_vol = sound;
    g_music_vol = music;
    Compat_AudioSetGain(sound);
}

// ---------------------------------------------------------------- misc
int message_box(const char* text, const char* caption, uint32_t type) {
    std::fprintf(stderr, "maya: message box: %s: %s\n", caption ? caption : "", text ? text : "");
    if (g_msgbox) return g_msgbox(text ? text : "", caption ? caption : "Septerra Core", type);
    return 1;
}

const std::string& game_dir() { return g_game_dir; }
const std::string& save_dir() { return g_save_dir; }
void set_dirs(const std::string& game, const std::string& save) { g_game_dir = game; g_save_dir = save; }

[[noreturn]] void game_exit_throw(int code);
void game_exit(int code) { game_exit_throw(code); }

void on_frame_game_thread() {
    if (g_frame_hook) g_frame_hook();
}

void set_message_box(MessageBoxFn fn) { g_msgbox = fn; }
void set_frame_hook(FrameHook fn) { g_frame_hook = fn; }
void set_cursor_fn(CursorFn fn) { g_cursor_fn = fn; }
void cursor_request(int what, int x, int y) {
    if (g_cursor_fn) g_cursor_fn(what, x, y);
}

}  // namespace host

// ---------------------------------------------------------------- runtime internals used by the Windows functions
namespace runtime {

void draw_overlays(bool, uint16_t*, int, int, int) {}

void idle_sleep() {
    // nothing to do for the game: give the CPU back for a moment
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
    host::checkpoint();
}

void set_wait_cursor(bool wait) { host::cursor_request(host::CURSOR_WAIT, wait ? 1 : 0, 0); }
void warp_mouse(int x, int y) {
    host::warp_pointer(x, y);
    host::cursor_request(host::CURSOR_WARP, x, y);
}
void show_cursor(bool show) { host::cursor_request(host::CURSOR_SHOW, show ? 1 : 0, 0); }

}  // namespace runtime
