// Maya - the QuickTime calls of the game: its movies (the M*.DB, topware.db,
// valkyrie.db and monolith.db files are QuickTime movies) are played here, with a
// small reader of their own formats: Cinepak video and IMA4 ADPCM sound.
//
// The game opens a movie, starts it, then waits in its message loop until
// IsMovieDone says it has ended (a key or a click makes it call StopMovie). The
// movie plays on a thread of its own: each picture goes straight into the game's
// picture (host::present_movie_frame), the sound to an SDL audio stream, both on
// the game's clock, which stops while Maya's menu is open.
#include "QTML.h"
#include "Game-Config.h"
#include "Game-Memory.h"
#include "runtime/host.h"
#include <SDL3/SDL.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "CLIB.h"
#if !defined(_WIN32)
#include <strings.h>
#endif

namespace {

// ---------------------------------------------------------------- QuickTime file

uint32_t be32(const uint8_t* p) { return (uint32_t(p[0]) << 24) | (uint32_t(p[1]) << 16) | (uint32_t(p[2]) << 8) | p[3]; }
uint16_t be16(const uint8_t* p) { return uint16_t((p[0] << 8) | p[1]); }
uint32_t be24(const uint8_t* p) { return (uint32_t(p[0]) << 16) | (uint32_t(p[1]) << 8) | p[2]; }

struct Track {
    bool video = false, audio = false;
    uint32_t fourcc = 0;
    int width = 0, height = 0;
    int channels = 0, rate = 0;
    uint32_t timescale = 0;
    std::vector<uint32_t> chunk_offsets;
    std::vector<std::array<uint32_t, 2>> stsc;  // first chunk (1-based), samples per chunk
    std::vector<uint32_t> sizes;                // per sample (video)
    uint32_t fixed_size = 0, sample_count = 0;
    std::vector<std::array<uint32_t, 2>> stts;  // count, duration
};

struct QtFile {
    std::vector<uint8_t> data;
    Track video, audio;
    bool has_video = false, has_audio = false;
};

void parse_atoms(QtFile& f, size_t o, size_t e, Track* tk) {
    const std::vector<uint8_t>& d = f.data;
    while (o + 8 <= e) {
        uint64_t sz = be32(&d[o]);
        const uint32_t type = be32(&d[o + 4]);
        size_t h = 8;
        if (sz == 1 && o + 16 <= e) { sz = (uint64_t(be32(&d[o + 8])) << 32) | be32(&d[o + 12]); h = 16; }
        if (sz == 0) sz = e - o;
        if (sz < h || o + sz > e) break;
        const size_t b = o + h, en = o + size_t(sz);
        switch (type) {
        case 'moov': case 'mdia': case 'minf': case 'stbl': parse_atoms(f, b, en, tk); break;
        case 'trak': {
            Track t;
            parse_atoms(f, b, en, &t);
            if (t.video && !f.has_video && t.fourcc == 'cvid') { f.video = std::move(t); f.has_video = true; }
            else if (t.audio && !f.has_audio && t.fourcc == 'ima4') { f.audio = std::move(t); f.has_audio = true; }
            break;
        }
        case 'mdhd':
            if (tk && en - b >= 20) tk->timescale = be32(&d[b + 12]);
            break;
        case 'hdlr':
            if (tk && en - b >= 12) {
                const uint32_t sub = be32(&d[b + 8]);
                if (sub == 'vide') tk->video = true;
                if (sub == 'soun') tk->audio = true;
            }
            break;
        case 'stsd':
            if (tk && en - b >= 16) {
                const size_t p = b + 8;
                tk->fourcc = be32(&d[p + 4]);
                if (tk->video && p + 36 <= en) { tk->width = be16(&d[p + 32]); tk->height = be16(&d[p + 34]); }
                if (tk->audio && p + 36 <= en) { tk->channels = be16(&d[p + 24]); tk->rate = int(be32(&d[p + 32]) >> 16); }
            }
            break;
        case 'stco':
            if (tk && en - b >= 8) {
                const uint32_t n = be32(&d[b + 4]);
                for (uint32_t i = 0; i < n && b + 8 + 4 * i + 4 <= en; i++) tk->chunk_offsets.push_back(be32(&d[b + 8 + 4 * i]));
            }
            break;
        case 'stsc':
            if (tk && en - b >= 8) {
                const uint32_t n = be32(&d[b + 4]);
                for (uint32_t i = 0; i < n && b + 8 + 12 * i + 12 <= en; i++)
                    tk->stsc.push_back({be32(&d[b + 8 + 12 * i]), be32(&d[b + 12 + 12 * i])});
            }
            break;
        case 'stsz':
            if (tk && en - b >= 12) {
                tk->fixed_size = be32(&d[b + 4]);
                tk->sample_count = be32(&d[b + 8]);
                if (!tk->fixed_size)
                    for (uint32_t i = 0; i < tk->sample_count && b + 12 + 4 * i + 4 <= en; i++) tk->sizes.push_back(be32(&d[b + 12 + 4 * i]));
            }
            break;
        case 'stts':
            if (tk && en - b >= 8) {
                const uint32_t n = be32(&d[b + 4]);
                for (uint32_t i = 0; i < n && b + 8 + 8 * i + 8 <= en; i++) tk->stts.push_back({be32(&d[b + 8 + 8 * i]), be32(&d[b + 12 + 8 * i])});
            }
            break;
        default: break;
        }
        o = en;
    }
}

// Where each sample of a track is: (offset in the file, samples in its chunk)
struct ChunkRun { uint32_t offset, samples; };
std::vector<ChunkRun> chunks_of(const Track& t) {
    std::vector<ChunkRun> out;
    for (size_t c = 0; c < t.chunk_offsets.size(); c++) {
        uint32_t per = 0;
        for (const auto& e : t.stsc)
            if (e[0] <= c + 1) per = e[1];
        out.push_back({t.chunk_offsets[c], per});
    }
    return out;
}

// ---------------------------------------------------------------- Cinepak

uint16_t rgb565(int r, int g, int b) {
    r = std::clamp(r, 0, 255); g = std::clamp(g, 0, 255); b = std::clamp(b, 0, 255);
    return uint16_t(((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3));
}

struct Cinepak {
    int w = 0, h = 0;
    std::vector<uint16_t> pic;               // w x h, RGB565
    struct Strip { uint16_t v4[256][4]; uint16_t v1[256][4]; } strips[32];

    void init(int width, int height) {
        w = width;
        h = height;
        pic.assign(size_t(w) * h, 0);
        std::memset(static_cast<void*>(strips), 0, sizeof(strips));
    }

    static void codebook(uint16_t (*cb)[4], int id, const uint8_t* p, const uint8_t* e) {
        const int n = (id & 0x04) ? 4 : 6;
        uint32_t flag = 0, mask = 0;
        for (int i = 0; i < 256; i++) {
            if ((id & 0x01) && !(mask >>= 1)) {
                if (p + 4 > e) break;
                flag = be32(p); p += 4; mask = 0x80000000u;
            }
            if ((id & 0x01) && !(flag & mask)) continue;
            if (p + n > e) break;
            const int y[4] = {p[0], p[1], p[2], p[3]};
            if (n == 6) {
                const int u = int8_t(p[4]), v = int8_t(p[5]);
                for (int k = 0; k < 4; k++) cb[i][k] = rgb565(y[k] + v * 2, y[k] - u / 2 - v, y[k] + u * 2);
            } else {
                for (int k = 0; k < 4; k++) cb[i][k] = rgb565(y[k], y[k], y[k]);
            }
            p += n;
        }
    }

    void vectors(const Strip& s, int id, int x1, int y1, int x2, int y2, const uint8_t* p, const uint8_t* e) {
        uint32_t flag = 0, mask = 0;
        for (int y = y1; y < y2; y += 4) {
            for (int x = x1; x < x2; x += 4) {
                if ((id & 0x01) && !(mask >>= 1)) {
                    if (p + 4 > e) return;
                    flag = be32(p); p += 4; mask = 0x80000000u;
                }
                if ((id & 0x01) && !(flag & mask)) continue;  // block unchanged
                if (!(id & 0x02) && !(mask >>= 1)) {
                    if (p + 4 > e) return;
                    flag = be32(p); p += 4; mask = 0x80000000u;
                }
                uint16_t blk[4][4];
                if ((id & 0x02) || (~flag & mask)) {          // V1: one entry, each pixel doubled
                    if (p >= e) return;
                    const uint16_t* c = s.v1[*p++];
                    blk[0][0] = blk[0][1] = blk[1][0] = blk[1][1] = c[0];
                    blk[0][2] = blk[0][3] = blk[1][2] = blk[1][3] = c[1];
                    blk[2][0] = blk[2][1] = blk[3][0] = blk[3][1] = c[2];
                    blk[2][2] = blk[2][3] = blk[3][2] = blk[3][3] = c[3];
                } else {                                      // V4: four entries, one per 2x2
                    if (p + 4 > e) return;
                    const uint16_t* c0 = s.v4[p[0]]; const uint16_t* c1 = s.v4[p[1]];
                    const uint16_t* c2 = s.v4[p[2]]; const uint16_t* c3 = s.v4[p[3]];
                    p += 4;
                    blk[0][0] = c0[0]; blk[0][1] = c0[1]; blk[0][2] = c1[0]; blk[0][3] = c1[1];
                    blk[1][0] = c0[2]; blk[1][1] = c0[3]; blk[1][2] = c1[2]; blk[1][3] = c1[3];
                    blk[2][0] = c2[0]; blk[2][1] = c2[1]; blk[2][2] = c3[0]; blk[2][3] = c3[1];
                    blk[3][0] = c2[2]; blk[3][1] = c2[3]; blk[3][2] = c3[2]; blk[3][3] = c3[3];
                }
                for (int j = 0; j < 4 && y + j < h; j++)
                    for (int i = 0; i < 4 && x + i < w; i++) pic[size_t(y + j) * w + x + i] = blk[j][i];
            }
        }
    }

    void frame(const uint8_t* p, size_t n) {
        if (n < 10) return;
        const uint8_t* e = p + n;
        const int flags = p[0];
        const int nstrips = std::min<int>(be16(p + 8), 32);
        p += 10;
        int y0 = 0;
        for (int i = 0; i < nstrips; i++) {
            if (p + 12 > e) return;
            int y1 = be16(p + 4), x1 = be16(p + 6), y2 = be16(p + 8), x2 = be16(p + 10);
            if (!y1) { y1 = y0; y2 = y0 + be16(p + 8); }
            const uint32_t ssize = be24(p + 1);
            if (ssize < 12) return;
            p += 12;
            const uint8_t* se = std::min(e, p + (ssize - 12));
            if (i > 0 && !(flags & 0x01)) strips[i] = strips[i - 1];
            Strip& s = strips[i];
            if (x2 > w) x2 = w;
            if (y2 > h) y2 = h;
            const uint8_t* q = p;
            while (q + 4 <= se && x1 < x2 && y1 < y2) {
                const int id = q[0];
                const uint32_t csize = be24(q + 1);
                if (csize < 4) break;
                const uint8_t* cd = q + 4;
                const uint8_t* ce = std::min(se, q + csize);
                switch (id) {
                case 0x20: case 0x21: case 0x24: case 0x25: codebook(s.v4, id, cd, ce); break;
                case 0x22: case 0x23: case 0x26: case 0x27: codebook(s.v1, id, cd, ce); break;
                case 0x30: case 0x31: case 0x32: vectors(s, id, x1, y1, x2, y2, cd, ce); break;
                default: break;
                }
                q += csize;
            }
            p = se;
            y0 = y2;
        }
    }
};

// ---------------------------------------------------------------- IMA4 (QuickTime ADPCM)

const int kImaIndex[16] = {-1, -1, -1, -1, 2, 4, 6, 8, -1, -1, -1, -1, 2, 4, 6, 8};
const int kImaStep[89] = {
    7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66, 73, 80, 88, 97, 107, 118,
    130, 143, 157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658, 724, 796, 876, 963, 1060,
    1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871, 5358, 5894, 6484,
    7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767};

// One 34-byte packet: 64 samples of one channel, written every `stride` samples.
void ima4_packet(const uint8_t* p, int16_t* out, int stride) {
    int pred = int16_t(be16(p) & 0xFF80), idx = be16(p) & 0x7F;
    idx = std::clamp(idx, 0, 88);
    for (int i = 0; i < 32; i++) {
        for (int half = 0; half < 2; half++) {
            const int nib = half ? (p[2 + i] >> 4) : (p[2 + i] & 15);
            const int step = kImaStep[idx];
            int diff = step >> 3;
            if (nib & 4) diff += step;
            if (nib & 2) diff += step >> 1;
            if (nib & 1) diff += step >> 2;
            pred = std::clamp(nib & 8 ? pred - diff : pred + diff, -32768, 32767);
            idx = std::clamp(idx + kImaIndex[nib], 0, 88);
            out[(i * 2 + half) * stride] = int16_t(pred);
        }
    }
}

// ---------------------------------------------------------------- the movie

struct MovieRec {
    std::unique_ptr<QtFile> file;
    Cinepak cinepak;
    std::vector<uint32_t> frame_off, frame_size;
    std::vector<double> frame_time;   // seconds
    std::vector<int16_t> pcm;          // whole sound track, interleaved
    int channels = 0, rate = 0;
    double duration = 0;
    int dst_x = 0, dst_y = 0, dst_w = 0, dst_h = 0;
    std::thread thread;
    std::atomic<bool> playing{false}, stop{false};
    SDL_AudioStream* audio = nullptr;
};

MovieRec* g_open[4] = {};  // opened files, by resRefNum - 1

// The game keeps the movie as a 32-bit handle: a guest cell holding the host pointer
struct Handle { MovieRec* m; };
MovieRec* rec_of(void* handle) { return handle ? static_cast<Handle*>(handle)->m : nullptr; }

std::string find_file(const char* name) {
#if defined(_WIN32)
    return name;
#else
    char buf[8192];
    if (CLIB_FindFile(name, buf)) return buf;
    return name;
#endif
}

bool load(MovieRec& m, const std::string& path) {
    FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return false;
    auto qf = std::make_unique<QtFile>();
    std::fseek(f, 0, SEEK_END);
    const long n = std::ftell(f);
    std::fseek(f, 0, SEEK_SET);
    if (n <= 0) { std::fclose(f); return false; }
    qf->data.resize(size_t(n));
    const size_t got = std::fread(qf->data.data(), 1, size_t(n), f);
    std::fclose(f);
    if (got != size_t(n)) return false;
    parse_atoms(*qf, 0, qf->data.size(), nullptr);
    if (!qf->has_video || qf->video.width <= 0 || qf->video.height <= 0) return false;

    // Pictures: where each one is and when it is shown
    const Track& v = qf->video;
    const double vts = v.timescale ? double(v.timescale) : 600.0;
    uint32_t idx = 0;
    for (const ChunkRun& c : chunks_of(v)) {
        uint32_t off = c.offset;
        for (uint32_t k = 0; k < c.samples && idx < v.sample_count; k++, idx++) {
            const uint32_t sz = v.fixed_size ? v.fixed_size : (idx < v.sizes.size() ? v.sizes[idx] : 0);
            m.frame_off.push_back(off);
            m.frame_size.push_back(sz);
            off += sz;
        }
    }
    double t = 0;
    for (const auto& e : v.stts)
        for (uint32_t k = 0; k < e[0]; k++) { m.frame_time.push_back(t / vts); t += e[1]; }
    m.frame_time.resize(m.frame_off.size(), t / vts);
    m.duration = t / vts;

    // Sound: decoded whole at once (two minutes is 10 MB)
    if (qf->has_audio && qf->audio.channels >= 1 && qf->audio.channels <= 2 && qf->audio.rate > 0) {
        const Track& a = qf->audio;
        m.channels = a.channels;
        m.rate = a.rate;
        const size_t packet = 34;
        for (const ChunkRun& c : chunks_of(a)) {
            const uint32_t blocks = c.samples / 64;
            size_t off = c.offset;
            for (uint32_t k = 0; k < blocks; k++) {
                if (off + packet * m.channels > qf->data.size()) break;
                const size_t base = m.pcm.size();
                m.pcm.resize(base + size_t(64) * m.channels);
                for (int ch = 0; ch < m.channels; ch++) ima4_packet(&qf->data[off + packet * ch], &m.pcm[base + ch], m.channels);
                off += packet * m.channels;
            }
        }
        m.duration = std::max(m.duration, double(m.pcm.size() / m.channels) / m.rate);
    }
    m.cinepak.init(v.width, v.height);
    m.file = std::move(qf);
    return true;
}

// Scales the movie picture into its place on the game's 640x480 picture
void show(MovieRec& m) {
    const int sw = m.cinepak.w, sh = m.cinepak.h;
    const int dw = m.dst_w > 0 ? m.dst_w : sw, dh = m.dst_h > 0 ? m.dst_h : sh;
    static thread_local std::vector<uint16_t> out;
    out.resize(size_t(dw) * dh);
    const uint16_t* pic = m.cinepak.pic.data();
    if (dw == sw && dh == sh) {
        std::memcpy(out.data(), pic, out.size() * 2);
    } else {
        // bilinear: the movies are smaller than the screen, and pixel doubling shows blocks
        auto r5 = [](uint16_t c) { return int(c >> 11); };
        auto g6 = [](uint16_t c) { return int((c >> 5) & 63); };
        auto b5 = [](uint16_t c) { return int(c & 31); };
        for (int y = 0; y < dh; y++) {
            const int fy = std::max(0, ((2 * y + 1) * sh * 128) / dh - 128);  // source y, 1/256 steps
            const int y0 = std::min(fy >> 8, sh - 1), y1 = std::min(y0 + 1, sh - 1), wy = fy & 255;
            const uint16_t* s0 = pic + size_t(y0) * sw;
            const uint16_t* s1 = pic + size_t(y1) * sw;
            uint16_t* d = &out[size_t(y) * dw];
            for (int x = 0; x < dw; x++) {
                const int fx = std::max(0, ((2 * x + 1) * sw * 128) / dw - 128);
                const int x0 = std::min(fx >> 8, sw - 1), x1 = std::min(x0 + 1, sw - 1), wx = fx & 255;
                const uint16_t a = s0[x0], b = s0[x1], c = s1[x0], e = s1[x1];
                const int w00 = (256 - wx) * (256 - wy), w01 = wx * (256 - wy), w10 = (256 - wx) * wy, w11 = wx * wy;
                const int r = (r5(a) * w00 + r5(b) * w01 + r5(c) * w10 + r5(e) * w11 + 32768) >> 16;
                const int g = (g6(a) * w00 + g6(b) * w01 + g6(c) * w10 + g6(e) * w11 + 32768) >> 16;
                const int bl = (b5(a) * w00 + b5(b) * w01 + b5(c) * w10 + b5(e) * w11 + 32768) >> 16;
                d[x] = uint16_t((r << 11) | (g << 5) | bl);
            }
        }
    }
    host::present_movie_frame(out.data(), dw * 2, dw, dh, m.dst_x, m.dst_y);
}

void play(MovieRec* m) {
    // A black screen around the movie
    {
        std::vector<uint16_t> black(size_t(host::kGameW) * host::kGameH, 0);
        host::present_movie_frame(black.data(), host::kGameW * 2, host::kGameW, host::kGameH, 0, 0);
    }
    if (!m->pcm.empty()) {
        const SDL_AudioSpec spec{SDL_AUDIO_S16, m->channels, m->rate};
        m->audio = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, nullptr, nullptr);
        if (m->audio) {
            SDL_SetAudioStreamGain(m->audio, host::music_volume());
            SDL_ResumeAudioStreamDevice(m->audio);
        }
    }
    const size_t frames_total = m->pcm.size() / std::max(1, m->channels);
    size_t fed = 0;       // sound frames given to the stream
    size_t next_pic = 0;  // next picture to show
    double clock = 0;     // seconds of movie played, on the game's clock
    uint64_t last = host::ticks_ms();
    bool paused = false;
    // The game stops a movie on a key; a click (a tap on Android) ends it here
    const uint32_t clicks0 = host::clicks();
    while (!m->stop) {
        const uint64_t now = host::ticks_ms();
        clock += double(now - last) / 1000.0;
        last = now;
        const bool p = host::paused();
        if (p != paused && m->audio) {
            if (p) SDL_PauseAudioStreamDevice(m->audio); else SDL_ResumeAudioStreamDevice(m->audio);
        }
        paused = p;
        if (paused) { std::this_thread::sleep_for(std::chrono::milliseconds(10)); continue; }
        if (host::clicks() != clicks0) { m->stop = true; break; }
        // sound: keep about a quarter of a second ahead of the clock
        if (m->audio) {
            SDL_SetAudioStreamGain(m->audio, host::music_volume());
            const size_t want = std::min(frames_total, size_t((clock + 0.25) * m->rate));
            if (want > fed) {
                SDL_PutAudioStreamData(m->audio, &m->pcm[fed * m->channels], int((want - fed) * m->channels * 2));
                fed = want;
            }
        }
        // pictures: decode every one up to the clock (each builds on the last), show the newest
        bool shown = false;
        while (next_pic < m->frame_off.size() && m->frame_time[next_pic] <= clock) {
            const uint32_t off = m->frame_off[next_pic], sz = m->frame_size[next_pic];
            if (size_t(off) + sz <= m->file->data.size()) m->cinepak.frame(&m->file->data[off], sz);
            next_pic++;
            shown = true;
        }
        if (shown) show(*m);
        if (clock >= m->duration && next_pic >= m->frame_off.size()) break;
        std::this_thread::sleep_for(std::chrono::milliseconds(4));
    }
    // let the last sound play out (at most a second), unless stopped
    if (m->audio) {
        SDL_FlushAudioStream(m->audio);  // or the stream keeps its last few bytes
        const uint64_t until = SDL_GetTicks() + 1000;
        while (!m->stop && SDL_GetAudioStreamQueued(m->audio) > 0 && SDL_GetTicks() < until)
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        SDL_DestroyAudioStream(m->audio);
        m->audio = nullptr;
    }
    m->playing = false;
    // wake the game's message loop, so it sees the movie is done
    host::Event e;
    e.type = host::EV_NONE;
    host::push_event(e);
}

void stop_movie(MovieRec* m) {
    if (!m) return;
    m->stop = true;
    if (m->thread.joinable()) m->thread.join();
    m->playing = false;
}

bool is_intro(const char* name) {
    const char* base = name;
    for (const char* p = name; *p; p++)
        if (*p == '\\' || *p == '/') base = p + 1;
    for (const char* n : {"monolith.db", "topware.db", "valkyrie.db", "m1.db"}) {
#if defined(_WIN32)
        if (_stricmp(base, n) == 0) return true;
#else
        if (strcasecmp(base, n) == 0) return true;
#endif
    }
    return false;
}

#pragma pack(push, 1)
struct MacRect { int16_t top, left, bottom, right; };
#pragma pack(pop)
struct FSSpec { int16_t vRefNum; int32_t parID; char name[256]; };
#pragma pack(push, 1)
struct EventRecord { uint16_t what; uint32_t message, when, where; uint16_t modifiers; };
#pragma pack(pop)
struct NativeEvent { uint32_t hWnd, Msg, wParam, lParam, time, x, y; };

}  // namespace

// Maya: save states wait until no movie is open
std::atomic<int> g_movies_alive{0};
int qtml_movies_alive() { return g_movies_alive.load(); }

extern "C" {

int16_t CCALL InitializeQTML_c(int32_t) { return 0; }
void CCALL TerminateQTML_c(void) {}
void* CCALL CreatePortAssociation_c(void*, void*, int32_t) { return (void*)4; }
void CCALL DestroyPortAssociation_c(void*) {}
void CCALL SetGWorld_c(void*, void*) {}
uint8_t* CCALL c2pstr_c(char* aStr) { return (uint8_t*)aStr; }
int16_t CCALL PtrToHand_c(const void*, PTR32(void*)* dstHndl, int32_t) {
    *dstHndl = (void**)5;
    return 0;
}
int16_t CCALL FSMakeFSSpec_c(int16_t vRefNum, int32_t dirID, char* fileName, void* spec) {
    FSSpec* s = static_cast<FSSpec*>(spec);
    s->vRefNum = vRefNum;
    s->parID = dirID;
    std::strncpy(s->name, fileName ? fileName : "", sizeof(s->name) - 1);
    s->name[sizeof(s->name) - 1] = 0;
    return 0;
}
int16_t CCALL QTSetDDPrimarySurface_c(void*, uint32_t) { return 0; }
int32_t CCALL NativeEventToMacEvent_c(void* nativeEvent, void* macEvent) {
    const NativeEvent* n = static_cast<const NativeEvent*>(nativeEvent);
    EventRecord* e = static_cast<EventRecord*>(macEvent);
    if (!n || !e) return 0;
    e->what = uint16_t(n->Msg);
    e->message = n->lParam;
    e->when = n->time;
    e->where = (n->x & 0xffff) | ((n->y & 0xffff) << 16);
    e->modifiers = uint16_t(n->wParam);
    return 0;
}
int16_t CCALL EnterMovies_c(void) { return 0; }
void CCALL ExitMovies_c(void) {}

int16_t CCALL OpenMovieFile_c(const void* fileSpec, int16_t* resRefNum, int8_t) {
    const FSSpec* s = static_cast<const FSSpec*>(fileSpec);
    if (!s || !resRefNum) return -50;
    if (!Intro_Play && is_intro(s->name)) return -43;
    int slot = 0;
    while (slot < 4 && g_open[slot]) slot++;
    if (slot == 4) return -42;  // tmfoErr
    auto* m = new MovieRec;
    if (!load(*m, find_file(s->name))) {
        std::fprintf(stderr, "maya: movie %s could not be read\n", s->name);
        delete m;
        return -43;  // fnfErr: the game goes on without it
    }
    g_open[slot] = m;
    g_movies_alive++;
    *resRefNum = int16_t(slot + 1);
    return 0;
}

int16_t CCALL CloseMovieFile_c(int16_t ref) {
    if (ref < 1 || ref > 4) return -50;
    g_open[ref - 1] = nullptr;  // the movie made from it keeps the data
    return 0;
}

int16_t CCALL NewMovieFromFile_c(PTR32(void)* theMovie, int16_t ref, int16_t*, uint8_t*, int16_t, uint8_t*) {
    if (!theMovie) return -50;
    *theMovie = nullptr;
    if (ref < 1 || ref > 4 || !g_open[ref - 1]) return -50;
    auto* h = static_cast<Handle*>(x86_malloc(sizeof(Handle)));
    if (!h) return -108;  // memFullErr
    h->m = g_open[ref - 1];
    *theMovie = h;
    return 0;
}

void CCALL GetMovieBox_c(void* theMovie, void* boxRect) {
    MovieRec* m = rec_of(theMovie);
    MacRect* r = static_cast<MacRect*>(boxRect);
    if (!r) return;
    std::memset(r, 0, sizeof(*r));
    if (!m) return;
    r->bottom = int16_t(m->cinepak.h);
    r->right = int16_t(m->cinepak.w);
}

void* CCALL NewMovieController_c(void* theMovie, const void* movieRect, int32_t) {
    MovieRec* m = rec_of(theMovie);
    if (!m) return nullptr;
    if (const MacRect* r = static_cast<const MacRect*>(movieRect)) {
        m->dst_x = r->left;
        m->dst_y = r->top;
        m->dst_w = r->right - r->left;
        m->dst_h = r->bottom - r->top;
    } else {
        m->dst_w = m->cinepak.w;
        m->dst_h = m->cinepak.h;
        m->dst_x = (host::kGameW - m->dst_w) / 2;
        m->dst_y = (host::kGameH - m->dst_h) / 2;
    }
    return theMovie;
}

void CCALL DisposeMovieController_c(void* mc) { stop_movie(rec_of(mc)); }

void CCALL StartMovie_c(void* theMovie) {
    MovieRec* m = rec_of(theMovie);
    if (!m) return;
    stop_movie(m);
    m->stop = false;
    m->playing = true;
    m->thread = std::thread(play, m);

}

void CCALL StopMovie_c(void* theMovie) { stop_movie(rec_of(theMovie)); }

uint8_t CCALL IsMovieDone_c(void* theMovie) {
    MovieRec* m = rec_of(theMovie);
    return (m && m->playing) ? 0 : 1;
}

void CCALL DisposeMovie_c(void* theMovie) {
    MovieRec* m = rec_of(theMovie);
    if (!m) return;
    stop_movie(m);
    for (MovieRec*& o : g_open)
        if (o == m) o = nullptr;
    delete m;
    g_movies_alive--;
    x86_free(theMovie);
}

int16_t CCALL QTRegisterAccessKey_c(uint8_t*, int32_t, void*) { return 0; }
int16_t CCALL QTUnregisterAccessKey_c(uint8_t*, int32_t, void*) { return 0; }
void* CCALL MCIsPlayerEvent_c(void*, const void*) { return nullptr; }
void* CCALL MCDoAction_c(void*, int16_t, void*) { return nullptr; }

}

