// Maya - GPU picture shaders
#include "frontend/gpu_filters.h"
#include "frontend/gpu_shaders.h"

namespace maya {

bool GpuFilters::init(SDL_Renderer* ren, std::string& why) {
    shutdown();
    dev = static_cast<SDL_GPUDevice*>(SDL_GetPointerProperty(SDL_GetRendererProperties(ren), SDL_PROP_RENDERER_GPU_DEVICE_POINTER, nullptr));
    if (!dev) { why = "the renderer is not the GPU renderer"; return false; }
    if (!(SDL_GetGPUShaderFormats(dev) & SDL_GPU_SHADERFORMAT_SPIRV)) {
        why = std::string("GPU driver '") + SDL_GetGPUDeviceDriver(dev) + "' does not take SPIR-V";
        dev = nullptr;
        return false;
    }
    struct Src { const unsigned char* code; size_t size; SDL_GPURenderState** out; };
    const Src src[4] = {
        {gpu_shaders::xbr_spv, sizeof(gpu_shaders::xbr_spv), &xbr},
        {gpu_shaders::fsr_easu_spv, sizeof(gpu_shaders::fsr_easu_spv), &easu},
        {gpu_shaders::fsr_rcas_spv, sizeof(gpu_shaders::fsr_rcas_spv), &rcas},
        {gpu_shaders::crt_spv, sizeof(gpu_shaders::crt_spv), &crt},
    };
    for (int i = 0; i < 4; i++) {
        SDL_GPUShaderCreateInfo si{};
        si.code = src[i].code;
        si.code_size = src[i].size;
        si.entrypoint = "main";
        si.format = SDL_GPU_SHADERFORMAT_SPIRV;
        si.stage = SDL_GPU_SHADERSTAGE_FRAGMENT;
        si.num_samplers = 1;
        si.num_uniform_buffers = 1;
        sh[i] = SDL_CreateGPUShader(dev, &si);
        if (!sh[i]) { why = std::string("shader: ") + SDL_GetError(); shutdown(); return false; }
        SDL_GPURenderStateCreateInfo ci{};
        ci.fragment_shader = sh[i];
        *src[i].out = SDL_CreateGPURenderState(ren, &ci);
        if (!*src[i].out) { why = std::string("render state: ") + SDL_GetError(); shutdown(); return false; }
    }
    return true;
}

void GpuFilters::shutdown() {
    for (SDL_GPURenderState** st : {&xbr, &easu, &rcas, &crt}) {
        if (*st) SDL_DestroyGPURenderState(*st);
        *st = nullptr;
    }
    for (auto& s : sh) {
        if (s && dev) SDL_ReleaseGPUShader(dev, s);
        s = nullptr;
    }
    dev = nullptr;
}

}  // namespace maya
