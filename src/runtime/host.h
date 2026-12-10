// Maya - what the game side (Windows functions run on the game thread) needs from the
// frontend (window, menu, input and sound on the main thread), and back.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace host {

// ---------------------------------------------------------------- video
constexpr int kGameW = 640, kGameH = 480;

// The game finished a frame (Flip, or a Blt/Lock to the primary surface):
// RGB565 pixels, `pitch` in bytes. Copied; returns at once.
void present(const uint16_t* pixels, int pitch, int w, int h);
// Movies draw straight into the presented frame (RGB565, 640x480)
void present_movie_frame(const uint16_t* pixels, int pitch, int w, int h, int x, int y);

// ---------------------------------------------------------------- input
enum EventType : int { EV_NONE, EV_MOUSE_MOVE, EV_MOUSE_BUTTON, EV_KEY, EV_FOCUS, EV_QUIT, EV_APP };

struct Event {
    int type = EV_NONE;
    int x = 0, y = 0;        // game coordinates (0..639, 0..479)
    int button = 0;          // 0 left, 1 right, 2 middle
    bool down = false;
    int vkey = 0;            // Windows virtual key
    int scancode = 0;        // PC scan code (set 1)
    int code = 0;            // EV_APP
};

// Called by the frontend (any thread)
void push_event(const Event& e);
// Called by the game thread: next event, false if none. `wait` blocks until one comes.
bool pop_event(Event& e, bool remove, bool wait);
// Current pointer position in game coordinates
void mouse_pos(int& x, int& y);
bool key_down(int vkey);
uint32_t clicks();               // mouse button presses so far

// ---------------------------------------------------------------- time and pause
// Milliseconds since start, stopped while the game is paused (menu open).
uint32_t ticks_ms();
uint64_t ticks_us();
// The game thread (and the game's timer threads) call this often: it blocks while
// the game is paused, and returns at once otherwise.
void checkpoint();
bool paused();
void set_paused(bool p);           // frontend
bool quitting();                   // the session is ending: game threads should stop
// Save states: let paused game threads run on to a safe place (on), the game clock
// (continues from `ms`), the last frame, and no input left over
void wake_paused(bool on);
void set_ticks_ms(uint64_t ms);
void copy_frame(std::vector<uint16_t>& out);
void clear_events();

// ---------------------------------------------------------------- sound
// Volume scale applied by the DirectSound mixer (0..1), and music (MP3 streams)
float sound_volume();
float music_volume();

// ---------------------------------------------------------------- misc
// A message box from the game (errors). Returns the button: 1 OK, 2 Cancel, 4 Retry
int message_box(const char* text, const char* caption, uint32_t type);
// Folder of the game data (UTF-8, ends with a separator) and where saves go
const std::string& game_dir();
const std::string& save_dir();
// The game called ExitProcess / the main loop ended
[[noreturn]] void game_exit(int code);
// Cheat hook: runs on the game thread after each presented frame
void on_frame_game_thread();

}  // namespace host
