// Maya - the game runtime: loads septerra.exe and runs it on the interpreter with
// the Windows functions it needs.
#pragma once
#include <cstdint>
#include <string>

namespace runtime {

struct Options {
    std::string game_dir;       // folder with septerra.exe and the .db files (ends with a separator)
    std::string save_dir;       // where the game's saves go
    bool movies = true;         // play the QuickTime movies
    bool intro = true;          // and the ones at start (publisher logos, opening)
    bool sounds = true;
    bool point_sounds = true;
    bool run_default = false;   // characters run by default
    bool preselect = false;     // right click preselects characters in combat (not implemented yet)
    std::string text_file;      // a translation of the game's text: a file or gametext::kBuiltinPtbr; "": English
};

// Checks that `dir` holds a version 1.04 septerra.exe and the data files.
// Returns "" if fine, or what is wrong.
std::string check_game_dir(const std::string& dir);

// Starts the game on its own thread. Returns false (and why) if it could not.
bool start(const Options& opt, std::string& error);
// The game thread is running
bool running();
// Exit code once it stopped
int exit_code();

// Game memory, for cheats and the status readers (0 if not loaded)
bool loaded();

// A battle is on (between the game's battle start and end)
bool in_battle();
void set_in_battle(bool on);   // save states

// One line about the game thread's CPU (diagnostics)
std::string debug_status();

// ---------------------------------------------------------------- internal
void ddraw_set_vtables(uint32_t ddraw, uint32_t surface);
void dsound_set_vtables(uint32_t dsound, uint32_t buffer);
void draw_overlays(bool backbuffer, uint16_t* pixels, int pitch, int w, int h);
void idle_sleep();
void set_wait_cursor(bool wait);
void warp_mouse(int x, int y);
void show_cursor(bool show);

}  // namespace runtime
