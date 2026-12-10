#version 450
// Maya (from ThunderMan) - AMD FidelityFX Super Resolution 1.0, RCAS (robust contrast
// adaptive sharpening) pass. Port of the reference FsrRcasF from ffx_fsr1.h
// (Copyright (c) 2021 Advanced Micro Devices, Inc., MIT licence), fp32 path.
// Runs on the EASU output, so the texture and the picture have the same size.
#include "common.glsl"

const float kRcasLimit = 0.25 - (1.0 / 16.0);

void main() {
    ivec2 sp = ivec2(floor(v_uv * P.tex.xy));
    //    b
    //  d e f
    //    h
    vec3 b = px(sp + ivec2(0, -1));
    vec3 d = px(sp + ivec2(-1, 0));
    vec3 e = px(sp);
    vec3 f = px(sp + ivec2(1, 0));
    vec3 h = px(sp + ivec2(0, 1));

    vec3 mn4 = min(min(b, d), min(f, h));
    vec3 mx4 = max(max(b, d), max(f, h));
    // Largest negative lobe that neither clips to black nor to white.
    vec3 hitMin = min(mn4, e) / max(4.0 * mx4, vec3(1e-5));
    vec3 hitMax = (1.0 - max(mx4, e)) / min(4.0 * min(mn4, e) - 4.0, vec3(-1e-5));
    vec3 lobeRGB = max(-hitMin, hitMax);
    float sharp = exp2(-P.outp.w);  // w: sharpness in stops, 0 = strongest
    float lobe = max(-kRcasLimit, min(max(lobeRGB.r, max(lobeRGB.g, lobeRGB.b)), 0.0)) * sharp;
    float rcpL = 1.0 / (4.0 * lobe + 1.0);
    vec3 pix = (lobe * (b + d + h + f) + e) * rcpL;
    o_color = vec4(clamp(pix, 0.0, 1.0), 1.0) * v_color;
}
