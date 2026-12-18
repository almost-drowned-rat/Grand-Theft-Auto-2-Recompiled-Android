/*
 * GTA 2 Recompiled - ENHANCED LIGHTING bloom (docs/re/lighting.md): lamps, neon, fire, explosions and headlight
 * lamps glow softly past their edges. The world only: it runs at the world's end (gbh_daynight_world_end), before
 * the HUD is drawn, so text, bars and the radar stay sharp.
 *
 * Steps, on two quarter-size targets of the game picture:
 *   1. bright pass: the picture's bright parts (soft threshold on the brightest channel) into A
 *   2. blur: A -> B horizontally, B -> A vertically, twice (a wide, soft glow)
 *   3. composite: A added onto the game picture (ONE, ONE)
 * The game picture's render pass is ended for it and opened again (load) afterwards; the batch is flushed first.
 */
#include "gta2_render.h"

#include <string.h>

static const uint32_t k_bvs[] =
#include "shaders/bloom_vert.spv.h"
    ;
static const uint32_t k_bfs[] =
#include "shaders/bloom_frag.spv.h"
    ;

static wr_vk_target *g_a, *g_b;
static uint32_t g_bw, g_bh;
static VkPipelineLayout g_blayout;
static VkPipeline g_copy, g_add, g_copy4;
static wr_vk_target *g_c;   /* heat haze: a full-size copy of the picture */
static int g_ready, g_failed;

typedef struct { float p0[4], p1[4]; } bloom_pc;

static VkPipeline make_pipe(VkShaderModule vs, VkShaderModule fs, int add)   /* add 2: plain, alpha written too */
{
    VkPipelineShaderStageCreateInfo st[2] = {
        { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, NULL, 0, VK_SHADER_STAGE_VERTEX_BIT, vs, "main", NULL },
        { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, NULL, 0, VK_SHADER_STAGE_FRAGMENT_BIT, fs, "main", NULL },
    };
    VkPipelineVertexInputStateCreateInfo vi = { VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO };
    VkPipelineInputAssemblyStateCreateInfo ia = { VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO };
    ia.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    VkPipelineViewportStateCreateInfo vp = { VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO };
    vp.viewportCount = 1;
    vp.scissorCount = 1;
    VkPipelineRasterizationStateCreateInfo rs = { VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO };
    rs.polygonMode = VK_POLYGON_MODE_FILL;
    rs.cullMode = VK_CULL_MODE_NONE;
    rs.lineWidth = 1.0f;
    VkPipelineMultisampleStateCreateInfo ms = { VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO };
    ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
    VkPipelineDepthStencilStateCreateInfo ds = { VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO };
    VkDynamicState dyn[2] = { VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR };
    VkPipelineDynamicStateCreateInfo dy = { VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO };
    dy.dynamicStateCount = 2;
    dy.pDynamicStates = dyn;
    VkPipelineColorBlendAttachmentState ba = { 0 };
    ba.colorWriteMask = add == 2 ? 0xF : 0x7;   /* rgb: the game picture's alpha stays */
    if (add == 2)
        add = 0;
    if (add) {
        ba.blendEnable = VK_TRUE;
        ba.colorBlendOp = ba.alphaBlendOp = VK_BLEND_OP_ADD;
        ba.srcColorBlendFactor = ba.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
        ba.dstColorBlendFactor = ba.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
    }
    VkPipelineColorBlendStateCreateInfo cb = { VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO };
    cb.attachmentCount = 1;
    cb.pAttachments = &ba;
    VkGraphicsPipelineCreateInfo ci = { VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO };
    ci.stageCount = 2;
    ci.pStages = st;
    ci.pVertexInputState = &vi;
    ci.pInputAssemblyState = &ia;
    ci.pViewportState = &vp;
    ci.pRasterizationState = &rs;
    ci.pMultisampleState = &ms;
    ci.pDepthStencilState = &ds;
    ci.pColorBlendState = &cb;
    ci.pDynamicState = &dy;
    ci.layout = g_blayout;
    ci.renderPass = g_vk.target_clear;
    VkPipeline p = VK_NULL_HANDLE;
    if (vkCreateGraphicsPipelines(g_vk.dev, VK_NULL_HANDLE, 1, &ci, NULL, &p) != VK_SUCCESS)
        return VK_NULL_HANDLE;
    return p;
}

static int bloom_init(void)
{
    if (g_ready)
        return 1;
    if (g_failed || !g_gfx.vk)
        return 0;
    g_failed = 1;   /* until everything is there */
    VkPushConstantRange pc = { VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(bloom_pc) };
    VkPipelineLayoutCreateInfo li = { VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO };
    li.setLayoutCount = 1;
    li.pSetLayouts = &g_vk.tex_layout;
    li.pushConstantRangeCount = 1;
    li.pPushConstantRanges = &pc;
    if (vkCreatePipelineLayout(g_vk.dev, &li, NULL, &g_blayout) != VK_SUCCESS)
        return 0;
    VkShaderModule vs = wr_vk_shader(k_bvs, sizeof k_bvs), fs = wr_vk_shader(k_bfs, sizeof k_bfs);
    g_copy = make_pipe(vs, fs, 0);
    g_add = make_pipe(vs, fs, 1);
    g_copy4 = make_pipe(vs, fs, 2);
    vkDestroyShaderModule(g_vk.dev, vs, NULL);
    vkDestroyShaderModule(g_vk.dev, fs, NULL);
    if (!g_copy || !g_add || !g_copy4) {
        wr_log("bloom: pipeline creation failed - no bloom");
        return 0;
    }
    g_failed = 0;
    g_ready = 1;
    return 1;
}

static int bloom_targets(void)
{
    uint32_t w = (g_gfx.tw + 3) / 4, h = (g_gfx.th + 3) / 4;
    if (g_a && g_bw == w && g_bh == h)
        return 1;
    if (g_a) wr_vk_target_destroy(g_a);
    if (g_b) wr_vk_target_destroy(g_b);
    g_a = wr_vk_target_create(w, h, g_gfx.linear);
    g_b = wr_vk_target_create(w, h, g_gfx.linear);
    g_bw = w;
    g_bh = h;
    return g_a && g_b;
}

static void pass(VkCommandBuffer cmd, wr_vk_target *dst, VkPipeline pipe, VkDescriptorSet src, const bloom_pc *p,
                 uint32_t w, uint32_t h)
{
    VkViewport v = { 0, 0, (float)w, (float)h, 0, 1 };
    VkRect2D sc = { { 0, 0 }, { w, h } };
    if (dst)
        wr_vk_target_begin(dst, 1, NULL);
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipe);
    vkCmdSetViewport(cmd, 0, 1, &v);
    vkCmdSetScissor(cmd, 0, 1, &sc);
    vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, g_blayout, 0, 1, &src, 0, NULL);
    vkCmdPushConstants(cmd, g_blayout, VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof *p, p);
    vkCmdDraw(cmd, 3, 1, 0, 0);
    if (dst)
        wr_vk_target_end();
}

/* the world is drawn: its glow onto the picture (split: 0 = everywhere, 0.5 = the right half only) */
void gbh_bloom_world(float split, float dark)
{
    VkCommandBuffer cmd = g_gfx.cmd;
    if (!cmd || !g_gfx.target || !g_gfx.in_target || !bloom_init() || !bloom_targets())
        return;
    gbh_flush();
    wr_vk_target_end();
    g_gfx.in_target = 0;

    bloom_pc p;
    memset(&p, 0, sizeof p);
    /* 1. bright pass: full picture -> A (quarter size); tx = one source texel */
    p.p0[0] = 1.0f / (float)g_gfx.tw;
    p.p0[1] = 1.0f / (float)g_gfx.th;
    p.p0[2] = 0;
    /* (maintainer 2026-12-03: fit every time of day) by day only the brightest things glow, and less: the threshold
     * rises from 0.62 at night to 0.9 in full daylight, the strength falls to 40 % (dark = 1 night .. 0 day) */
    if (dark < 0) dark = 0;
    if (dark > 1) dark = 1;
    p.p0[3] = 0.62f + 0.28f * (1.0f - dark);   /* threshold on the brightest channel */
    p.p1[3] = 0.3f;    /* soft knee */
    pass(cmd, g_a, g_copy, g_gfx.target->set, &p, g_bw, g_bh);
    /* 2. blur twice: A -> B (x), B -> A (y), the second round wider */
    p.p0[0] = 1.0f / (float)g_bw;
    p.p0[1] = 1.0f / (float)g_bh;
    p.p0[2] = 1;
    for (int r = 0; r < 2; r++) {
        float s = r ? 1.25f : 0.75f;   /* (maintainer 2026-12-02: the flamethrower's glow was too big) */
        p.p1[0] = s; p.p1[1] = 0;
        pass(cmd, g_b, g_copy, g_a->set, &p, g_bw, g_bh);
        p.p1[0] = 0; p.p1[1] = s;
        pass(cmd, g_a, g_copy, g_b->set, &p, g_bw, g_bh);
    }
    /* 3. composite: A onto the game picture (its pass opened again, load) */
    if (!gfx_begin_drawing())
        return;
    p.p0[2] = 2;
    p.p1[0] = split;
    p.p1[2] = 0.6f * (0.4f + 0.6f * dark);   /* strength */
    pass(cmd, NULL, g_add, g_a->set, &p, g_gfx.tw, g_gfx.th);
}

/* PAUSE BACKGROUND BLURRED (maintainer 2026-12-18: the game blurred behind the menu): the picture drawn so far, blurred
 * in place - shrunk to a quarter (4 taps each), blurred three rounds (wider each time), laid back over the whole picture
 * (rgb, no blend; the quarter's bilinear upscale smooths it further). The picture's pass is ended and opened again. */
void gbh_blur_scene(void)
{
    VkCommandBuffer cmd = g_gfx.cmd;
    if (!cmd || !g_gfx.target || !g_gfx.in_target || !bloom_init() || !bloom_targets())
        return;
    gbh_flush();
    wr_vk_target_end();
    g_gfx.in_target = 0;
    bloom_pc p;
    memset(&p, 0, sizeof p);
    p.p0[0] = 1.0f / (float)g_gfx.tw;   /* shrink: the bright pass with no threshold = a plain 4-tap average */
    p.p0[1] = 1.0f / (float)g_gfx.th;
    p.p0[2] = 0;
    p.p0[3] = -1.0f;
    p.p1[3] = 0.001f;
    pass(cmd, g_a, g_copy, g_gfx.target->set, &p, g_bw, g_bh);
    p.p0[0] = 1.0f / (float)g_bw;
    p.p0[1] = 1.0f / (float)g_bh;
    p.p0[2] = 1;
    p.p0[3] = 0;
    p.p1[3] = 0;
    for (int r = 0; r < 3; r++) {
        float s = 1.0f + 0.75f * (float)r;
        p.p1[0] = s; p.p1[1] = 0;
        pass(cmd, g_b, g_copy, g_a->set, &p, g_bw, g_bh);
        p.p1[0] = 0; p.p1[1] = s;
        pass(cmd, g_a, g_copy, g_b->set, &p, g_bw, g_bh);
    }
    if (!gfx_begin_drawing())
        return;
    memset(&p, 0, sizeof p);
    p.p0[2] = 3;   /* a plain copy, over the picture */
    pass(cmd, NULL, g_copy, g_a->set, &p, g_gfx.tw, g_gfx.th);
}

/* ENHANCED LIGHTING heat haze (gbh.c gbh_haze): the world's picture so far, copied full size, for the haze to sample
 * with a wobble; NULL = none. The game picture's pass is ended for the copy and opened again (load). */
VkDescriptorSet gbh_scene_copy(void)
{
    VkCommandBuffer cmd = g_gfx.cmd;
    if (!cmd || !g_gfx.target || !g_gfx.in_target || !bloom_init())
        return VK_NULL_HANDLE;
    static uint32_t cw, ch;
    if (!g_c || cw != g_gfx.tw || ch != g_gfx.th) {
        if (g_c)
            wr_vk_target_destroy(g_c);
        g_c = wr_vk_target_create(g_gfx.tw, g_gfx.th, g_gfx.linear);
        cw = g_gfx.tw;
        ch = g_gfx.th;
        if (!g_c)
            return VK_NULL_HANDLE;
    }
    gbh_flush();
    wr_vk_target_end();
    g_gfx.in_target = 0;
    bloom_pc p;
    memset(&p, 0, sizeof p);
    p.p0[2] = 3;
    pass(cmd, g_c, g_copy4, g_gfx.target->set, &p, g_gfx.tw, g_gfx.th);
    if (!gfx_begin_drawing())
        return VK_NULL_HANDLE;
    return g_c->set;
}
