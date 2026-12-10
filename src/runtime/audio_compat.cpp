// Maya - SDL2-style audio devices (callback driven) on SDL3 audio streams.
#define MAYA_AUDIO_COMPAT_IMPL
#include "sdl2_audio_compat.h"
#include <SDL3/SDL.h>

#include <mutex>
#include <vector>

namespace {

struct Dev {
    SDL_AudioStream* stream = nullptr;
    Compat_AudioSpec spec{};
    std::vector<uint8_t> chunk;
    bool user_paused = true;
};

std::mutex g_mtx;
std::vector<Dev*> g_devs;  // index + 1 = device id
bool g_paused = false;
float g_gain = 1.0f;

void SDLCALL feed(void* userdata, SDL_AudioStream* stream, int additional, int) {
    Dev* d = static_cast<Dev*>(userdata);
    while (additional > 0) {
        std::memset(d->chunk.data(), d->spec.silence, d->chunk.size());
        d->spec.callback(d->spec.userdata, d->chunk.data(), (int)d->chunk.size());
        SDL_PutAudioStreamData(stream, d->chunk.data(), (int)d->chunk.size());
        additional -= (int)d->chunk.size();
    }
}

void apply(Dev* d) {
    if (!d || !d->stream) return;
    if (d->user_paused || g_paused) SDL_PauseAudioStreamDevice(d->stream);
    else SDL_ResumeAudioStreamDevice(d->stream);
    SDL_SetAudioStreamGain(d->stream, g_gain);
}

Dev* get(Compat_AudioDeviceID id) {
    std::lock_guard<std::mutex> lk(g_mtx);
    if (id == 0 || id > g_devs.size()) return nullptr;
    return g_devs[id - 1];
}

}  // namespace

Compat_AudioDeviceID Compat_OpenAudioDevice(const char*, int, const Compat_AudioSpec* desired, Compat_AudioSpec* obtained, int) {
    if (!SDL_WasInit(SDL_INIT_AUDIO) && !SDL_InitSubSystem(SDL_INIT_AUDIO)) return 0;
    Dev* d = new Dev;
    d->spec = *desired;
    if (d->spec.format != 0x8010 && d->spec.format != 0x0008) d->spec.format = 0x8010;
    if (d->spec.channels < 1 || d->spec.channels > 2) d->spec.channels = 2;
    if (d->spec.samples == 0) d->spec.samples = 1024;
    d->spec.silence = d->spec.format == 0x0008 ? 0x80 : 0;
    d->spec.size = (uint32_t)d->spec.samples * d->spec.channels * (d->spec.format == 0x0008 ? 1 : 2);
    d->chunk.resize(d->spec.size);

    SDL_AudioSpec s3;
    s3.format = d->spec.format == 0x0008 ? SDL_AUDIO_U8 : SDL_AUDIO_S16LE;
    s3.channels = d->spec.channels;
    s3.freq = d->spec.freq;
    d->stream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &s3, feed, d);
    if (!d->stream) { delete d; return 0; }
    if (obtained) *obtained = d->spec;
    std::lock_guard<std::mutex> lk(g_mtx);
    g_devs.push_back(d);
    apply(d);
    return (Compat_AudioDeviceID)g_devs.size();
}

void Compat_CloseAudioDevice(Compat_AudioDeviceID id) {
    Dev* d = get(id);
    if (!d) return;
    SDL_DestroyAudioStream(d->stream);
    std::lock_guard<std::mutex> lk(g_mtx);
    g_devs[id - 1] = nullptr;
    delete d;
}

void Compat_PauseAudioDevice(Compat_AudioDeviceID id, int pause_on) {
    Dev* d = get(id);
    if (!d) return;
    std::lock_guard<std::mutex> lk(g_mtx);
    d->user_paused = pause_on != 0;
    apply(d);
}

void Compat_LockAudioDevice(Compat_AudioDeviceID id) {
    if (Dev* d = get(id)) SDL_LockAudioStream(d->stream);
}

void Compat_UnlockAudioDevice(Compat_AudioDeviceID id) {
    if (Dev* d = get(id)) SDL_UnlockAudioStream(d->stream);
}

void Compat_AudioSetPaused(int paused) {
    std::lock_guard<std::mutex> lk(g_mtx);
    g_paused = paused != 0;
    for (Dev* d : g_devs) apply(d);
}

void Compat_AudioSetGain(float gain) {
    std::lock_guard<std::mutex> lk(g_mtx);
    g_gain = gain;
    for (Dev* d : g_devs) apply(d);
}
