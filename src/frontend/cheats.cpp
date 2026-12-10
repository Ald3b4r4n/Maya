// Maya - cheats
#include "frontend/cheats.h"
#include "runtime/host_frontend.h"
#include "runtime/runtime.h"
#include "x86/cpu.h"
#include <algorithm>
#include <atomic>
#include <cstring>
#include <mutex>
#include <unordered_map>

namespace maya::cheats {

namespace {

// Variables of septerra.exe 1.04 (the first four from SR-Septerra, MIT)
constexpr uint32_t kShowEnemyStatus = 0x4AF27C;
constexpr uint32_t kShowEnemyLOS = 0x4AF180;
constexpr uint32_t kHideText = 0x4B0930;
constexpr uint32_t kShowFPS = 0x4AE868;
constexpr uint32_t kBattleParty = 0x4DE628;  // the three party members in battle
constexpr uint32_t kCharacters = 0x4DE688;   // the nine characters, 0x1C8 bytes each
constexpr int kCharSize = 0x1C8, kCharCount = 9;
constexpr uint32_t kCoreCharge = 0x136;      // word: 3333 = level 1, 6666 = level 2, 10000 = full
constexpr uint32_t kHitPoints = 0x12E;       // dword
constexpr uint32_t kMaxHitPoints = 0xA2;     // word
constexpr uint32_t kItemTable = 0x4AE9BC;    // 16 bytes an item: definition, kind (+5), count (+6)
constexpr uint32_t kItemCount = 0x4AE9C0;
constexpr uint32_t kScriptGlobals = 0x4AEF60;  // +4: {name, name length, value, mask} x +8
constexpr uint32_t kResources = 0x4AEFF0;      // {data, id, uses} x [0x4AEFF4]
constexpr uint32_t kResourceCount = 0x4AEFF4;
constexpr uint32_t kItemText = 0x0500003C;     // the items' names and descriptions

std::atomic<uint32_t> g_flags{0};
enum : uint32_t { F_STATUS = 1, F_SIGHT = 2, F_HIDE = 4, F_FPS = 8, F_CORE = 16, F_HP = 32, F_MONEY = 64, F_ITEMS = 128 };

std::atomic<int> g_money{-1};
std::atomic<int> g_set_money{-1};
int g_money_floor = -1;          // infinite money: it never goes below this
uint32_t g_cash_var = 0;         // PlayerCash's entry

std::mutex g_mtx;
std::vector<Item> g_items;       // the list, remade by the game thread
std::vector<std::pair<int, int>> g_adds;
std::unordered_map<int, int> g_kept;  // consumables never run out: the counts to keep
int g_list_age = 0;

bool guest_ok(uint32_t p) { return p >= 0x10000 && p < 0x7FFF0000u; }

int kind_of(int k) {
    switch (k) {
        case 3: return K_CONSUMABLE;
        case 5: return K_ACCESSORY;
        case 6: return K_ARMOR;
        case 7: return K_FOOTWEAR;
        case 8: return K_ENGINE;
        case 21: return K_BLADE;
        case 22: return K_KNIVES;
        case 23: return K_WRENCH;
        default: return (k >= 9 && k <= 20) ? K_GUN : -1;  // 4: the story's items, 24: Fate Cards
    }
}

// The game's text: a = 1 .. z = 26, A = 0x1F .., 0 = 0x41 .., 0xFF a space, 0xFE the
// end of a name (its description follows)
std::string decode(uint32_t p, uint32_t n, std::string* about) {
    std::string out, *to = &out;
    for (uint32_t i = 0; i < n; i++) {
        const uint8_t c = x86::rd8(p + i);
        if (c == 0) break;
        if (c >= 1 && c <= 26) *to += char('a' + c - 1);
        else if (c >= 0x1F && c <= 0x38) *to += char('A' + c - 0x1F);
        else if (c >= 0x41 && c <= 0x4A) *to += char('0' + c - 0x41);
        else if (c == 0xFF) *to += ' ';
        else if (c == 0xFE) { if (!about) break; to = about; }
        else {
            static const struct { uint8_t c; char ch; } punct[] = {{0x3C, ','}, {0x3D, ':'}, {0x3E, '\''}, {0x3F, '!'}, {0x40, '-'},
                                                                   {0x4D, '.'}, {0x4E, '?'}, {0x4F, '"'}};
            for (auto& q : punct)
                if (q.c == c) { *to += q.ch; break; }
        }
    }
    while (!out.empty() && out.back() == ' ') out.pop_back();
    return out;
}

uint32_t item_text_table() {
    const uint32_t res = x86::rd32(kResources), n = x86::rd32(kResourceCount);
    if (!guest_ok(res) || n > 0x10000) return 0;
    for (uint32_t i = 0; i < n; i++) {
        const uint32_t data = x86::rd32(res + 12 * i);
        if (!data) break;
        if (x86::rd32(res + 12 * i + 4) == kItemText && guest_ok(data) && x86::rd32(data) == 0x30305854) return data;  // "TX00"
    }
    return 0;
}

uint32_t cash_var() {
    const uint32_t g = x86::rd32(kScriptGlobals);
    if (!guest_ok(g)) return 0;
    const uint32_t arr = x86::rd32(g + 4), n = x86::rd32(g + 8);
    if (!guest_ok(arr) || n > 0x10000) return 0;
    auto is_cash = [&](uint32_t e) {
        const uint32_t name = x86::rd32(e), len = x86::rd32(e + 4);
        return (len == 10 || len == 11) && guest_ok(name) && std::memcmp(x86::ptr(name), "PlayerCash", len) == 0;  // 11: with its 0
    };
    if (g_cash_var >= arr && g_cash_var < arr + 16 * n && is_cash(g_cash_var)) return g_cash_var;
    g_cash_var = 0;
    for (uint32_t i = 0; i < n; i++)
        if (is_cash(arr + 16 * i)) return g_cash_var = arr + 16 * i;
    return 0;
}

void make_list(uint32_t table, uint32_t n) {
    std::unordered_map<uint32_t, std::pair<uint32_t, uint32_t>> text;
    if (const uint32_t t = item_text_table()) {
        const uint32_t tn = x86::rd32(t + 4);
        for (uint32_t i = 0; i < tn && i < 0x4000; i++) {
            const uint32_t e = t + 12 + 12 * i;
            text[x86::rd32(e)] = {x86::rd32(e + 4), x86::rd32(e + 8)};
        }
    }
    std::vector<Item> list;
    for (uint32_t i = 0; i < n; i++) {
        const uint32_t e = table + 16 * i, def = x86::rd32(e);
        const int kind = kind_of(x86::rd8(e + 5));
        if (kind < 0 || !guest_ok(def)) continue;
        auto it = text.find(x86::rd32(def));
        if (it == text.end() || !guest_ok(it->second.first)) continue;
        Item item{int(i), kind, x86::rd8(e + 6), "", ""};
        item.name = decode(it->second.first, std::min<uint32_t>(it->second.second, 512), nullptr);
        auto ab = text.find(x86::rd32(def + 4));  // "name" 0xFE "what it does"
        if (ab != text.end() && guest_ok(ab->second.first)) {
            std::string about;
            decode(ab->second.first, std::min<uint32_t>(ab->second.second, 1024), &about);
            item.about = about;
        }
        if (item.name.empty() || item.name == "XXX") continue;
        list.push_back(std::move(item));
    }
    std::lock_guard<std::mutex> lk(g_mtx);
    g_items.swap(list);
}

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
    if (f & F_HP) {
        auto heal = [](uint32_t ch) {
            const int hp = int32_t(x86::rd32(ch + kHitPoints)), max = int16_t(x86::rd16(ch + kMaxHitPoints));
            if (hp > 0 && max > 0 && hp < max) x86::wr32(ch + kHitPoints, uint32_t(max));  // the fallen stay down
        };
        for (int i = 0; i < kCharCount; i++) heal(kCharacters + kCharSize * i);
        if (runtime::in_battle())
            for (int i = 0; i < 3; i++) {
                const uint32_t ch = x86::rd32(kBattleParty + 4 * i);
                if (guest_ok(ch)) heal(ch);
            }
    }

    // Money
    if (const uint32_t cash = cash_var()) {
        int v = int(x86::rd32(cash + 8));
        const int want = g_set_money.exchange(-1);
        if (want >= 0) {
            v = std::min(want, kMaxMoney);
            x86::wr32(cash + 8, uint32_t(v));
            if (g_money_floor >= 0) g_money_floor = v;
        }
        if (f & F_MONEY) {
            if (g_money_floor < 0 || v > g_money_floor) g_money_floor = v;
            else if (v < g_money_floor) x86::wr32(cash + 8, uint32_t(v = g_money_floor));
        } else {
            g_money_floor = -1;
        }
        g_money = v;
    } else {
        g_money = -1;
    }

    // Items
    const uint32_t table = x86::rd32(kItemTable), n = std::min<uint32_t>(x86::rd32(kItemCount), 0x200);
    if (!guest_ok(table) || !n) {
        std::lock_guard<std::mutex> lk(g_mtx);
        g_items.clear();
        g_adds.clear();
        g_kept.clear();
        return;
    }
    std::vector<std::pair<int, int>> adds;
    {
        std::lock_guard<std::mutex> lk(g_mtx);
        adds.swap(g_adds);
    }
    bool changed = !adds.empty();
    for (auto [i, d] : adds) {
        if (i < 0 || uint32_t(i) >= n || kind_of(x86::rd8(table + 16 * i + 5)) < 0) continue;
        const uint32_t e = table + 16 * uint32_t(i);
        const int c = std::clamp(int(x86::rd8(e + 6)) + d, 0, 99);
        x86::wr8(e + 6, uint8_t(c));
        g_kept[i] = c;
    }
    if (f & F_ITEMS) {
        for (uint32_t i = 0; i < n; i++) {
            const uint32_t e = table + 16 * i;
            if (x86::rd8(e + 5) != 3) continue;  // consumables
            const int c = x86::rd8(e + 6);
            auto it = g_kept.find(int(i));
            if (it == g_kept.end() || c > it->second) g_kept[int(i)] = c;
            else if (c < it->second) { x86::wr8(e + 6, uint8_t(it->second)); changed = true; }
        }
    } else {
        g_kept.clear();
    }
    if (changed || ++g_list_age >= 30) {
        g_list_age = 0;
        make_list(table, n);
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
    if (c.cheat_infinite_hp) f |= F_HP;
    if (c.cheat_infinite_money) f |= F_MONEY;
    if (c.cheat_keep_items) f |= F_ITEMS;
    g_flags = f;
}

int count(const Config& c) {
    return int(c.cheat_enemy_status) + int(c.cheat_enemy_sight) + int(c.cheat_hide_text) + int(c.cheat_fps) + int(c.cheat_full_core) +
           int(c.cheat_infinite_hp) + int(c.cheat_infinite_money) + int(c.cheat_keep_items);
}

int money() { return g_money; }
void set_money(int value) { g_set_money = std::clamp(value, 0, kMaxMoney); }

std::vector<Item> items() {
    std::lock_guard<std::mutex> lk(g_mtx);
    return g_items;
}

void add_item(int index, int n) {
    std::lock_guard<std::mutex> lk(g_mtx);
    g_adds.push_back({index, n});
    for (Item& it : g_items)  // shown at once; the game thread makes it so
        if (it.index == index) it.count = std::clamp(it.count + n, 0, 99);
}

}  // namespace maya::cheats
