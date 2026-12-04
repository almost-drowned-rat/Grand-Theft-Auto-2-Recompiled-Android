#version 450
// GTA 2 pre-transformed (D3DTLVERTEX) vertices: screen pixels + rhw.
// w = 1/rhw makes the varyings perspective-correct (D3D TEXTUREPERSPECTIVE);
// no depth: the game draws in painter's order.
// ENHANCED LIGHTING: a lit draw also carries its world position (blocks), the colour the lights scale (base,
// vertex colour x shade, 0..255), the ambient, and the indices of up to 16 lights chosen for its polygon.
layout(location = 0) in vec2 a_pos;     // game screen pixels, D3D pixel centres at integers
layout(location = 1) in float a_w;      // 1 / rhw
layout(location = 2) in vec2 a_uv;
layout(location = 3) in vec4 a_color;
layout(location = 4) in vec3 a_wpos;
layout(location = 5) in vec4 a_base;    // rgb / 255, a = 1: lit per pixel
layout(location = 6) in vec4 a_amb;     // rgb / 255
layout(location = 7) in uvec4 a_l0;     // light indices, 0xFFFF = none
layout(location = 8) in uvec4 a_l1;
layout(location = 9) in uvec4 a_l2;
layout(location = 10) in uvec4 a_l3;
layout(location = 11) in uvec4 a_l4;
layout(location = 12) in uvec4 a_l5;
layout(location = 13) in uvec4 a_l6;
layout(location = 14) in uvec4 a_l7;
layout(push_constant) uniform PC { vec4 xform; } pc;   // ndc = pos * xform.xy + xform.zw
layout(location = 0) out vec2 v_uv;
layout(location = 1) out vec4 v_color;
layout(location = 2) out vec3 v_wpos;
layout(location = 3) flat out vec4 v_base;
layout(location = 4) flat out vec4 v_amb;
layout(location = 5) flat out uvec4 v_l0;
layout(location = 6) flat out uvec4 v_l1;
layout(location = 7) out float v_ndcx;
layout(location = 8) flat out uvec4 v_l2;
layout(location = 9) flat out uvec4 v_l3;   // dev split screen (ambient alpha 254)
layout(location = 10) flat out uvec4 v_l4;
layout(location = 11) flat out uvec4 v_l5;
layout(location = 12) flat out uvec4 v_l6;
layout(location = 13) flat out uvec4 v_l7;
void main()
{
    vec2 ndc = a_pos * pc.xform.xy + pc.xform.zw;
    gl_Position = vec4(ndc * a_w, 0.0, a_w);
    v_uv = a_uv;
    v_color = a_color;
    v_wpos = a_wpos;
    v_base = a_base;
    v_amb = a_amb;
    v_l0 = a_l0;
    v_l1 = a_l1;
    v_l2 = a_l2;
    v_l3 = a_l3;
    v_l4 = a_l4;
    v_l5 = a_l5;
    v_l6 = a_l6;
    v_l7 = a_l7;
    v_ndcx = ndc.x;
}
