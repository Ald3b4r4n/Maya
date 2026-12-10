// Maya - cheats
#include "frontend/cheats.h"
#include "runtime/host_frontend.h"
#include "runtime/runtime.h"
#include "x86/cpu.h"
#include <atomic>

namespace maya::cheats {

namespace {

// Variables of septerra.exe 1.04 (from SR-Septerra, MIT)
constexpr uint32_t kShowEnemyStatus = 0x4AF27C;
constexpr uint32_t kShowEnemyLOS = 0x4AF180;
constexpr uint32_t kHideText = 0x4B0930;
constexpr uint32_t kShowFPS = 0x4AE868;
constexpr uint32_t kBattleParty = 0x4DE628;  // the three party members in battle
constexpr uint32_t kCoreCharge = 0x136;      // word: 3333 = level 1, 6666 = level 2, 10000 = full

std::atomic<uint32_t> g_flags{0};
enum : uint32_t { F_STATUS = 1, F_SIGHT = 2, F_HIDE = 4, F_FPS = 8, F_CORE = 16 };

bool guest_ok(uint32_t p) { return p >= 0x10000 && p < 0x7FFF0000u; }

void on_frame() {
    const uint32_t f = g_flags.load(std::memory_order_relaxed);
    x86::wr32(kShowEnemyStatus, (f & F_STATUS) ? 1 : 0);
    x86::wr32(kShowEnemyLOS, (f & F_SIGHT) ? 1 : 0);
    x86::wr32(kHideText, (f & F_HIDE) ? 1 : 0);
    x86::wr32(kShowFPS, (f & F_FPS) ? 1 : 0);
    if ((f & F_CORE) && runtime::in_battle()) {
        for (int i = 0; i < 3; i++) {
            const uint32_t ch = x86::rd32(kBattleParty + 4 * i);
            if (guest_ok(ch)) x86::wr16(ch + kCoreCharge, 10000);
        }
    }
}

}  // namespace

void install() { host::set_frame_hook(on_frame); }

void apply(const Config& c) {
    uint32_t f = 0;
    if (c.cheat_enemy_status) f |= F_STATUS;
    if (c.cheat_enemy_sight) f |= F_SIGHT;
    if (c.cheat_hide_text) f |= F_HIDE;
    if (c.cheat_fps) f |= F_FPS;
    if (c.cheat_full_core) f |= F_CORE;
    g_flags = f;
}

int count(const Config& c) {
    return int(c.cheat_enemy_status) + int(c.cheat_enemy_sight) + int(c.cheat_hide_text) + int(c.cheat_fps) + int(c.cheat_full_core);
}

}  // namespace maya::cheats
