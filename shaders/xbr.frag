#version 450
// Maya (from ThunderMan) - xBR level 2 pixel-art upscaler, single pass.
// Algorithm by Hyllian (xBR, MIT licence); this is an independent GLSL
// implementation of the level-2 rules with anti-aliased edges.
#include "common.glsl"

const vec4 Ao = vec4( 1.0, -1.0, -1.0,  1.0);
const vec4 Bo = vec4( 1.0,  1.0, -1.0, -1.0);
const vec4 Co = vec4( 1.5,  0.5, -0.5,  0.5);
const vec4 Ax = vec4( 1.0, -1.0, -1.0,  1.0);
const vec4 Bx = vec4( 0.5,  2.0, -0.5, -2.0);
const vec4 Cx = vec4( 1.0,  1.0, -0.5,  0.0);
const vec4 Ay = vec4( 1.0, -1.0, -1.0,  1.0);
const vec4 By = vec4( 2.0,  0.5, -2.0, -0.5);
const vec4 Cy = vec4( 2.0,  0.0, -1.0,  0.5);
const vec4 Ci = vec4(0.25);

const vec3 kY = vec3(0.2126, 0.7152, 0.0722) * 48.0;  // luma, scaled so 15 is "similar"
const float kEq = 15.0;
const float kLv2 = 2.0;

vec4 luma4(vec3 a, vec3 b, vec3 c, vec3 d) { return vec4(dot(a, kY), dot(b, kY), dot(c, kY), dot(d, kY)); }
vec4 df(vec4 a, vec4 b) { return abs(a - b); }
vec4 eq(vec4 a, vec4 b) { return step(df(a, b), vec4(kEq)); }
vec4 neq(vec4 a, vec4 b) { return 1.0 - eq(a, b); }
vec4 ne(vec4 a, vec4 b) { return vec4(notEqual(a, b)); }
vec4 wd(vec4 a, vec4 b, vec4 c, vec4 d, vec4 e, vec4 f, vec4 g, vec4 h) {
    return df(a, b) + df(a, c) + df(d, e) + df(d, f) + 4.0 * df(g, h);
}
float cdist(vec3 a, vec3 b) { vec3 d = abs(a - b); return d.r + d.g + d.b; }

void main() {
    vec2 pos = v_uv * P.tex.xy;          // in source texels
    ivec2 e0 = ivec2(floor(pos));
    vec2 fp = fract(pos);

    //      A1 B1 C1
    //   A0  A  B  C C4
    //   D0  D  E  F F4
    //   G0  G  H  I I4
    //      G5 H5 I5
    vec3 A1 = px(e0 + ivec2(-1, -2)), B1 = px(e0 + ivec2(0, -2)), C1 = px(e0 + ivec2(1, -2));
    vec3 A0 = px(e0 + ivec2(-2, -1)), A = px(e0 + ivec2(-1, -1)), B = px(e0 + ivec2(0, -1)), C = px(e0 + ivec2(1, -1)), C4 = px(e0 + ivec2(2, -1));
    vec3 D0 = px(e0 + ivec2(-2, 0)), D = px(e0 + ivec2(-1, 0)), E = px(e0), F = px(e0 + ivec2(1, 0)), F4 = px(e0 + ivec2(2, 0));
    vec3 G0 = px(e0 + ivec2(-2, 1)), G = px(e0 + ivec2(-1, 1)), H = px(e0 + ivec2(0, 1)), I = px(e0 + ivec2(1, 1)), I4 = px(e0 + ivec2(2, 1));
    vec3 G5 = px(e0 + ivec2(-1, 2)), H5 = px(e0 + ivec2(0, 2)), I5 = px(e0 + ivec2(1, 2));

    // Each vector lane is one corner of E: x bottom-right, y top-right, z top-left, w bottom-left.
    vec4 b = luma4(B, D, H, F);
    vec4 c = luma4(C, A, G, I);
    vec4 e = vec4(dot(E, kY));
    vec4 d = b.yzwx, f = b.wxyz, g = c.zwxy, h = b.zwxy, i = c.wxyz;
    vec4 i4 = luma4(I4, C1, A0, G5);
    vec4 i5 = luma4(I5, C4, A1, G0);
    vec4 h5 = luma4(H5, F4, B1, D0);
    vec4 f4 = h5.yzwx;

    float scale = max(P.outp.z, 1.0);
    vec4 delta = vec4(1.0 / scale);
    vec4 deltaL = vec4(0.5, 1.0, 0.5, 1.0) / scale;
    vec4 deltaU = deltaL.yxwz;

    vec4 fx = Ao * fp.y + Bo * fp.x;
    vec4 fx_left = Ax * fp.y + Bx * fp.x;
    vec4 fx_up = Ay * fp.y + By * fp.x;

    vec4 irlv0 = ne(e, f) * ne(e, h);
    vec4 irlv1 = irlv0 * clamp(neq(f, b) * neq(h, d) + eq(e, i) * neq(f, i4) * neq(h, i5) + eq(e, g) + eq(e, c), 0.0, 1.0);
    vec4 irlv2_left = ne(e, g) * ne(d, g);
    vec4 irlv2_up = ne(e, c) * ne(b, c);

    vec4 fx45i = clamp((fx + delta - Co - Ci) / (2.0 * delta), 0.0, 1.0);
    vec4 fx45 = clamp((fx + delta - Co) / (2.0 * delta), 0.0, 1.0);
    vec4 fx30 = clamp((fx_left + deltaL - Cx) / (2.0 * deltaL), 0.0, 1.0);
    vec4 fx60 = clamp((fx_up + deltaU - Cy) / (2.0 * deltaU), 0.0, 1.0);

    vec4 wd1 = wd(e, c, g, i, h5, f4, h, f);
    vec4 wd2 = wd(h, d, i5, f, i4, b, e, i);

    vec4 edri = step(wd1, wd2) * irlv0;
    vec4 edr = step(wd1 + 0.1, wd2) * irlv1;
    vec4 edr_left = step(kLv2 * df(f, g), df(h, c)) * irlv2_left * edr;
    vec4 edr_up = step(kLv2 * df(h, c), df(f, g)) * irlv2_up * edr;

    fx45 *= edr;
    fx30 *= edr_left;
    fx60 *= edr_up;
    fx45i *= edri;

    vec4 px_ = step(df(e, f), df(e, h));  // 1: blend towards F, 0: towards H
    vec4 m = max(max(fx30, fx60), max(fx45, fx45i));

    vec3 res1 = E;
    res1 = mix(res1, mix(H, F, px_.x), m.x);
    res1 = mix(res1, mix(B, D, px_.z), m.z);
    vec3 res2 = E;
    res2 = mix(res2, mix(F, B, px_.y), m.y);
    res2 = mix(res2, mix(D, H, px_.w), m.w);
    vec3 res = mix(res1, res2, step(cdist(E, res1), cdist(E, res2)));

    o_color = vec4(res, 1.0) * v_color;
}
