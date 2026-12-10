// Maya - i386 interpreter
//
// Instructions are decoded once into blocks (straight-line runs that end at a jump,
// call, return or hook) and kept in a cache; executing a block is a loop over its
// pre-decoded instructions. Arithmetic flags are evaluated lazily from the last
// operation. The x87 FPU keeps its registers as doubles.
#include "x86/cpu.h"
#include <atomic>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>
#include <chrono>

#if defined(_MSC_VER)
#include <intrin.h>
#endif

namespace x86 {

void* (*low_alloc)(uint32_t size) = nullptr;
void (*low_free)(void* p) = nullptr;
void (*on_fatal)(const char* msg) = nullptr;

// ---------------------------------------------------------------------------
// Decoded instructions

enum Op : uint16_t {
    O_BAD, O_HOOK,
    O_ALU,          // cc = alu op (add or adc sbb and sub xor cmp), form
    O_TEST,
    O_INC, O_DEC, O_NOT, O_NEG,
    O_MUL1, O_IMUL1, O_DIV, O_IDIV,
    O_IMUL2,        // reg = reg * rm
    O_IMUL3,        // reg = rm * imm
    O_MOV,          // form
    O_MOVZX, O_MOVSX,   // imm2 = source size
    O_LEA,
    O_XCHG,
    O_PUSH_R, O_PUSH_I, O_PUSH_E, O_POP_R, O_POP_E,
    O_PUSHAD, O_POPAD, O_PUSHFD, O_POPFD,
    O_SHIFT,        // cc = kind (rol ror rcl rcr shl shr sal sar), form: count source
    O_SHLD, O_SHRD, // form: 0 imm, 1 cl
    O_JMP, O_JMP_E, O_JCC, O_CALL, O_CALL_E, O_RET,
    O_LOOP, O_LOOPE, O_LOOPNE, O_JECXZ,
    O_SETCC, O_CMOVCC,
    O_CBW, O_CWD,
    O_MOVS, O_STOS, O_LODS, O_SCAS, O_CMPS,
    O_LEAVE, O_ENTER,
    O_CLC, O_STC, O_CMC, O_CLD, O_STD, O_CLI, O_STI,
    O_LAHF, O_SAHF,
    O_NOP,
    O_BT,           // cc = 0 bt 1 bts 2 btr 3 btc; form: 0 reg index, 1 imm index
    O_BSF, O_BSR, O_BSWAP,
    O_CMPXCHG, O_XADD, O_CMPXCHG8B,
    O_CPUID, O_RDTSC,
    O_INT3, O_HLT,
    O_FPU,          // cc = escape (0..7)
    O_XLAT, O_SALC,
    O_FWAIT,
};

enum Form : uint8_t { FM_EG, FM_GE, FM_EI };      // ALU/MOV/TEST forms
enum : uint8_t { NOREG = 0xFF };

struct Insn {
    uint16_t op = O_BAD;
    uint8_t len = 0;
    uint8_t osz = 4;          // operand size (1, 2, 4)
    uint8_t form = 0;
    uint8_t cc = 0;
    uint8_t modreg = 0;       // rm operand is a register
    uint8_t rm = 0;           // register number when modreg
    uint8_t reg = 0;          // modrm.reg
    uint8_t base = NOREG, index = NOREG, scale = 0;
    uint8_t fs = 0;           // fs segment override
    uint8_t rep = 0;          // 1 = rep/repe, 2 = repne
    uint8_t lock = 0;
    uint32_t disp = 0, imm = 0, imm2 = 0;
    uint32_t eip = 0;
};

struct Block {
    uint32_t start = 0, end = 0;   // end = address after the last instruction
    std::vector<Insn> insns;
};

// ---------------------------------------------------------------------------
// Hooks and block cache

struct HookEntry { HookFn fn; const char* name; };
static std::mutex g_mtx;
static std::unordered_map<uint32_t, HookEntry> g_hooks;
static uint32_t g_img_lo = 0, g_img_hi = 0;
static std::atomic<Block*>* g_direct = nullptr;     // one slot per byte of the image
static std::unordered_map<uint32_t, Block*> g_other;
static uint32_t g_thunk_base = 0, g_thunk_next = 0, g_thunk_end = 0;

void init(uint32_t lo, uint32_t hi) {
    g_img_lo = lo;
    g_img_hi = hi;
    g_direct = new std::atomic<Block*>[hi - lo];
    for (uint32_t i = 0; i < hi - lo; i++) g_direct[i].store(nullptr, std::memory_order_relaxed);
}

void add_hook(uint32_t addr, HookFn fn, const char* name) {
    std::lock_guard<std::mutex> lk(g_mtx);
    g_hooks[addr] = HookEntry{fn, name};
}

const char* hook_name(uint32_t addr) {
    std::lock_guard<std::mutex> lk(g_mtx);
    auto it = g_hooks.find(addr);
    return it == g_hooks.end() ? nullptr : it->second.name;
}

uint32_t make_thunk(HookFn fn, const char* name) {
    if (g_thunk_next == g_thunk_end) {
        const uint32_t size = 0x10000;
        uint8_t* p = static_cast<uint8_t*>(low_alloc(size));
        if (!p) { std::fprintf(stderr, "x86: no memory for thunks\n"); std::abort(); }
        std::memset(p, 0xF4, size);  // hlt
        g_thunk_base = gaddr(p);
        g_thunk_next = g_thunk_base;
        g_thunk_end = g_thunk_base + size;
    }
    uint32_t a = g_thunk_next;
    g_thunk_next += 4;
    add_hook(a, fn, name);
    return a;
}

static bool hook_at(uint32_t a, HookEntry* out) {
    auto it = g_hooks.find(a);
    if (it == g_hooks.end()) return false;
    if (out) *out = it->second;
    return true;
}

// ---------------------------------------------------------------------------
// Decoder

struct Decoder {
    uint32_t p;
    uint8_t u8() { return rd8(p++); }
    uint16_t u16() { uint16_t v = rd16(p); p += 2; return v; }
    uint32_t u32() { uint32_t v = rd32(p); p += 4; return v; }
    uint32_t imm(int sz) { return sz == 1 ? (uint32_t)u8() : sz == 2 ? (uint32_t)u16() : u32(); }
    uint32_t simm8() { return (uint32_t)(int32_t)(int8_t)u8(); }

    void modrm(Insn& i) {
        uint8_t m = u8();
        uint8_t mod = m >> 6;
        i.reg = (m >> 3) & 7;
        uint8_t rm = m & 7;
        if (mod == 3) { i.modreg = 1; i.rm = rm; return; }
        i.modreg = 0;
        if (rm == 4) {
            uint8_t sib = u8();
            uint8_t ss = sib >> 6, idx = (sib >> 3) & 7, b = sib & 7;
            i.scale = ss;
            i.index = (idx == 4) ? NOREG : idx;
            if (b == 5 && mod == 0) { i.base = NOREG; i.disp = u32(); }
            else i.base = b;
        } else if (rm == 5 && mod == 0) {
            i.base = NOREG; i.disp = u32();
        } else {
            i.base = rm;
        }
        if (mod == 1) i.disp = simm8();
        else if (mod == 2) i.disp = u32();
    }
};

static bool is_branch(uint16_t op) {
    switch (op) {
    case O_JMP: case O_JMP_E: case O_JCC: case O_CALL: case O_CALL_E: case O_RET:
    case O_LOOP: case O_LOOPE: case O_LOOPNE: case O_JECXZ: case O_HOOK:
    case O_INT3: case O_HLT: case O_BAD:
        return true;
    default:
        return false;
    }
}

static void decode(uint32_t addr, Insn& i) {
    Decoder d{addr};
    i = Insn{};
    i.eip = addr;
    int osz = 4;
    // prefixes
    for (;;) {
        uint8_t b = rd8(d.p);
        if (b == 0x66) { osz = 2; d.p++; }
        else if (b == 0xF3) { i.rep = 1; d.p++; }
        else if (b == 0xF2) { i.rep = 2; d.p++; }
        else if (b == 0xF0) { i.lock = 1; d.p++; }
        else if (b == 0x64) { i.fs = 1; d.p++; }
        else if (b == 0x26 || b == 0x2E || b == 0x36 || b == 0x3E || b == 0x65) { d.p++; }
        else if (b == 0x67) { i.op = O_BAD; i.len = 1; return; }
        else break;
    }
    uint8_t o = d.u8();
    i.osz = (uint8_t)osz;
    auto done = [&]() { i.len = (uint8_t)(d.p - addr); };

    // ALU group 00-3F (except segment/BCD opcodes)
    if (o < 0x40 && (o & 7) < 6) {
        uint8_t aop = o >> 3, f = o & 7;
        i.op = O_ALU; i.cc = aop;
        switch (f) {
        case 0: i.osz = 1; d.modrm(i); i.form = FM_EG; break;
        case 1: d.modrm(i); i.form = FM_EG; break;
        case 2: i.osz = 1; d.modrm(i); i.form = FM_GE; break;
        case 3: d.modrm(i); i.form = FM_GE; break;
        case 4: i.osz = 1; i.modreg = 1; i.rm = EAX; i.form = FM_EI; i.imm = d.imm(1); break;
        case 5: i.modreg = 1; i.rm = EAX; i.form = FM_EI; i.imm = d.imm(osz); break;
        }
        done(); return;
    }
    switch (o) {
    case 0x27: case 0x2F: case 0x37: case 0x3F: i.op = O_BAD; break;  // BCD
    case 0x40: case 0x41: case 0x42: case 0x43: case 0x44: case 0x45: case 0x46: case 0x47:
        i.op = O_INC; i.modreg = 1; i.rm = o & 7; break;
    case 0x48: case 0x49: case 0x4A: case 0x4B: case 0x4C: case 0x4D: case 0x4E: case 0x4F:
        i.op = O_DEC; i.modreg = 1; i.rm = o & 7; break;
    case 0x50: case 0x51: case 0x52: case 0x53: case 0x54: case 0x55: case 0x56: case 0x57:
        i.op = O_PUSH_R; i.reg = o & 7; break;
    case 0x58: case 0x59: case 0x5A: case 0x5B: case 0x5C: case 0x5D: case 0x5E: case 0x5F:
        i.op = O_POP_R; i.reg = o & 7; break;
    case 0x60: i.op = O_PUSHAD; break;
    case 0x61: i.op = O_POPAD; break;
    case 0x68: i.op = O_PUSH_I; i.imm = d.imm(osz); break;
    case 0x6A: i.op = O_PUSH_I; i.imm = d.simm8(); break;
    case 0x69: i.op = O_IMUL3; d.modrm(i); i.imm = d.imm(osz); break;
    case 0x6B: i.op = O_IMUL3; d.modrm(i); i.imm = d.simm8(); break;
    case 0x70: case 0x71: case 0x72: case 0x73: case 0x74: case 0x75: case 0x76: case 0x77:
    case 0x78: case 0x79: case 0x7A: case 0x7B: case 0x7C: case 0x7D: case 0x7E: case 0x7F: {
        i.op = O_JCC; i.cc = o & 15; uint32_t r = d.simm8(); i.imm = d.p + r; break;
    }
    case 0x80: case 0x82: i.osz = 1; d.modrm(i); i.op = O_ALU; i.cc = i.reg; i.form = FM_EI; i.imm = d.imm(1); break;
    case 0x81: d.modrm(i); i.op = O_ALU; i.cc = i.reg; i.form = FM_EI; i.imm = d.imm(osz); break;
    case 0x83: d.modrm(i); i.op = O_ALU; i.cc = i.reg; i.form = FM_EI; i.imm = d.simm8(); break;
    case 0x84: i.osz = 1; d.modrm(i); i.op = O_TEST; i.form = FM_EG; break;
    case 0x85: d.modrm(i); i.op = O_TEST; i.form = FM_EG; break;
    case 0x86: i.osz = 1; d.modrm(i); i.op = O_XCHG; break;
    case 0x87: d.modrm(i); i.op = O_XCHG; break;
    case 0x88: i.osz = 1; d.modrm(i); i.op = O_MOV; i.form = FM_EG; break;
    case 0x89: d.modrm(i); i.op = O_MOV; i.form = FM_EG; break;
    case 0x8A: i.osz = 1; d.modrm(i); i.op = O_MOV; i.form = FM_GE; break;
    case 0x8B: d.modrm(i); i.op = O_MOV; i.form = FM_GE; break;
    case 0x8D: d.modrm(i); i.op = O_LEA; break;
    case 0x8F: d.modrm(i); i.op = O_POP_E; break;
    case 0x90: i.op = O_NOP; break;
    case 0x91: case 0x92: case 0x93: case 0x94: case 0x95: case 0x96: case 0x97:
        i.op = O_XCHG; i.modreg = 1; i.rm = o & 7; i.reg = EAX; break;
    case 0x98: i.op = O_CBW; break;
    case 0x99: i.op = O_CWD; break;
    case 0x9B: i.op = O_FWAIT; break;
    case 0x9C: i.op = O_PUSHFD; break;
    case 0x9D: i.op = O_POPFD; break;
    case 0x9E: i.op = O_SAHF; break;
    case 0x9F: i.op = O_LAHF; break;
    case 0xA0: i.osz = 1; i.op = O_MOV; i.form = FM_GE; i.reg = EAX; i.disp = d.u32(); break;
    case 0xA1: i.op = O_MOV; i.form = FM_GE; i.reg = EAX; i.disp = d.u32(); break;
    case 0xA2: i.osz = 1; i.op = O_MOV; i.form = FM_EG; i.reg = EAX; i.disp = d.u32(); break;
    case 0xA3: i.op = O_MOV; i.form = FM_EG; i.reg = EAX; i.disp = d.u32(); break;
    case 0xA4: i.osz = 1; i.op = O_MOVS; break;
    case 0xA5: i.op = O_MOVS; break;
    case 0xA6: i.osz = 1; i.op = O_CMPS; break;
    case 0xA7: i.op = O_CMPS; break;
    case 0xA8: i.osz = 1; i.op = O_TEST; i.form = FM_EI; i.modreg = 1; i.rm = EAX; i.imm = d.imm(1); break;
    case 0xA9: i.op = O_TEST; i.form = FM_EI; i.modreg = 1; i.rm = EAX; i.imm = d.imm(osz); break;
    case 0xAA: i.osz = 1; i.op = O_STOS; break;
    case 0xAB: i.op = O_STOS; break;
    case 0xAC: i.osz = 1; i.op = O_LODS; break;
    case 0xAD: i.op = O_LODS; break;
    case 0xAE: i.osz = 1; i.op = O_SCAS; break;
    case 0xAF: i.op = O_SCAS; break;
    case 0xB0: case 0xB1: case 0xB2: case 0xB3: case 0xB4: case 0xB5: case 0xB6: case 0xB7:
        i.osz = 1; i.op = O_MOV; i.form = FM_EI; i.modreg = 1; i.rm = o & 7; i.imm = d.imm(1); break;
    case 0xB8: case 0xB9: case 0xBA: case 0xBB: case 0xBC: case 0xBD: case 0xBE: case 0xBF:
        i.op = O_MOV; i.form = FM_EI; i.modreg = 1; i.rm = o & 7; i.imm = d.imm(osz); break;
    case 0xC0: i.osz = 1; d.modrm(i); i.op = O_SHIFT; i.cc = i.reg; i.form = 0; i.imm = d.u8(); break;
    case 0xC1: d.modrm(i); i.op = O_SHIFT; i.cc = i.reg; i.form = 0; i.imm = d.u8(); break;
    case 0xC2: i.op = O_RET; i.imm = d.u16(); break;
    case 0xC3: i.op = O_RET; i.imm = 0; break;
    case 0xC6: i.osz = 1; d.modrm(i); i.op = O_MOV; i.form = FM_EI; i.imm = d.imm(1); break;
    case 0xC7: d.modrm(i); i.op = O_MOV; i.form = FM_EI; i.imm = d.imm(osz); break;
    case 0xC8: i.op = O_ENTER; i.imm = d.u16(); i.imm2 = d.u8(); break;
    case 0xC9: i.op = O_LEAVE; break;
    case 0xCC: i.op = O_INT3; break;
    case 0xD0: i.osz = 1; d.modrm(i); i.op = O_SHIFT; i.cc = i.reg; i.form = 0; i.imm = 1; break;
    case 0xD1: d.modrm(i); i.op = O_SHIFT; i.cc = i.reg; i.form = 0; i.imm = 1; break;
    case 0xD2: i.osz = 1; d.modrm(i); i.op = O_SHIFT; i.cc = i.reg; i.form = 1; break;
    case 0xD3: d.modrm(i); i.op = O_SHIFT; i.cc = i.reg; i.form = 1; break;
    case 0xD6: i.op = O_SALC; break;
    case 0xD7: i.op = O_XLAT; break;
    case 0xD8: case 0xD9: case 0xDA: case 0xDB: case 0xDC: case 0xDD: case 0xDE: case 0xDF:
        i.op = O_FPU; i.cc = o & 7; d.modrm(i); break;
    case 0xE0: { i.op = O_LOOPNE; uint32_t r = d.simm8(); i.imm = d.p + r; break; }
    case 0xE1: { i.op = O_LOOPE; uint32_t r = d.simm8(); i.imm = d.p + r; break; }
    case 0xE2: { i.op = O_LOOP; uint32_t r = d.simm8(); i.imm = d.p + r; break; }
    case 0xE3: { i.op = O_JECXZ; uint32_t r = d.simm8(); i.imm = d.p + r; break; }
    case 0xE8: { i.op = O_CALL; uint32_t r = d.u32(); i.imm = d.p + r; break; }
    case 0xE9: { i.op = O_JMP; uint32_t r = d.u32(); i.imm = d.p + r; break; }
    case 0xEB: { i.op = O_JMP; uint32_t r = d.simm8(); i.imm = d.p + r; break; }
    case 0xF4: i.op = O_HLT; break;
    case 0xF5: i.op = O_CMC; break;
    case 0xF6: case 0xF7: {
        if (o == 0xF6) i.osz = 1;
        d.modrm(i);
        switch (i.reg) {
        case 0: case 1: i.op = O_TEST; i.form = FM_EI; i.imm = d.imm(i.osz); break;
        case 2: i.op = O_NOT; break;
        case 3: i.op = O_NEG; break;
        case 4: i.op = O_MUL1; break;
        case 5: i.op = O_IMUL1; break;
        case 6: i.op = O_DIV; break;
        case 7: i.op = O_IDIV; break;
        }
        break;
    }
    case 0xF8: i.op = O_CLC; break;
    case 0xF9: i.op = O_STC; break;
    case 0xFA: i.op = O_CLI; break;
    case 0xFB: i.op = O_STI; break;
    case 0xFC: i.op = O_CLD; break;
    case 0xFD: i.op = O_STD; break;
    case 0xFE: i.osz = 1; d.modrm(i);
        if (i.reg == 0) i.op = O_INC; else if (i.reg == 1) i.op = O_DEC; else i.op = O_BAD;
        break;
    case 0xFF: d.modrm(i);
        switch (i.reg) {
        case 0: i.op = O_INC; break;
        case 1: i.op = O_DEC; break;
        case 2: i.op = O_CALL_E; break;
        case 4: i.op = O_JMP_E; break;
        case 6: i.op = O_PUSH_E; break;
        default: i.op = O_BAD; break;
        }
        break;
    case 0x0F: {
        uint8_t o2 = d.u8();
        if (o2 >= 0x80 && o2 <= 0x8F) { i.op = O_JCC; i.cc = o2 & 15; uint32_t r = d.u32(); i.imm = d.p + r; break; }
        if (o2 >= 0x90 && o2 <= 0x9F) { i.op = O_SETCC; i.cc = o2 & 15; i.osz = 1; d.modrm(i); break; }
        if (o2 >= 0x40 && o2 <= 0x4F) { i.op = O_CMOVCC; i.cc = o2 & 15; d.modrm(i); break; }
        if (o2 >= 0xC8 && o2 <= 0xCF) { i.op = O_BSWAP; i.reg = o2 & 7; break; }
        switch (o2) {
        case 0x1F: d.modrm(i); i.op = O_NOP; break;
        case 0x31: i.op = O_RDTSC; break;
        case 0xA2: i.op = O_CPUID; break;
        case 0xA3: d.modrm(i); i.op = O_BT; i.cc = 0; i.form = 0; break;
        case 0xAB: d.modrm(i); i.op = O_BT; i.cc = 1; i.form = 0; break;
        case 0xB3: d.modrm(i); i.op = O_BT; i.cc = 2; i.form = 0; break;
        case 0xBB: d.modrm(i); i.op = O_BT; i.cc = 3; i.form = 0; break;
        case 0xBA: d.modrm(i); if (i.reg < 4) { i.op = O_BAD; break; }
            i.op = O_BT; i.cc = i.reg - 4; i.form = 1; i.imm = d.u8(); break;
        case 0xA4: d.modrm(i); i.op = O_SHLD; i.form = 0; i.imm = d.u8(); break;
        case 0xA5: d.modrm(i); i.op = O_SHLD; i.form = 1; break;
        case 0xAC: d.modrm(i); i.op = O_SHRD; i.form = 0; i.imm = d.u8(); break;
        case 0xAD: d.modrm(i); i.op = O_SHRD; i.form = 1; break;
        case 0xAF: d.modrm(i); i.op = O_IMUL2; break;
        case 0xB0: i.osz = 1; d.modrm(i); i.op = O_CMPXCHG; break;
        case 0xB1: d.modrm(i); i.op = O_CMPXCHG; break;
        case 0xB6: d.modrm(i); i.op = O_MOVZX; i.imm2 = 1; break;
        case 0xB7: d.modrm(i); i.op = O_MOVZX; i.imm2 = 2; break;
        case 0xBE: d.modrm(i); i.op = O_MOVSX; i.imm2 = 1; break;
        case 0xBF: d.modrm(i); i.op = O_MOVSX; i.imm2 = 2; break;
        case 0xBC: d.modrm(i); i.op = O_BSF; break;
        case 0xBD: d.modrm(i); i.op = O_BSR; break;
        case 0xC0: i.osz = 1; d.modrm(i); i.op = O_XADD; break;
        case 0xC1: d.modrm(i); i.op = O_XADD; break;
        case 0xC7: d.modrm(i); i.op = (i.reg == 1) ? O_CMPXCHG8B : O_BAD; break;
        default: i.op = O_BAD; i.imm = 0x0F00 | o2; break;
        }
        break;
    }
    default:
        i.op = O_BAD; i.imm = o;
        break;
    }
    done();
}

static Block* build_block(uint32_t addr) {
    Block* b = new Block;
    b->start = addr;
    HookEntry he;
    if (hook_at(addr, &he)) {
        Insn i;
        i.op = O_HOOK; i.eip = addr; i.len = 0;
        b->insns.push_back(i);
        b->end = addr;
        return b;
    }
    uint32_t p = addr;
    for (int n = 0; n < 128; n++) {
        if (n > 0 && hook_at(p, nullptr)) break;
        Insn i;
        decode(p, i);
        b->insns.push_back(i);
        p += i.len;
        if (is_branch(i.op)) break;
    }
    b->end = p;
    return b;
}

static Block* get_block(uint32_t addr) {
    if (addr >= g_img_lo && addr < g_img_hi) {
        Block* b = g_direct[addr - g_img_lo].load(std::memory_order_acquire);
        if (b) return b;
        std::lock_guard<std::mutex> lk(g_mtx);
        b = g_direct[addr - g_img_lo].load(std::memory_order_relaxed);
        if (!b) {
            b = build_block(addr);
            g_direct[addr - g_img_lo].store(b, std::memory_order_release);
        }
        return b;
    }
    std::lock_guard<std::mutex> lk(g_mtx);
    auto it = g_other.find(addr);
    if (it != g_other.end()) return it->second;
    Block* b = build_block(addr);
    g_other[addr] = b;
    return b;
}

// ---------------------------------------------------------------------------
// Flags

enum : uint8_t { LF_NONE, LF_ADD, LF_ADC, LF_SUB, LF_SBB, LF_LOGIC, LF_INC, LF_DEC };

static inline uint32_t szmask(int sz) { return sz == 4 ? 0xFFFFFFFFu : sz == 2 ? 0xFFFFu : 0xFFu; }
static inline uint32_t szsign(int sz) { return sz == 4 ? 0x80000000u : sz == 2 ? 0x8000u : 0x80u; }

static inline bool parity8(uint32_t v) {
    v &= 0xFF; v ^= v >> 4; v ^= v >> 2; v ^= v >> 1;
    return !(v & 1);
}

static inline bool lf_cf(const Cpu& c) {
    uint32_t m = szmask(c.lf_sz);
    uint32_t a = c.lf_a & m, b = c.lf_b & m, r = c.lf_res & m;
    switch (c.lf_op) {
    case LF_ADD: return r < a;
    case LF_ADC: return c.lf_cin ? r <= a : r < a;
    case LF_SUB: return a < b;
    case LF_SBB: return c.lf_cin ? a <= b : a < b;
    case LF_LOGIC: return false;
    case LF_INC: case LF_DEC: return c.lf_cin != 0;
    default: return (c.flags & F_CF) != 0;
    }
}
static inline bool lf_zf(const Cpu& c) {
    if (c.lf_op == LF_NONE) return (c.flags & F_ZF) != 0;
    return (c.lf_res & szmask(c.lf_sz)) == 0;
}
static inline bool lf_sf(const Cpu& c) {
    if (c.lf_op == LF_NONE) return (c.flags & F_SF) != 0;
    return (c.lf_res & szsign(c.lf_sz)) != 0;
}
static inline bool lf_of(const Cpu& c) {
    uint32_t s = szsign(c.lf_sz);
    uint32_t a = c.lf_a, b = c.lf_b, r = c.lf_res;
    switch (c.lf_op) {
    case LF_ADD: case LF_ADC: return (((a ^ r) & (b ^ r)) & s) != 0;
    case LF_SUB: case LF_SBB: return (((a ^ b) & (a ^ r)) & s) != 0;
    case LF_LOGIC: return false;
    case LF_INC: return (r & szmask(c.lf_sz)) == s;
    case LF_DEC: return (a & szmask(c.lf_sz)) == s;
    default: return (c.flags & F_OF) != 0;
    }
}
static inline bool lf_pf(const Cpu& c) {
    if (c.lf_op == LF_NONE) return (c.flags & F_PF) != 0;
    return parity8(c.lf_res);
}
static inline bool lf_af(const Cpu& c) {
    switch (c.lf_op) {
    case LF_ADD: case LF_ADC: case LF_SUB: case LF_SBB: return ((c.lf_a ^ c.lf_b ^ c.lf_res) & 0x10) != 0;
    case LF_INC: return (c.lf_res & 0xF) == 0;
    case LF_DEC: return (c.lf_res & 0xF) == 0xF;
    case LF_LOGIC: return false;
    default: return (c.flags & F_AF) != 0;
    }
}

uint32_t Cpu::get_flags() {
    if (lf_op != LF_NONE) {
        uint32_t f = flags & ~(F_CF | F_PF | F_AF | F_ZF | F_SF | F_OF);
        if (lf_cf(*this)) f |= F_CF;
        if (lf_pf(*this)) f |= F_PF;
        if (lf_af(*this)) f |= F_AF;
        if (lf_zf(*this)) f |= F_ZF;
        if (lf_sf(*this)) f |= F_SF;
        if (lf_of(*this)) f |= F_OF;
        flags = f;
        lf_op = LF_NONE;
    }
    return flags | 0x2;
}

void Cpu::set_flags(uint32_t f) {
    lf_op = LF_NONE;
    flags = (f & 0x0DD5) | 0x202;
}

static inline void materialize(Cpu& c) { c.get_flags(); }

static inline void set_cf(Cpu& c, bool v) {
    materialize(c);
    if (v) c.flags |= F_CF; else c.flags &= ~F_CF;
}

static inline bool cond(Cpu& c, int cc) {
    // fast paths after CMP/SUB
    if (c.lf_op == LF_SUB) {
        uint32_t m = szmask(c.lf_sz);
        uint32_t a = c.lf_a & m, b = c.lf_b & m;
        int sh = 32 - 8 * c.lf_sz;
        int32_t sa = (int32_t)(a << sh) >> sh, sb = (int32_t)(b << sh) >> sh;
        switch (cc) {
        case 2: return a < b;
        case 3: return a >= b;
        case 4: return a == b;
        case 5: return a != b;
        case 6: return a <= b;
        case 7: return a > b;
        case 12: return sa < sb;
        case 13: return sa >= sb;
        case 14: return sa <= sb;
        case 15: return sa > sb;
        default: break;
        }
    }
    bool r;
    switch (cc >> 1) {
    case 0: r = lf_of(c); break;
    case 1: r = lf_cf(c); break;
    case 2: r = lf_zf(c); break;
    case 3: r = lf_cf(c) || lf_zf(c); break;
    case 4: r = lf_sf(c); break;
    case 5: r = lf_pf(c); break;
    case 6: r = lf_sf(c) != lf_of(c); break;
    default: r = lf_zf(c) || (lf_sf(c) != lf_of(c)); break;
    }
    return (cc & 1) ? !r : r;
}

// ---------------------------------------------------------------------------
// Operands

static inline uint32_t ea(const Cpu& c, const Insn& i) {
    uint32_t a = i.disp;
    if (i.base != NOREG) a += c.r[i.base];
    if (i.index != NOREG) a += c.r[i.index] << i.scale;
    if (i.fs) a += c.fs_base;
    return a;
}

static inline uint32_t getreg(const Cpu& c, int n, int sz) {
    if (sz == 4) return c.r[n];
    if (sz == 2) return c.r[n] & 0xFFFF;
    return n < 4 ? (c.r[n] & 0xFF) : ((c.r[n - 4] >> 8) & 0xFF);
}
static inline void setreg(Cpu& c, int n, int sz, uint32_t v) {
    if (sz == 4) c.r[n] = v;
    else if (sz == 2) c.r[n] = (c.r[n] & 0xFFFF0000u) | (v & 0xFFFF);
    else if (n < 4) c.r[n] = (c.r[n] & 0xFFFFFF00u) | (v & 0xFF);
    else c.r[n - 4] = (c.r[n - 4] & 0xFFFF00FFu) | ((v & 0xFF) << 8);
}
static inline uint32_t rdm(uint32_t a, int sz) {
    return sz == 4 ? rd32(a) : sz == 2 ? rd16(a) : rd8(a);
}
static inline void wrm(uint32_t a, int sz, uint32_t v) {
    if (sz == 4) wr32(a, v); else if (sz == 2) wr16(a, (uint16_t)v); else wr8(a, (uint8_t)v);
}
static inline uint32_t get_rm(const Cpu& c, const Insn& i, int sz) {
    return i.modreg ? getreg(c, i.rm, sz) : rdm(ea(c, i), sz);
}
static inline void set_rm(Cpu& c, const Insn& i, int sz, uint32_t v) {
    if (i.modreg) setreg(c, i.rm, sz, v); else wrm(ea(c, i), sz, v);
}
static inline uint32_t sext(uint32_t v, int sz) {
    return sz == 4 ? v : sz == 2 ? (uint32_t)(int32_t)(int16_t)v : (uint32_t)(int32_t)(int8_t)v;
}

static inline uint32_t do_alu(Cpu& c, int op, int sz, uint32_t a, uint32_t b) {
    uint32_t r;
    switch (op) {
    case 0: r = a + b; c.lf_op = LF_ADD; break;
    case 1: r = a | b; c.lf_op = LF_LOGIC; break;
    case 2: { uint8_t cin = lf_cf(c); r = a + b + cin; c.lf_cin = cin; c.lf_op = LF_ADC; break; }
    case 3: { uint8_t cin = lf_cf(c); r = a - b - cin; c.lf_cin = cin; c.lf_op = LF_SBB; break; }
    case 4: r = a & b; c.lf_op = LF_LOGIC; break;
    case 5: r = a - b; c.lf_op = LF_SUB; break;
    case 6: r = a ^ b; c.lf_op = LF_LOGIC; break;
    default: r = a - b; c.lf_op = LF_SUB; break;  // cmp
    }
    c.lf_a = a; c.lf_b = b; c.lf_res = r; c.lf_sz = (uint8_t)sz;
    return r & szmask(sz);
}

static void set_logic_flags(Cpu& c, uint32_t r, int sz) {
    c.lf_a = 0; c.lf_b = 0; c.lf_res = r; c.lf_sz = (uint8_t)sz; c.lf_op = LF_LOGIC;
}

// Explicit flag result (shifts, multiplies): sets SF ZF PF from r, CF and OF given
static void set_szp(Cpu& c, uint32_t r, int sz, bool cf, bool of) {
    materialize(c);
    uint32_t f = c.flags & ~(F_CF | F_PF | F_ZF | F_SF | F_OF);
    r &= szmask(sz);
    if (cf) f |= F_CF;
    if (of) f |= F_OF;
    if (r == 0) f |= F_ZF;
    if (r & szsign(sz)) f |= F_SF;
    if (parity8(r)) f |= F_PF;
    c.flags = f;
}

static void do_shift(Cpu& c, const Insn& i, int kind, uint32_t count) {
    int sz = i.osz;
    int bits = sz * 8;
    uint32_t m = szmask(sz), s = szsign(sz);
    count &= 31;
    if (count == 0) return;
    uint32_t v = get_rm(c, i, sz);
    uint32_t r = v;
    materialize(c);
    bool cf = (c.flags & F_CF) != 0, of = (c.flags & F_OF) != 0;
    switch (kind) {
    case 0: {  // rol
        uint32_t n = count % bits;
        if (n) r = ((v << n) | (v >> (bits - n))) & m;
        cf = r & 1;
        of = ((r & s) != 0) != cf;
        set_rm(c, i, sz, r);
        c.flags = (c.flags & ~(F_CF | F_OF)) | (cf ? F_CF : 0) | (of ? F_OF : 0);
        return;
    }
    case 1: {  // ror
        uint32_t n = count % bits;
        if (n) r = ((v >> n) | (v << (bits - n))) & m;
        cf = (r & s) != 0;
        of = ((r ^ (r << 1)) & s) != 0;
        set_rm(c, i, sz, r);
        c.flags = (c.flags & ~(F_CF | F_OF)) | (cf ? F_CF : 0) | (of ? F_OF : 0);
        return;
    }
    case 2: {  // rcl
        uint32_t n = count % (bits + 1);
        uint64_t x = ((uint64_t)(cf ? 1 : 0) << bits) | v;
        for (uint32_t k = 0; k < n; k++) {
            uint64_t top = (x >> bits) & 1;
            x = ((x << 1) | top) & ((2ull << bits) - 1);
        }
        r = (uint32_t)(x & m);
        cf = (x >> bits) & 1;
        of = ((r & s) != 0) != cf;
        set_rm(c, i, sz, r);
        c.flags = (c.flags & ~(F_CF | F_OF)) | (cf ? F_CF : 0) | (of ? F_OF : 0);
        return;
    }
    case 3: {  // rcr
        uint32_t n = count % (bits + 1);
        uint64_t x = ((uint64_t)(cf ? 1 : 0) << bits) | v;
        for (uint32_t k = 0; k < n; k++) {
            uint64_t low = x & 1;
            x = (x >> 1) | (low << bits);
        }
        r = (uint32_t)(x & m);
        cf = (x >> bits) & 1;
        of = ((r ^ (r << 1)) & s) != 0;
        set_rm(c, i, sz, r);
        c.flags = (c.flags & ~(F_CF | F_OF)) | (cf ? F_CF : 0) | (of ? F_OF : 0);
        return;
    }
    case 4: case 6:  // shl/sal
        if (count <= (uint32_t)bits) {
            cf = count <= (uint32_t)bits ? ((v >> (bits - count)) & 1) : 0;
            r = count == 32 ? 0 : (v << count) & m;
        } else { cf = false; r = 0; }
        of = ((r & s) != 0) != cf;
        break;
    case 5:  // shr
        cf = (count <= (uint32_t)bits) ? ((v >> (count - 1)) & 1) : 0;
        r = count >= 32 ? 0 : (v >> count) & m;
        of = (v & s) != 0;
        break;
    case 7: {  // sar
        int32_t sv = (int32_t)sext(v, sz);
        uint32_t n = count > 31 ? 31 : count;
        cf = ((sv >> (n - 1)) & 1) != 0;
        r = (uint32_t)(sv >> n) & m;
        of = false;
        break;
    }
    }
    set_rm(c, i, sz, r);
    set_szp(c, r, sz, cf, of);
}

// ---------------------------------------------------------------------------
// FPU

static inline double& ST(Cpu& c, int i) { return c.st[(c.ftop + i) & 7]; }

void fpush(Cpu& c, double v) {
    c.ftop = (c.ftop - 1) & 7;
    c.st[c.ftop] = v;
    c.ftag &= ~(1u << c.ftop);
}
double fpop(Cpu& c) {
    double v = c.st[c.ftop];
    c.ftag |= (1u << c.ftop);
    c.ftop = (c.ftop + 1) & 7;
    return v;
}

static double f80_load(uint32_t a) {
    uint64_t mant = rd64(a);
    uint16_t se = rd16(a + 8);
    int sign = se >> 15;
    int exp = se & 0x7FFF;
    double v;
    if (exp == 0 && mant == 0) v = 0.0;
    else if (exp == 0x7FFF) v = (mant << 1) ? NAN : INFINITY;
    else v = std::ldexp((double)mant, exp - 16383 - 63);
    return sign ? -v : v;
}
static void f80_store(uint32_t a, double d) {
    uint64_t mant = 0;
    uint16_t se = 0;
    if (std::signbit(d)) se = 0x8000;
    if (std::isnan(d)) { mant = 0xC000000000000000ull; se |= 0x7FFF; }
    else if (std::isinf(d)) { mant = 0x8000000000000000ull; se |= 0x7FFF; }
    else if (d != 0.0) {
        int e;
        double m = std::frexp(std::fabs(d), &e);  // [0.5, 1)
        mant = (uint64_t)std::ldexp(m, 64);
        se |= (uint16_t)(e - 1 + 16383);
    }
    wr64(a, mant);
    wr16(a + 8, se);
}

static double fround(Cpu& c, double v) {
    switch ((c.fcw >> 10) & 3) {
    case 0: return std::nearbyint(v);
    case 1: return std::floor(v);
    case 2: return std::ceil(v);
    default: return std::trunc(v);
    }
}
static int64_t f2int(Cpu& c, double v, int bits) {
    double r = fround(c, v);
    double lim = std::ldexp(1.0, bits - 1);
    if (!(r >= -lim && r < lim)) return bits == 64 ? INT64_MIN : (bits == 32 ? (int64_t)INT32_MIN : (int64_t)INT16_MIN);
    return (int64_t)r;
}

static void fcompare(Cpu& c, double a, double b) {
    c.fsw &= ~(0x4500);
    if (std::isnan(a) || std::isnan(b)) c.fsw |= 0x4500;
    else if (a < b) c.fsw |= 0x0100;
    else if (a == b) c.fsw |= 0x4000;
}
static void fcomi(Cpu& c, double a, double b) {
    materialize(c);
    c.flags &= ~(F_ZF | F_PF | F_CF | F_OF | F_SF | F_AF);
    if (std::isnan(a) || std::isnan(b)) c.flags |= F_ZF | F_PF | F_CF;
    else if (a < b) c.flags |= F_CF;
    else if (a == b) c.flags |= F_ZF;
}

static double farith(int op, double a, double b) {
    switch (op) {
    case 0: return a + b;
    case 1: return a * b;
    case 4: return a - b;
    case 5: return b - a;
    case 6: return a / b;
    case 7: return b / a;
    default: return a;
    }
}

static void exec_fpu(Cpu& c, const Insn& i) {
    int esc = i.cc, reg = i.reg;
    if (!i.modreg) {
        uint32_t a = ea(c, i);
        switch (esc) {
        case 0: case 2: case 4: case 6: {
            double m;
            if (esc == 0) { uint32_t u = rd32(a); float f; std::memcpy(&f, &u, 4); m = f; }
            else if (esc == 4) { uint64_t u = rd64(a); std::memcpy(&m, &u, 8); }
            else if (esc == 2) m = (double)(int32_t)rd32(a);
            else m = (double)(int16_t)rd16(a);
            if (reg == 2 || reg == 3) { fcompare(c, ST(c, 0), m); if (reg == 3) fpop(c); }
            else ST(c, 0) = farith(reg, ST(c, 0), m);
            return;
        }
        case 1:
            switch (reg) {
            case 0: { uint32_t u = rd32(a); float f; std::memcpy(&f, &u, 4); fpush(c, f); return; }
            case 2: case 3: { float f = (float)ST(c, 0); uint32_t u; std::memcpy(&u, &f, 4); wr32(a, u); if (reg == 3) fpop(c); return; }
            case 4: c.fcw = rd16(a); c.fsw = rd16(a + 4) & ~0x3800; return;  // fldenv (partial)
            case 5: c.fcw = rd16(a); return;
            case 6:  // fnstenv
                std::memset(ptr(a), 0, 28);
                wr16(a, c.fcw); wr16(a + 4, (uint16_t)((c.fsw & ~0x3800) | (c.ftop << 11)));
                wr16(a + 8, 0xFFFF);
                return;
            case 7: wr16(a, c.fcw); return;
            }
            break;
        case 3:
            switch (reg) {
            case 0: fpush(c, (double)(int32_t)rd32(a)); return;
            case 1: wr32(a, (uint32_t)(int32_t)std::trunc(ST(c, 0))); fpop(c); return;
            case 2: wr32(a, (uint32_t)f2int(c, ST(c, 0), 32)); return;
            case 3: wr32(a, (uint32_t)f2int(c, ST(c, 0), 32)); fpop(c); return;
            case 5: fpush(c, f80_load(a)); return;
            case 7: f80_store(a, ST(c, 0)); fpop(c); return;
            }
            break;
        case 5:
            switch (reg) {
            case 0: { uint64_t u = rd64(a); double d; std::memcpy(&d, &u, 8); fpush(c, d); return; }
            case 1: wr64(a, (uint64_t)(int64_t)std::trunc(ST(c, 0))); fpop(c); return;
            case 2: case 3: { double d = ST(c, 0); uint64_t u; std::memcpy(&u, &d, 8); wr64(a, u); if (reg == 3) fpop(c); return; }
            case 4: {  // frstor
                c.fcw = rd16(a); uint16_t sw = rd16(a + 4); c.fsw = sw & ~0x3800; c.ftop = (sw >> 11) & 7;
                c.ftag = 0;
                for (int k = 0; k < 8; k++) c.st[(c.ftop + k) & 7] = f80_load(a + 28 + 10 * k);
                return;
            }
            case 6: {  // fnsave
                std::memset(ptr(a), 0, 28);
                wr16(a, c.fcw); wr16(a + 4, (uint16_t)((c.fsw & ~0x3800) | (c.ftop << 11)));
                for (int k = 0; k < 8; k++) f80_store(a + 28 + 10 * k, c.st[(c.ftop + k) & 7]);
                c.fcw = 0x037F; c.fsw = 0; c.ftop = 0; c.ftag = 0xFF;
                return;
            }
            case 7: wr16(a, (uint16_t)((c.fsw & ~0x3800) | (c.ftop << 11))); return;
            }
            break;
        case 7:
            switch (reg) {
            case 0: fpush(c, (double)(int16_t)rd16(a)); return;
            case 1: wr16(a, (uint16_t)(int16_t)std::trunc(ST(c, 0))); fpop(c); return;
            case 2: wr16(a, (uint16_t)f2int(c, ST(c, 0), 16)); return;
            case 3: wr16(a, (uint16_t)f2int(c, ST(c, 0), 16)); fpop(c); return;
            case 5: fpush(c, (double)(int64_t)rd64(a)); return;
            case 7: wr64(a, (uint64_t)f2int(c, ST(c, 0), 64)); fpop(c); return;
            }
            break;
        }
        fatal(c, "FPU memory op %X /%d not implemented at %08X", 0xD8 + esc, reg, i.eip);
    }
    int s = i.rm;
    switch (esc) {
    case 0:
        if (reg == 2 || reg == 3) { fcompare(c, ST(c, 0), ST(c, s)); if (reg == 3) fpop(c); }
        else ST(c, 0) = farith(reg, ST(c, 0), ST(c, s));
        return;
    case 1:
        switch (reg) {
        case 0: { double v = ST(c, s); fpush(c, v); return; }
        case 1: { double t = ST(c, 0); ST(c, 0) = ST(c, s); ST(c, s) = t; return; }
        case 2: return;  // fnop
        case 4:
            switch (s) {
            case 0: ST(c, 0) = -ST(c, 0); return;
            case 1: ST(c, 0) = std::fabs(ST(c, 0)); return;
            case 4: fcompare(c, ST(c, 0), 0.0); return;
            case 5: {  // fxam
                double v = ST(c, 0);
                c.fsw &= ~0x4700;
                if (std::signbit(v)) c.fsw |= 0x0200;
                if (c.ftag & (1u << c.ftop)) c.fsw |= 0x4100;
                else if (std::isnan(v)) c.fsw |= 0x0100;
                else if (std::isinf(v)) c.fsw |= 0x0500;
                else if (v == 0.0) c.fsw |= 0x4000;
                else c.fsw |= 0x0400;
                return;
            }
            }
            break;
        case 5:
            switch (s) {
            case 0: fpush(c, 1.0); return;
            case 1: fpush(c, 3.321928094887362347870319429489390175864831393); return;
            case 2: fpush(c, 1.442695040888963407359924681001892137426645954); return;
            case 3: fpush(c, 3.141592653589793238462643383279502884197169399); return;
            case 4: fpush(c, 0.301029995663981195213738894724493026768189881); return;
            case 5: fpush(c, 0.693147180559945309417232121458176568075500134); return;
            case 6: fpush(c, 0.0); return;
            }
            break;
        case 6:
            switch (s) {
            case 0: ST(c, 0) = std::exp2(ST(c, 0)) - 1.0; return;
            case 1: { double x = ST(c, 0), y = ST(c, 1); fpop(c); ST(c, 0) = y * std::log2(x); return; }
            case 2: ST(c, 0) = std::tan(ST(c, 0)); fpush(c, 1.0); c.fsw &= ~0x0400; return;
            case 3: { double x = ST(c, 0), y = ST(c, 1); fpop(c); ST(c, 0) = std::atan2(y, x); return; }
            case 4: {  // fxtract
                double v = ST(c, 0); int e; double m = std::frexp(v, &e);
                ST(c, 0) = (double)(e - 1); fpush(c, m * 2.0); return;
            }
            case 5: ST(c, 0) = std::remainder(ST(c, 0), ST(c, 1)); c.fsw &= ~0x0400; return;
            case 6: c.ftop = (c.ftop - 1) & 7; return;
            case 7: c.ftop = (c.ftop + 1) & 7; return;
            }
            break;
        case 7:
            switch (s) {
            case 0: ST(c, 0) = std::fmod(ST(c, 0), ST(c, 1)); c.fsw &= ~0x0400; return;
            case 1: { double x = ST(c, 0), y = ST(c, 1); fpop(c); ST(c, 0) = y * std::log2(x + 1.0); return; }
            case 2: ST(c, 0) = std::sqrt(ST(c, 0)); return;
            case 3: { double v = ST(c, 0); ST(c, 0) = std::sin(v); fpush(c, std::cos(v)); c.fsw &= ~0x0400; return; }
            case 4: ST(c, 0) = fround(c, ST(c, 0)); return;
            case 5: ST(c, 0) = std::ldexp(ST(c, 0), (int)std::trunc(ST(c, 1))); return;
            case 6: ST(c, 0) = std::sin(ST(c, 0)); c.fsw &= ~0x0400; return;
            case 7: ST(c, 0) = std::cos(ST(c, 0)); c.fsw &= ~0x0400; return;
            }
            break;
        }
        break;
    case 2:
        if (reg == 5 && s == 1) { fcompare(c, ST(c, 0), ST(c, 1)); fpop(c); fpop(c); return; }  // fucompp
        if (reg < 4) {  // fcmovb/e/be/u
            bool t = reg == 0 ? lf_cf(c) : reg == 1 ? lf_zf(c) : reg == 2 ? (lf_cf(c) || lf_zf(c)) : lf_pf(c);
            if (t) ST(c, 0) = ST(c, s);
            return;
        }
        break;
    case 3:
        if (reg == 4 && s == 2) { c.fsw &= 0x7F00 & ~0x00FF; return; }  // fnclex
        if (reg == 4 && s == 3) { c.fcw = 0x037F; c.fsw = 0; c.ftop = 0; c.ftag = 0xFF; return; }  // fninit
        if (reg == 5 || reg == 6) { fcomi(c, ST(c, 0), ST(c, s)); return; }
        if (reg < 4) {  // fcmovnb/ne/nbe/nu
            bool t = reg == 0 ? lf_cf(c) : reg == 1 ? lf_zf(c) : reg == 2 ? (lf_cf(c) || lf_zf(c)) : lf_pf(c);
            if (!t) ST(c, 0) = ST(c, s);
            return;
        }
        break;
    case 4:
        switch (reg) {
        case 0: ST(c, s) = ST(c, s) + ST(c, 0); return;
        case 1: ST(c, s) = ST(c, s) * ST(c, 0); return;
        case 2: fcompare(c, ST(c, 0), ST(c, s)); return;
        case 3: fcompare(c, ST(c, 0), ST(c, s)); fpop(c); return;
        case 4: ST(c, s) = ST(c, 0) - ST(c, s); return;
        case 5: ST(c, s) = ST(c, s) - ST(c, 0); return;
        case 6: ST(c, s) = ST(c, 0) / ST(c, s); return;
        case 7: ST(c, s) = ST(c, s) / ST(c, 0); return;
        }
        break;
    case 5:
        switch (reg) {
        case 0: c.ftag |= 1u << ((c.ftop + s) & 7); return;  // ffree
        case 2: ST(c, s) = ST(c, 0); return;
        case 3: ST(c, s) = ST(c, 0); fpop(c); return;
        case 4: fcompare(c, ST(c, 0), ST(c, s)); return;
        case 5: fcompare(c, ST(c, 0), ST(c, s)); fpop(c); return;
        }
        break;
    case 6:
        switch (reg) {
        case 0: ST(c, s) = ST(c, s) + ST(c, 0); fpop(c); return;
        case 1: ST(c, s) = ST(c, s) * ST(c, 0); fpop(c); return;
        case 3: if (s == 1) { fcompare(c, ST(c, 0), ST(c, 1)); fpop(c); fpop(c); return; } break;
        case 4: ST(c, s) = ST(c, 0) - ST(c, s); fpop(c); return;
        case 5: ST(c, s) = ST(c, s) - ST(c, 0); fpop(c); return;
        case 6: ST(c, s) = ST(c, 0) / ST(c, s); fpop(c); return;
        case 7: ST(c, s) = ST(c, s) / ST(c, 0); fpop(c); return;
        }
        break;
    case 7:
        if (reg == 4 && s == 0) { c.r[EAX] = (c.r[EAX] & 0xFFFF0000u) | (uint16_t)((c.fsw & ~0x3800) | (c.ftop << 11)); return; }
        if (reg == 5 || reg == 6) { fcomi(c, ST(c, 0), ST(c, s)); fpop(c); return; }
        if (reg == 0) { c.ftag |= 1u << ((c.ftop + s) & 7); fpop(c); return; }  // ffreep
        break;
    }
    fatal(c, "FPU op %X %02X not implemented at %08X", 0xD8 + esc, 0xC0 | (reg << 3) | s, i.eip);
}

// ---------------------------------------------------------------------------
// String instructions

static void exec_string(Cpu& c, const Insn& i) {
    int sz = i.osz;
    int32_t step = (c.flags & F_DF) ? -sz : sz;
    uint32_t& ecx = c.r[ECX];
    switch (i.op) {
    case O_MOVS:
        if (i.rep) {
            if (step > 0 && ecx) {
                uint32_t n = ecx * sz;
                uint8_t* dst = ptr(c.r[EDI]);
                const uint8_t* src = ptr(c.r[ESI]);
                if (dst >= src + n || src >= dst + n || dst < src) {
                    // forward copy; overlapping with dst < src behaves like memmove
                    if (dst < src && dst + n > src) {
                        for (uint32_t k = 0; k < n; k++) dst[k] = src[k];
                    } else std::memcpy(dst, src, n);
                } else {
                    for (uint32_t k = 0; k < n; k++) dst[k] = src[k];  // byte-wise like the CPU
                }
                c.r[ESI] += n; c.r[EDI] += n; ecx = 0;
                return;
            }
            while (ecx) { wrm(c.r[EDI], sz, rdm(c.r[ESI], sz)); c.r[ESI] += step; c.r[EDI] += step; ecx--; }
        } else {
            wrm(c.r[EDI], sz, rdm(c.r[ESI], sz)); c.r[ESI] += step; c.r[EDI] += step;
        }
        return;
    case O_STOS: {
        uint32_t v = getreg(c, EAX, sz);
        if (i.rep) {
            if (step > 0 && ecx) {
                uint8_t* dst = ptr(c.r[EDI]);
                if (sz == 1) std::memset(dst, (int)v, ecx);
                else if (sz == 4 && v == 0) std::memset(dst, 0, (size_t)ecx * 4);
                else for (uint32_t k = 0; k < ecx; k++) wrm(c.r[EDI] + k * sz, sz, v);
                c.r[EDI] += ecx * sz; ecx = 0;
                return;
            }
            while (ecx) { wrm(c.r[EDI], sz, v); c.r[EDI] += step; ecx--; }
        } else { wrm(c.r[EDI], sz, v); c.r[EDI] += step; }
        return;
    }
    case O_LODS:
        if (i.rep) { while (ecx) { setreg(c, EAX, sz, rdm(c.r[ESI], sz)); c.r[ESI] += step; ecx--; } }
        else { setreg(c, EAX, sz, rdm(c.r[ESI], sz)); c.r[ESI] += step; }
        return;
    case O_SCAS: {
        uint32_t a = getreg(c, EAX, sz);
        if (!i.rep) { do_alu(c, 7, sz, a, rdm(c.r[EDI], sz)); c.r[EDI] += step; return; }
        while (ecx) {
            uint32_t b = rdm(c.r[EDI], sz);
            do_alu(c, 7, sz, a, b);
            c.r[EDI] += step; ecx--;
            bool eq = (a & szmask(sz)) == b;
            if (i.rep == 1 && !eq) break;
            if (i.rep == 2 && eq) break;
        }
        return;
    }
    case O_CMPS:
        if (!i.rep) { do_alu(c, 7, sz, rdm(c.r[ESI], sz), rdm(c.r[EDI], sz)); c.r[ESI] += step; c.r[EDI] += step; return; }
        while (ecx) {
            uint32_t a = rdm(c.r[ESI], sz), b = rdm(c.r[EDI], sz);
            do_alu(c, 7, sz, a, b);
            c.r[ESI] += step; c.r[EDI] += step; ecx--;
            if (i.rep == 1 && a != b) break;
            if (i.rep == 2 && a == b) break;
        }
        return;
    }
}

// ---------------------------------------------------------------------------
// Execution

static uint64_t host_tsc() {
    using namespace std::chrono;
    return (uint64_t)duration_cast<nanoseconds>(steady_clock::now().time_since_epoch()).count() / 4;  // ~250 MHz
}

static void exec_block(Cpu& c, const Block* b) {
    const Insn* ip = b->insns.data();
    const Insn* endp = ip + b->insns.size();
    c.icount += b->insns.size();
    for (; ip != endp; ++ip) {
        const Insn& i = *ip;
        int sz = i.osz;
        switch (i.op) {
        case O_HOOK: {
            HookEntry he;
            {
                std::lock_guard<std::mutex> lk(g_mtx);
                auto it = g_hooks.find(i.eip);
                he = it->second;
            }
            c.eip = i.eip;
            he.fn(c);
            return;
        }
        case O_ALU: {
            uint32_t a, b;
            switch (i.form) {
            case FM_EG:
                if (i.lock && !i.modreg) {
                    uint32_t addr = ea(c, i);
                    std::lock_guard<std::mutex> lk(g_mtx);
                    a = rdm(addr, sz); b = getreg(c, i.reg, sz);
                    uint32_t r = do_alu(c, i.cc, sz, a, b);
                    if (i.cc != 7) wrm(addr, sz, r);
                    break;
                }
                a = get_rm(c, i, sz); b = getreg(c, i.reg, sz);
                { uint32_t r = do_alu(c, i.cc, sz, a, b); if (i.cc != 7) set_rm(c, i, sz, r); }
                break;
            case FM_GE:
                a = getreg(c, i.reg, sz); b = get_rm(c, i, sz);
                { uint32_t r = do_alu(c, i.cc, sz, a, b); if (i.cc != 7) setreg(c, i.reg, sz, r); }
                break;
            default:
                if (i.lock && !i.modreg) {
                    uint32_t addr = ea(c, i);
                    std::lock_guard<std::mutex> lk(g_mtx);
                    a = rdm(addr, sz);
                    uint32_t r = do_alu(c, i.cc, sz, a, i.imm & szmask(sz));
                    if (i.cc != 7) wrm(addr, sz, r);
                    break;
                }
                a = get_rm(c, i, sz);
                { uint32_t r = do_alu(c, i.cc, sz, a, i.imm & szmask(sz)); if (i.cc != 7) set_rm(c, i, sz, r); }
                break;
            }
            break;
        }
        case O_TEST: {
            uint32_t a = get_rm(c, i, sz);
            uint32_t b = i.form == FM_EI ? i.imm : getreg(c, i.reg, sz);
            set_logic_flags(c, a & b & szmask(sz), sz);
            break;
        }
        case O_INC: case O_DEC: {
            uint8_t cf = lf_cf(c);
            uint32_t a = get_rm(c, i, sz);
            uint32_t r = i.op == O_INC ? a + 1 : a - 1;
            set_rm(c, i, sz, r & szmask(sz));
            c.lf_a = a; c.lf_b = 1; c.lf_res = r; c.lf_sz = (uint8_t)sz; c.lf_cin = cf;
            c.lf_op = i.op == O_INC ? LF_INC : LF_DEC;
            break;
        }
        case O_NOT: set_rm(c, i, sz, ~get_rm(c, i, sz) & szmask(sz)); break;
        case O_NEG: {
            uint32_t a = get_rm(c, i, sz);
            uint32_t r = do_alu(c, 5, sz, 0, a);
            set_rm(c, i, sz, r);
            break;
        }
        case O_MUL1: {
            uint32_t b = get_rm(c, i, sz);
            if (sz == 1) {
                uint32_t r = (c.r[EAX] & 0xFF) * b;
                setreg(c, EAX, 2, r);
                bool hi = (r & 0xFF00) != 0;
                set_szp(c, r, 1, hi, hi);
            } else if (sz == 2) {
                uint32_t r = (c.r[EAX] & 0xFFFF) * b;
                setreg(c, EAX, 2, r); setreg(c, EDX, 2, r >> 16);
                bool hi = (r >> 16) != 0;
                set_szp(c, r, 2, hi, hi);
            } else {
                uint64_t r = (uint64_t)c.r[EAX] * b;
                c.r[EAX] = (uint32_t)r; c.r[EDX] = (uint32_t)(r >> 32);
                bool hi = c.r[EDX] != 0;
                set_szp(c, (uint32_t)r, 4, hi, hi);
            }
            break;
        }
        case O_IMUL1: {
            int32_t b = (int32_t)sext(get_rm(c, i, sz), sz);
            if (sz == 1) {
                int32_t r = (int32_t)(int8_t)c.r[EAX] * b;
                setreg(c, EAX, 2, (uint32_t)r);
                bool ov = r != (int8_t)r;
                set_szp(c, (uint32_t)r, 1, ov, ov);
            } else if (sz == 2) {
                int32_t r = (int32_t)(int16_t)c.r[EAX] * b;
                setreg(c, EAX, 2, (uint32_t)r); setreg(c, EDX, 2, (uint32_t)r >> 16);
                bool ov = r != (int16_t)r;
                set_szp(c, (uint32_t)r, 2, ov, ov);
            } else {
                int64_t r = (int64_t)(int32_t)c.r[EAX] * b;
                c.r[EAX] = (uint32_t)r; c.r[EDX] = (uint32_t)((uint64_t)r >> 32);
                bool ov = r != (int32_t)r;
                set_szp(c, (uint32_t)r, 4, ov, ov);
            }
            break;
        }
        case O_IMUL2: case O_IMUL3: {
            int64_t a = i.op == O_IMUL2 ? (int32_t)sext(getreg(c, i.reg, sz), sz) : (int32_t)sext(get_rm(c, i, sz), sz);
            int64_t b = i.op == O_IMUL2 ? (int32_t)sext(get_rm(c, i, sz), sz) : (int32_t)sext(i.imm & szmask(sz), sz);
            int64_t r = a * b;
            bool ov = sz == 4 ? r != (int32_t)r : r != (int16_t)r;
            setreg(c, i.reg, sz, (uint32_t)r);
            set_szp(c, (uint32_t)r, sz, ov, ov);
            break;
        }
        case O_DIV: {
            uint32_t b = get_rm(c, i, sz);
            if (b == 0) fatal(c, "division by zero at %08X", i.eip);
            if (sz == 1) {
                uint32_t a = c.r[EAX] & 0xFFFF;
                uint32_t q = a / b, r = a % b;
                if (q > 0xFF) fatal(c, "division overflow at %08X", i.eip);
                setreg(c, EAX, 2, (r << 8) | q);
            } else if (sz == 2) {
                uint32_t a = ((c.r[EDX] & 0xFFFF) << 16) | (c.r[EAX] & 0xFFFF);
                uint32_t q = a / b, r = a % b;
                if (q > 0xFFFF) fatal(c, "division overflow at %08X", i.eip);
                setreg(c, EAX, 2, q); setreg(c, EDX, 2, r);
            } else {
                uint64_t a = ((uint64_t)c.r[EDX] << 32) | c.r[EAX];
                uint64_t q = a / b, r = a % b;
                if (q > 0xFFFFFFFFull) fatal(c, "division overflow at %08X", i.eip);
                c.r[EAX] = (uint32_t)q; c.r[EDX] = (uint32_t)r;
            }
            break;
        }
        case O_IDIV: {
            int32_t b = (int32_t)sext(get_rm(c, i, sz), sz);
            if (b == 0) fatal(c, "division by zero at %08X", i.eip);
            if (sz == 1) {
                int32_t a = (int16_t)c.r[EAX];
                int32_t q = a / b, r = a % b;
                if (q != (int8_t)q) fatal(c, "division overflow at %08X", i.eip);
                setreg(c, EAX, 2, ((uint32_t)(r & 0xFF) << 8) | (q & 0xFF));
            } else if (sz == 2) {
                int32_t a = (int32_t)(((c.r[EDX] & 0xFFFF) << 16) | (c.r[EAX] & 0xFFFF));
                int32_t q = a / b, r = a % b;
                if (q != (int16_t)q) fatal(c, "division overflow at %08X", i.eip);
                setreg(c, EAX, 2, (uint32_t)q); setreg(c, EDX, 2, (uint32_t)r);
            } else {
                int64_t a = (int64_t)(((uint64_t)c.r[EDX] << 32) | c.r[EAX]);
                if (a == INT64_MIN && b == -1) fatal(c, "division overflow at %08X", i.eip);
                int64_t q = a / b, r = a % b;
                if (q != (int32_t)q) fatal(c, "division overflow at %08X", i.eip);
                c.r[EAX] = (uint32_t)q; c.r[EDX] = (uint32_t)r;
            }
            break;
        }
        case O_MOV:
            switch (i.form) {
            case FM_EG:
                if (!i.modreg) wrm(ea(c, i), sz, getreg(c, i.reg, sz));
                else setreg(c, i.rm, sz, getreg(c, i.reg, sz));
                break;
            case FM_GE:
                if (!i.modreg) setreg(c, i.reg, sz, rdm(ea(c, i), sz));
                else setreg(c, i.reg, sz, getreg(c, i.rm, sz));
                break;
            default:
                set_rm(c, i, sz, i.imm);
                break;
            }
            break;
        case O_MOVZX: setreg(c, i.reg, sz, get_rm(c, i, i.imm2)); break;
        case O_MOVSX: setreg(c, i.reg, sz, sext(get_rm(c, i, i.imm2), i.imm2)); break;
        case O_LEA: {
            uint32_t a = i.disp;
            if (i.base != NOREG) a += c.r[i.base];
            if (i.index != NOREG) a += c.r[i.index] << i.scale;
            setreg(c, i.reg, sz, a);
            break;
        }
        case O_XCHG: {
            if (!i.modreg) {
                uint32_t addr = ea(c, i);
                std::lock_guard<std::mutex> lk(g_mtx);
                uint32_t a = rdm(addr, sz), b = getreg(c, i.reg, sz);
                wrm(addr, sz, b); setreg(c, i.reg, sz, a);
            } else {
                uint32_t a = getreg(c, i.rm, sz), b = getreg(c, i.reg, sz);
                setreg(c, i.rm, sz, b); setreg(c, i.reg, sz, a);
            }
            break;
        }
        case O_PUSH_R:
            if (sz == 2) { c.r[ESP] -= 2; wr16(c.r[ESP], (uint16_t)c.r[i.reg]); }
            else push32(c, c.r[i.reg]);
            break;
        case O_PUSH_I:
            if (sz == 2) { c.r[ESP] -= 2; wr16(c.r[ESP], (uint16_t)i.imm); }
            else push32(c, i.imm);
            break;
        case O_PUSH_E: {
            uint32_t v = get_rm(c, i, sz);
            if (sz == 2) { c.r[ESP] -= 2; wr16(c.r[ESP], (uint16_t)v); } else push32(c, v);
            break;
        }
        case O_POP_R:
            if (sz == 2) { setreg(c, i.reg, 2, rd16(c.r[ESP])); c.r[ESP] += 2; }
            else { uint32_t v = rd32(c.r[ESP]); c.r[ESP] += 4; c.r[i.reg] = v; }
            break;
        case O_POP_E: {
            uint32_t v;
            if (sz == 2) { v = rd16(c.r[ESP]); c.r[ESP] += 2; } else { v = rd32(c.r[ESP]); c.r[ESP] += 4; }
            set_rm(c, i, sz, v);
            break;
        }
        case O_PUSHAD: {
            uint32_t sp = c.r[ESP];
            for (int k = 0; k < 8; k++) push32(c, k == ESP ? sp : c.r[k]);
            break;
        }
        case O_POPAD:
            for (int k = 7; k >= 0; k--) { uint32_t v = pop32(c); if (k != ESP) c.r[k] = v; }
            break;
        case O_PUSHFD: push32(c, c.get_flags()); break;
        case O_POPFD: c.set_flags(pop32(c)); break;
        case O_SHIFT: do_shift(c, i, i.cc, i.form ? (c.r[ECX] & 0xFF) : i.imm); break;
        case O_SHLD: case O_SHRD: {
            uint32_t n = (i.form ? c.r[ECX] : i.imm) & 31;
            if (!n) break;
            uint32_t d = get_rm(c, i, sz), s = getreg(c, i.reg, sz);
            uint32_t r; bool cf;
            if (sz == 4) {
                if (i.op == O_SHLD) { r = (d << n) | (s >> (32 - n)); cf = (d >> (32 - n)) & 1; }
                else { r = (d >> n) | (s << (32 - n)); cf = (d >> (n - 1)) & 1; }
            } else {
                uint32_t x = (d << 16) | s;  // 16-bit form
                if (i.op == O_SHLD) { r = (uint32_t)((((uint64_t)x << n) >> 16) & 0xFFFF); cf = (d >> (16 - n)) & 1; }
                else { uint32_t y = (s << 16) | d; r = (y >> n) & 0xFFFF; cf = (d >> (n - 1)) & 1; }
            }
            bool of = ((r ^ d) & szsign(sz)) != 0;
            set_rm(c, i, sz, r);
            set_szp(c, r, sz, cf, of);
            break;
        }
        case O_JMP: c.eip = i.imm; return;
        case O_JMP_E: c.eip = get_rm(c, i, 4); return;
        case O_JCC: c.eip = cond(c, i.cc) ? i.imm : i.eip + i.len; return;
        case O_CALL: push32(c, i.eip + i.len); c.eip = i.imm; return;
        case O_CALL_E: { uint32_t t = get_rm(c, i, 4); push32(c, i.eip + i.len); c.eip = t; return; }
        case O_RET: c.eip = pop32(c); c.r[ESP] += i.imm; return;
        case O_LOOP: c.r[ECX]--; c.eip = c.r[ECX] ? i.imm : i.eip + i.len; return;
        case O_LOOPE: c.r[ECX]--; c.eip = (c.r[ECX] && lf_zf(c)) ? i.imm : i.eip + i.len; return;
        case O_LOOPNE: c.r[ECX]--; c.eip = (c.r[ECX] && !lf_zf(c)) ? i.imm : i.eip + i.len; return;
        case O_JECXZ: c.eip = c.r[ECX] == 0 ? i.imm : i.eip + i.len; return;
        case O_SETCC: set_rm(c, i, 1, cond(c, i.cc) ? 1 : 0); break;
        case O_CMOVCC: { uint32_t v = get_rm(c, i, sz); if (cond(c, i.cc)) setreg(c, i.reg, sz, v); break; }
        case O_CBW:
            if (sz == 2) setreg(c, EAX, 2, (uint32_t)(int32_t)(int8_t)c.r[EAX]);
            else c.r[EAX] = (uint32_t)(int32_t)(int16_t)c.r[EAX];
            break;
        case O_CWD:
            if (sz == 2) setreg(c, EDX, 2, (c.r[EAX] & 0x8000) ? 0xFFFF : 0);
            else c.r[EDX] = (c.r[EAX] & 0x80000000u) ? 0xFFFFFFFFu : 0;
            break;
        case O_MOVS: case O_STOS: case O_LODS: case O_SCAS: case O_CMPS: exec_string(c, i); break;
        case O_LEAVE: c.r[ESP] = c.r[EBP]; c.r[EBP] = pop32(c); break;
        case O_ENTER: {
            push32(c, c.r[EBP]);
            uint32_t frame = c.r[ESP];
            int level = i.imm2 & 31;
            for (int k = 1; k < level; k++) { c.r[EBP] -= 4; push32(c, rd32(c.r[EBP])); }
            if (level > 0) push32(c, frame);
            c.r[EBP] = frame;
            c.r[ESP] -= i.imm;
            break;
        }
        case O_CLC: set_cf(c, false); break;
        case O_STC: set_cf(c, true); break;
        case O_CMC: set_cf(c, !lf_cf(c)); break;
        case O_CLD: c.flags &= ~F_DF; break;
        case O_STD: c.flags |= F_DF; break;
        case O_CLI: case O_STI: case O_NOP: case O_FWAIT: break;
        case O_LAHF: setreg(c, 4 /* AH */, 1, c.get_flags() & 0xFF); break;
        case O_SAHF: { uint32_t f = c.get_flags(); c.set_flags((f & ~0xFFu) | ((c.r[EAX] >> 8) & 0xD5)); break; }
        case O_BT: {
            uint32_t bitoff = i.form ? i.imm : getreg(c, i.reg, sz);
            uint32_t v, addr = 0;
            int bits = sz * 8;
            if (i.modreg) { v = getreg(c, i.rm, sz); bitoff &= bits - 1; }
            else {
                addr = ea(c, i);
                if (!i.form) { int32_t so = (int32_t)sext(bitoff, sz); addr += (uint32_t)((so >> 3) & ~(sz - 1)); bitoff = (uint32_t)so & (bits - 1); }
                else bitoff &= bits - 1;
                v = rdm(addr, sz);
            }
            bool bit = (v >> bitoff) & 1;
            set_cf(c, bit);
            if (i.cc) {
                if (i.cc == 1) v |= 1u << bitoff; else if (i.cc == 2) v &= ~(1u << bitoff); else v ^= 1u << bitoff;
                if (i.modreg) setreg(c, i.rm, sz, v); else wrm(addr, sz, v);
            }
            break;
        }
        case O_BSF: case O_BSR: {
            uint32_t v = get_rm(c, i, sz);
            materialize(c);
            if (v == 0) { c.flags |= F_ZF; break; }
            c.flags &= ~F_ZF;
            uint32_t n = 0;
            if (i.op == O_BSF) { while (!((v >> n) & 1)) n++; }
            else { n = 31; while (!((v >> n) & 1)) n--; }
            setreg(c, i.reg, sz, n);
            break;
        }
        case O_BSWAP: {
            uint32_t v = c.r[i.reg];
            c.r[i.reg] = (v >> 24) | ((v >> 8) & 0xFF00) | ((v << 8) & 0xFF0000) | (v << 24);
            break;
        }
        case O_CMPXCHG: {
            std::lock_guard<std::mutex> lk(g_mtx);
            uint32_t d = get_rm(c, i, sz), a = getreg(c, EAX, sz);
            do_alu(c, 7, sz, a, d);
            if (a == d) set_rm(c, i, sz, getreg(c, i.reg, sz));
            else setreg(c, EAX, sz, d);
            break;
        }
        case O_XADD: {
            std::lock_guard<std::mutex> lk(g_mtx);
            uint32_t d = get_rm(c, i, sz), s = getreg(c, i.reg, sz);
            uint32_t r = do_alu(c, 0, sz, d, s);
            setreg(c, i.reg, sz, d);
            set_rm(c, i, sz, r);
            break;
        }
        case O_CMPXCHG8B: {
            std::lock_guard<std::mutex> lk(g_mtx);
            uint32_t addr = ea(c, i);
            uint64_t m = rd64(addr), e = ((uint64_t)c.r[EDX] << 32) | c.r[EAX];
            materialize(c);
            if (m == e) { wr64(addr, ((uint64_t)c.r[ECX] << 32) | c.r[EBX]); c.flags |= F_ZF; }
            else { c.r[EAX] = (uint32_t)m; c.r[EDX] = (uint32_t)(m >> 32); c.flags &= ~F_ZF; }
            break;
        }
        case O_CPUID: {
            uint32_t leaf = c.r[EAX];
            if (leaf == 0) { c.r[EAX] = 1; c.r[EBX] = 0x756E6547; c.r[EDX] = 0x49656E69; c.r[ECX] = 0x6C65746E; }
            else { c.r[EAX] = 0x00000543; c.r[EBX] = 0; c.r[ECX] = 0; c.r[EDX] = 0x00008111; }  // FPU TSC CX8 CMOV, no MMX/SSE
            break;
        }
        case O_RDTSC: { uint64_t t = host_tsc(); c.r[EAX] = (uint32_t)t; c.r[EDX] = (uint32_t)(t >> 32); break; }
        case O_FPU: exec_fpu(c, i); break;
        case O_XLAT: setreg(c, EAX, 1, rd8(c.r[EBX] + (c.r[EAX] & 0xFF))); break;
        case O_SALC: setreg(c, EAX, 1, lf_cf(c) ? 0xFF : 0); break;
        case O_INT3: fatal(c, "int3 at %08X", i.eip);
        case O_HLT: fatal(c, "hlt at %08X (unhooked thunk?)", i.eip);
        default:
            fatal(c, "unimplemented instruction at %08X (opcode %X)", i.eip, i.imm);
        }
    }
    c.eip = b->end;
}

// ---------------------------------------------------------------------------
// Running and calling

static uint32_t g_ret_thunk = 0;

static void ret_hook(Cpu& c) {
    c.stop_level = c.run_depth;
}

void run(Cpu& c) {
    int depth = ++c.run_depth;
    while (c.stop_level != depth) {
        const Block* b = get_block(c.eip);
        exec_block(c, b);
    }
    c.stop_level = 0;
    c.run_depth--;
}

uint32_t call(Cpu& c, uint32_t addr, int n, const uint32_t* args) {
    static std::once_flag once;
    std::call_once(once, [] { g_ret_thunk = make_thunk(ret_hook, "<return to host>"); });
    uint32_t saved_eip = c.eip, saved_esp = c.r[ESP];
    for (int k = n - 1; k >= 0; k--) push32(c, args[k]);
    push32(c, g_ret_thunk);
    c.eip = addr;
    run(c);
    c.eip = saved_eip;
    c.r[ESP] = saved_esp;  // works for both cdecl and stdcall callees
    return c.r[EAX];
}

static thread_local Cpu* t_cpu = nullptr;

Cpu& this_cpu() {
    if (!t_cpu) {
        Cpu* c = new Cpu;
        const uint32_t stack = 1024 * 1024;
        uint8_t* s = static_cast<uint8_t*>(low_alloc(stack));
        uint8_t* tib = static_cast<uint8_t*>(low_alloc(4096));
        if (!s || !tib) { std::fprintf(stderr, "x86: no memory for a thread stack\n"); std::abort(); }
        std::memset(tib, 0, 4096);
        c->stack_lo = gaddr(s);
        c->stack_hi = gaddr(s) + stack;
        c->r[ESP] = c->stack_hi - 16;
        c->fs_base = gaddr(tib);
        wr32(c->fs_base + 0x00, 0xFFFFFFFFu);        // SEH chain end
        wr32(c->fs_base + 0x04, c->stack_hi);        // stack base
        wr32(c->fs_base + 0x08, c->stack_lo);        // stack limit
        wr32(c->fs_base + 0x18, c->fs_base);         // self
        t_cpu = c;
    }
    return *t_cpu;
}

void release_this_cpu() {
    if (!t_cpu) return;
    if (low_free) { low_free(ptr(t_cpu->stack_lo)); low_free(ptr(t_cpu->fs_base)); }
    delete t_cpu;
    t_cpu = nullptr;
}

void dump(Cpu& c, const char* why) {
    std::fprintf(stderr,
        "x86: %s\n eip=%08X eax=%08X ecx=%08X edx=%08X ebx=%08X\n esp=%08X ebp=%08X esi=%08X edi=%08X fl=%08X\n",
        why, c.eip, c.r[EAX], c.r[ECX], c.r[EDX], c.r[EBX], c.r[ESP], c.r[EBP], c.r[ESI], c.r[EDI], c.get_flags());
    if (c.r[ESP] >= c.stack_lo && c.r[ESP] < c.stack_hi) {
        std::fprintf(stderr, " stack:");
        for (int k = 0; k < 12 && c.r[ESP] + 4 * k < c.stack_hi; k++) std::fprintf(stderr, " %08X", rd32(c.r[ESP] + 4 * k));
        std::fprintf(stderr, "\n");
    }
}

void fatal(Cpu& c, const char* fmt, ...) {
    char buf[512];
    va_list ap;
    va_start(ap, fmt);
    std::vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    dump(c, buf);
    std::fflush(stderr);
    if (on_fatal) on_fatal(buf);
    std::abort();
}

}  // namespace x86
