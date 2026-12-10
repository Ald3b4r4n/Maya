// Maya - loads the user's septerra.exe (version 1.04) and runs it on the interpreter.
//
// The program image is mapped at its own base address (0x400000) in the low part of
// the address space. Its imports, and the C library functions statically linked into
// it, are pointed at host implementations (the Windows functions of SR-Septerra by
// Roman Pauer, MIT). The program's own code runs unchanged; nothing of it is part of
// Maya.
//
// The addresses below (functions replaced by the host, small patches) come from
// SR-Septerra's description of the 1.04 executable (SRW-games/Septerra Core, MIT).
#include "runtime/runtime.h"
#include "runtime/savestate.h"
#include "runtime/game_text.h"
#include "runtime/host.h"
#include "runtime/host_frontend.h"
#include "x86/cpu.h"

#include "CLIB.h"
#include "Game-Config.h"
#include "Game-DataFiles.h"
#include "Game-Memory.h"
#include "Game-Patch.h"
#include "Game-Registry.h"
#include "Game-SoundEngine.h"
#include "MSS.h"
#include "QTML.h"
#include "WinApi-ddraw.h"
#include "WinApi-dsound.h"
#include "WinApi-gdi32.h"
#include "WinApi.h"
#include "WinApi-kernel32.h"
#include "WinApi-user32.h"
#include "WinApi-winmm.h"

#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#else
#include <sys/mman.h>
#endif

// The generated wrappers call the Windows functions through their addresses
struct ThunkDef { const char* name; x86::HookFn fn; };
struct VtblDef { const char* name; const char* const* entries; int count; };

extern "C" int32_t CCALL sprintf2_c(char* str, const char* format, uint32_t* ap);
extern "C" int32_t CCALL sscanf2_c(const char* str, const char* format, uint32_t* ap);
extern "C" uint32_t CCALL _beginthread_c(void (*start_address)(void*), uint32_t stack_size, void* arglist);
extern "C" void CCALL sync_c(void);
extern "C" int32_t CCALL _except_handler4_c(int32_t, void*, int32_t);
extern "C" uint32_t CCALL SoundEngine_StartTimer(void);
extern "C" void CCALL SoundEngine_StopTimer(uint32_t);
extern "C" void CCALL Patch_PushKeyEvent(uint32_t key);
extern int32_t Patch_PreselectCharacters;

#include "runtime/thunks_gen.inc"

namespace {

constexpr uint32_t kImageBase = 0x400000;
constexpr uint32_t kWinMain = 0x412B80;
constexpr uint32_t kGetRecordName = 0x4106E0;
constexpr uint32_t kSecurityCookie = 0x4A4BC0;
constexpr uint32_t kExeSize = 729088;

// Functions of the program replaced by host code (SRW-games/Septerra Core/SRW/llasm/external_procedures.sci)
const struct { uint32_t addr; const char* name; } kExternal[] = {
    {0x48e480, "ASI_startup_asm2c"}, {0x48e4e0, "ASI_shutdown_asm2c"}, {0x48e660, "ASI_stream_close_asm2c"},
    {0x48e6a0, "ASI_stream_process_asm2c"},
    {0x44e3e0, "InitializeQTML_asm2c"}, {0x44e540, "TerminateQTML_asm2c"}, {0x447090, "CreatePortAssociation_asm2c"},
    {0x4470b0, "DestroyPortAssociation_asm2c"}, {0x44a2f0, "SetGWorld_asm2c"}, {0x44ddd0, "c2pstr_asm2c"},
    {0x449710, "PtrToHand_asm2c"}, {0x448750, "FSMakeFSSpec_asm2c"}, {0x4475f0, "QTSetDDPrimarySurface_asm2c"},
    {0x447150, "NativeEventToMacEvent_asm2c"}, {0x44e590, "EnterMovies_asm2c"}, {0x44e5b0, "ExitMovies_asm2c"},
    {0x44e6d0, "StartMovie_asm2c"}, {0x44e6f0, "StopMovie_asm2c"}, {0x44f7d0, "IsMovieDone_asm2c"},
    {0x44e890, "DisposeMovie_asm2c"}, {0x4503f0, "OpenMovieFile_asm2c"}, {0x44f750, "CloseMovieFile_asm2c"},
    {0x44f8f0, "NewMovieFromFile_asm2c"}, {0x44f9f0, "GetMovieBox_asm2c"}, {0x450310, "NewMovieController_asm2c"},
    {0x450330, "DisposeMovieController_asm2c"}, {0x451110, "QTRegisterAccessKey_asm2c"},
    {0x451130, "QTUnregisterAccessKey_asm2c"}, {0x458300, "MCIsPlayerEvent_asm2c"}, {0x458380, "MCDoAction_asm2c"},
    {0x469420, "memset_asm2c"}, {0x46a660, "memcpy_asm2c"}, {0x469d44, "_stricmp_asm2c"}, {0x469fe0, "strncpy_asm2c"},
    {0x46a15a, "strncmp_asm2c"}, {0x46ab00, "strncat_asm2c"}, {0x4692c8, "malloc_asm2c"}, {0x46938b, "free_asm2c"},
    {0x469eb2, "calloc_asm2c"}, {0x46ac40, "_alloca_probe_asm2c"}, {0x46a104, "atol_asm2c"}, {0x46a12a, "atol_asm2c"},
    {0x46a338, "toupper_asm2c"}, {0x46949a, "sprintf_asm2c"}, {0x46a3c7, "sscanf_asm2c"}, {0x469690, "system_asm2c"},
    {0x46c3eb, "srand_asm2c"}, {0x46c3f8, "rand_asm2c"}, {0x4698e0, "_aulldiv_asm2c"}, {0x46b090, "_alldiv_asm2c"},
    {0x46b050, "_time64_asm2c"}, {0x46962e, "_check_security_cookie_asm2c"}, {0x46a480, "_except_handler4_asm2c"},
    {0x46c518, "_beginthread_asm2c"}, {0x469830, "_ftol2_sse_asm2c"}, {0x469866, "_ftol2_asm2c"},
    {0x46c5d0, "_ftol_asm2c"}, {0x469990, "_CIcos_asm2c"}, {0x469ac0, "_CIsin_asm2c"}, {0x469f0a, "_CIatan2_asm2c"},
    {0x469f20, "_CIsqrt_asm2c"}, {0x46a62a, "_CIfmod_asm2c"}, {0x46aa10, "_CItan_asm2c"}, {0x46acb0, "_CIpow_asm2c"},
    {0x468FD0, "DirectDrawCreate_asm2c"}, {0x468FE8, "DirectSoundCreate_asm2c"},
    {0x445460, "OpenGameDataFiles_asm2c"}, {0x445880, "CloseGameDataFiles_asm2c"}, {0x445900, "RecordOpen_asm2c"},
    {0x445ae0, "RecordTryOpen_asm2c"}, {0x445b60, "RecordGetDataFilePathAndOffset_asm2c"},
    {0x445be0, "RecordSeek_asm2c"}, {0x445c80, "RecordRead_asm2c"}, {0x445ec0, "RecordClose_asm2c"},
    {0x445f30, "RecordGetSize_asm2c"}, {0x4461e0, "GetFirstLevelRecordKey_asm2c"},
    {0x4461f0, "GetNextLevelRecordKey_asm2c"},
    {0x431C00, "Registry_SetValueDword_asm2c"}, {0x431CD0, "Registry_GetValueDword_asm2c"},
    {0x431D50, "Registry_GetValueString_asm2c"},
    {0x468130, "SoundEngine_DecodeMP3Stream_asm2c"}, {0x468D10, "SoundEngine_OpenMP3Stream_asm2c"},
};

std::map<std::string, x86::HookFn> g_fns;     // asm2c name -> hook
std::map<std::string, uint32_t> g_thunks;     // asm2c name -> guest thunk address

std::thread g_game_thread;
std::atomic<bool> g_running{false};
std::atomic<int> g_exit_code{0};
bool g_loaded = false;
runtime::Options g_opt;
std::string g_cmdline_storage;

struct GameExit { int code; };

uint32_t thunk_for(const std::string& name) {
    auto it = g_thunks.find(name);
    if (it != g_thunks.end()) return it->second;
    auto f = g_fns.find(name);
    if (f == g_fns.end()) return 0;
    uint32_t a = x86::make_thunk(f->second, f->first.c_str());
    g_thunks[name] = a;
    return a;
}

void missing_import(x86::Cpu& c) {
    const char* n = x86::hook_name(c.eip);
    x86::fatal(c, "the game called %s, which Maya does not implement", n ? n : "?");
}

// ------------------------------------------------------------ hand-written C library parts

void h_alloca_probe(x86::Cpu& c) {
    // eax = size; allocates on the stack and returns to the caller with esp lowered
    uint32_t ret = x86::rd32(c.r[x86::ESP]);
    uint32_t sp = c.r[x86::ESP] + 4;
    sp -= c.r[x86::EAX];
    c.r[x86::ESP] = sp;
    c.eip = ret;
}
void h_aulldiv(x86::Cpu& c) {
    uint64_t a = (uint64_t)x86::arg(c, 0) | ((uint64_t)x86::arg(c, 1) << 32);
    uint64_t b = (uint64_t)x86::arg(c, 2) | ((uint64_t)x86::arg(c, 3) << 32);
    uint64_t q = b ? a / b : 0;
    c.r[x86::EAX] = (uint32_t)q;
    c.r[x86::EDX] = (uint32_t)(q >> 32);
    x86::ret_from(c, 4);
}
void h_alldiv(x86::Cpu& c) {
    int64_t a = (int64_t)((uint64_t)x86::arg(c, 0) | ((uint64_t)x86::arg(c, 1) << 32));
    int64_t b = (int64_t)((uint64_t)x86::arg(c, 2) | ((uint64_t)x86::arg(c, 3) << 32));
    int64_t q = b ? a / b : 0;
    c.r[x86::EAX] = (uint32_t)q;
    c.r[x86::EDX] = (uint32_t)((uint64_t)q >> 32);
    x86::ret_from(c, 4);
}
void h_time64(x86::Cpu& c) {
    int64_t t = (int64_t)std::time(nullptr);
    uint32_t p = x86::arg(c, 0);
    if (p) x86::wr64(p, (uint64_t)t);
    c.r[x86::EAX] = (uint32_t)t;
    c.r[x86::EDX] = (uint32_t)((uint64_t)t >> 32);
    x86::ret_from(c, 0);
}
void h_security_cookie(x86::Cpu& c) {
    if (c.r[x86::ECX] != x86::rd32(kSecurityCookie)) x86::fatal(c, "security cookie check failed");
    x86::ret_from(c, 0);
}
void h_ftol32(x86::Cpu& c) {
    double v = x86::fpop(c);
    c.r[x86::EAX] = (uint32_t)(int32_t)std::trunc(v);
    x86::ret_from(c, 0);
}
void h_ftol64(x86::Cpu& c) {
    double v = x86::fpop(c);
    int64_t r = (v < 9223372036854775808.0 && v > -9223372036854775808.0) ? (int64_t)std::trunc(v) : INT64_MIN;
    c.r[x86::EAX] = (uint32_t)r;
    c.r[x86::EDX] = (uint32_t)((uint64_t)r >> 32);
    x86::ret_from(c, 0);
}
void h_cicos(x86::Cpu& c) { x86::fst(c, 0) = std::cos(x86::fst(c, 0)); x86::ret_from(c, 0); }
void h_cisin(x86::Cpu& c) { x86::fst(c, 0) = std::sin(x86::fst(c, 0)); x86::ret_from(c, 0); }
void h_citan(x86::Cpu& c) { x86::fst(c, 0) = std::tan(x86::fst(c, 0)); x86::ret_from(c, 0); }
void h_cisqrt(x86::Cpu& c) { x86::fst(c, 0) = std::sqrt(x86::fst(c, 0)); x86::ret_from(c, 0); }
void h_ciatan2(x86::Cpu& c) { x86::fst(c, 1) = std::atan2(x86::fst(c, 1), x86::fst(c, 0)); x86::fpop(c); x86::ret_from(c, 0); }
void h_cifmod(x86::Cpu& c) { x86::fst(c, 1) = std::fmod(x86::fst(c, 1), x86::fst(c, 0)); x86::fpop(c); x86::ret_from(c, 0); }
void h_cipow(x86::Cpu& c) { x86::fst(c, 1) = std::pow(x86::fst(c, 1), x86::fst(c, 0)); x86::fpop(c); x86::ret_from(c, 0); }

// ------------------------------------------------------------ patches (SRW instruction_replacements.sci)

// mov eax, [4AE91C] / test / jz: the original reads through a NULL pointer
void p_null_check(x86::Cpu& c) {
    c.r[x86::EAX] = x86::rd32(0x4AE91C);
    c.eip = c.r[x86::EAX] ? 0x412396 : 0x4124B7;
}
// call timeSetEvent -> the sound engine timer
void p_start_timer(x86::Cpu& c) {
    c.r[x86::EAX] = SoundEngine_StartTimer();
    c.eip = 0x46437E;
}
// call timeKillEvent
void p_stop_timer(x86::Cpu& c) {
    SoundEngine_StopTimer(x86::rd32(c.r[x86::ESP]));
    c.r[x86::ESP] += 4;
    c.eip = 0x46449A;
}
// flush the save to disk, then mov ecx, [esp+10Ch]
void p_sync_after_save(x86::Cpu& c) {
    sync_c();
    c.r[x86::ECX] = x86::rd32(c.r[x86::ESP] + 0x10C);
    c.eip = 0x4327D5;
}
// dead code: ret
void p_ret(x86::Cpu& c) { c.eip = x86::pop32(c); }

// Start and end of a battle (the cheats need to know): the original `push eax` /
// `push ecx` is done here, then the game goes on after it.
std::atomic<bool> g_in_battle{false};
void p_battle_start(x86::Cpu& c) {
    x86::push32(c, c.r[x86::EAX]);
    g_in_battle = true;
    c.eip = 0x43B955;
}
void p_battle_end(x86::Cpu& c) {
    x86::push32(c, c.r[x86::ECX]);
    g_in_battle = false;
    c.eip = 0x40E289;
}

// ------------------------------------------------------------ loading

std::string read_file(const std::string& path) {
    std::ifstream f(std::filesystem::u8path(path), std::ios::binary);
    if (!f) return {};
    return std::string((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
}

void* map_fixed(uint32_t addr, uint32_t size) {
#if defined(_WIN32)
    return VirtualAlloc((void*)(uintptr_t)addr, size, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
#else
    int flags = MAP_PRIVATE | MAP_ANONYMOUS;
#ifdef MAP_FIXED_NOREPLACE
    flags |= MAP_FIXED_NOREPLACE;
#endif
    void* p = mmap((void*)(uintptr_t)addr, size, PROT_READ | PROT_WRITE, flags, -1, 0);
    if (p == MAP_FAILED) return nullptr;
    if (p != (void*)(uintptr_t)addr) { munmap(p, size); return nullptr; }
    return p;
#endif
}

template <class T> T get(const std::string& s, size_t o) { T v{}; if (o + sizeof(T) <= s.size()) std::memcpy(&v, s.data() + o, sizeof(T)); return v; }

// Save states: the main thread's safe places (its message calls) and the sound
// thread's (waiting on the sound pipe) go through savestate first.
x86::HookFn g_orig_peek = nullptr, g_orig_get = nullptr, g_orig_wait = nullptr, g_orig_read = nullptr;

void w_peek(x86::Cpu& c) { if (!savestate::gate_main(c)) g_orig_peek(c); }
void w_get(x86::Cpu& c) { if (!savestate::gate_main(c)) g_orig_get(c); }
void w_wait(x86::Cpu& c) { if (!savestate::gate_main(c)) g_orig_wait(c); }
void w_read(x86::Cpu& c) {
    const uint32_t h = x86::arg(c, 0);
    if (h >= 0x10000 && h < 0xFFFFFFF0u && x86::rd32(h) == HT_PIPE && savestate::gate_reader(c, x86::ptr(h))) return;
    g_orig_read(c);
}

uint32_t crc32_of(const std::string& d) {
    uint32_t table[256];
    for (uint32_t i = 0; i < 256; i++) {
        uint32_t c = i;
        for (int k = 0; k < 8; k++) c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
        table[i] = c;
    }
    uint32_t crc = 0xFFFFFFFFu;
    for (unsigned char ch : d) crc = table[(crc ^ ch) & 0xFF] ^ (crc >> 8);
    return ~crc;
}

bool load_image(const std::string& exe, std::string& err) {
    if (exe.size() < 0x400 || exe[0] != 'M' || exe[1] != 'Z') { err = "septerra.exe is not a Windows program"; return false; }
    uint32_t pe = get<uint32_t>(exe, 0x3C);
    if (get<uint32_t>(exe, pe) != 0x4550) { err = "septerra.exe is not a Windows program"; return false; }
    uint16_t nsec = get<uint16_t>(exe, pe + 6);
    uint16_t optsz = get<uint16_t>(exe, pe + 20);
    uint32_t opt = pe + 24;
    uint32_t entry = get<uint32_t>(exe, opt + 16);
    uint32_t base = get<uint32_t>(exe, opt + 28);
    uint32_t imgsize = get<uint32_t>(exe, opt + 56);
    uint32_t hdrsize = get<uint32_t>(exe, opt + 60);
    if (base != kImageBase || entry != 0x6B3B1 || imgsize != 0xF6000) {
        err = "this septerra.exe is not version 1.04 (the GOG.com release is)";
        return false;
    }
    uint8_t* img = static_cast<uint8_t*>(map_fixed(kImageBase, imgsize));
    if (!img) { err = "could not reserve the game's memory at 0x400000"; return false; }
    savestate::set_image(kImageBase, imgsize);
    savestate::set_exe_crc(crc32_of(exe));
    std::memset(img, 0, imgsize);
    std::memcpy(img, exe.data(), std::min<size_t>(hdrsize, exe.size()));
    uint32_t sec = opt + optsz;
    for (int i = 0; i < nsec; i++, sec += 40) {
        uint32_t va = get<uint32_t>(exe, sec + 12);
        uint32_t rawsz = get<uint32_t>(exe, sec + 16);
        uint32_t rawptr = get<uint32_t>(exe, sec + 20);
        uint32_t vsz = get<uint32_t>(exe, sec + 8);
        uint32_t n = std::min(rawsz, vsz ? vsz : rawsz);
        if (rawptr + n > exe.size() || va + n > imgsize) { err = "septerra.exe is damaged"; return false; }
        std::memcpy(img + va, exe.data() + rawptr, n);
    }
    // Imports
    uint32_t imp = get<uint32_t>(exe, opt + 104);
    for (uint32_t d = kImageBase + imp;; d += 20) {
        uint32_t ilt = x86::rd32(d), name = x86::rd32(d + 12), iat = x86::rd32(d + 16);
        if (!name && !iat) break;
        std::string dll = reinterpret_cast<const char*>(x86::ptr(kImageBase + name));
        uint32_t lookup = kImageBase + (ilt ? ilt : iat);
        for (uint32_t k = 0;; k++) {
            uint32_t e = x86::rd32(lookup + 4 * k);
            if (!e) break;
            std::string fn;
            if (e & 0x80000000u) {
                if ((dll == "DSOUND.dll" || dll == "DSOUND.DLL") && (e & 0xFFFF) == 1) fn = "DirectSoundCreate";
                else fn = dll + "#" + std::to_string(e & 0xFFFF);
            } else {
                fn = reinterpret_cast<const char*>(x86::ptr(kImageBase + e + 2));
            }
            uint32_t t = thunk_for(fn + "_asm2c");
            if (!t) {
                static std::vector<std::string> names;
                names.push_back(dll + "!" + fn);
                t = x86::make_thunk(missing_import, names.back().c_str());
            }
            x86::wr32(kImageBase + iat + 4 * k, t);
        }
    }
    return true;
}

void install_hooks() {
    for (auto& e : kExternal) {
        auto f = g_fns.find(e.name);
        if (f == g_fns.end()) { std::fprintf(stderr, "maya: no host function for %s\n", e.name); continue; }
        x86::add_hook(e.addr, f->second, e.name);
    }
    x86::add_hook(0x412391, p_null_check, "patch: NULL pointer");
    x86::add_hook(0x46436B, p_start_timer, "patch: sound timer start");
    x86::add_hook(0x464494, p_stop_timer, "patch: sound timer stop");
    x86::add_hook(0x4327CE, p_sync_after_save, "patch: sync after save");
    x86::add_hook(0x4105FD, p_ret, "patch: ret");
    x86::add_hook(0x43B954, p_battle_start, "maya: battle start");
    x86::add_hook(0x40E288, p_battle_end, "maya: battle end");
}

uint32_t make_vtable(const char* name) {
    for (auto& v : g_vtables) {
        if (std::strcmp(v.name, name) != 0) continue;
        uint32_t* t = static_cast<uint32_t*>(x86_malloc(4 * v.count));
        for (int i = 0; i < v.count; i++) {
            uint32_t a = thunk_for(v.entries[i]);
            if (!a) std::fprintf(stderr, "maya: vtable %s: no %s\n", name, v.entries[i]);
            t[i] = a;
        }
        return x86::gaddr(t);
    }
    return 0;
}

void register_functions() {
    for (auto& t : g_generated_thunks) g_fns[t.name] = t.fn;
    g_fns["_alloca_probe_asm2c"] = h_alloca_probe;
    g_fns["_aulldiv_asm2c"] = h_aulldiv;
    g_fns["_alldiv_asm2c"] = h_alldiv;
    g_fns["_time64_asm2c"] = h_time64;
    g_fns["_check_security_cookie_asm2c"] = h_security_cookie;
    g_fns["_ftol2_sse_asm2c"] = h_ftol32;
    g_fns["_ftol2_asm2c"] = h_ftol64;
    g_fns["_ftol_asm2c"] = h_ftol64;
    g_fns["_CIcos_asm2c"] = h_cicos;
    g_fns["_CIsin_asm2c"] = h_cisin;
    g_fns["_CItan_asm2c"] = h_citan;
    g_fns["_CIsqrt_asm2c"] = h_cisqrt;
    g_fns["_CIatan2_asm2c"] = h_ciatan2;
    g_fns["_CIfmod_asm2c"] = h_cifmod;
    g_fns["_CIpow_asm2c"] = h_cipow;
    g_orig_peek = g_fns["PeekMessageA_asm2c"];
    g_orig_get = g_fns["GetMessageA_asm2c"];
    g_orig_wait = g_fns["WaitMessage_asm2c"];
    g_orig_read = g_fns["ReadFile_asm2c"];
    g_fns["PeekMessageA_asm2c"] = w_peek;
    g_fns["GetMessageA_asm2c"] = w_get;
    g_fns["WaitMessage_asm2c"] = w_wait;
    g_fns["ReadFile_asm2c"] = w_read;
}

x86::Cpu* g_game_cpu = nullptr;

void game_thread_main() {
    x86::Cpu& c = x86::this_cpu();
    g_game_cpu = &c;
    savestate::set_main_cpu(&c);
    int code = 0;
    try {
        char* cmd = static_cast<char*>(x86_malloc(64));
        std::strcpy(cmd, g_cmdline_storage.c_str());
        uint32_t a[4] = {1, 0, x86::gaddr(cmd), 5};  // hInstance, hPrevInstance, lpCmdLine, SW_SHOW
        code = (int)x86::call(c, kWinMain, 4, a);
    } catch (const GameExit& e) {
        code = e.code;
    }
    g_exit_code = code;
    g_running = false;
}

}  // namespace

// ------------------------------------------------------------ calls from the host code into the game

extern "C" const char* CCALL GetRecordName_asm(uint32_t key) {
    uint32_t a[1] = {key};
    return reinterpret_cast<const char*>(x86::ptr(x86::call(x86::this_cpu(), kGetRecordName, 1, a)));
}

extern "C" uint32_t CCALL MessageProc_asm(const char* text, uint32_t type, uint32_t code,
                                          uint32_t (*proc)(const char*, uint32_t, uint32_t)) {
    uint32_t a[4] = {x86::gaddr(text), type, code, x86::gaddr((const void*)proc)};
    return x86::call(x86::this_cpu(), x86::gaddr((const void*)proc), 4, a);
}

extern "C" void CCALL run_thread_asm(void* arglist, void (*start)(void*)) {
    x86::Cpu& c = x86::this_cpu();
    savestate::register_thread(&c);
    try {
        uint32_t a[1] = {x86::gaddr(arglist)};
        x86::call(c, x86::gaddr((const void*)start), 1, a);
    } catch (const GameExit&) {
    }
    savestate::unregister_thread(&c);
    x86::release_this_cpu();
}

void maya_exit(int code) { host::game_exit(code); }

namespace host {
[[noreturn]] void game_exit_throw(int code) { throw GameExit{code}; }
}

namespace runtime {

std::string check_game_dir(const std::string& dir) {
    std::string exe = read_file(dir + "septerra.exe");
    if (exe.empty()) exe = read_file(dir + "Septerra.exe");
    if (exe.empty()) exe = read_file(dir + "SEPTERRA.EXE");
    if (exe.empty()) return "septerra.exe was not found in this folder";
    if (exe.size() != kExeSize) return "this septerra.exe is not version 1.04 (the GOG.com release is)";
    for (const char* f : {"septerra.idx", "level.db", "anim.db", "sound.db", "text.db"}) {
        std::ifstream t(std::filesystem::u8path(dir + f), std::ios::binary);
        if (!t) {
            std::string up = f;
            for (auto& ch : up) ch = (char)std::toupper((unsigned char)ch);
            std::ifstream t2(std::filesystem::u8path(dir + up), std::ios::binary);
            if (!t2) return std::string("the game file ") + f + " is missing";
        }
    }
    return {};
}

bool start(const Options& opt, std::string& error) {
    if (g_running) { error = "the game is already running"; return false; }
    if (g_loaded) { error = "the game can only be started once per session; restart Maya"; return false; }
    g_opt = opt;
    {
        std::error_code ec;
        std::filesystem::current_path(std::filesystem::u8path(opt.game_dir), ec);
        if (ec) { error = "could not open the game folder: " + ec.message(); return false; }
    }
    host::set_dirs(opt.game_dir, opt.save_dir);
    {
        // SR-Septerra's settings (septerra-sr.cfg in the game folder, if the user has one), then Maya's
        char arg0[] = "maya";
        char* argv[] = {arg0, nullptr};
        ReadConfiguration(1, argv);
        Option_MoviesPlay = opt.movies;
        Intro_Play = opt.intro ? 1 : 0;
        Option_SoundsPlay = opt.sounds;
        Option_PointSoundsPlay = opt.point_sounds;
        Option_DefaultMovement = opt.run_default ? 1 : 0;
        Audio_SampleRate = 44100;
    }
    {
        // the game's text in another language (dev: MAYA_TEXT_FILE)
        const char* tf = std::getenv("MAYA_TEXT_FILE");
        const int n = gametext::load(tf ? tf : opt.text_file);
        if (n) std::fprintf(stderr, "maya: game text: %d translated strings\n", n);
    }
    std::string exe = read_file(opt.game_dir + "septerra.exe");
    if (exe.empty()) exe = read_file(opt.game_dir + "Septerra.exe");
    if (exe.empty()) exe = read_file(opt.game_dir + "SEPTERRA.EXE");
    if (exe.empty()) { error = "septerra.exe was not found"; return false; }

    // The image goes first, at its fixed address; the guest heap takes what is left below 2 GB
    x86::low_alloc = [](uint32_t n) { return x86_malloc(n); };
    x86::low_free = [](void* p) { x86_free(p); };
    {
        // reserve the image address before the allocator claims the low memory
        void* probe = map_fixed(kImageBase, 0xF6000);
        if (!probe) { error = "could not reserve the game's memory at 0x400000"; return false; }
#if defined(_WIN32)
        VirtualFree(probe, 0, MEM_RELEASE);
#else
        munmap(probe, 0xF6000);
#endif
    }
    if (!g_loaded) {
        if (0 != x86_init_malloc()) { error = "could not set up the game's memory"; return false; }
    }
    x86::init(kImageBase, kImageBase + 0xF6000);
    register_functions();
    if (!load_image(exe, error)) return false;
    install_hooks();
    ddraw_set_vtables(make_vtable("IDirectDrawVtbl_asm2c"), make_vtable("IDirectDrawSurfaceVtbl_asm2c"));
    dsound_set_vtables(make_vtable("IDirectSoundVtbl_asm2c"), make_vtable("IDirectSoundBufferVtbl_asm2c"));

    // Security cookie, as the C library start-up would set it
    {
        uint32_t ck = x86::rd32(kSecurityCookie);
        ck ^= (uint32_t)std::chrono::steady_clock::now().time_since_epoch().count();
        x86::wr32(kSecurityCookie, ck);
    }
    // Options through the program's command line (as SR-Septerra does)
    g_cmdline_storage.clear();
    if (!opt.movies) g_cmdline_storage += " /m";
    if (opt.run_default) g_cmdline_storage += " /r";
    if (!opt.point_sounds) g_cmdline_storage += " /p";
    if (!opt.sounds) g_cmdline_storage += " /q";
    Patch_PreselectCharacters = opt.preselect ? 1 : 0;

    g_loaded = true;
    g_running = true;
    g_game_thread = std::thread(game_thread_main);
    g_game_thread.detach();
    return true;
}

bool running() { return g_running; }
bool in_battle() { return g_in_battle; }
void set_in_battle(bool on) { g_in_battle = on; }

std::string debug_status() {
    x86::Cpu* c = g_game_cpu;
    if (!c) return "not started";
    char buf[160];
    std::snprintf(buf, sizeof buf, "eip=%08X esp=%08X icount=%llu depth=%d", c->eip, c->r[x86::ESP],
                  (unsigned long long)c->icount, c->run_depth);
    return buf;
}
int exit_code() { return g_exit_code; }
bool loaded() { return g_loaded; }

}  // namespace runtime
