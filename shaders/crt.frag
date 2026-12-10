#version 450
// Maya (from ThunderMan) - simple CRT look: sharp horizontal sampling, gaussian scanlines
// shaped by brightness, and a soft RGB aperture-grille mask.
#include "common.glsl"

vec3 lin(vec3 c) { return c * c; }

vec3 row(int y, float x) {
    // Horizontally: sharp-bilinear between the two nearest texels.
    float xi = floor(x - 0.5);
    float t = x - 0.5 - xi;
    float scale = max(P.outp.z, 1.0);
    t = clamp((t - 0.5) * scale * 0.5 + 0.5, 0.0, 1.0);
    return mix(lin(px(ivec2(int(xi), y))), lin(px(ivec2(int(xi) + 1, y))), t);
}

void main() {
    vec2 pos = v_uv * P.tex.xy;
    float yc = pos.y - 0.5;
    int y0 = int(floor(yc));
    float dy = yc - float(y0);
    vec3 c0 = row(y0, pos.x), c1 = row(y0 + 1, pos.x);
    // Brighter lines bloom wider, like a real beam.
    vec3 w0 = exp(-pow(vec3(dy) / (0.30 + 0.20 * sqrt(c0)), vec3(2.0)));
    vec3 w1 = exp(-pow(vec3(1.0 - dy) / (0.30 + 0.20 * sqrt(c1)), vec3(2.0)));
    vec3 col = c0 * w0 + c1 * w1;

    float strength = clamp(P.outp.w, 0.0, 1.0);
    int m = int(mod(gl_FragCoord.x, 3.0));
    vec3 mask = vec3(m == 0 ? 1.0 : 0.7, m == 1 ? 1.0 : 0.7, m == 2 ? 1.0 : 0.7);
    col *= mix(vec3(1.0), mask, strength) * 1.25;
    o_color = vec4(sqrt(clamp(col, 0.0, 1.0)), 1.0) * v_color;
}
