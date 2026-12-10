// Maya - the game's text in another language (see game_text.h)
#include "runtime/game_text.h"
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <map>
#include <vector>
#include <unordered_map>

// lang/maya-ptbr.txt, built in (tools/embed.cmake)
extern const unsigned char kGameTextPtbr[];
extern const std::size_t kGameTextPtbr_size;

namespace gametext {

namespace {

std::unordered_map<uint32_t, std::map<uint32_t, std::string>> g_text;  // record -> id -> codes

// Letters with accents in the game's main font (made for its European versions). ã õ Ã Õ
// are not in it: patch_font draws them over Polish and Hungarian letters.
struct Accent { uint32_t cp; uint8_t code; };
const Accent kAccents[] = {
    {0xE4, 0x1B}, {0xDF, 0x1C}, {0xF6, 0x1D}, {0xFC, 0x1E}, {0xC4, 0x39}, {0xD6, 0x3A}, {0xDC, 0x3B},
    {0xE1, 0x53}, {0x10D, 0x54}, {0x10F, 0x55}, {0xE9, 0x56}, {0x11B, 0x57}, {0xED, 0x58}, {0x148, 0x59},
    {0xF3, 0x5A}, {0x159, 0x5B}, {0x161, 0x5C}, {0x165, 0x5D}, {0xFA, 0x5E}, {0x16F, 0x5F}, {0xFD, 0x60},
    {0x17E, 0x61}, {0xC1, 0x62}, {0x10C, 0x63}, {0x10E, 0x64}, {0xC9, 0x65}, {0x11A, 0x66}, {0xCD, 0x67},
    {0x147, 0x68}, {0xD3, 0x69}, {0x158, 0x6A}, {0x160, 0x6B}, {0x164, 0x6C}, {0xDA, 0x6D}, {0x16E, 0x6E},
    {0xDD, 0x6F}, {0x17D, 0x70}, {0xE0, 0x71}, {0xE2, 0x72}, {0xE7, 0x73}, {0xE8, 0x74}, {0xEB, 0x75},
    {0xEA, 0x76}, {0xEE, 0x77}, {0xEF, 0x78}, {0xF4, 0x79}, {0x153, 0x7A}, {0xFB, 0x7B}, {0xC0, 0x7C},
    {0xC2, 0x7D}, {0xC7, 0x7E}, {0xC8, 0x7F}, {0xCB, 0x80}, {0xCA, 0x81}, {0xCE, 0x82}, {0xCF, 0x83},
    {0xD4, 0x84}, {0x152, 0x85}, {0xDB, 0x86}, {0xC3, 0x87}, {0x106, 0x88}, {0x118, 0x89}, {0x141, 0x8A},
    {0x143, 0x8B}, {0x15A, 0x8C}, {0x179, 0x8D}, {0x17B, 0x8E}, {0xE3, 0x8F}, {0x107, 0x90}, {0x119, 0x91},
    {0x142, 0x92}, {0x144, 0x93}, {0x15B, 0x94}, {0x17A, 0x95}, {0x17C, 0x96}, {0xF1, 0x97}, {0xD1, 0x98},
    {0xA1, 0x99}, {0xBF, 0x9A}, {0xF5, 0x9B}, {0xF9, 0x9C}, {0xEC, 0x9D}, {0xF2, 0x9E}, {0x171, 0x9F},
    {0xD5, 0xA0}, {0x170, 0xA1}, {'+', 0xA2}, {'=', 0x51},
};
constexpr uint32_t kFontKey = 0x01001F4A;  // the font record (anim.db)

uint8_t ascii_code(uint32_t c) {
    if (c >= 'a' && c <= 'z') return uint8_t(1 + c - 'a');
    if (c >= 'A' && c <= 'Z') return uint8_t(0x1F + c - 'A');
    if (c >= '0' && c <= '9') return uint8_t(0x41 + c - '0');
    switch (c) {
        case ' ': return 0xFF;
        case '|': return 0xFE;
        case ',': return 0x3C;
        case ':': return 0x3D;
        case '\'': return 0x3E;
        case '!': return 0x3F;
        case '-': return 0x40;
        case '(': return 0x4B;
        case ')': return 0x4C;
        case '.': return 0x4D;
        case '?': return 0x4E;
        case '"': return 0x4F;
        case ';': return 0x50;
        default: return 0;
    }
}

// The letter without its accent
uint32_t plain(uint32_t cp) {
    static const char* const from = "àáâãäåèéêëìíîïòóôõöùúûüçñÀÁÂÃÄÅÈÉÊËÌÍÎÏÒÓÔÕÖÙÚÛÜÇÑ";
    static const char* const to = "aaaaaaeeeeiiiiooooouuuucnAAAAAAEEEEIIIIOOOOOUUUUCN";
    // walk `from` as UTF-8 (two bytes a letter)
    for (size_t i = 0, k = 0; from[i]; i += 2, k++) {
        const uint32_t f = ((uint32_t(uint8_t(from[i])) & 0x1F) << 6) | (uint8_t(from[i + 1]) & 0x3F);
        if (f == cp) return uint8_t(to[k]);
    }
    switch (cp) {
        case 0x2019: case 0x2018: return '\'';
        case 0x201C: case 0x201D: return '"';
        case 0x2013: case 0x2014: return '-';
        case 0x2026: return '.';
        case 0xAA: return 'a';
        case 0xBA: return 'o';
        default: return 0;
    }
}

int hexval(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

}  // namespace

std::string encode(const std::string& s) {
    std::string out;
    for (size_t i = 0; i < s.size();) {
        const uint8_t b = uint8_t(s[i]);
        if (b == '{' && i + 3 < s.size() && s[i + 3] == '}' && hexval(s[i + 1]) >= 0 && hexval(s[i + 2]) >= 0) {
            out += char(hexval(s[i + 1]) * 16 + hexval(s[i + 2]));
            i += 4;
            continue;
        }
        uint32_t cp = b;
        int n = 1;
        if (b >= 0xF0) { cp = b & 0x07; n = 4; }
        else if (b >= 0xE0) { cp = b & 0x0F; n = 3; }
        else if (b >= 0xC0) { cp = b & 0x1F; n = 2; }
        for (int k = 1; k < n && i + k < s.size(); k++) cp = (cp << 6) | (uint8_t(s[i + k]) & 0x3F);
        i += n;
        if (cp == 0x2026) { out += "\x4D\x4D\x4D"; continue; }  // …
        uint8_t code = ascii_code(cp);
        if (!code)
            for (const Accent& a : kAccents)
                if (a.cp == cp) { code = a.code; break; }
        if (!code) code = ascii_code(plain(cp));
        if (code) out += char(code);
    }
    return out;
}

std::string decode(const std::string& codes) {
    std::string out;
    for (uint8_t c : codes) {
        if (c >= 1 && c <= 26) out += char('a' + c - 1);
        else if (c >= 0x1F && c <= 0x38) out += char('A' + c - 0x1F);
        else if (c >= 0x41 && c <= 0x4A) out += char('0' + c - 0x41);
        else if (c == 0xFF) out += ' ';
        else if (c == 0xFE) out += '|';
        else {
            static const char punct[] = {0x3C, ',', 0x3D, ':', 0x3E, '\'', 0x3F, '!', 0x40, '-', 0x4B, '(', 0x4C, ')',
                                         0x4D, '.', 0x4E, '?', 0x4F, '"', 0x50, ';'};
            bool done = false;
            for (size_t k = 0; k < sizeof(punct); k += 2)
                if (uint8_t(punct[k]) == c) { out += punct[k + 1]; done = true; break; }
            if (!done) {
                for (const Accent& a : kAccents)
                    if (a.code == c) {
                        if (a.cp < 0x80) out += char(a.cp);
                        else {  // all of them are below U+0800
                            out += char(0xC0 | (a.cp >> 6));
                            out += char(0x80 | (a.cp & 0x3F));
                        }
                        done = true;
                        break;
                    }
            }
            if (!done) {
                char b[8];
                std::snprintf(b, sizeof(b), "{%02x}", c);
                out += b;
            }
        }
    }
    return out;
}

int load(const std::string& path) {
    g_text.clear();
    if (path.empty()) return 0;
    std::string data;
    if (path == kBuiltinPtbr) {
        data.assign(reinterpret_cast<const char*>(kGameTextPtbr), kGameTextPtbr_size);
    } else {
        FILE* f = std::fopen(path.c_str(), "rb");
        if (!f) return 0;
        char buf[65536];
        size_t n;
        while ((n = std::fread(buf, 1, sizeof(buf), f)) > 0) data.append(buf, n);
        std::fclose(f);
    }
    if (data.size() >= 3 && std::memcmp(data.data(), "\xEF\xBB\xBF", 3) == 0) data.erase(0, 3);
    int count = 0;
    for (size_t p = 0; p < data.size();) {
        size_t e = data.find('\n', p);
        if (e == std::string::npos) e = data.size();
        std::string line = data.substr(p, e - p);
        p = e + 1;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty() || line[0] == '#') continue;
        const size_t tab = line.find('\t');
        if (tab == std::string::npos) continue;
        unsigned key = 0, id = 0;
        if (std::sscanf(line.c_str(), "%x %u", &key, &id) != 2) continue;
        g_text[key][id] = encode(line.substr(tab + 1));
        count++;
    }
    return count;
}

namespace {

// The font record ("AM04"): anims, frames, palettes, images {w, h, .., first row, rows},
// pixels, spans {pixel offset, pixels skipped, length} and rows {first span, spans}; the
// spans of a row cover its width. Draws ã õ Ã Õ:
// the tilde of ñ over a, o, A and O, in place of ą ő Ą Ő.
struct Font {
    std::string d;
    uint32_t hdr[16];
    bool parse(const std::string& s) {
        if (s.size() < 64 || std::memcmp(s.data(), "AM04", 4) != 0) return false;
        d = s;
        std::memcpy(hdr, d.data(), 64);
        return hdr[15] && size_t(hdr[14]) + size_t(hdr[15]) * 8 <= d.size();
    }
    template <class T> T get(size_t at) const { T v; std::memcpy(&v, d.data() + at, sizeof(T)); return v; }
    template <class T> void put(size_t at, T v) { std::memcpy(&d[at], &v, sizeof(T)); }
    size_t frame(int i) const { return hdr[4] + 26 * size_t(i); }
    size_t image(int i) const { return hdr[8] + 24 * size_t(i); }
    // The glyph of font 2 (the text font) for a code
    int glyph_frame(uint8_t code) const { return get<uint16_t>(hdr[2] + 0x4C * 2 + 0x2C) + code; }
    std::vector<std::vector<uint8_t>> pixels(int img, int& w, int& h) const {
        const size_t o = image(img);
        w = get<uint16_t>(o);
        h = get<uint16_t>(o + 2);
        const uint32_t r0 = get<uint32_t>(o + 16), rn = get<uint32_t>(o + 20);
        std::vector<std::vector<uint8_t>> g(h, std::vector<uint8_t>(w, 0));
        for (uint32_t y = 0; y < rn && int(y) < h; y++) {
            const size_t r = hdr[14] + 8 * size_t(r0 + y);
            const uint32_t s0 = get<uint32_t>(r), sn = get<uint32_t>(r + 4);
            int x = 0;
            for (uint32_t k = 0; k < sn; k++) {
                const size_t sp = hdr[12] + 8 * size_t(s0 + k);
                const uint32_t po = get<uint32_t>(sp);
                x += get<uint16_t>(sp + 4);
                const uint16_t n = get<uint16_t>(sp + 6);
                for (int i = 0; i < n; i++, x++)
                    if (x < w) g[y][x] = uint8_t(d[hdr[10] + po + i]);
            }
        }
        return g;
    }
};

std::string patch_font(const std::string& orig) {
    Font f;
    if (!f.parse(orig)) return "";
    // the sections after the images: pixels, spans, rows, in this order, to the end
    if (f.hdr[12] != f.hdr[10] + f.hdr[11] || f.hdr[14] != f.hdr[12] + f.hdr[13] * 8) return "";
    std::string pix = f.d.substr(f.hdr[10], f.hdr[11]);
    std::string spans = f.d.substr(f.hdr[12], size_t(f.hdr[13]) * 8);
    std::string rows = f.d.substr(f.hdr[14], size_t(f.hdr[15]) * 8);
    std::string head = f.d.substr(0, f.hdr[10]);
    auto img_of = [&](uint8_t code) { return int(f.get<uint16_t>(f.frame(f.glyph_frame(code)))); };
    // the tilde: the rows of ñ / Ñ above the top of n / N
    int tw, th, nw, nh;
    auto tilde = f.pixels(img_of(0x97), tw, th);
    f.pixels(img_of(14), nw, nh);  // n
    const int trows = th - nh;
    if (trows <= 0 || trows > 6) return "";
    struct Make { uint8_t base, into; };
    const Make make[] = {{1, 0x8F}, {15, 0x9B}, {0x1F, 0x87}, {0x2D, 0xA0}};  // a o A O -> ã õ Ã Õ
    for (const Make& m : make) {
        int bw, bh;
        auto body = f.pixels(img_of(m.base), bw, bh);
        // the tilde over the middle of the letter
        const int shift = (bw - tw) / 2;
        std::vector<std::vector<uint8_t>> g(trows, std::vector<uint8_t>(bw, 0));
        for (int y = 0; y < trows; y++)
            for (int x = 0; x < tw; x++)
                if (tilde[y][x] && x + shift >= 0 && x + shift < bw) g[y][x + shift] = tilde[y][x];
        for (auto& r : body) g.push_back(r);
        const int h = int(g.size());
        const uint32_t row0 = uint32_t(rows.size() / 8);
        for (int y = 0; y < h; y++) {
            const uint32_t s0 = uint32_t(spans.size() / 8);
            uint32_t sn = 0;
            auto span = [&](int skip, int from, int n) {
                const uint32_t po = uint32_t(pix.size());
                for (int k = 0; k < n; k++) pix += char(g[y][from + k]);
                char sp[8];
                const uint16_t ss = uint16_t(skip), nn = uint16_t(n);
                std::memcpy(sp, &po, 4);
                std::memcpy(sp + 4, &ss, 2);
                std::memcpy(sp + 6, &nn, 2);
                spans.append(sp, 8);
                sn++;
            };
            int cur = 0;
            for (int x = 0; x < bw;) {
                if (!g[y][x]) { x++; continue; }
                int e = x;
                while (e < bw && g[y][e]) e++;
                span(x - cur, x, e - x);
                cur = x = e;
            }
            if (cur < bw || !sn) span(bw - cur, 0, 0);
            char r[8];
            std::memcpy(r, &s0, 4);
            std::memcpy(r + 4, &sn, 4);
            rows.append(r, 8);
        }
        // the image and the frame of the replaced letter
        const int fr = f.glyph_frame(m.into);
        const int img = img_of(m.into);
        const size_t io = f.image(img);
        const uint16_t w16 = uint16_t(bw), h16 = uint16_t(h);
        const uint32_t rn = uint32_t(h);
        std::memcpy(&head[io], &w16, 2);
        std::memcpy(&head[io + 2], &h16, 2);
        std::memcpy(&head[io + 16], &row0, 4);
        std::memcpy(&head[io + 20], &rn, 4);
        // the vertical offset grows with the height (bottom on the line); the width of the base letter
        const int16_t y = int16_t(f.get<int16_t>(f.frame(f.glyph_frame(m.base)) + 8) + trows);
        const int16_t adv = f.get<int16_t>(f.frame(f.glyph_frame(m.base)) + 14);
        std::memcpy(&head[f.frame(fr) + 8], &y, 2);
        std::memcpy(&head[f.frame(fr) + 24], &y, 2);
        std::memcpy(&head[f.frame(fr) + 14], &adv, 2);
    }
    uint32_t hdr[16];
    std::memcpy(hdr, head.data(), 64);
    hdr[11] = uint32_t(pix.size());
    hdr[12] = hdr[10] + hdr[11];
    hdr[13] = uint32_t(spans.size() / 8);
    hdr[14] = hdr[12] + uint32_t(spans.size());
    hdr[15] = uint32_t(rows.size() / 8);
    std::memcpy(&head[0], hdr, 64);
    return head + pix + spans + rows;
}

}  // namespace

bool has(uint32_t key) { return g_text.count(key) != 0 || (key == kFontKey && !g_text.empty()); }

std::string apply(uint32_t key, const std::string& orig) {
    if (key == kFontKey) return g_text.empty() ? "" : patch_font(orig);
    auto it = g_text.find(key);
    if (it == g_text.end() || orig.size() < 12 || std::memcmp(orig.data(), "TX00", 4) != 0) return "";
    auto rd = [&](size_t at) {
        uint32_t v;
        std::memcpy(&v, orig.data() + at, 4);
        return v;
    };
    const uint32_t count = rd(4);
    if (12 + size_t(count) * 12 > orig.size()) return "";
    std::string strings, table;
    for (uint32_t i = 0; i < count; i++) {
        const uint32_t id = rd(12 + 12 * i), off = rd(16 + 12 * i), len = rd(20 + 12 * i);
        std::string s;
        auto t = it->second.find(id);
        if (t != it->second.end()) s = t->second + '\0';
        else if (size_t(off) + len <= orig.size()) s = orig.substr(off, len);
        const uint32_t v[3] = {id, uint32_t(12 + 12 * count + strings.size()), uint32_t(s.size())};
        table.append(reinterpret_cast<const char*>(v), 12);
        strings += s;
    }
    std::string out = "TX00";
    const uint32_t h[2] = {count, uint32_t(strings.size())};
    out.append(reinterpret_cast<const char*>(h), 8);
    return out + table + strings;
}

}  // namespace gametext
