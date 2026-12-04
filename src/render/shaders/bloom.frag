#version 450
// ENHANCED LIGHTING bloom (render/bloom.c), three steps on quarter-size targets:
//  mode 0: the bright parts of the game picture (4 bilinear taps = a 4x4 block), with a soft threshold
//  mode 1: a 9-tap gaussian along p1.xy (5 bilinear taps)
//  mode 2: the glow, added onto the game picture (ONE, ONE blend) - only right of p1.x (dev split screen)
//  mode 3: a full-size copy of the picture (heat haze)
layout(set = 0, binding = 0) uniform sampler2D u_tex;
layout(push_constant) uniform P {
    vec4 p0;   // source texel size x / y, mode, threshold
    vec4 p1;   // blur direction x / y (in source texels) or split x, strength, knee
} pc;
layout(location = 0) in vec2 v_uv;
layout(location = 0) out vec4 o_color;

void main()
{
    vec2 tx = pc.p0.xy;
    int mode = int(pc.p0.z + 0.5);
    if (mode == 0) {
        vec3 c = texture(u_tex, v_uv + tx * vec2(-1.0, -1.0)).rgb + texture(u_tex, v_uv + tx * vec2(1.0, -1.0)).rgb
               + texture(u_tex, v_uv + tx * vec2(-1.0, 1.0)).rgb + texture(u_tex, v_uv + tx * vec2(1.0, 1.0)).rgb;
        c *= 0.25;
        // the brightest channel decides: a saturated neon / fire glows as much as a white lamp
        float m = max(c.r, max(c.g, c.b));
        float w = smoothstep(pc.p0.w, pc.p0.w + pc.p1.w, m);
        o_color = vec4(c * w, 1.0);
    } else if (mode == 1) {
        vec2 d = pc.p1.xy * tx;
        vec3 c = texture(u_tex, v_uv).rgb * 0.2270270270;
        c += (texture(u_tex, v_uv + d * 1.3846153846).rgb + texture(u_tex, v_uv - d * 1.3846153846).rgb) * 0.3162162162;
        c += (texture(u_tex, v_uv + d * 3.2307692308).rgb + texture(u_tex, v_uv - d * 3.2307692308).rgb) * 0.0702702703;
        o_color = vec4(c, 1.0);
    } else if (mode == 3) {
        // a plain copy of the picture (the heat haze samples it, gbh.c gbh_haze), opaque
        o_color = vec4(texture(u_tex, v_uv).rgb, 1.0);
    } else {
        if (v_uv.x < pc.p1.x)
            discard;
        o_color = vec4(texture(u_tex, v_uv).rgb * pc.p1.z, 0.0);
    }
}
