// Maya - the SDL2 audio calls of SR-Septerra's DirectSound, implemented on SDL3.
// This header deliberately does not include SDL: the names below are SDL2's.
#pragma once
#include <stdint.h>
#include <string.h>

typedef uint32_t Compat_AudioDeviceID;
typedef void (*Compat_AudioCallback)(void* userdata, uint8_t* stream, int len);

typedef struct Compat_AudioSpec {
    int freq;
    uint16_t format;
    uint8_t channels;
    uint8_t silence;
    uint16_t samples;
    uint32_t size;
    Compat_AudioCallback callback;
    void* userdata;
} Compat_AudioSpec;

Compat_AudioDeviceID Compat_OpenAudioDevice(const char* device, int iscapture, const Compat_AudioSpec* desired,
                                            Compat_AudioSpec* obtained, int allowed_changes);
void Compat_CloseAudioDevice(Compat_AudioDeviceID dev);
void Compat_PauseAudioDevice(Compat_AudioDeviceID dev, int pause_on);
void Compat_LockAudioDevice(Compat_AudioDeviceID dev);
void Compat_UnlockAudioDevice(Compat_AudioDeviceID dev);
// Maya: pauses every open device while the game is paused, and sets the volume (0..1)
void Compat_AudioSetPaused(int paused);
void Compat_AudioSetGain(float gain);

#ifndef MAYA_AUDIO_COMPAT_IMPL
#define SDL_AudioDeviceID Compat_AudioDeviceID
#define SDL_AudioSpec Compat_AudioSpec

typedef uint8_t Uint8;
typedef int8_t Sint8;
typedef uint16_t Uint16;
typedef int16_t Sint16;
typedef uint32_t Uint32;
typedef int32_t Sint32;
#define SDL_Swap16(x) ((uint16_t)((((uint16_t)(x)) << 8) | (((uint16_t)(x)) >> 8)))
#define AUDIO_U16LSB 0x0010
#define AUDIO_U16MSB 0x1010
#define AUDIO_S16MSB 0x9010
#define AUDIO_U8 0x0008
#define AUDIO_S8 0x8008
#define AUDIO_S16LSB 0x8010
#define AUDIO_S16SYS AUDIO_S16LSB
#define SDL_AUDIO_STOPPED 0
#define SDL_AUDIO_PLAYING 1
#define SDL_AUDIO_PAUSED 2
#define SDL_AUDIO_ALLOW_FREQUENCY_CHANGE 0x1
#define SDL_AUDIO_ALLOW_FORMAT_CHANGE 0x2
#define SDL_AUDIO_ALLOW_CHANNELS_CHANGE 0x4
#define SDL_AUDIO_ALLOW_SAMPLES_CHANGE 0x8
#define SDL_AUDIO_ALLOW_ANY_CHANGE 0xF
#define SDL_INIT_AUDIO 0x10
#define SDL_memset memset
#define SDL_memcpy memcpy

#define SDL_OpenAudioDevice Compat_OpenAudioDevice
#define SDL_CloseAudioDevice Compat_CloseAudioDevice
#define SDL_PauseAudioDevice Compat_PauseAudioDevice
#define SDL_LockAudioDevice Compat_LockAudioDevice
#define SDL_UnlockAudioDevice Compat_UnlockAudioDevice
#define SDL_InitSubSystem(x) 0
#define SDL_QuitSubSystem(x) ((void)0)

#endif
