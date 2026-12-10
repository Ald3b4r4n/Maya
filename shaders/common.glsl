// Maya (from ThunderMan) - shared interface of the picture shaders (SDL GPU renderer, Vulkan).
//
// SDL's GPU renderer runs its own vertex shader and passes the vertex colour and
// texture coordinate; the texture being drawn is fragment sampler 0 (set 2) and
// our parameters are fragment uniform buffer 0 (set 3).
layout(location = 0) in vec4 v_color;
layout(location = 1) in vec2 v_uv;
layout(location = 0) out vec4 o_color;

layout(set = 2, binding = 0) uniform sampler2D u_tex;

layout(set = 3, binding = 0) uniform Params {
    vec4 tex;    // xy: texture size in texels, zw: size of the picture inside it
    vec4 outp;   // xy: output size in pixels, z: output/picture scale, w: effect strength
} P;

// Texel at integer coordinates, clamped to the picture (the texture is larger).
vec3 px(ivec2 c) {
    c = clamp(c, ivec2(0), ivec2(P.tex.zw) - 1);
    return texelFetch(u_tex, c, 0).rgb;
}
