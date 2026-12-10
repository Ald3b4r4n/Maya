// Maya - user settings
#include "frontend/config.h"
#include "frontend/path_util.h"
#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <map>
#include <sstream>

namespace maya {

namespace {

std::string trim(const std::string& s) {
    size_t a = s.find_first_not_of(" \t\r\n"), b = s.find_last_not_of(" \t\r\n");
    return a == std::string::npos ? std::string() : s.substr(a, b - a + 1);
}

struct Field {
    const char* key;
    enum Kind { BOOL, INT, STR } kind;
    size_t offset;
    int lo, hi;
};

#define F_BOOL(k, m) {k, Field::BOOL, offsetof(Config, m), 0, 1}
#define F_INT(k, m, lo, hi) {k, Field::INT, offsetof(Config, m), lo, hi}
#define F_STR(k, m) {k, Field::STR, offsetof(Config, m), 0, 0}

const Field kFields[] = {
    F_STR("game_dir", game_dir),
    F_BOOL("sounds", sounds),
    F_BOOL("point_sounds", point_sounds),
    F_BOOL("run_default", run_default),
    F_INT("language", language, 0, 2),
    F_INT("game_language", game_language, 0, 2),
    F_BOOL("movies", movies),
    F_BOOL("intro", intro),
    F_BOOL("fullscreen", fullscreen),
    F_INT("window_scale", window_scale, 1, 4),
    F_BOOL("vsync", vsync),
    F_INT("filter", filter, 0, FILTER_COUNT - 1),
    F_INT("fsr_sharpness", fsr_sharpness, 0, 100),
    F_INT("crt_mask", crt_mask, 0, 100),
    F_INT("aspect", aspect, 0, ASPECT_COUNT - 1),
    F_BOOL("show_fps", show_fps),
    F_INT("volume", volume, 0, 100),
    F_BOOL("cheat_enemy_status", cheat_enemy_status),
    F_BOOL("cheat_enemy_sight", cheat_enemy_sight),
    F_BOOL("cheat_full_core", cheat_full_core),
    F_BOOL("cheat_hide_text", cheat_hide_text),
    F_BOOL("cheat_fps", cheat_fps),
    F_BOOL("cheat_infinite_hp", cheat_infinite_hp),
    F_BOOL("cheat_infinite_money", cheat_infinite_money),
    F_BOOL("cheat_keep_items", cheat_keep_items),
    F_BOOL("touch_controls", touch_controls),
    F_INT("touch_mode", touch_mode, 0, TOUCH_MODE_COUNT - 1),
    F_INT("touch_size", touch_size, 60, 160),
    F_INT("touch_opacity", touch_opacity, 20, 100),
    F_INT("pointer_speed", pointer_speed, 25, 300),
    F_BOOL("haptics", haptics),
    F_INT("long_press_ms", long_press_ms, 250, 1200),
    F_INT("deadzone", deadzone, 5, 60),
    F_STR("last_played", last_played),
    F_INT("last_seconds", last_seconds, 0, 0x7FFFFFFF),
    F_INT("total_seconds", total_seconds, 0, 0x7FFFFFFF),
};

}  // namespace

void Config::load(const std::string& path) {
    std::ifstream f(u8_to_path(path));
    if (!f) return;
    std::string line;
    while (std::getline(f, line)) {
        line = trim(line);
        if (line.empty() || line[0] == '#' || line[0] == ';' || line[0] == '[') continue;
        size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        const std::string k = trim(line.substr(0, eq)), v = trim(line.substr(eq + 1));
        for (const Field& fd : kFields) {
            if (k != fd.key) continue;
            char* base = reinterpret_cast<char*>(this) + fd.offset;
            switch (fd.kind) {
            case Field::BOOL: *reinterpret_cast<bool*>(base) = v == "1" || v == "true" || v == "yes" || v == "on"; break;
            case Field::INT: *reinterpret_cast<int*>(base) = std::clamp(std::atoi(v.c_str()), fd.lo, fd.hi); break;
            case Field::STR: *reinterpret_cast<std::string*>(base) = v; break;
            }
        }
    }
}

void Config::save(const std::string& path) const {
    std::ostringstream o;
    o << "# Maya settings. Edited by the menu; safe to edit by hand while Maya is closed.\n";
    for (const Field& fd : kFields) {
        const char* base = reinterpret_cast<const char*>(this) + fd.offset;
        o << fd.key << " = ";
        switch (fd.kind) {
        case Field::BOOL: o << (*reinterpret_cast<const bool*>(base) ? 1 : 0); break;
        case Field::INT: o << *reinterpret_cast<const int*>(base); break;
        case Field::STR: o << *reinterpret_cast<const std::string*>(base); break;
        }
        o << "\n";
    }
    std::ofstream f(u8_to_path(path), std::ios::trunc);
    f << o.str();
}

}  // namespace maya
