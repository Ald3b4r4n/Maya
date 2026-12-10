// Maya - what the frontend uses of the host side (see host.h for the game side).
#pragma once
#include "runtime/host.h"

namespace host {

// The latest frame the game presented (RGB565, 640x480). Returns false if there was
// no new frame since `seq`, which it updates.
bool take_frame(uint16_t* dst, uint64_t& seq);

void set_quitting();
void set_volume(float sound, float music);
void set_dirs(const std::string& game, const std::string& save);
void clear_input();
// Sets where the game's pointer is (no event; SetCursorPos)
void warp_pointer(int x, int y);

using MessageBoxFn = int (*)(const char* text, const char* caption, uint32_t type);
void set_message_box(MessageBoxFn fn);
// Runs on the game thread after every frame (cheats)
using FrameHook = void (*)();
void set_frame_hook(FrameHook fn);

// Requests from the game about the mouse pointer
enum CursorRequest { CURSOR_SHOW, CURSOR_WAIT, CURSOR_WARP };
using CursorFn = void (*)(int what, int a, int b);
void set_cursor_fn(CursorFn fn);
void cursor_request(int what, int a, int b);

}  // namespace host
