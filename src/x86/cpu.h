// Maya - i386 interpreter for the original Septerra Core program
//
// The game's code runs on this interpreter, unchanged, from the user's own copy of
// septerra.exe. Guest addresses are host addresses: all guest memory (the program
// image, its heap and the stacks) is kept in the low 2 GB of the address space, so a
// 32-bit guest pointer can be used directly by the host code that implements the
// Windows functions the game calls.
#pragma once
#include <cstdint>
#include <cstring>

namespace x86 {

enum Reg : uint8_t { EAX, ECX, EDX, EBX, ESP, EBP, ESI, EDI };

// Flag bits (EFLAGS)
enum : uint32_t {
    F_CF = 0x0001, F_PF = 0x0004, F_AF = 0x0010, F_ZF = 0x0040,
    F_SF = 0x0080, F_TF = 0x0100, F_IF = 0x0200, F_DF = 0x0400, F_OF = 0x0800,
};

struct Cpu;
using HookFn = void (*)(Cpu&);

struct Cpu {
    uint32_t r[8] = {};
    uint32_t eip = 0;

    // Lazy flags: the last arithmetic operation, evaluated when a flag is needed.
    uint32_t lf_a = 0, lf_b = 0, lf_res = 0;
    uint8_t lf_op = 0;        // LF_* (0 = flags are in `flags`)
    uint8_t lf_sz = 4;        // operand size in bytes
    uint8_t lf_cin = 0;       // carry in (ADC/SBB) or CF kept (INC/DEC)
    uint32_t flags = 0x202;   // materialised flags, DF and IF always live here

    // x87
    double st[8] = {};
    uint32_t ftop = 0;
    uint16_t fsw = 0;         // status word without TOP
    uint16_t fcw = 0x037F;
    uint8_t ftag = 0xFF;      // bit set = register empty

    uint32_t fs_base = 0;     // thread information block

    // Run control
    int run_depth = 0;
    int stop_level = 0;
    uint64_t icount = 0;
    void* user = nullptr;
    uint32_t stack_lo = 0, stack_hi = 0;

    // Register helpers
    uint32_t& eax() { return r[EAX]; }
    uint32_t& esp() { return r[ESP]; }
    uint32_t get_flags();
    void set_flags(uint32_t f);
};

// Guest memory is host memory
inline uint8_t* ptr(uint32_t a) { return reinterpret_cast<uint8_t*>(static_cast<uintptr_t>(a)); }
inline uint8_t rd8(uint32_t a) { return *ptr(a); }
inline uint16_t rd16(uint32_t a) { uint16_t v; std::memcpy(&v, ptr(a), 2); return v; }
inline uint32_t rd32(uint32_t a) { uint32_t v; std::memcpy(&v, ptr(a), 4); return v; }
inline uint64_t rd64(uint32_t a) { uint64_t v; std::memcpy(&v, ptr(a), 8); return v; }
inline void wr8(uint32_t a, uint8_t v) { *ptr(a) = v; }
inline void wr16(uint32_t a, uint16_t v) { std::memcpy(ptr(a), &v, 2); }
inline void wr32(uint32_t a, uint32_t v) { std::memcpy(ptr(a), &v, 4); }
inline void wr64(uint32_t a, uint64_t v) { std::memcpy(ptr(a), &v, 8); }
inline uint32_t gaddr(const void* p) { return static_cast<uint32_t>(reinterpret_cast<uintptr_t>(p)); }

inline void push32(Cpu& c, uint32_t v) { c.r[ESP] -= 4; wr32(c.r[ESP], v); }
inline uint32_t pop32(Cpu& c) { uint32_t v = rd32(c.r[ESP]); c.r[ESP] += 4; return v; }
// Argument n (0-based) of a function that has just been called (return address on top)
inline uint32_t arg(Cpu& c, int n) { return rd32(c.r[ESP] + 4 + 4 * n); }
// Return from a hooked function: pops the return address and `npop` dwords of arguments
inline void ret_from(Cpu& c, int npop) { c.eip = pop32(c); c.r[ESP] += 4 * npop; }

// FPU stack access for hooks (st(0) etc.)
inline double& fst(Cpu& c, int i) { return c.st[(c.ftop + i) & 7]; }
void fpush(Cpu& c, double v);
double fpop(Cpu& c);

// Address-space setup: the code area the block cache indexes directly.
void init(uint32_t image_lo, uint32_t image_hi);

// Hooks: when the guest reaches `addr`, `fn` runs instead of the code there. The
// hook sets the next eip (usually with ret_from).
void add_hook(uint32_t addr, HookFn fn, const char* name);
const char* hook_name(uint32_t addr);

// A page of guest addresses that only hold hooks ("thunks"): imports and host
// functions the game calls through pointers. Returns the guest address.
uint32_t make_thunk(HookFn fn, const char* name);

// Runs guest code until the current call returns (see call()).
void run(Cpu& c);
// Calls guest function `addr` with `n` 32-bit arguments (pushed right to left) and
// returns eax. Works from inside hooks (nested).
uint32_t call(Cpu& c, uint32_t addr, int n, const uint32_t* args);

// The CPU of the calling host thread (created with its own guest stack on first use)
Cpu& this_cpu();
void release_this_cpu();

// Diagnostics
void dump(Cpu& c, const char* why);
[[noreturn]] void fatal(Cpu& c, const char* fmt, ...);
extern void (*on_fatal)(const char* msg);  // shows the error to the user before exit

// Allocator for guest memory (low addresses), provided by the runtime
extern void* (*low_alloc)(uint32_t size);
extern void (*low_free)(void* p);

}  // namespace x86
