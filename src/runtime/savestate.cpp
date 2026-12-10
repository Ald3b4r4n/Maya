// Maya - save states (see savestate.h).
//
// A state is: the game's image and heap (the low memory the 32-bit program can see),
// its threads' registers, and a description of the host objects that the game holds
// through that memory: open files (path and position), the sound pipe, critical
// sections, music streams (decoder included) and sound buffers. Loading puts the memory
// back at the same addresses and binds each of those objects again: the ones of this
// session are kept where they are the same, the others made anew.
#include "runtime/savestate.h"
#include "runtime/savestate_hooks.h"
#include "runtime/host.h"
#include "runtime/runtime.h"
#include "x86/cpu.h"

#include "Game-Memory.h"
#include "WinApi.h"
#include "CLIB.h"
#include "zstd.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <ctime>
#include <map>
#include <mutex>
#include <set>

#if defined(_WIN32)
// (not <windows.h>: its error codes and min / max clash with the Windows functions' own)
extern "C" __declspec(dllimport) int __stdcall PeekNamedPipe(void*, void*, unsigned long, unsigned long*, unsigned long*, unsigned long*);
extern "C" __declspec(dllimport) void __stdcall Sleep(unsigned long);
#else
#include <poll.h>
#endif

// The Windows functions' side of it
#include "WinApi-kernel32.h"
int DSound_IsPrimary(void* buffer);
int DSound_PrimaryOffset(void);
void DSound_LockDevice(uint32_t device, int lock);
void DSound_SetLive(void* primary);
void DSound_GetHost(void* primary, void** conv, void** accum, uint32_t* device);
void DSound_SetHost(void* primary, void* conv, void* accum, uint32_t device);
void DSound_ClearHost(void* secondary);
void SoundEngine_StreamCallbacks(void** read9, void** seek9);
void DataFiles_SaveState(std::string& out);
bool DataFiles_LoadState(const std::string& in, size_t& p);
int qtml_movies_alive();
namespace mss_state {
void save(void* host_stream, std::string& out);
void* load(void* user, void* read_cb, void* seek_cb, const std::string& in, size_t& p);
void destroy(void* host_stream);
}

#ifndef MAYA_VERSION
#define MAYA_VERSION "dev"
#endif

namespace savestate {
namespace {

constexpr char kMagic[8] = {'M', 'A', 'Y', 'A', 'S', 'T', 'A', 'T'};
constexpr uint32_t kFormat = 3;  // 3: the pipe ends and the primary buffer by role
constexpr uint32_t kFormatOld = 2;  // Maya 0.4 and 0.5: read too
#if defined(_WIN32)
constexpr uint32_t kPlatform = 1;
#elif defined(__ANDROID__)
constexpr uint32_t kPlatform = 2;
#else
constexpr uint32_t kPlatform = 3;
#endif

// ---------------------------------------------------------------- registries
struct FileEntry { std::string path, mode; };
struct Mp3Entry { uint32_t user = 0; };

std::mutex g_reg;
std::mutex g_timer;  // the sound timer's writes to the pipe
std::map<uint32_t, FileEntry> g_files;
std::map<uint32_t, int> g_pipes;  // handle -> 0 read end, 1 write end
std::set<uint32_t> g_cs, g_dsbufs;
std::map<uint32_t, Mp3Entry> g_mp3;

uint32_t a32(const void* p) { return static_cast<uint32_t>(reinterpret_cast<uintptr_t>(p)); }
void* p32(uint32_t a) { return reinterpret_cast<void*>(static_cast<uintptr_t>(a)); }

// ---------------------------------------------------------------- threads and requests
std::mutex g_mtx;
std::condition_variable g_cv;
x86::Cpu* g_main = nullptr;
std::vector<x86::Cpu*> g_threads;       // the game's other threads
std::vector<x86::Cpu*> g_parked;
bool g_freeze = false;
uint64_t g_epoch = 0;                   // loads so far (parked threads see their state replaced)

std::atomic<int> g_req{OP_NONE};
std::string g_req_path;
std::chrono::steady_clock::time_point g_req_time;
bool g_has_result = false;
Op g_res_op = OP_NONE;
bool g_res_ok = false;
std::string g_res_msg;

uint32_t g_exe_crc = 0, g_img_base = 0, g_img_size = 0;

void finish(Op op, bool ok, const std::string& msg) {
    std::lock_guard<std::mutex> lk(g_mtx);
    g_has_result = true;
    g_res_op = op;
    g_res_ok = ok;
    g_res_msg = msg;
    std::fprintf(stderr, "maya: state %s: %s\n", op == OP_SAVE ? "save" : "load", msg.c_str());
}

// ---------------------------------------------------------------- serialization
struct Writer {
    std::string s;
    template <class T> void put(const T& v) { s.append(reinterpret_cast<const char*>(&v), sizeof(T)); }
    void bytes(const void* p, size_t n) { s.append(static_cast<const char*>(p), n); }
    void str(const std::string& v) { put((uint32_t)v.size()); s += v; }
};

struct Reader {
    const std::string& s;
    size_t p = 0;
    bool ok = true;
    explicit Reader(const std::string& d, size_t at = 0) : s(d), p(at) {}
    template <class T> T get() {
        T v{};
        if (!ok || p + sizeof(T) > s.size()) { ok = false; return v; }
        std::memcpy(&v, s.data() + p, sizeof(T));
        p += sizeof(T);
        return v;
    }
    const char* bytes(size_t n) {
        if (!ok || p + n > s.size()) { ok = false; return nullptr; }
        const char* r = s.data() + p;
        p += n;
        return r;
    }
    std::string str() {
        uint32_t n = get<uint32_t>();
        const char* b = bytes(n);
        return b ? std::string(b, n) : std::string();
    }
};

void put_cpu(Writer& w, const x86::Cpu& c) {
    for (uint32_t r : c.r) w.put(r);
    w.put(c.eip);
    w.put(c.lf_a); w.put(c.lf_b); w.put(c.lf_res);
    w.put(c.lf_op); w.put(c.lf_sz); w.put(c.lf_cin);
    w.put(c.flags);
    for (double d : c.st) w.put(d);
    w.put(c.ftop); w.put(c.fsw); w.put(c.fcw); w.put(c.ftag);
    w.put(c.fs_base); w.put(c.stack_lo); w.put(c.stack_hi);
}

void get_cpu(Reader& r, x86::Cpu& c) {
    for (uint32_t& v : c.r) v = r.get<uint32_t>();
    c.eip = r.get<uint32_t>();
    c.lf_a = r.get<uint32_t>(); c.lf_b = r.get<uint32_t>(); c.lf_res = r.get<uint32_t>();
    c.lf_op = r.get<uint8_t>(); c.lf_sz = r.get<uint8_t>(); c.lf_cin = r.get<uint8_t>();
    c.flags = r.get<uint32_t>();
    for (double& d : c.st) d = r.get<double>();
    c.ftop = r.get<uint32_t>(); c.fsw = r.get<uint16_t>(); c.fcw = r.get<uint16_t>(); c.ftag = r.get<uint8_t>();
    c.fs_base = r.get<uint32_t>(); c.stack_lo = r.get<uint32_t>(); c.stack_hi = r.get<uint32_t>();
}

uint32_t crc32(const void* data, size_t n, uint32_t crc = 0) {
    static uint32_t table[256];
    static bool init = false;
    if (!init) {
        for (uint32_t i = 0; i < 256; i++) {
            uint32_t c = i;
            for (int k = 0; k < 8; k++) c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
            table[i] = c;
        }
        init = true;
    }
    crc = ~crc;
    const uint8_t* p = static_cast<const uint8_t*>(data);
    for (size_t i = 0; i < n; i++) crc = table[(crc ^ p[i]) & 0xFF] ^ (crc >> 8);
    return ~crc;
}

// ---------------------------------------------------------------- compression
// zstd, fast level: the game's memory is mostly pictures and sound, about 2:1.
void lz_compress(const std::string& in, std::string& out) {
    out.resize(ZSTD_compressBound(in.size()));
    const size_t n = ZSTD_compress(out.data(), out.size(), in.data(), in.size(), 1);
    out.resize(ZSTD_isError(n) ? 0 : n);
}

bool lz_decompress(const char* in, size_t n, std::string& out, size_t expect) {
    out.resize(expect);
    const size_t r = ZSTD_decompress(out.data(), expect, in, n);
    return !ZSTD_isError(r) && r == expect;
}

// ---------------------------------------------------------------- file
std::vector<uint16_t> thumbnail() {
    std::vector<uint16_t> frame, t(size_t(kThumbW) * kThumbH);
    host::copy_frame(frame);
    if (frame.size() < size_t(host::kGameW) * host::kGameH) return t;
    for (int y = 0; y < kThumbH; y++)
        for (int x = 0; x < kThumbW; x++) {
            int r = 0, g = 0, b = 0;
            for (int j = 0; j < 4; j++)
                for (int i = 0; i < 4; i++) {
                    const uint16_t c = frame[size_t(y * 4 + j) * host::kGameW + size_t(x * 4 + i)];
                    r += c >> 11; g += (c >> 5) & 63; b += c & 31;
                }
            t[size_t(y) * kThumbW + x] = uint16_t(((r / 16) << 11) | ((g / 16) << 5) | (b / 16));
        }
    return t;
}

// Header: magic, format, platform, exe crc, saved_at, game_ms, version, thumbnail,
// payload sizes (raw and compressed), then the payload.
bool write_file(const std::string& path, const std::string& payload) {
    Writer h;
    h.bytes(kMagic, 8);
    h.put(kFormat);
    h.put(kPlatform);
    h.put(g_exe_crc);
    h.put((int64_t)std::time(nullptr));
    h.put(host::ticks_ms());
    h.str(MAYA_VERSION);
    const std::vector<uint16_t> t = thumbnail();
    h.bytes(t.data(), t.size() * 2);
    std::string packed;
    lz_compress(payload, packed);
    h.put((uint64_t)payload.size());
    h.put((uint64_t)packed.size());
    h.put(crc32(packed.data(), packed.size()));
    const std::string tmp = path + ".tmp";
    FILE* f = std::fopen(tmp.c_str(), "wb");
    if (!f) return false;
    bool ok = std::fwrite(h.s.data(), 1, h.s.size(), f) == h.s.size() &&
              std::fwrite(packed.data(), 1, packed.size(), f) == packed.size();
    ok = (std::fclose(f) == 0) && ok;
    if (!ok) { std::remove(tmp.c_str()); return false; }
    std::remove(path.c_str());
    return std::rename(tmp.c_str(), path.c_str()) == 0;
}

struct Header {
    uint32_t format = 0, platform = 0, exe_crc = 0, game_ms = 0;
    int64_t saved_at = 0;
    std::string version;
    std::vector<uint16_t> thumb;
    uint64_t raw = 0, packed = 0;
    uint32_t crc = 0;
    size_t data_at = 0;
};

bool parse_header(const std::string& d, Header& h) {
    if (d.size() < 8 || std::memcmp(d.data(), kMagic, 8) != 0) return false;
    Reader r(d, 8);
    h.format = r.get<uint32_t>();
    h.platform = r.get<uint32_t>();
    h.exe_crc = r.get<uint32_t>();
    h.saved_at = r.get<int64_t>();
    h.game_ms = r.get<uint32_t>();
    h.version = r.str();
    const char* t = r.bytes(size_t(kThumbW) * kThumbH * 2);
    if (t) h.thumb.assign(reinterpret_cast<const uint16_t*>(t), reinterpret_cast<const uint16_t*>(t) + size_t(kThumbW) * kThumbH);
    h.raw = r.get<uint64_t>();
    h.packed = r.get<uint64_t>();
    h.crc = r.get<uint32_t>();
    h.data_at = r.p;
    return r.ok;
}

bool read_all(const std::string& path, std::string& out, size_t limit = SIZE_MAX) {
    FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return false;
    out.clear();
    char buf[65536];
    size_t n;
    while (out.size() < limit && (n = std::fread(buf, 1, std::min(sizeof buf, limit - out.size()), f)) > 0) out.append(buf, n);
    std::fclose(f);
    return true;
}

// ---------------------------------------------------------------- capture
void heap_free_cb(void* user, uint32_t start, uint32_t length) {
    static_cast<std::vector<std::pair<uint32_t, uint32_t>>*>(user)->push_back({start, length});
}

uint32_t primary_buffer();

std::string capture() {
    Writer w;
    // threads
    w.put((uint32_t)(1 + g_parked.size()));
    put_cpu(w, *g_main);
    for (x86::Cpu* c : g_parked) put_cpu(w, *c);
    // image
    w.put(g_img_base);
    w.put(g_img_size);
    w.bytes(p32(g_img_base), g_img_size);
    // heap: the blocks, and their used parts
    std::vector<x86_heap_block_info> blocks(4096);
    int nb = x86_heap_blocks(blocks.data(), (int)blocks.size());
    blocks.resize(size_t(std::min<int>(nb, 4096)));
    w.put((uint32_t)blocks.size());
    for (const auto& b : blocks) w.put(b);
    for (const auto& b : blocks) {
        std::vector<std::pair<uint32_t, uint32_t>> fr;
        x86_heap_free_ranges(b.address, heap_free_cb, &fr);
        std::sort(fr.begin(), fr.end());
        uint32_t at = b.address;
        const uint32_t end = b.address + uint32_t(b.size);
        std::vector<std::pair<uint32_t, uint32_t>> used;
        for (auto& f : fr) {
            if (f.first > at) used.push_back({at, f.first - at});
            at = std::max(at, f.first + f.second);
        }
        if (at < end) used.push_back({at, end - at});
        w.put((uint32_t)used.size());
        for (auto& u : used) {
            w.put(u.first);
            w.put(u.second);
            w.bytes(p32(u.first), u.second);
        }
    }
    // host objects
    std::lock_guard<std::mutex> lk(g_reg);
    w.put((uint32_t)g_files.size());
    for (auto& [a, f] : g_files) {
        auto* h = static_cast<T_handle*>(p32(a));
        int64_t pos = -1;
        if (h->fh.f) {
#if defined(_WIN32)
            pos = _ftelli64(static_cast<FILE*>(h->fh.f));
#else
            pos = (int64_t)ftello(static_cast<FILE*>(h->fh.f));
#endif
        }
        w.put(a);
        w.str(f.path);
        w.str(f.mode);
        w.put(pos);
    }
    w.put((uint32_t)g_pipes.size());
    for (auto& [a, end] : g_pipes) { w.put(a); w.put((uint8_t)end); }
    w.put((uint32_t)g_cs.size());
    for (uint32_t a : g_cs) w.put(a);
    w.put((uint32_t)g_mp3.size());
    for (auto& [cell, m] : g_mp3) {
        w.put(cell);
        w.put(m.user);
        std::string s;
        mss_state::save(*static_cast<void**>(p32(cell)), s);
        w.put((uint64_t)s.size());
        w.bytes(s.data(), s.size());
    }
    w.put((uint32_t)g_dsbufs.size());
    for (uint32_t a : g_dsbufs) w.put(a);
    w.put(primary_buffer());
    // the database's open records
    std::string df;
    DataFiles_SaveState(df);
    w.put((uint64_t)df.size());
    w.bytes(df.data(), df.size());
    // the rest
    w.put(CLIB_rand_state);
    w.put((uint8_t)(runtime::in_battle() ? 1 : 0));
    w.put((uint64_t)host::ticks_ms());
    return w.s;
}

// ---------------------------------------------------------------- restore
uint32_t primary_buffer() {
    for (uint32_t a : g_dsbufs)
        if (DSound_IsPrimary(p32(a))) return a;
    return 0;
}

std::string reopen_mode(const std::string& m) {
    // never truncate again: a file written to is opened for update
    if (m.empty()) return "rb";
    if (m[0] == 'w') return "r+b";
    return m;
}

// Puts the state of `data` (the payload) back. Returns "" when done, or why not; when
// it returns an error before "changing", nothing was changed.
std::string restore(const std::string& data, uint32_t format) {
    Reader r(data);
    // threads
    const uint32_t ncpu = r.get<uint32_t>();
    if (!r.ok || ncpu != 1 + g_parked.size()) return "the game is in a different state (threads)";
    std::vector<x86::Cpu> cpus(ncpu);
    for (auto& c : cpus) get_cpu(r, c);
    // image
    const uint32_t ib = r.get<uint32_t>(), is = r.get<uint32_t>();
    if (!r.ok || ib != g_img_base || is != g_img_size) return "the state is from another game program";
    const char* image = r.bytes(is);
    // heap
    const uint32_t nb = r.get<uint32_t>();
    if (!r.ok || nb > 4096) return "damaged state";
    std::vector<x86_heap_block_info> blocks(nb);
    for (auto& b : blocks) b = r.get<x86_heap_block_info>();
    struct Range { uint32_t at, len; const char* bytes; };
    std::vector<Range> ranges;
    for (uint32_t i = 0; i < nb && r.ok; i++) {
        const uint32_t nu = r.get<uint32_t>();
        for (uint32_t k = 0; k < nu && r.ok; k++) {
            Range g;
            g.at = r.get<uint32_t>();
            g.len = r.get<uint32_t>();
            g.bytes = r.bytes(g.len);
            if (g.at < blocks[i].address || uint64_t(g.at) + g.len > uint64_t(blocks[i].address) + uint32_t(blocks[i].size)) r.ok = false;
            ranges.push_back(g);
        }
    }
    if (!r.ok || !image) return "damaged state";
    // host objects
    struct SFile { uint32_t a; std::string path, mode; int64_t pos; };
    std::vector<SFile> files(r.get<uint32_t>());
    for (auto& f : files) { f.a = r.get<uint32_t>(); f.path = r.str(); f.mode = r.str(); f.pos = r.get<int64_t>(); }
    struct SPipe { uint32_t a; int end; };
    std::vector<SPipe> pipes(r.get<uint32_t>());
    for (auto& pp : pipes) {
        pp.a = r.get<uint32_t>();
        pp.end = format == kFormatOld ? -1 : r.get<uint8_t>();
    }
    std::vector<uint32_t> css(r.get<uint32_t>());
    for (auto& a : css) a = r.get<uint32_t>();
    struct SMp3 { uint32_t cell, user; size_t at, len; };
    std::vector<SMp3> mp3s(r.get<uint32_t>());
    for (auto& m : mp3s) {
        m.cell = r.get<uint32_t>();
        m.user = r.get<uint32_t>();
        m.len = (size_t)r.get<uint64_t>();
        m.at = r.p;
        r.bytes(m.len);
    }
    std::vector<uint32_t> dsb(r.get<uint32_t>());
    for (auto& a : dsb) a = r.get<uint32_t>();
    uint32_t state_primary = format == kFormatOld ? 0 : r.get<uint32_t>();
    const size_t df_len = (size_t)r.get<uint64_t>();
    const size_t df_at = r.p;
    r.bytes(df_len);
    const uint32_t rand_state = r.get<uint32_t>();
    const uint8_t battle = r.get<uint8_t>();
    const uint64_t ticks = r.get<uint64_t>();
    if (!r.ok) return "damaged state";

    std::lock_guard<std::mutex> lk(g_reg);
    // the sound pipe and the primary sound buffer, made at start: this session's go to
    // the state's, wherever they are
    std::map<int, void*> cur_pipe;  // end -> host pipe
    for (auto& [a, end] : g_pipes) cur_pipe[end] = static_cast<T_handle*>(p32(a))->pph.pp;
    if (format == kFormatOld) {
        // the old format has no roles. The game makes its one pipe at start, its two ends one
        // after the other, so they lie in the same order as this session's; and the primary
        // buffer is marked so in the state's own memory.
        if (pipes.size() != 2 || g_pipes.size() != 2) return "damaged state";
        const bool read_first = g_pipes.begin()->second == 0;
        const bool state_first = pipes[0].a < pipes[1].a;
        pipes[state_first ? 0 : 1].end = read_first ? 0 : 1;
        pipes[state_first ? 1 : 0].end = read_first ? 1 : 0;
        const uint32_t off = (uint32_t)DSound_PrimaryOffset();
        for (uint32_t a : dsb) {
            const uint32_t at = a + off;
            for (const auto& g : ranges)
                if (at >= g.at && at < g.at + g.len && g.bytes[at - g.at]) state_primary = a;
            if (at >= g_img_base && at < g_img_base + is && image[at - g_img_base]) state_primary = a;
        }
    }
    for (const auto& pp : pipes)
        if (!cur_pipe.count(pp.end)) return "the game's sound is not ready yet; try again in a moment";
    const uint32_t primary = primary_buffer();
    if (!primary) return "the game's sound is not ready yet; try again in a moment";
    if (!state_primary || std::find(dsb.begin(), dsb.end(), state_primary) == dsb.end()) return "damaged state";

    // what this session holds now
    std::map<uint32_t, void*> cur_cs, cur_file;
    for (uint32_t a : g_cs) cur_cs[a] = *static_cast<void**>(p32(a));
    for (auto& [a, f] : g_files) cur_file[a] = static_cast<T_handle*>(p32(a))->fh.f;
    std::vector<void*> cur_mp3;
    for (auto& [cell, m] : g_mp3) cur_mp3.push_back(*static_cast<void**>(p32(cell)));
    void *conv = nullptr, *accum = nullptr;
    uint32_t device = 0;
    DSound_GetHost(p32(primary), &conv, &accum, &device);

    // the memory: changing from here on
    if (x86_heap_set_blocks(blocks.data(), (int)blocks.size()) != 0)
        return "the game's memory could not be placed at the state's addresses";
    std::memcpy(p32(g_img_base), image, is);
    for (const auto& b : blocks) std::memset(p32(b.address), 0, uint32_t(b.size));
    for (const auto& g : ranges) std::memcpy(p32(g.at), g.bytes, g.len);

    // files: the same file keeps its handle, others are opened again
    std::set<void*> reused;
    std::map<uint32_t, FileEntry> new_files;
    for (auto& f : files) {
        auto* h = static_cast<T_handle*>(p32(f.a));
        void* fp = nullptr;
        auto it = cur_file.find(f.a);
        if (it != cur_file.end() && g_files[f.a].path == f.path && it->second && !reused.count(it->second)) {
            fp = it->second;
            reused.insert(fp);
        } else {
            fp = std::fopen(f.path.c_str(), reopen_mode(f.mode).c_str());
            if (!fp) std::fprintf(stderr, "maya: state: could not open %s again\n", f.path.c_str());
        }
        if (fp && f.pos >= 0) {
#if defined(_WIN32)
            _fseeki64(static_cast<FILE*>(fp), f.pos, SEEK_SET);
#else
            fseeko(static_cast<FILE*>(fp), (off_t)f.pos, SEEK_SET);
#endif
        }
        h->handle_type = HT_FILE;
        h->fh.f = fp;
        new_files[f.a] = FileEntry{f.path, f.mode};
    }
    for (auto& [a, fp] : cur_file)
        if (fp && !reused.count(fp)) std::fclose(static_cast<FILE*>(fp));
    g_files = std::move(new_files);
    // the pipe
    std::map<uint32_t, int> new_pipes;
    for (const auto& pp : pipes) {
        auto* h = static_cast<T_handle*>(p32(pp.a));
        h->handle_type = HT_PIPE;
        h->pph.pp = cur_pipe[pp.end];
        new_pipes[pp.a] = pp.end;
    }
    g_pipes = std::move(new_pipes);
    // critical sections: nobody holds one at a safe place
    std::set<uint32_t> new_cs;
    for (uint32_t a : css) {
        auto it = cur_cs.find(a);
        if (it != cur_cs.end() && it->second) {
            *static_cast<void**>(p32(a)) = it->second;
            new_cs.insert(a);
        } else {
            g_cs.erase(a);
            *static_cast<void**>(p32(a)) = nullptr;
            new_cs.insert(a);
            g_reg.unlock();
            InitializeCriticalSection_c(p32(a));  // tracks it (registry lock)
            g_reg.lock();
        }
    }
    g_cs = std::move(new_cs);
    // music streams
    for (void* s : cur_mp3) mss_state::destroy(s);
    g_mp3.clear();
    void *read9 = nullptr, *seek9 = nullptr;
    SoundEngine_StreamCallbacks(&read9, &seek9);
    for (auto& m : mp3s) {
        size_t p = m.at;
        void* s = mss_state::load(p32(m.user), read9, seek9, data, p);
        *static_cast<void**>(p32(m.cell)) = s;
        if (s) g_mp3[m.cell] = Mp3Entry{m.user};
        else std::fprintf(stderr, "maya: state: a music stream could not be restored\n");
    }
    // sound buffers
    g_dsbufs.clear();
    for (uint32_t a : dsb) {
        if (a == state_primary) DSound_SetHost(p32(a), conv, accum, device);
        else DSound_ClearHost(p32(a));
        g_dsbufs.insert(a);
    }
    DSound_SetLive(p32(state_primary));  // the device is locked
    if (state_primary != primary || std::getenv("MAYA_STATE_DEBUG")) std::fprintf(stderr, "maya: state: sound from %08x to %08x\n", primary, state_primary);
    // records, threads, the rest
    {
        size_t p = df_at;
        if (!DataFiles_LoadState(data, p)) std::fprintf(stderr, "maya: state: the open records could not be restored\n");
    }
    auto arch = [](x86::Cpu& dst, const x86::Cpu& src) {
        std::memcpy(dst.r, src.r, sizeof dst.r);
        dst.eip = src.eip;
        dst.lf_a = src.lf_a; dst.lf_b = src.lf_b; dst.lf_res = src.lf_res;
        dst.lf_op = src.lf_op; dst.lf_sz = src.lf_sz; dst.lf_cin = src.lf_cin;
        dst.flags = src.flags;
        std::memcpy(dst.st, src.st, sizeof dst.st);
        dst.ftop = src.ftop; dst.fsw = src.fsw; dst.fcw = src.fcw; dst.ftag = src.ftag;
        dst.fs_base = src.fs_base; dst.stack_lo = src.stack_lo; dst.stack_hi = src.stack_hi;
    };
    arch(*g_main, cpus[0]);
    for (size_t i = 0; i < g_parked.size(); i++) arch(*g_parked[i], cpus[i + 1]);
    CLIB_rand_state = rand_state;
    runtime::set_in_battle(battle != 0);
    host::set_ticks_ms(ticks);
    host::clear_events();
    return "";
}

// ---------------------------------------------------------------- the operation, on the game thread
bool run_op(Op op, const std::string& path) {
    // stop the other threads at their safe place
    {
        std::unique_lock<std::mutex> lk(g_mtx);
        g_freeze = true;
        const bool all = g_cv.wait_for(lk, std::chrono::seconds(3), [] { return g_parked.size() == g_threads.size(); });
        if (!all) {
            g_freeze = false;
            lk.unlock();
            g_cv.notify_all();
            finish(op, false, "the game is busy; try again in a moment");
            return false;
        }
    }
    std::lock_guard<std::mutex> timer_lock(g_timer);
    uint32_t device = 0;  // the audio device: the same before and after a load
    {
        std::lock_guard<std::mutex> lk(g_reg);
        if (const uint32_t primary = primary_buffer()) {
            void *conv, *accum;
            DSound_GetHost(p32(primary), &conv, &accum, &device);
        }
    }
    DSound_LockDevice(device, 1);
    x86_heap_lock();

    bool replaced = false;
    const auto t0 = std::chrono::steady_clock::now();
    auto ms = [&] { return (long long)std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count(); };
    if (op == OP_SAVE) {
        const std::string payload = capture();
        if (std::getenv("MAYA_STATE_DEBUG")) std::fprintf(stderr, "maya: state: captured %zu bytes in %lld ms\n", payload.size(), ms());
        if (const char* dump = std::getenv("MAYA_STATE_DUMP")) {
            if (FILE* f = std::fopen(dump, "wb")) { std::fwrite(payload.data(), 1, payload.size(), f); std::fclose(f); }
        }
        const bool ok = write_file(path, payload);
        x86_heap_unlock();
        DSound_LockDevice(device, 0);
        if (std::getenv("MAYA_STATE_DEBUG")) std::fprintf(stderr, "maya: state: save took %lld ms\n", ms());
        finish(op, ok, ok ? "saved" : "could not write " + path);
    } else {
        std::string file, payload, err;
        Header h;
        if (!read_all(path, file)) err = "no state in this slot";
        else if (!parse_header(file, h)) err = "not a Maya state";
        else if (h.format != kFormat && h.format != kFormatOld) err = "a state of another Maya version";
        else if (h.platform != kPlatform) err = "a state from another system (Windows and Android states differ)";
        else if (h.exe_crc != g_exe_crc) err = "a state of another septerra.exe";
        else if (h.data_at + h.packed > file.size() || crc32(file.data() + h.data_at, (size_t)h.packed) != h.crc) err = "damaged state";
        else if (!lz_decompress(file.data() + h.data_at, (size_t)h.packed, payload, (size_t)h.raw)) err = "damaged state";
        else {
            if (std::getenv("MAYA_STATE_DEBUG")) std::fprintf(stderr, "maya: state: %zu bytes, %llu packed\n", payload.size(), (unsigned long long)h.packed);
            err = restore(payload, h.format);
        }
        replaced = err.empty();
        x86_heap_unlock();
        DSound_LockDevice(device, 0);
        if (std::getenv("MAYA_STATE_DEBUG")) std::fprintf(stderr, "maya: state: load took %lld ms\n", ms());
        finish(op, replaced, replaced ? "loaded" : err);
    }
    {
        std::lock_guard<std::mutex> lk(g_mtx);
        g_freeze = false;
        if (replaced) g_epoch++;
    }
    g_cv.notify_all();
    return replaced;
}

bool pipe_ready(void* h) {
    auto* hd = static_cast<T_handle*>(h);
    if (hd->handle_type != HT_PIPE || !hd->pph.pp) return true;
#if defined(_WIN32)
    unsigned long avail = 0;
    if (!PeekNamedPipe(hd->pph.pp, nullptr, 0, nullptr, &avail, nullptr)) return true;
    if (avail) return true;
    Sleep(2);
    return false;
#else
    pollfd p{(int)(intptr_t)hd->pph.pp, POLLIN, 0};
    return poll(&p, 1, 5) != 0;
#endif
}

}  // namespace

// ---------------------------------------------------------------- public
bool request(Op op, const std::string& path) {
    if (op == OP_NONE) return false;
    {
        std::lock_guard<std::mutex> lk(g_mtx);
        if (g_req != OP_NONE) return false;
        g_req_path = path;
        g_req_time = std::chrono::steady_clock::now();
        g_req = op;
    }
    host::wake_paused(true);
    return true;
}

bool pending() { return g_req != OP_NONE; }

bool take_result(Op& op, bool& ok, std::string& message) {
    std::lock_guard<std::mutex> lk(g_mtx);
    if (!g_has_result) return false;
    g_has_result = false;
    op = g_res_op;
    ok = g_res_ok;
    message = g_res_msg;
    return true;
}

bool read_info(const std::string& path, Info& info) {
    std::string d;
    if (!read_all(path, d, 1 << 16)) return false;
    Header h;
    if (!parse_header(d, h)) return false;
    info.saved_at = h.saved_at;
    info.game_ms = h.game_ms;
    info.maya_version = h.version;
    info.thumb = h.thumb;
    return true;
}

void set_main_cpu(x86::Cpu* c) { g_main = c; }
void set_exe_crc(uint32_t crc) { g_exe_crc = crc; }
void set_image(uint32_t base, uint32_t size) { g_img_base = base; g_img_size = size; }

void register_thread(x86::Cpu* c) {
    std::lock_guard<std::mutex> lk(g_mtx);
    g_threads.push_back(c);
}

void unregister_thread(x86::Cpu* c) {
    {
        std::lock_guard<std::mutex> lk(g_mtx);
        g_threads.erase(std::remove(g_threads.begin(), g_threads.end(), c), g_threads.end());
    }
    g_cv.notify_all();
}

bool gate_main(x86::Cpu& c) {
    const int op = g_req.load();
    if (op != OP_NONE && std::getenv("MAYA_STATE_DEBUG")) {
        static int n = 0;
        if (n++ < 5) std::fprintf(stderr, "maya: state gate: main=%d depth=%d movies=%d\n", &c == g_main, c.run_depth, qtml_movies_alive());
    }
    if (op == OP_NONE || &c != g_main || c.run_depth != 1) return false;
    // not during a movie (its thread draws and plays on its own)
    if (qtml_movies_alive() > 0) {
        if (std::chrono::steady_clock::now() - g_req_time > std::chrono::seconds(op == OP_LOAD ? 120 : 2)) {
            std::string path;
            { std::lock_guard<std::mutex> lk(g_mtx); path = g_req_path; g_req = OP_NONE; }
            host::wake_paused(false);
            finish(Op(op), false, "not during a movie");
        }
        return false;
    }
    // the game must have started its sound (a load at start waits for it)
    bool ready;
    {
        std::lock_guard<std::mutex> lk(g_reg);
        ready = primary_buffer() != 0 && !g_pipes.empty();
    }
    {
        std::lock_guard<std::mutex> lk(g_mtx);
        ready = ready && !g_threads.empty();
    }
    std::string path;
    {
        std::lock_guard<std::mutex> lk(g_mtx);
        if (!ready && std::chrono::steady_clock::now() - g_req_time < std::chrono::seconds(op == OP_LOAD ? 120 : 0)) return false;
        path = g_req_path;
        g_req = OP_NONE;
    }
    if (!ready) {
        host::wake_paused(false);
        finish(Op(op), false, "the game is still starting");
        return false;
    }
    // the paused threads stay awake until the others are parked
    const bool replaced = run_op(Op(op), path);
    host::wake_paused(false);
    return replaced;
}

bool gate_reader(x86::Cpu& c, void* pipe_handle) {
    for (;;) {
        {
            std::unique_lock<std::mutex> lk(g_mtx);
            if (g_freeze) {
                const uint64_t epoch = g_epoch;
                g_parked.push_back(&c);
                g_cv.notify_all();
                g_cv.wait(lk, [] { return !g_freeze; });
                g_parked.erase(std::remove(g_parked.begin(), g_parked.end(), &c), g_parked.end());
                if (g_epoch != epoch) return true;
                continue;
            }
        }
        if (host::quitting() || pipe_ready(pipe_handle)) return false;
    }
}

}  // namespace savestate

// ---------------------------------------------------------------- the Windows functions' hooks
using savestate::a32;

void ss_track_file(void* h, const char* path, const char* mode) {
    std::lock_guard<std::mutex> lk(savestate::g_reg);
    savestate::g_files[a32(h)] = savestate::FileEntry{path ? path : "", mode ? mode : ""};
}
void ss_track_pipe(void* h, int write_end) {
    std::lock_guard<std::mutex> lk(savestate::g_reg);
    savestate::g_pipes[a32(h)] = write_end ? 1 : 0;
}
void ss_untrack_handle(void* h) {
    std::lock_guard<std::mutex> lk(savestate::g_reg);
    savestate::g_files.erase(a32(h));
    savestate::g_pipes.erase(a32(h));
}
void ss_track_cs(void* cs) {
    std::lock_guard<std::mutex> lk(savestate::g_reg);
    savestate::g_cs.insert(a32(cs));
}
void ss_untrack_cs(void* cs) {
    std::lock_guard<std::mutex> lk(savestate::g_reg);
    savestate::g_cs.erase(a32(cs));
}
void ss_track_mp3(void* cell, void* user, void*) {
    std::lock_guard<std::mutex> lk(savestate::g_reg);
    savestate::g_mp3[a32(cell)] = savestate::Mp3Entry{a32(user)};
}
void ss_untrack_mp3(void* cell) {
    std::lock_guard<std::mutex> lk(savestate::g_reg);
    savestate::g_mp3.erase(a32(cell));
}
void ss_track_dsbuffer(void* b) {
    std::lock_guard<std::mutex> lk(savestate::g_reg);
    savestate::g_dsbufs.insert(a32(b));
}
void ss_timer_lock() { savestate::g_timer.lock(); }
void ss_timer_unlock() { savestate::g_timer.unlock(); }
void ss_untrack_dsbuffer(void* b) {
    std::lock_guard<std::mutex> lk(savestate::g_reg);
    savestate::g_dsbufs.erase(a32(b));
}
