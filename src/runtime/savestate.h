// Maya - save states: the whole game at one moment (its memory, its two threads and the
// host objects it holds), written to a file and put back later, also in a new session.
//
// The game's threads stop at safe places: the main thread when it asks for its window
// messages (PeekMessage, GetMessage, WaitMessage) at the top of its own code, the sound
// thread while it waits for the sound timer. Both are then in host code with nothing of
// the game half done, and a state taken there can be put back there.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace x86 { struct Cpu; }

namespace savestate {

// ---------------------------------------------------------------- frontend
enum Op : int { OP_NONE, OP_SAVE, OP_LOAD };

// Asks for a save or a load into / from `path`; it happens on the game thread at its
// next safe place (within a frame, or when the menu closes). False if one is pending.
bool request(Op op, const std::string& path);
bool pending();
// The outcome of the last request, once: true if there is one
bool take_result(Op& op, bool& ok, std::string& message);

// What a state file holds, without loading it
struct Info {
    int64_t saved_at = 0;          // seconds since 1970 (UTC)
    uint32_t game_ms = 0;          // the game's clock
    std::string maya_version;
    std::vector<uint16_t> thumb;   // kThumbW x kThumbH, RGB565
};
constexpr int kThumbW = 160, kThumbH = 120;
bool read_info(const std::string& path, Info& info);

// ---------------------------------------------------------------- runtime
void set_main_cpu(x86::Cpu* c);
void register_thread(x86::Cpu* c);
void unregister_thread(x86::Cpu* c);
void set_exe_crc(uint32_t crc);
void set_image(uint32_t base, uint32_t size);
// The safe places. They return true if the thread's state was replaced by a load:
// the caller then returns to the interpreter without running the function, which runs
// the function the restored state was in.
bool gate_main(x86::Cpu& c);
bool gate_reader(x86::Cpu& c, void* pipe_handle);

}  // namespace savestate
