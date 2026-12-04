#version 450
// D3D6 MODULATE / MODULATEALPHA: texture x diffuse.
// ENHANCED LIGHTING (v_base.a = 1): the diffuse comes from the game's own light formula
// (d3ddll: colour = base x sum(light colour x intensity x (radius - d) / radius) + ambient), here per pixel
// instead of per corner, plus: a light behind a wall does not light its face, and spot lights (headlights).
layout(location = 0) in vec2 v_uv;
layout(location = 1) in vec4 v_color;
layout(location = 2) in vec3 v_wpos;
layout(location = 3) flat in vec4 v_base;
layout(location = 4) flat in vec4 v_amb;
layout(location = 5) flat in uvec4 v_l0;
layout(location = 6) flat in uvec4 v_l1;
layout(location = 8) flat in uvec4 v_l2;
layout(location = 9) flat in uvec4 v_l3;
layout(location = 10) flat in uvec4 v_l4;
layout(location = 11) flat in uvec4 v_l5;
layout(location = 12) flat in uvec4 v_l6;
layout(location = 13) flat in uvec4 v_l7;
layout(location = 7) in float v_ndcx;
layout(location = 0) out vec4 o_color;
layout(set = 0, binding = 0) uniform sampler2D u_tex;
struct Light { vec4 pos_r; vec4 col_inv; vec4 spot; };   // xyz radius | rgb x intensity, 1 / radius | dir, cos (< -1: point)
layout(std430, set = 1, binding = 0) readonly buffer Lights { Light l[]; } u_l;

vec3 one(uint i, vec3 p, vec3 n)
{
    if (i == 0xFFFFu)
        return vec3(0.0);
    Light L = u_l.l[i];
    if (L.spot.w < -15.0)   // the sun (gbh.c synth_begin): directional, spot.xyz = toward the sun; soft on the far side
        return L.col_inv.rgb * clamp(dot(n, L.spot.xyz) * 0.8 + 0.2, 0.0, 1.0);
    vec3 d = p - L.pos_r.xyz;
    float dist = length(d);
    float f = max(L.pos_r.w - dist, 0.0) * L.col_inv.w;
    if (f <= 0.0)
        return vec3(0.0);
    vec3 to = dist > 1e-4 ? -d / dist : vec3(0.0, 0.0, 1.0);
    // a face turned away from the light (a wall's far side): fade out over a small angle, so no light shines through
    f *= clamp(dot(n, to) * 4.0 + 1.0, 0.0, 1.0);
    // spot.w: -2 point (the game's, linear fall-off); -3 the port's soft point; below -8: the port's soft spot with
    // the cone's cos = spot.w + 10; -1..1: a linear spot
    float cw = L.spot.w;
    if (cw < -2.5 && cw > -8.0)                            // soft points only: spots keep the linear fall-off
        f *= f;
    if (cw > -2.5 && cw < -1.5) {
        // the game's point lights (street lamps, neon): a natural pool - bright under the lamp, then a soft
        // inverse-square-like fade that reaches zero at the game's radius (maintainer 2026-12-02: the linear
        // fall-off looked like a flat stencilled disc); exactly the same light in total (integral over the disc)
        float t = dist * L.col_inv.w;                       // 0 at the lamp, 1 at the radius
        float w = 1.0 - t * t;
        f = w * w / (1.0 + t * t) * 1.223 * clamp(dot(n, to) * 4.0 + 1.0, 0.0, 1.0);   // same light in total as linear
    }
    if (cw < -8.0) {                                       // the port's headlights: an oval pool on the road
        cw += 10.0;
        float r = L.pos_r.w;
        float along = dot(d, L.spot.xyz);                   // ahead of the lamp
        float across = length(d - L.spot.xyz * along);
        // the pool: an ellipse whose centre lies ahead of the lamp, narrow at the lamp and round at its end
        float u = (along - 0.45 * r) / (0.55 * r), v = across / (0.12 * r + 0.32 * max(along, 0.0));
        float q = u * u + v * v;
        float pool = clamp(1.0 - q, 0.0, 1.0);
        pool *= pool;
        // brighter near the lamp, as light falls off with distance
        pool *= 1.0 / (1.0 + 2.5 * max(along, 0.0) / r);
        float c = dot(-to, L.spot.xyz);
        pool *= smoothstep(cw - 0.25, cw + 0.1, c);         // nothing behind the lamp
        return L.col_inv.rgb * pool * 1.8 * clamp(dot(n, to) * 4.0 + 1.0, 0.0, 1.0);
    }
    if (cw > -1.5) {                                        // spot: brightest on the axis, soft to the cone's edge
        float c = dot(-to, L.spot.xyz);
        f *= smoothstep(cw, cw + (1.0 - cw) * 0.2, c);
    }
    return L.col_inv.rgb * f;
}

void main()
{
    vec4 t = texture(u_tex, v_uv);
    if (v_base.a < 0.5 || (v_amb.a < 0.999 && v_ndcx < 0.0)) {   // unlit, or the dev split screen's left half
        o_color = t * v_color;
        if (v_base.a > 0.2)   // the port's added flame glow (gbh.c, base alpha 0x40): only the sprite's own texels
            o_color.rgb *= t.a;
        return;
    }
    vec3 n = cross(dFdx(v_wpos), dFdy(v_wpos));
    float nl = length(n);
    n = nl > 1e-12 ? n / nl : vec3(0.0, 0.0, 1.0);
    vec3 s = one(v_l0.x, v_wpos, n) + one(v_l0.y, v_wpos, n) + one(v_l0.z, v_wpos, n) + one(v_l0.w, v_wpos, n)
           + one(v_l1.x, v_wpos, n) + one(v_l1.y, v_wpos, n) + one(v_l1.z, v_wpos, n) + one(v_l1.w, v_wpos, n)
           + one(v_l2.x, v_wpos, n) + one(v_l2.y, v_wpos, n) + one(v_l2.z, v_wpos, n) + one(v_l2.w, v_wpos, n)
           + one(v_l3.x, v_wpos, n) + one(v_l3.y, v_wpos, n) + one(v_l3.z, v_wpos, n) + one(v_l3.w, v_wpos, n);
    // 16 more (a jam's headlights next to street lamps); the list ends at the first unused slot
    if (v_l4.x != 0xFFFFu)
        s += one(v_l4.x, v_wpos, n) + one(v_l4.y, v_wpos, n) + one(v_l4.z, v_wpos, n) + one(v_l4.w, v_wpos, n)
           + one(v_l5.x, v_wpos, n) + one(v_l5.y, v_wpos, n) + one(v_l5.z, v_wpos, n) + one(v_l5.w, v_wpos, n)
           + one(v_l6.x, v_wpos, n) + one(v_l6.y, v_wpos, n) + one(v_l6.z, v_wpos, n) + one(v_l6.w, v_wpos, n)
           + one(v_l7.x, v_wpos, n) + one(v_l7.y, v_wpos, n) + one(v_l7.z, v_wpos, n) + one(v_l7.w, v_wpos, n);
    vec3 c = clamp(v_base.rgb * s + v_amb.rgb, 0.0, 1.0);
    o_color = t * vec4(c, v_color.a);
    if (v_base.a < 0.9) {
        // a neon sign (base alpha 0xC0): its bright saturated texels glow in their own colour, day and night (the
        // same test as gbh.c neon_texel, soft at the edge)
        float m = max(t.r, max(t.g, t.b)), sat = (m - min(t.r, min(t.g, t.b))) / max(m, 1e-4);
        float e = smoothstep(0.42, 0.55, m) * smoothstep(0.45, 0.6, sat);
        o_color.rgb = max(o_color.rgb, t.rgb * e);
    }
}
