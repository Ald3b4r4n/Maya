// Maya - MP3 music streams for the game's sound engine, decoded with minimp3 (CC0).
//
// Replaces SR-Septerra's MSS.c (which uses libmpg123) with the same interface: the
// game asks for 44100 Hz, mono, signed 16-bit samples.
#include "MSS.h"
#include "Game-Memory.h"
#include "savestate_hooks.h"

#define MINIMP3_IMPLEMENTATION
#define MINIMP3_NO_SIMD
#include "minimp3.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

namespace {

int g_started = 0;

struct Mp3Stream {
    void* user;
    ssize_t (*read_cb)(void*, void*, size_t);
    off_t (*seek_cb)(void*, off_t, int);
    mp3dec_t dec;
    std::vector<uint8_t> in;      // undecoded bytes
    size_t in_pos = 0;
    bool eof = false;
    // decoded frame, mono at the source rate
    std::vector<int16_t> pcm;
    size_t pcm_pos = 0;
    int rate = 44100;
    // resampler position (16.16) into pcm
    uint32_t frac = 0;
    int16_t last = 0;
};

bool refill(Mp3Stream* s) {
    if (s->in_pos > 0) {
        s->in.erase(s->in.begin(), s->in.begin() + (ptrdiff_t)s->in_pos);
        s->in_pos = 0;
    }
    if (s->eof) return false;
    size_t old = s->in.size();
    s->in.resize(old + 16384);
    ssize_t n = s->read_cb(s->user, s->in.data() + old, 16384);
    if (n <= 0) { s->in.resize(old); s->eof = true; return false; }
    s->in.resize(old + (size_t)n);
    return true;
}

// Decodes the next frame into s->pcm (mono). Returns false at the end of the stream.
bool next_frame(Mp3Stream* s) {
    mp3d_sample_t buf[MINIMP3_MAX_SAMPLES_PER_FRAME];
    for (;;) {
        if (s->in.size() - s->in_pos < 16 * 1024 && !s->eof) refill(s);
        size_t avail = s->in.size() - s->in_pos;
        if (avail == 0) return false;
        mp3dec_frame_info_t info{};
        int samples = mp3dec_decode_frame(&s->dec, s->in.data() + s->in_pos, (int)avail, buf, &info);
        if (info.frame_bytes == 0) {
            if (s->eof) return false;
            if (!refill(s)) return false;
            continue;
        }
        s->in_pos += (size_t)info.frame_bytes;
        if (samples == 0) continue;  // skipped data (ID3 etc.)
        s->rate = info.hz ? info.hz : 44100;
        s->pcm.resize((size_t)samples);
        if (info.channels == 2) {
            for (int i = 0; i < samples; i++) s->pcm[(size_t)i] = (int16_t)(((int)buf[2 * i] + (int)buf[2 * i + 1]) / 2);
        } else {
            std::memcpy(s->pcm.data(), buf, (size_t)samples * 2);
        }
        s->pcm_pos = 0;
        return true;
    }
}

}  // namespace

// Maya: save states. A stream is kept whole (decoder, undecoded and decoded data) so the
// music goes on from the same sample after a load.
namespace mss_state {

template <class T> void put(std::string& o, const T& v) { o.append(reinterpret_cast<const char*>(&v), sizeof(T)); }
template <class T> bool take(const std::string& i, size_t& p, T& v) {
    if (p + sizeof(T) > i.size()) return false;
    std::memcpy(&v, i.data() + p, sizeof(T));
    p += sizeof(T);
    return true;
}

void save(void* host_stream, std::string& out) {
    const Mp3Stream* s = static_cast<const Mp3Stream*>(host_stream);
    put(out, s->dec);
    put(out, (uint64_t)s->in.size());
    out.append(reinterpret_cast<const char*>(s->in.data()), s->in.size());
    put(out, (uint64_t)s->in_pos);
    put(out, (uint8_t)s->eof);
    put(out, (uint64_t)s->pcm.size());
    out.append(reinterpret_cast<const char*>(s->pcm.data()), s->pcm.size() * 2);
    put(out, (uint64_t)s->pcm_pos);
    put(out, (int32_t)s->rate);
    put(out, s->frac);
    put(out, s->last);
}

// A new stream for the game's handle `cell`, from save(); nullptr if `in` is damaged
void* load(void* user, void* read_cb, void* seek_cb, const std::string& in, size_t& p) {
    auto* s = new Mp3Stream;
    s->user = user;
    s->read_cb = reinterpret_cast<ssize_t (*)(void*, void*, size_t)>(read_cb);
    s->seek_cb = reinterpret_cast<off_t (*)(void*, off_t, int)>(seek_cb);
    uint64_t n = 0, pos = 0, pn = 0, ppos = 0;
    uint8_t eof = 0;
    int32_t rate = 0;
    bool ok = take(in, p, s->dec) && take(in, p, n) && p + n <= in.size();
    if (ok) { s->in.assign(in.data() + p, in.data() + p + n); p += n; }
    ok = ok && take(in, p, pos) && take(in, p, eof) && take(in, p, pn) && p + pn * 2 <= in.size();
    if (ok) { s->pcm.resize(pn); std::memcpy(s->pcm.data(), in.data() + p, pn * 2); p += pn * 2; }
    ok = ok && take(in, p, ppos) && take(in, p, rate) && take(in, p, s->frac) && take(in, p, s->last);
    if (!ok || pos > s->in.size() || ppos > s->pcm.size()) { delete s; return nullptr; }
    s->in_pos = (size_t)pos;
    s->eof = eof != 0;
    s->pcm_pos = (size_t)ppos;
    s->rate = rate;
    return s;
}

void destroy(void* host_stream) { delete static_cast<Mp3Stream*>(host_stream); }

}  // namespace mss_state

extern "C" uint32_t CCALL ASI_startup_c(void) {
    if (g_started) { g_started++; return 2; }  // ASI_ALREADY_STARTED
    g_started = 1;
    return 0;
}

extern "C" uint32_t CCALL ASI_shutdown_c(void) {
    if (!g_started) return 8;  // ASI_NOT_INIT
    g_started--;
    return 0;
}

void* ASI_stream_open_mpg123(void* user, ssize_t (*read_CB)(void*, void*, size_t), off_t (*lseek_CB)(void*, off_t, int)) {
    if (!g_started) return nullptr;
    auto* s = new Mp3Stream;
    s->user = user;
    s->read_cb = read_CB;
    s->seek_cb = lseek_CB;
    mp3dec_init(&s->dec);
    lseek_CB(user, 0, SEEK_SET);
    // The game keeps a 32-bit handle: it points at a low-memory cell holding the stream
    void** cell = static_cast<void**>(x86_malloc(sizeof(void*)));
    if (!cell) { delete s; return nullptr; }
    *cell = s;
    ss_track_mp3(cell, user, (void*)read_CB);
    return cell;
}

extern "C" uint32_t CCALL ASI_stream_close_c(void* stream) {
    if (!g_started) return 8;
    if (stream) {
        void** cell = static_cast<void**>(stream);
        ss_untrack_mp3(cell);
        delete static_cast<Mp3Stream*>(*cell);
        x86_free(cell);
    }
    return 0;
}

extern "C" int32_t CCALL ASI_stream_process_c(void* stream, void* buffer, int32_t request_size) {
    if (!g_started || !stream) return 0;
    Mp3Stream* s = static_cast<Mp3Stream*>(*static_cast<void**>(stream));
    int16_t* out = static_cast<int16_t*>(buffer);
    int32_t want = request_size / 2, done = 0;
    while (done < want) {
        if (s->pcm_pos >= s->pcm.size()) {
            if (!next_frame(s)) break;
        }
        if (s->rate == 44100) {
            size_t n = std::min<size_t>(s->pcm.size() - s->pcm_pos, (size_t)(want - done));
            std::memcpy(out + done, s->pcm.data() + s->pcm_pos, n * 2);
            s->pcm_pos += n;
            done += (int32_t)n;
            if (n) s->last = out[done - 1];
        } else {
            // linear resampling to 44100 Hz
            uint32_t step = (uint32_t)(((uint64_t)s->rate << 16) / 44100);
            while (done < want && s->pcm_pos < s->pcm.size()) {
                int a = s->last, b = s->pcm[s->pcm_pos];
                out[done++] = (int16_t)(a + (((b - a) * (int)(s->frac >> 1)) >> 15));
                s->frac += step;
                while (s->frac >= 0x10000 && s->pcm_pos < s->pcm.size()) {
                    s->frac -= 0x10000;
                    s->last = s->pcm[s->pcm_pos++];
                }
            }
        }
    }
    if (done < want) std::memset(out + done, 0, (size_t)(want - done) * 2);
    if (request_size & 1) static_cast<uint8_t*>(buffer)[request_size - 1] = 0;
    return done * 2;
}
