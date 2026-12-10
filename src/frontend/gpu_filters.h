// Maya - GPU picture shaders (xBR, AMD FSR 1, CRT) for SDL's GPU renderer
#pragma once
#include <SDL3/SDL.h>
#include <string>

namespace maya {

struct GpuFilters {
    // Uniform block shared by all shaders (std140, see shaders/common.glsl)
    struct Params {
        float tex[4];   // texture size, picture size inside it
        float outp[4];  // output size, output/picture scale, strength
    };

    // Creates the shaders when `ren` is SDL's GPU renderer on a device that takes
    // SPIR-V (Vulkan). Returns false otherwise; `why` says what was missing.
    bool init(SDL_Renderer* ren, std::string& why);
    void shutdown();
    bool ok() const { return xbr != nullptr; }

    void set(SDL_GPURenderState* st, const Params& p) { SDL_SetGPURenderStateFragmentUniforms(st, 0, &p, sizeof(p)); }

    SDL_GPUDevice* dev = nullptr;
    SDL_GPUShader* sh[4]{};
    SDL_GPURenderState* xbr = nullptr;
    SDL_GPURenderState* easu = nullptr;
    SDL_GPURenderState* rcas = nullptr;
    SDL_GPURenderState* crt = nullptr;
};

}  // namespace maya
