// Maya - unit tests of the x86 interpreter: small hand-assembled functions run
// through x86::call and checked against the results a real x86 gives.
#include "x86/cpu.h"
#include <cmath>
#include <cstdio>
#include <cstring>
#include <initializer_list>
#include <vector>
#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <sys/mman.h>
#endif

namespace {

uint8_t* g_arena = nullptr;
uint32_t g_used = 0;
constexpr uint32_t kArenaAt = 0x30000000u, kArenaSize = 8u << 20;

void* arena_alloc(uint32_t size) {
    size = (size + 15) & ~15u;
    if (g_used + size > kArenaSize) return nullptr;
    void* p = g_arena + g_used;
    g_used += size;
    return p;
}
void arena_free(void*) {}

bool map_arena() {
#if defined(_WIN32)
    g_arena = static_cast<uint8_t*>(VirtualAlloc((void*)(uintptr_t)kArenaAt, kArenaSize, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE));
#else
    void* p = mmap((void*)(uintptr_t)kArenaAt, kArenaSize, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED, -1, 0);
    g_arena = p == MAP_FAILED ? nullptr : static_cast<uint8_t*>(p);
#endif
    return g_arena != nullptr;
}

int g_fail = 0, g_run = 0;

uint32_t code(std::initializer_list<uint8_t> bytes) {
    uint8_t* p = static_cast<uint8_t*>(arena_alloc(uint32_t(bytes.size())));
    std::memcpy(p, bytes.begin(), bytes.size());
    return x86::gaddr(p);
}

void check(const char* name, uint32_t got, uint32_t want) {
    g_run++;
    if (got != want) {
        g_fail++;
        std::printf("FAIL %s: got 0x%08X, want 0x%08X\n", name, got, want);
    }
}

uint32_t run(uint32_t fn, std::initializer_list<uint32_t> args) {
    std::vector<uint32_t> a(args);
    return x86::call(x86::this_cpu(), fn, int(a.size()), a.data());
}

}  // namespace

int main() {
    if (!map_arena()) {
        std::printf("cannot map the test arena at 0x%08X\n", kArenaAt);
        return 1;
    }
    x86::low_alloc = arena_alloc;
    x86::low_free = arena_free;
    x86::init(kArenaAt, kArenaAt + 0x1000);

    // mov eax,[esp+4]; add eax,[esp+8]; ret
    const uint32_t add = code({0x8B, 0x44, 0x24, 0x04, 0x03, 0x44, 0x24, 0x08, 0xC3});
    check("add", run(add, {40, 2}), 42);
    check("add wraps", run(add, {0xFFFFFFFFu, 2}), 1);

    // mov eax,[esp+4]; imul eax,[esp+8]; ret
    const uint32_t mul = code({0x8B, 0x44, 0x24, 0x04, 0x0F, 0xAF, 0x44, 0x24, 0x08, 0xC3});
    check("imul", run(mul, {uint32_t(-7), 6}), uint32_t(-42));

    // mov eax,[esp+4]; cdq; idiv dword [esp+8]; ret   (quotient)
    const uint32_t div = code({0x8B, 0x44, 0x24, 0x04, 0x99, 0xF7, 0x7C, 0x24, 0x08, 0xC3});
    check("idiv", run(div, {uint32_t(-100), 7}), uint32_t(-14));
    // ... mov eax,edx  (remainder)
    const uint32_t rem = code({0x8B, 0x44, 0x24, 0x04, 0x99, 0xF7, 0x7C, 0x24, 0x08, 0x89, 0xD0, 0xC3});
    check("idiv remainder", run(rem, {uint32_t(-100), 7}), uint32_t(-2));

    // sum 1..n: xor eax,eax; mov ecx,[esp+4]; l: add eax,ecx; loop l; ret
    const uint32_t sum = code({0x31, 0xC0, 0x8B, 0x4C, 0x24, 0x04, 0x01, 0xC8, 0xE2, 0xFC, 0xC3});
    check("loop", run(sum, {100}), 5050);

    // unsigned compare: mov eax,[esp+4]; cmp eax,[esp+8]; setb al; movzx eax,al; ret
    const uint32_t below = code({0x8B, 0x44, 0x24, 0x04, 0x3B, 0x44, 0x24, 0x08, 0x0F, 0x92, 0xC0, 0x0F, 0xB6, 0xC0, 0xC3});
    check("setb true", run(below, {1, 0x80000000u}), 1);
    check("setb false", run(below, {0x80000000u, 1}), 0);
    // signed: setl
    const uint32_t less = code({0x8B, 0x44, 0x24, 0x04, 0x3B, 0x44, 0x24, 0x08, 0x0F, 0x9C, 0xC0, 0x0F, 0xB6, 0xC0, 0xC3});
    check("setl true", run(less, {0x80000000u, 1}), 1);
    check("setl false", run(less, {1, 0x80000000u}), 0);

    // shifts: mov eax,[esp+4]; mov ecx,[esp+8]; sar eax,cl; ret
    const uint32_t sar = code({0x8B, 0x44, 0x24, 0x04, 0x8B, 0x4C, 0x24, 0x08, 0xD3, 0xF8, 0xC3});
    check("sar", run(sar, {0x80000000u, 4}), 0xF8000000u);

    // string move: push esi; push edi; mov edi,[esp+12]; mov esi,[esp+16]; mov ecx,[esp+20];
    //              rep movsb; mov eax,edi; pop edi; pop esi; ret
    const uint32_t movs = code({0x56, 0x57, 0x8B, 0x7C, 0x24, 0x0C, 0x8B, 0x74, 0x24, 0x10, 0x8B, 0x4C, 0x24, 0x14, 0xF3,
                                0xA4, 0x89, 0xF8, 0x5F, 0x5E, 0xC3});
    char* src = static_cast<char*>(arena_alloc(16));
    char* dst = static_cast<char*>(arena_alloc(16));
    std::strcpy(src, "Septerra");
    const uint32_t end = run(movs, {x86::gaddr(dst), x86::gaddr(src), 9});
    check("rep movsb end", end, x86::gaddr(dst) + 9);
    check("rep movsb data", std::strcmp(dst, "Septerra") == 0, 1);

    // FPU: fild dword [esp+4]; fild dword [esp+8]; fdivp st1,st0; fistp dword [esp+4]; mov eax,[esp+4]; ret
    // (round to nearest: 22/7 = 3.14 -> 3)
    const uint32_t fdiv = code({0xDB, 0x44, 0x24, 0x04, 0xDB, 0x44, 0x24, 0x08, 0xDE, 0xF9, 0xDB, 0x5C, 0x24, 0x04, 0x8B, 0x44,
                                0x24, 0x04, 0xC3});
    check("fdiv + fistp", run(fdiv, {22, 7}), 3);
    check("fistp rounds to nearest", run(fdiv, {7, 2}), 4);  // 3.5 -> 4 (to even)

    // A call inside the guest: call +5 (to add); ret   via a small wrapper
    // push [esp+8]; push [esp+8]; call add; add esp,8; ret
    const uint32_t wrap_at = x86::gaddr(arena_alloc(32));
    {
        uint8_t* p = x86::ptr(wrap_at);
        const uint8_t pre[] = {0xFF, 0x74, 0x24, 0x08, 0xFF, 0x74, 0x24, 0x08, 0xE8};
        std::memcpy(p, pre, sizeof(pre));
        const int32_t rel = int32_t(add - (wrap_at + sizeof(pre) + 4));
        std::memcpy(p + sizeof(pre), &rel, 4);
        const uint8_t post[] = {0x83, 0xC4, 0x08, 0xC3};
        std::memcpy(p + sizeof(pre) + 4, post, sizeof(post));
    }
    check("nested call", run(wrap_at, {1000, 337}), 1337);

    std::printf("%d of %d checks passed\n", g_run - g_fail, g_run);
    return g_fail ? 1 : 0;
}
