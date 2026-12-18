/*
 * GTA 2 Recompiled - native d3ddll.dll (gbh_*), see docs/re/gbh_api.md.
 *
 * The original is a DirectX 6 renderer of pre-transformed D3DTLVERTEX
 * polygons: no z-buffer (painter's order), perspective-correct texturing,
 * three blend modes, 8-bit paletted textures in power-of-two cache slots,
 * CPU point lighting. This reproduces its behaviour on the winrecomp Vulkan
 * 1.1 backend, including what it writes back into the caller's vertex array
 * (rhw, colours, normalised UVs, tile UV permutation, sprite vertices) and
 * the FPU control word it sets for the whole process.
 *
 * Draws are batched: consecutive polygons with the same texture, sampler and
 * blend mode become one vkCmdDraw.
 */
#include "gta2_render.h"
#include "../gta2_options.h"
#include "../gta2_daynight.h"
#include "../gta2_gameplay.h"
#include "../mods/gta2_mods.h"   /* a renderer mod (RTX Remix) gets every call too: g_mod_r */

#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

static const uint32_t k_vs[] =
#include "shaders/gbh_vert.spv.h"
;
static const uint32_t k_fs[] =
#include "shaders/gbh_frag.spv.h"
;

/* ---- state ---------------------------------------------------------------------------------- */

/* BLEND_ACC: alpha blending into the fog layer (colour premultiplied, alpha = coverage, from a clear target);
 * BLEND_PREMUL: that layer over the picture (ONE, 1 - alpha; the picture's alpha stays) - together exactly the same
 * picture as blending each wisp onto it directly */
enum { BLEND_OPAQUE, BLEND_ALPHA, BLEND_ADD, BLEND_ACC, BLEND_PREMUL, BLEND_N };

/* wx..l: ENHANCED LIGHTING only (base alpha 255 = lit per pixel; zero for everything else) */
typedef struct gvert {
    float x, y, w, u, v;
    uint32_t rgba;
    float wx, wy, wz;
    uint32_t base, amb;       /* RGBA bytes: the colour the lights scale (x shade), the ambient */
    uint16_t l[32];           /* light indices in this frame's light buffer, 0xFFFF = none */
} gvert;

typedef struct gpal { uint32_t rgba[256]; } gpal;

typedef struct gtex {
    uint32_t va;               /* guest GBH_Texture */
    uint16_t w, h;
    uint32_t pixels;           /* guest 8-bit indices, pitch 256 */
    gpal *pal;
    uint32_t size;             /* cache class edge (pow2) */
    float inv_size;
    wr_vk_texture *vk;
    int dirty;
    uint64_t used_frame;
    float avg[3];              /* ENHANCED LIGHTING: mean colour of the visible texels (0..1), for glows */
    uint32_t mean;             /* the plain mean colour of the visible texels (RGBA bytes): a car's paint, for DEBRIS */
    int sprite;                /* ENHANCED LIGHTING: the style's sprite drawn (-1 none / not found), for pixels */
    uint32_t sprite_px;        /* the pixel pointer sprite was looked up for */
    int neon;                  /* ENHANCED LIGHTING: a lit sign (bright saturated colours on a dark ground) */
    float neon_rgb[3];         /* the glowing texels' colour x their share of the texture */
} gtex;

#define MAX_PALS 16384
static gpal *g_pals[MAX_PALS];

/* guest GBH_Texture address -> host record: open addressing, grows at 50 %
 * load (GTA 2 registers thousands of textures per level). */
static gtex **g_tex_hash;
static uint32_t g_tex_cap, g_ntex, g_ntomb;
#define TOMB ((gtex *)1)

typedef struct light {
    uint32_t packed;
    float intensity, radius, radius2, inv_radius;
    float x, y, z;
    float r, g, b;
    float dx, dy, dz, cosc;   /* ENHANCED LIGHTING spot (headlights): direction, cos of the half angle; cosc < -1 = point */
    int gpu;                  /* its index in the frame's light buffer ... */
    uint64_t gpu_key;         /* ... of this frame */
} light;
static light g_lights[256];
static int g_nlights;
static float g_ambient = 51.0f;
/* DAY / NIGHT (gta2_daynight.c): set per frame in gbh_SetAmbient; g_dn = the cycle changes this frame's light */
static int g_dn;
static float g_dn_amb[3];
static uint64_t g_dn_frame;   /* the frame it was set in: menus never call SetAmbient, so it must not linger */
static uint64_t g_dn_end_frame = ~0ull;   /* world_end's frame: the HUD's own SetAmbient(1.0) stays untouched */
static int g_trace = -1;   /* WR_GBH_TRACE=<frame>: every draw of that frame into the log */
void gbh_bloom_world(float split, float dark);   /* bloom.c */
/* how dark the world is this frame: 1 night .. 0 full daylight, from the world's ambient (DAY / NIGHT's or the
 * level's own); the port's effects follow it so they fit every time of day (maintainer 2026-12-03) */
/* the sun (ENHANCED with DAY / NIGHT, maintainer 2026-12-03: the day looked flat and empty): strength 0..1 and the
 * direction toward it (map x east, y south, z up), set with the ambient; the ambient is lowered by what the sun adds */
static float g_sun, g_sun_dir[3], g_sun_rgb[3];
static float g_dark = 1.0f;
static int g_split;                 /* dev GTA2_LIGHTING=3: split screen, ORIGINAL left, ENHANCED right */

static uint64_t g_fit_frame;   /* (defined below) */
static int fit_solve(void);
void gta2_carfire_draw(void);   /* gta2_carfire.c */
void gta2_fx_draw(void);        /* gta2_fx.c */
void gta2_blast_draw(void);     /* gta2_blast.c */
int gta2_carfire_haze(float (*out)[5], int max);   /* gta2_carfire.c */
void gbh_haze(const float (*src)[5], int n);
void gta2_fog_draw(void);       /* gta2_fog.c */


static float g_world_light[3] = { 1, 1, 1 };   /* the world's light of this frame, kept at its end (WEATHER) */

void gbh_daynight_world_end(void)
{
    for (int c = 0; c < 3; c++) {
        float a = g_dn && g_dn_frame == g_gfx.frames ? g_dn_amb[c] : g_ambient;
        g_world_light[c] = (a < 0 ? 0 : a > 255 ? 255 : a) / 255.0f;
    }
    g_dn = 0;
    /* ENHANCED LIGHTING: the car fires' smoke, embers and sparks over the world, under the glow */
    if (gbh_lighting_enhanced() && g_fit_frame == g_gfx.frames && fit_solve()) {
        gta2_carfire_draw();
        if (!g_mod_r) {   /* the fires shimmer (the picture under the smoke, embers on top); a renderer mod: its own */
            float hz[24][5];
            int nh = gta2_carfire_haze(hz, 24);
            gbh_haze((const float (*)[5])hz, nh);
        }
        gta2_fx_draw();   /* embers over the smoke */
        gta2_blast_draw();   /* after a blast: its smoke cloud, the debris in the air (gta2_blast.c) */
    }
    /* WEATHER > FOG (gta2_fog.c): over the world, under the glow and the HUD, in any LIGHTING */
    if (g_fit_frame == g_gfx.frames && fit_solve())
        gta2_fog_draw();
    g_dn_end_frame = g_gfx.frames;
    /* ENHANCED LIGHTING: the world's glow, before the HUD (dev split screen: the right half only); a renderer mod
     * has its own */
    if (!g_mod_r && gbh_lighting_enhanced() && !getenv("GTA2_NOBLOOM"))
        gbh_bloom_world(g_split ? 0.5f : 0.0f, g_dark);
    if (g_trace > 0 && (uint32_t)g_trace == (uint32_t)g_gfx.frames)
        wr_log("trace: DAY / NIGHT world end (HUD next)");
}

static float g_win[4];             /* SetWindow reject rect: left, top, right, bottom */
static uint32_t g_globals;         /* guest GBH_Globals (0xA0 bytes) */
static uint16_t g_serial;
static uint16_t g_saved_cw;

/* ENHANCED LIGHTING (docs/re/lighting.md): the lights per pixel on the GPU */
#define GPU_LIGHTS 4096
typedef struct glight { float pos_r[4], col_inv[4], spot[4]; } glight;
static wr_vk_buffer g_lbuf[WR_VK_FRAMES];
static VkDescriptorSetLayout g_lset_layout;
static VkDescriptorPool g_lpool;
static VkDescriptorSet g_lset[WR_VK_FRAMES];
static uint64_t g_lkey = ~0ull;   /* the frame the buffer is filled for */
static uint32_t g_lgpu_n;

/* Vulkan */
static VkPipelineLayout g_layout;
static VkPipeline g_pipes[BLEND_N];
static wr_vk_texture *g_white;
static int g_vk_ready;

/* current batch */
static VkDescriptorSet g_bset;
static int g_bblend = -1;
static uint32_t g_layer_w, g_layer_h;   /* the fog layer is being drawn (its size), 0 = the game picture */
static VkDeviceSize g_boff;
static uint32_t g_bcount;
static VkCommandBuffer g_bcmd;

/* TEXTURE FILTERING override: -1 = as the game asks, 0 = nearest, 1 = linear */

/* ---- pipelines -------------------------------------------------------------------------------- */

static int pipes_init(void)
{
    if (g_vk_ready)
        return 1;
    if (!g_gfx.vk)
        return 0;
    VkPushConstantRange pc = { VK_SHADER_STAGE_VERTEX_BIT, 0, 16 };
    /* set 1: the frame's light buffer (ENHANCED LIGHTING) */
    VkDescriptorSetLayoutBinding lb = { 0, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, NULL };
    VkDescriptorSetLayoutCreateInfo lli = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO };
    lli.bindingCount = 1;
    lli.pBindings = &lb;
    if (vkCreateDescriptorSetLayout(g_vk.dev, &lli, NULL, &g_lset_layout) != VK_SUCCESS)
        return 0;
    VkDescriptorPoolSize ps = { VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, WR_VK_FRAMES };
    VkDescriptorPoolCreateInfo pi = { VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO };
    pi.maxSets = WR_VK_FRAMES;
    pi.poolSizeCount = 1;
    pi.pPoolSizes = &ps;
    if (vkCreateDescriptorPool(g_vk.dev, &pi, NULL, &g_lpool) != VK_SUCCESS)
        return 0;
    for (int f = 0; f < WR_VK_FRAMES; f++) {
        if (!wr_vk_buffer_create(&g_lbuf[f], GPU_LIGHTS * sizeof(glight), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, 1))
            return 0;
        memset(g_lbuf[f].map, 0, GPU_LIGHTS * sizeof(glight));
        VkDescriptorSetAllocateInfo ai = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO };
        ai.descriptorPool = g_lpool;
        ai.descriptorSetCount = 1;
        ai.pSetLayouts = &g_lset_layout;
        if (vkAllocateDescriptorSets(g_vk.dev, &ai, &g_lset[f]) != VK_SUCCESS)
            return 0;
        VkDescriptorBufferInfo bi = { g_lbuf[f].buf, 0, VK_WHOLE_SIZE };
        VkWriteDescriptorSet w = { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET };
        w.dstSet = g_lset[f];
        w.descriptorCount = 1;
        w.descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
        w.pBufferInfo = &bi;
        vkUpdateDescriptorSets(g_vk.dev, 1, &w, 0, NULL);
    }
    VkDescriptorSetLayout sets[2] = { g_vk.tex_layout, g_lset_layout };
    VkPipelineLayoutCreateInfo li = { VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO };
    li.setLayoutCount = 2;
    li.pSetLayouts = sets;
    li.pushConstantRangeCount = 1;
    li.pPushConstantRanges = &pc;
    if (vkCreatePipelineLayout(g_vk.dev, &li, NULL, &g_layout) != VK_SUCCESS)
        return 0;
    VkShaderModule vs = wr_vk_shader(k_vs, sizeof k_vs), fs = wr_vk_shader(k_fs, sizeof k_fs);
    VkPipelineShaderStageCreateInfo st[2] = {
        { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, NULL, 0, VK_SHADER_STAGE_VERTEX_BIT, vs, "main", NULL },
        { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, NULL, 0, VK_SHADER_STAGE_FRAGMENT_BIT, fs, "main", NULL },
    };
    VkVertexInputBindingDescription vb = { 0, sizeof(gvert), VK_VERTEX_INPUT_RATE_VERTEX };
    VkVertexInputAttributeDescription va[15] = {
        { 0, 0, VK_FORMAT_R32G32_SFLOAT, offsetof(gvert, x) },
        { 1, 0, VK_FORMAT_R32_SFLOAT, offsetof(gvert, w) },
        { 2, 0, VK_FORMAT_R32G32_SFLOAT, offsetof(gvert, u) },
        { 3, 0, VK_FORMAT_R8G8B8A8_UNORM, offsetof(gvert, rgba) },
        { 4, 0, VK_FORMAT_R32G32B32_SFLOAT, offsetof(gvert, wx) },
        { 5, 0, VK_FORMAT_R8G8B8A8_UNORM, offsetof(gvert, base) },
        { 6, 0, VK_FORMAT_R8G8B8A8_UNORM, offsetof(gvert, amb) },
        { 7, 0, VK_FORMAT_R16G16B16A16_UINT, offsetof(gvert, l) },
        { 8, 0, VK_FORMAT_R16G16B16A16_UINT, offsetof(gvert, l) + 8 },
        { 9, 0, VK_FORMAT_R16G16B16A16_UINT, offsetof(gvert, l) + 16 },
        { 10, 0, VK_FORMAT_R16G16B16A16_UINT, offsetof(gvert, l) + 24 },
        { 11, 0, VK_FORMAT_R16G16B16A16_UINT, offsetof(gvert, l) + 32 },
        { 12, 0, VK_FORMAT_R16G16B16A16_UINT, offsetof(gvert, l) + 40 },
        { 13, 0, VK_FORMAT_R16G16B16A16_UINT, offsetof(gvert, l) + 48 },
        { 14, 0, VK_FORMAT_R16G16B16A16_UINT, offsetof(gvert, l) + 56 },
    };
    VkPipelineVertexInputStateCreateInfo vi = { VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO };
    vi.vertexBindingDescriptionCount = 1;
    vi.pVertexBindingDescriptions = &vb;
    vi.vertexAttributeDescriptionCount = 15;
    vi.pVertexAttributeDescriptions = va;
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
    int ok = 1;
    for (int b = 0; b < BLEND_N; b++) {
        VkPipelineColorBlendAttachmentState ba = { 0 };
        ba.colorWriteMask = 0xF;
        if (b != BLEND_OPAQUE) {
            ba.blendEnable = VK_TRUE;
            ba.colorBlendOp = ba.alphaBlendOp = VK_BLEND_OP_ADD;
            if (b == BLEND_ALPHA) {
                ba.srcColorBlendFactor = ba.srcAlphaBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
                ba.dstColorBlendFactor = ba.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
            } else if (b == BLEND_ACC) {
                ba.srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
                ba.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
                ba.dstColorBlendFactor = ba.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
            } else if (b == BLEND_PREMUL) {
                ba.srcColorBlendFactor = VK_BLEND_FACTOR_ONE;
                ba.dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
                ba.srcAlphaBlendFactor = VK_BLEND_FACTOR_ZERO;
                ba.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
            } else {
                ba.srcColorBlendFactor = ba.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
                ba.dstColorBlendFactor = ba.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
            }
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
        ci.layout = g_layout;
        ci.renderPass = g_vk.target_clear;
        if (vkCreateGraphicsPipelines(g_vk.dev, VK_NULL_HANDLE, 1, &ci, NULL, &g_pipes[b]) != VK_SUCCESS)
            ok = 0;
    }
    vkDestroyShaderModule(g_vk.dev, vs, NULL);
    vkDestroyShaderModule(g_vk.dev, fs, NULL);
    uint32_t white = 0xFFFFFFFFu;
    g_white = wr_vk_texture_create(1, 1, &white, g_gfx.nearest);
    if (!ok || !g_white) {
        wr_log("gbh: pipeline creation failed");
        return 0;
    }
    g_vk_ready = 1;
    return 1;
}

extern float g_port_quad_scale, g_port_quad_tint, g_port_quad_alpha;
extern uint32_t g_gta2_object_drawing;   /* gta2_manual.c sub_004BE060: the sprite object being drawn, or 0 */

/* ---- batching --------------------------------------------------------------------------------- */

static void flush(void)
{
    if (!g_bcount || !g_bcmd)
        return;
    VkCommandBuffer cmd = g_bcmd;
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, g_pipes[g_bblend]);
    uint32_t vw = g_layer_w ? g_layer_w : g_gfx.tw, vh = g_layer_w ? g_layer_h : g_gfx.th;
    VkViewport v = { 0, 0, (float)vw, (float)vh, 0, 1 };
    VkRect2D sc = { { 0, 0 }, { vw, vh } };
    vkCmdSetViewport(cmd, 0, 1, &v);
    vkCmdSetScissor(cmd, 0, 1, &sc);
    float W = (float)g_gfx.w, H = (float)g_gfx.h;
    float xf[4] = { 2.0f / W, 2.0f / H, 1.0f / W - 1.0f, 1.0f / H - 1.0f };
    vkCmdPushConstants(cmd, g_layout, VK_SHADER_STAGE_VERTEX_BIT, 0, 16, xf);
    VkDescriptorSet sets[2] = { g_bset, g_lset[g_vk.frame] };
    vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, g_layout, 0, 2, sets, 0, NULL);
    VkBuffer vb = wr_vk_vertex_buffer();
    vkCmdBindVertexBuffers(cmd, 0, 1, &vb, &g_boff);
    vkCmdDraw(cmd, g_bcount, 1, 0, 0);
    g_bcount = 0;
}

void gbh_flush(void)
{
    flush();
    g_bcmd = NULL;
}

static void emit(VkDescriptorSet set, int blend, const gvert *v, uint32_t n)
{
    VkCommandBuffer cmd = gfx_begin_drawing();
    if (!cmd || !pipes_init())
        return;
    if (g_layer_w && blend == BLEND_ALPHA)
        blend = BLEND_ACC;
    if (cmd != g_bcmd || set != g_bset || blend != g_bblend) {
        flush();
        g_bcmd = cmd;
        g_bset = set;
        g_bblend = blend;
    }
    VkDeviceSize off = wr_vk_push_verts(v, n * sizeof(gvert));
    if (off == VK_WHOLE_SIZE) {
        WR_ONCE("gbh: frame vertex buffer full, polygons dropped");
        return;
    }
    if (g_bcount && off != g_boff + (VkDeviceSize)g_bcount * sizeof(gvert)) {
        flush();   /* not contiguous (alignment): start a new draw */
    }
    if (!g_bcount)
        g_boff = off;
    g_bcount += n;
}

/* ---- palettes / textures ---------------------------------------------------------------------- */

static uint32_t cache_size(uint32_t w, uint32_t h)
{
    uint32_t m = w > h ? w : h, s = 8;
    while (s < m && s < 4096)
        s <<= 1;
    return s;
}

static uint32_t tex_slot(uint32_t va) { return (va >> 5) * 2654435761u; }

static gtex *tex_find(uint32_t va)
{
    if (!g_tex_cap)
        return NULL;
    for (uint32_t i = tex_slot(va) & (g_tex_cap - 1), n = 0; n < g_tex_cap; i = (i + 1) & (g_tex_cap - 1), n++) {
        gtex *t = g_tex_hash[i];
        if (!t)
            return NULL;
        if (t != TOMB && t->va == va)
            return t;
    }
    return NULL;
}

static void tex_put(gtex **tab, uint32_t cap, gtex *t)
{
    for (uint32_t i = tex_slot(t->va) & (cap - 1);; i = (i + 1) & (cap - 1))
        if (!tab[i] || tab[i] == TOMB) {
            tab[i] = t;
            return;
        }
}

static void tex_insert(gtex *t)
{
    if ((g_ntex + g_ntomb + 1) * 2 > g_tex_cap) {
        uint32_t cap = g_tex_cap ? g_tex_cap : 4096;
        while ((g_ntex + 1) * 2 > cap / 2 * 1 + cap / 2 - cap / 4)
            cap *= 2;
        if (cap < 4096) cap = 4096;
        if ((g_ntex + 1) * 4 > cap) cap *= 2;
        gtex **tab = (gtex **)calloc(cap, sizeof *tab);
        for (uint32_t k = 0; k < g_tex_cap; k++)
            if (g_tex_hash[k] && g_tex_hash[k] != TOMB)
                tex_put(tab, cap, g_tex_hash[k]);
        free(g_tex_hash);
        g_tex_hash = tab;
        g_tex_cap = cap;
        g_ntomb = 0;
    }
    tex_put(g_tex_hash, g_tex_cap, t);
    g_ntex++;
}

static void tex_remove(gtex *t)
{
    if (!g_tex_cap)
        return;
    for (uint32_t i = tex_slot(t->va) & (g_tex_cap - 1), n = 0; n < g_tex_cap; i = (i + 1) & (g_tex_cap - 1), n++) {
        if (!g_tex_hash[i])
            return;
        if (g_tex_hash[i] == t) {
            g_tex_hash[i] = TOMB;
            g_ntex--;
            g_ntomb++;
            return;
        }
    }
}

/* Build the RGBA cache image the way d3ddll uploads it (docs/re/gbh_api.md
 * 2.4): texels at (0,0), column w := column w-1, row h := row h-1, last row :=
 * row 0; alpha = index != 0 (the alpha variant; opaque draws ignore it). */
static uint32_t *g_rgba;
static size_t g_rgba_cap;

/* ENHANCED LIGHTING: a neon sign texture - bright saturated texels (the same test as gbh.frag's neon_mask) on a dark
 * ground, as GTA 2's shop signs, the church's JESUS SAVES, lit grilles. Only world tiles (64 x 64). */
static int neon_texel(float r, float g, float b)
{
    float m = r > g ? (r > b ? r : b) : (g > b ? g : b), mn = r < g ? (r < b ? r : b) : (g < b ? g : b);
    return m >= 0.5f && m - mn >= 0.55f * m;
}

static void neon_classify(gtex *t, const uint32_t *rgba, uint32_t pitch, uint32_t w, uint32_t h)
{
    t->neon = 0;
    if (w != 64 || h != 64)
        return;
    uint32_t opaque = 0, lit = 0, dark = 0, mid = 0;
    double r = 0, g = 0, b = 0, litm = 0;
    for (uint32_t y = 0; y < h; y++)
        for (uint32_t x = 0; x < w; x++) {
            uint32_t c = rgba[(size_t)y * pitch + x];
            if (!(c >> 24))
                continue;
            opaque++;
            float cr = (float)(c & 255) / 255.0f, cg = (float)(c >> 8 & 255) / 255.0f, cb = (float)(c >> 16 & 255) / 255.0f;
            float m = cr > cg ? (cr > cb ? cr : cb) : (cg > cb ? cg : cb);
            if (m < 0.2f)
                dark++;
            if (neon_texel(cr, cg, cb)) {
                lit++;
                litm += m;
                r += cr; g += cg; b += cb;
            } else if (m >= 0.2f) {
                mid++;
            }
        }
    /* a sign: at least 12 % glowing texels (bright: mean brightest channel >= 0.6 - a blinking sign's dark frames
     * stay dark), a quarter dark ground, at most 45 % mid tones (brick, scaffolding, pipes, shop fronts, road
     * markings have more); checked on all tiles of ste / wil / bil.sty: 37 sign tiles, no other tile */
    if (opaque < 256 || lit * 100u < opaque * 12u || lit * 100u > opaque * 55u || dark * 4u < opaque ||
        mid * 100u > opaque * 45u || litm < 0.6 * lit)
        return;
    t->neon = 1;
    t->neon_rgb[0] = (float)(r / opaque);
    t->neon_rgb[1] = (float)(g / opaque);
    t->neon_rgb[2] = (float)(b / opaque);
}

static void tex_upload(gtex *t)
{
    uint32_t s = t->size, w = t->w, h = t->h;
    size_t need = (size_t)s * s;
    if (need > g_rgba_cap) {
        free(g_rgba);
        g_rgba = (uint32_t *)malloc(need * 4);
        g_rgba_cap = need;
    }
    memset(g_rgba, 0, need * 4);
    static const gpal black;
    const gpal *p = t->pal ? t->pal : &black;
    if (w > s) w = s;
    if (h > s) h = s;
    if (!wr_mem_valid(t->pixels, (h ? h - 1 : 0) * 256u + w)) {
        WR_ONCE("gbh: texture pixels outside guest memory");
        return;
    }
    const uint8_t *src = (const uint8_t *)wr_ptr(t->pixels);
    for (uint32_t y = 0; y < h; y++) {
        uint32_t *row = g_rgba + (size_t)y * s;
        const uint8_t *sr = src + (size_t)y * 256u;
        for (uint32_t x = 0; x < w; x++) {
            uint8_t i = sr[x];
            row[x] = p->rgba[i] | (i ? 0xFF000000u : 0u);
        }
        if (w < s && w)
            row[w] = row[w - 1];
    }
    {   /* the mean colour of the visible texels, weighted by brightness (a glow's light colour) */
        double r = 0, g = 0, b = 0, wsum = 0;
        uint64_t mr = 0, mg = 0, mb = 0, mn = 0;
        for (uint32_t y = 0; y < h; y++)
            for (uint32_t x = 0; x < w; x++) {
                uint32_t c = g_rgba[(size_t)y * s + x];
                if (!(c >> 24))
                    continue;
                double cr = (c & 255) / 255.0, cg = (c >> 8 & 255) / 255.0, cb = (c >> 16 & 255) / 255.0;
                double wt = cr + cg + cb;
                r += cr * wt; g += cg * wt; b += cb * wt; wsum += wt;
                mr += c & 255; mg += c >> 8 & 255; mb += c >> 16 & 255; mn++;
            }
        t->mean = mn ? 0xFF000000u | (uint32_t)(mb / mn) << 16 | (uint32_t)(mg / mn) << 8 | (uint32_t)(mr / mn) : 0;
        double n = (double)w * h;
        t->avg[0] = wsum > 0 ? (float)(r / n) : 0;   /* x coverage: a small spark lights less than a fireball */
        t->avg[1] = wsum > 0 ? (float)(g / n) : 0;
        t->avg[2] = wsum > 0 ? (float)(b / n) : 0;
    }
    neon_classify(t, g_rgba, s, w, h);
    if (h < s && h) {
        memcpy(g_rgba + (size_t)h * s, g_rgba + (size_t)(h - 1) * s, (size_t)s * 4);
        memcpy(g_rgba + (size_t)(s - 1) * s, g_rgba, (size_t)s * 4);
    }
    /* A texture already drawn this frame gets a fresh image: uploads run
     * before the frame's draws, so updating in place would change the
     * earlier draws too. */
    if (t->vk && t->used_frame == g_gfx.frames) {
        wr_vk_texture_destroy(t->vk);
        t->vk = NULL;
    }
    if (!t->vk)
        t->vk = wr_vk_texture_create(s, s, g_rgba, g_gfx.linear);
    else
        wr_vk_texture_update(t->vk, 0, 0, s, s, g_rgba, s);
    t->dirty = 0;
}

/* The game edits its GBH_Texture directly (the rolling HUD digits change
 * height and pixel pointer per frame), and d3ddll reads the struct at each
 * upload: so do we. A change of size or source is a new upload. */
static void tex_sync(gtex *t)
{
    uint32_t va = t->va;
    uint16_t w = wr_rd16(va + 0x0E), h = wr_rd16(va + 0x10);
    uint32_t px = wr_rd32(va + 0x14) + ((uint32_t)wr_rd8(va + 0x0D) << 8) + wr_rd8(va + 0x0C);
    if (w != t->w || h != t->h || px != t->pixels) {
        t->w = w;
        t->h = h;
        t->pixels = px;
        uint32_t size = cache_size(w, h);
        if (size != t->size && t->vk) {
            wr_vk_texture_destroy(t->vk);
            t->vk = NULL;
        }
        t->size = size;
        t->inv_size = 1.0f / (float)size;
        t->dirty = 1;
    }
}

static VkDescriptorSet tex_set(gtex *t, int nearest)
{
    if (t->dirty || !t->vk)
        tex_upload(t);
    if (!t->vk)
        return g_white->set;
    t->used_frame = g_gfx.frames;
    int fo = opt_texture_filter();   /* TEXTURE FILTERING: -1 the game's choice */
    if (fo >= 0)
        nearest = !fo;
    return nearest ? wr_vk_texture_alt_set(t->vk, g_gfx.nearest) : t->vk->set;
}

/* ---- the draw core (Triangle / Quad / Tile) -------------------------------------------------- */

static inline float rdf(uint32_t va) { float f; uint32_t u = wr_rd32(va); memcpy(&f, &u, 4); return f; }
static inline void wrf(uint32_t va, float f) { uint32_t u; memcpy(&u, &f, 4); wr_wr32(va, u); }

static void apply_lights(uint32_t verts, int n, uint32_t shade)
{
    float k = (float)(shade & 0xFF) / 255.0f;
    for (int i = 0; i < n; i++) {
        uint32_t v = verts + 0x20u * (uint32_t)i;
        uint32_t wp = verts + 0x80u + 0x20u * (uint32_t)i;
        float px = rdf(wp), py = rdf(wp + 4), pz = rdf(wp + 8);
        float R = 0, G = 0, B = 0;
        for (int l = 0; l < g_nlights; l++) {
            const light *L = &g_lights[l];
            if ((L->packed & 0x30000u) != 0x10000u)
                continue;
            float dx = px - L->x, dy = py - L->y, dz = pz - L->z;
            float d2 = dx * dx + dy * dy + dz * dz;
            if (d2 > L->radius2)
                continue;
            float f = (L->radius - sqrtf(d2)) * L->inv_radius;
            if (f <= 0)
                continue;
            f *= L->intensity;
            R += L->r * f;
            G += L->g * f;
            B += L->b * f;
        }
        uint32_t c = wr_rd32(v + 0x10);
        float r = (float)((c >> 16) & 255) * k * R + g_ambient;
        float g = (float)((c >> 8) & 255) * k * G + g_ambient;
        float b = (float)(c & 255) * k * B + g_ambient;
        if (r > 255) r = 255;
        if (g > 255) g = 255;
        if (b > 255) b = 255;
        /* fistp in the DLL's round-down mode */
        uint32_t ir = (uint32_t)floorf(r), ig = (uint32_t)floorf(g), ib = (uint32_t)floorf(b);
        wr_wr32(v + 0x10, (c & 0xFF000000u) | ir << 16 | ig << 8 | ib);
    }
}

/* DAY / NIGHT: apply_lights with the ambient as a colour (r, g, b) - the original formula, so the day (the
 * game's own ambient, untinted) is the original picture to the bit. */
static void apply_lights_dn(uint32_t verts, int n, uint32_t shade)
{
    float k = (float)(shade & 0xFF) / 255.0f;
    for (int i = 0; i < n; i++) {
        uint32_t v = verts + 0x20u * (uint32_t)i;
        uint32_t wp = verts + 0x80u + 0x20u * (uint32_t)i;
        float px = rdf(wp), py = rdf(wp + 4), pz = rdf(wp + 8);
        float R = 0, G = 0, B = 0;
        for (int l = 0; l < g_nlights; l++) {
            const light *L = &g_lights[l];
            if ((L->packed & 0x30000u) != 0x10000u)
                continue;
            float dx = px - L->x, dy = py - L->y, dz = pz - L->z;
            float d2 = dx * dx + dy * dy + dz * dz;
            if (d2 > L->radius2)
                continue;
            float f = (L->radius - sqrtf(d2)) * L->inv_radius;
            if (f <= 0)
                continue;
            f *= L->intensity;
            R += L->r * f;
            G += L->g * f;
            B += L->b * f;
        }
        uint32_t c = wr_rd32(v + 0x10);
        float r = (float)((c >> 16) & 255) * k * R + g_dn_amb[0];
        float g = (float)((c >> 8) & 255) * k * G + g_dn_amb[1];
        float b = (float)(c & 255) * k * B + g_dn_amb[2];
        if (r > 255) r = 255;
        if (g > 255) g = 255;
        if (b > 255) b = 255;
        /* fistp in the DLL's round-down mode, as apply_lights */
        uint32_t ir = (uint32_t)floorf(r), ig = (uint32_t)floorf(g), ib = (uint32_t)floorf(b);
        wr_wr32(v + 0x10, (c & 0xFF000000u) | ir << 16 | ig << 8 | ib);
    }
}

/* ---- ENHANCED LIGHTING ------------------------------------------------------------------------- */

/* Lights the port adds (headlights, fire, explosions; gta2_lights.c) - never part of the original CPU path */
static light g_synth[512];
static int g_nsynth;

int gbh_lighting_enhanced(void)
{
    static int env = -2;
    if (env == -2) {
        const char *e = getenv("GTA2_LIGHTING");   /* dev: 0 / 1 overrides the option */
        env = e && *e ? atoi(e) : -1;
    }
    g_split = env == 3;   /* dev: split screen, ORIGINAL left, ENHANCED right */
    return env >= 0 ? env : opt_get(OPT_LIGHTING) != 0;
}

/* the light's slot in this frame's GPU buffer (filled on first use; the frame must be open) */
static VkCommandBuffer g_lcmd;
/* a game light that looks like a traffic signal: one hue clearly dominant - red, amber (red + some green) or green */
static int signal_like(const light *L)
{
    float r = L->r, g = L->g, b = L->b;
    float mx = r > g ? (r > b ? r : b) : (g > b ? g : b), mn = r < g ? (r < b ? r : b) : (g < b ? g : b);
    if (mx <= 0 || mn > mx * 0.3f)
        return 0;
    return (r == mx && b < r * 0.3f) || (g == mx && r < g * 0.6f && b < g * 0.6f);
}

static int light_gpu(light *L)
{
    if (g_lkey != g_gfx.frames || g_lcmd != g_gfx.cmd) {
        g_lkey = g_gfx.frames;
        g_lcmd = g_gfx.cmd;
        g_lgpu_n = 0;
    }
    uint64_t key = g_lkey * 2u + (uint64_t)g_vk.frame;
    if (L->gpu_key == key + 1u)
        return L->gpu;
    if (g_lgpu_n >= GPU_LIGHTS)
        return -1;
    glight *d = (glight *)g_lbuf[g_vk.frame].map + g_lgpu_n;
    float rad = L->radius, in = L->intensity, cosc = L->cosc;
    if (cosc == -2.0f && signal_like(L)) {
        /* a traffic signal (a saturated red / amber / green game light): per pixel the game's big linear light
         * became a coloured cloud over the whole crossing (maintainer 2026-12-02: unnatural) - a small, soft
         * light that is strong at the lamp; the game's own vertex colours stay as they were */
        rad *= 0.5f;
        in *= 1.6f;
        cosc = -3.0f;
    }
    d->pos_r[0] = L->x; d->pos_r[1] = L->y; d->pos_r[2] = L->z; d->pos_r[3] = rad;
    d->col_inv[0] = L->r * in; d->col_inv[1] = L->g * in; d->col_inv[2] = L->b * in;
    d->col_inv[3] = 1.0f / rad;
    d->spot[0] = L->dx; d->spot[1] = L->dy; d->spot[2] = L->dz; d->spot[3] = cosc;
    L->gpu = (int)g_lgpu_n++;
    L->gpu_key = key + 1u;
    return L->gpu;
}

/* the port's own lights for this world draw (made at gbh_ResetLights) */
void gbh_synth_add(float x, float y, float z, float r, float g, float b, float intensity, float radius, float dx,
                   float dy, float dz, float cosc)
{
    if (g_nsynth >= (int)(sizeof g_synth / sizeof g_synth[0]) || radius <= 0.0f)
        return;
    light *L = &g_synth[g_nsynth++];
    memset(L, 0, sizeof *L);
    L->packed = 0x10000u;
    L->intensity = intensity;
    L->radius = radius;
    L->radius2 = radius * radius;
    L->inv_radius = 1.0f / radius;
    L->x = x; L->y = y; L->z = z;
    L->r = r; L->g = g; L->b = b;
    L->dx = dx; L->dy = dy; L->dz = dz;
    L->cosc = cosc;
}

/* Glows: the additive sprites (fire, explosions, muzzle flashes, sparks) carry no world position (no lighting flag), so
 * this frame's lit vertices give the screen -> world mapping: w = cam + a * (s / rhw) + b * (1 / rhw) for x and y,
 * z = c + d * (1 / rhw), fitted by least squares; the glows found light the next world draw. */
typedef struct glow { float x, y, z, r, g, b, rad, size; int fire; } glow;   /* fire: 0 flash, 1 fire, 2 fixed */
static glow g_glow[2][160];
static int g_nglow[2], g_gcur;
/* neon signs drawn in a world draw: their light for the next one (same double buffer as the glows) */
typedef struct neon { float x, y, z, r, g, b, area; } neon;
static neon g_neon[2][96];
static int g_nneon[2];
/* Two sets of normal equations (matrix | rhs): [0] every point, [1] the points that agree with the last frame's
 * fit. Maintainer 2026-12-18: the fog jumped at every flamethrower / shotgun shot - in those frames a lit draw whose
 * map position does not match its screen place (the floating points number, drawn huge at the ped) pulled the
 * least squares off, the view rect fell from ~18 x 15 to ~6 x 6 blocks and the fog's wisps were scattered anew
 * (GTA2_FOG_LOG). A point more than FIT_TOL blocks from where the last good fit puts it is left out; after a camera
 * cut (most points disagree) every point counts, as before. */
#define FIT_TOL 3.0
static double g_fx[2][3][4], g_fy[2][3][4], g_fz[2][2][3];
static int g_fn[2], g_fit_ok, g_fit_prev;   /* g_fit_prev: g_ax / g_ay hold a good fit of an earlier frame */
static uint64_t g_fit_frame = ~0ull;
static double g_ax[3], g_ay[3], g_az[2];

static void fit_reset(void)
{
    memset(g_fx, 0, sizeof g_fx);
    memset(g_fy, 0, sizeof g_fy);
    memset(g_fz, 0, sizeof g_fz);
    g_fn[0] = g_fn[1] = 0;
    g_fit_ok = 0;
}

static void fit_add(float sx, float sy, float rhw, float wx, float wy, float wz)
{
    if (rhw <= 1e-6f || g_fn[0] > 4000)
        return;
    double iv = 1.0 / rhw, ux[3] = { sx * iv, iv, 1.0 }, uy[3] = { sy * iv, iv, 1.0 }, uz[2] = { iv, 1.0 };
    int good = g_fit_prev && fabs(g_ax[0] * ux[0] + g_ax[1] * iv + g_ax[2] - wx) +
                             fabs(g_ay[0] * uy[0] + g_ay[1] * iv + g_ay[2] - wy) < FIT_TOL;
    for (int s = 0; s <= good; s++) {
        for (int i = 0; i < 3; i++) {
            for (int j = 0; j < 3; j++) {
                g_fx[s][i][j] += ux[i] * ux[j];
                g_fy[s][i][j] += uy[i] * uy[j];
            }
            g_fx[s][i][3] += ux[i] * wx;
            g_fy[s][i][3] += uy[i] * wy;
        }
        for (int i = 0; i < 2; i++) {
            for (int j = 0; j < 2; j++)
                g_fz[s][i][j] += uz[i] * uz[j];
            g_fz[s][i][2] += uz[i] * wz;
        }
        g_fn[s]++;
    }
    g_fit_ok = 0;
}

static int solve3(double m[3][4], double out[3])
{
    double a[3][4];
    memcpy(a, m, sizeof a);
    for (int c = 0; c < 3; c++) {
        int p = c;
        for (int r = c + 1; r < 3; r++)
            if (fabs(a[r][c]) > fabs(a[p][c])) p = r;
        if (fabs(a[p][c]) < 1e-12) return 0;
        for (int k = 0; k < 4; k++) { double t = a[c][k]; a[c][k] = a[p][k]; a[p][k] = t; }
        for (int r = 0; r < 3; r++) {
            if (r == c) continue;
            double f = a[r][c] / a[c][c];
            for (int k = 0; k < 4; k++) a[r][k] -= f * a[c][k];
        }
    }
    for (int i = 0; i < 3; i++) out[i] = a[i][3] / a[i][i];
    return 1;
}

static int fit_solve(void)
{
    if (g_fit_ok)
        return g_fit_ok > 0;
    g_fit_ok = -1;
    /* the agreeing points when they are most of the frame, else all (a camera cut, the first frame) */
    int s = g_fn[1] >= 16 && 2 * g_fn[1] > g_fn[0] ? 1 : 0;
    double ax[3], ay[3];
    if (g_fn[s] < 16 || !solve3(g_fx[s], ax) || !solve3(g_fy[s], ay))
        return 0;
    double (*fz)[3] = g_fz[s];
    double det = fz[0][0] * fz[1][1] - fz[0][1] * fz[1][0];
    if (fabs(det) < 1e-12)
        return 0;
    memcpy(g_ax, ax, sizeof ax);
    memcpy(g_ay, ay, sizeof ay);
    g_az[0] = (fz[0][2] * fz[1][1] - fz[0][1] * fz[1][2]) / det;
    g_az[1] = (fz[0][0] * fz[1][2] - fz[1][0] * fz[0][2]) / det;
    g_fit_prev = 1;
    g_fit_ok = 1;
    return 1;
}

/* Which style sprite a texture shows: the sprite records [style+0x20] (+0 u32 pixel pointer, +4 w, +5 h, 8 bytes;
 * docs/re/text.md) sorted by pixel pointer, looked up per texture. The sprite number counts over all types as in the
 * .sty file (SPRB: [style+0x14] u16[6] = first sprite of car, ped, code object, map object, user, font; [style+2] =
 * font glyphs, so the count = first font + glyphs). The three styles have the same counts, so the numbers are the
 * same in every district (checked: SPRB 77 474 552 90 173 723 in ste / wil / bil.sty). -1: not a sprite (tiles). */
typedef struct sprkey { uint32_t px; int id; } sprkey;
static sprkey *g_spr;
static int g_nspr;
static uint32_t g_spr_style, g_spr_idx;
static uint16_t g_sprb[6];

static int sprkey_cmp(const void *a, const void *b)
{
    uint32_t x = ((const sprkey *)a)->px, y = ((const sprkey *)b)->px;
    return x < y ? -1 : x > y;
}

static int tex_sprite(gtex *t)
{
    if (t->sprite_px == t->pixels && t->sprite != -2)
        return t->sprite;
    t->sprite_px = t->pixels;
    t->sprite = -1;
    uint32_t st = wr_rd32(0x00670684u);
    if (!st || !wr_mem_valid(st, 0x24))
        return -1;
    uint32_t idx = wr_rd32(st + 0x20), sb = wr_rd32(st + 0x14);
    if (!idx || !sb || !wr_mem_valid(sb, 12))
        return -1;
    if (st != g_spr_style || idx != g_spr_idx) {   /* a new style (level load): rebuild */
        for (int i = 0; i < 6; i++)
            g_sprb[i] = wr_rd16(sb + 2u * (uint32_t)i);
        int n = g_sprb[5] + wr_rd16(st + 2);
        if (n <= 0 || n > 8192 || !wr_mem_valid(idx, 8u * (uint32_t)n))
            return -1;
        free(g_spr);
        g_spr = (sprkey *)malloc(sizeof *g_spr * (size_t)n);
        if (!g_spr) {
            g_nspr = 0;
            return -1;
        }
        for (int i = 0; i < n; i++)
            g_spr[i] = (sprkey){ wr_rd32(idx + 8u * (uint32_t)i), i };
        qsort(g_spr, (size_t)n, sizeof *g_spr, sprkey_cmp);
        g_nspr = n;
        g_spr_style = st;
        g_spr_idx = idx;
    }
    int lo = 0, hi = g_nspr - 1;
    while (lo <= hi) {
        int m = (lo + hi) / 2;
        if (g_spr[m].px == t->pixels)
            return t->sprite = g_spr[m].id;
        if (g_spr[m].px < t->pixels)
            lo = m + 1;
        else
            hi = m - 1;
    }
    return -1;
}

static int sprite_type(int sp)   /* 0 car .. 5 font */
{
    int ty = 0;
    for (int i = 1; i < 6; i++)
        if (sp >= g_sprb[i])
            ty = i;
    return ty;
}

/* the style sprites drawn in the current frame, for the F12 capture's info.txt (which sprite is what on screen) */
typedef struct drawn { int sp; float x, y; uint8_t blend, lit; uint16_t w, h; } drawn;
static drawn g_drawn[1024];
static int g_ndrawn;
static uint64_t g_drawn_frame = ~0ull;

static void drawn_add(int sp, const gvert *q, int n, int blend, int lit, const gtex *t)
{
    if (g_drawn_frame != g_gfx.frames) {
        g_drawn_frame = g_gfx.frames;
        g_ndrawn = 0;
    }
    if (g_ndrawn >= (int)(sizeof g_drawn / sizeof g_drawn[0]))
        return;
    float x = 0, y = 0;
    for (int i = 0; i < n; i++) {
        x += q[i].x;
        y += q[i].y;
    }
    g_drawn[g_ndrawn++] = (drawn){ sp, x / (float)n, y / (float)n, (uint8_t)blend, (uint8_t)lit, t->w, t->h };
}

void gbh_write_sprites(FILE *f)
{
    static const char *const type[6] = { "car", "ped", "code", "map", "user", "font" };
    if (g_drawn_frame + 1u != g_gfx.frames && g_drawn_frame != g_gfx.frames)   /* gfx_flip counts the frame first */
        return;
    fprintf(f, "sprites drawn this frame (number as in the .sty, game screen centre, size, blend 0 opaque / 1 alpha / 2 add):\n");
    for (int i = 0; i < g_ndrawn; i++) {
        const drawn *d = &g_drawn[i];
        fprintf(f, "  sprite %d (%s) at %.0f,%.0f %ux%u blend %u%s\n", d->sp, type[sprite_type(d->sp)],
                d->x, d->y, d->w, d->h, d->blend, d->lit ? " lit" : "");
    }
}

/* an additive sprite (screen quad) as a glow for the next world draw */
/* a texture that looks like fire: bright, warm (red >= green > blue) - flames, burning wrecks, fireballs */
static int fire_like(const gtex *t)
{
    float r = t->avg[0], g = t->avg[1], b = t->avg[2];
    return r > 0.08f && r >= g && g >= r * 0.3f && g > b * 1.3f && r > b * 2.2f;   /* orange..yellow, not pure red */
}

/* a sprite as a glow for the next world draw: additive sprites (flashes, sparks, explosions), and sprites that look
 * like fire (flames are alpha sprites); scale = how much of the texture's colour reaches the screen */
/* kind 2 (fixed): a light the port sets itself (muzzle flash, phone, rocket motor): colour x intensity in r / g / b,
 * radius as given */
static void glow_push(float wx, float wy, float wz, float r, float g, float b, float rad, float size, int fire);
static int glow_at(const gvert *q, int n, float *wx, float *wy, float *wz, float *size);

static void glow_fixed(const gvert *q, int n, float r, float g, float b, float in, float rad)
{
    float wx, wy, wz, size;
    if (glow_at(q, n, &wx, &wy, &wz, &size))
        glow_push(wx, wy, wz, r * in, g * in, b * in, rad, size, 2);
}

static int glow_at(const gvert *q, int n, float *pwx, float *pwy, float *pwz, float *psize)
{
    /* the world only: after world_end come the HUD's additive sprites (screen pictures, no light) */
    if (g_fit_frame != g_gfx.frames || g_dn_end_frame == g_gfx.frames || !fit_solve())
        return 0;
    float sx = 0, sy = 0, rhw = 0, x0 = 1e30f, x1 = -1e30f, y0 = 1e30f, y1 = -1e30f;
    for (int i = 0; i < n; i++) {
        sx += q[i].x; sy += q[i].y; rhw += 1.0f / q[i].w;
        if (q[i].x < x0) x0 = q[i].x;
        if (q[i].x > x1) x1 = q[i].x;
        if (q[i].y < y0) y0 = q[i].y;
        if (q[i].y > y1) y1 = q[i].y;
    }
    sx /= (float)n; sy /= (float)n; rhw /= (float)n;
    if (rhw <= 1e-6f)
        return 0;
    double iv = 1.0 / rhw;
    float wx = (float)(g_ax[0] * sx * iv + g_ax[1] * iv + g_ax[2]);
    float wy = (float)(g_ay[0] * sy * iv + g_ay[1] * iv + g_ay[2]);
    float wz = (float)(g_az[0] * iv + g_az[1]);
    float size = (float)(fabs(g_ax[0]) * iv) * ((x1 - x0) > (y1 - y0) ? (x1 - x0) : (y1 - y0));   /* blocks */
    if (!(size > 0.01f) || size > 8.0f || wx < 0 || wy < 0 || wx > 256 || wy > 256)
        return 0;
    *pwx = wx; *pwy = wy; *pwz = wz; *psize = size;
    return 1;
}

static void glow_push(float wx, float wy, float wz, float r, float g, float b, float rad, float size, int fire)
{
    glow *G = g_glow[g_gcur];
    for (int i = 0; i < g_nglow[g_gcur]; i++) {   /* one light per cluster: an explosion is many sprites */
        float dx = G[i].x - wx, dy = G[i].y - wy;
        if ((G[i].fire == 2) == (fire == 2) && dx * dx + dy * dy < 0.6f * 0.6f) {
            if (fire == 2) {
                /* (maintainer 2026-12-02: a burst of fire lit a big disc - 12 flash sprites added up) fixed lights of
                 * one spot do not add up: the strongest counts */
                if (r + g + b > G[i].r + G[i].g + G[i].b) {
                    G[i].r = r; G[i].g = g; G[i].b = b;
                }
                return;
            }
            G[i].r += r; G[i].g += g; G[i].b += b;
            if (rad > G[i].rad) G[i].rad = rad;
            if (size > G[i].size) G[i].size = size;
            if (fire != 2)
                G[i].fire |= fire;
            return;
        }
    }
    if (g_nglow[g_gcur] >= (int)(sizeof g_glow[0] / sizeof g_glow[0][0]))
        return;
    G[g_nglow[g_gcur]++] = (glow){ wx, wy, wz, r, g, b, rad, size, fire };
}

static void glow_add(const gvert *q, int n, const gtex *t, float scale, int fire)
{
    float wx, wy, wz, size;
    if (!t || !glow_at(q, n, &wx, &wy, &wz, &size))
        return;
    float r = t->avg[0] * scale, g = t->avg[1] * scale, b = t->avg[2] * scale;
    if (r + g + b < 0.02f)
        return;
    /* (maintainer 2026-12-02: a burning car glowed like a ball around it) light close to the flames: a little more
     * than their own size; an explosion's flash reaches further */
    float rad = fire ? 0.35f + size * 1.1f : 0.7f + size * 1.4f;
    if (rad > (fire ? 2.0f : 3.5f)) rad = fire ? 2.0f : 3.5f;
    glow_push(wx, wy, wz, r, g, b, rad, size, fire);
}

/* a lit world face with a neon texture: a light in front of it (wall: out along the face's normal, towards the
 * camera's side; lid: above it), coloured as the sign's glowing texels; faces of one sign share one light */
static void neon_add(const gtex *t, const float wp[4][3], const gvert *q, int n)
{
    if (n != 4)
        return;
    float cx = 0, cy = 0, cz = 0, sx = 0, sy = 0;
    for (int i = 0; i < 4; i++) {
        cx += wp[i][0]; cy += wp[i][1]; cz += wp[i][2];
        sx += q[i].x; sy += q[i].y;
    }
    cx *= 0.25f; cy *= 0.25f; cz *= 0.25f; sx *= 0.25f; sy *= 0.25f;
    float ax = wp[1][0] - wp[0][0], ay = wp[1][1] - wp[0][1], az = wp[1][2] - wp[0][2];
    float bx = wp[3][0] - wp[0][0], by = wp[3][1] - wp[0][1], bz = wp[3][2] - wp[0][2];
    float nx = ay * bz - az * by, ny = az * bx - ax * bz, nz = ax * by - ay * bx;
    float nl = sqrtf(nx * nx + ny * ny + nz * nz);
    if (!(nl > 1e-6f) || cx < 0 || cy < 0 || cx > 256 || cy > 256)
        return;
    float area = nl;
    nx /= nl; ny /= nl; nz /= nl;
    float lx, ly, lz;
    if (fabsf(nz) > 0.7f) {   /* a lid (a roof sign, a lit floor): above it */
        lx = cx; ly = cy; lz = cz + 0.45f;
    } else {
        /* a wall is seen from the camera's side; the camera looks down on the screen centre (map x / y run as the
         * screen's) */
        float vx = (g_win[0] + g_win[2]) * 0.5f - sx, vy = (g_win[1] + g_win[3]) * 0.5f - sy;
        if (nx * vx + ny * vy < 0) {
            nx = -nx; ny = -ny;
        }
        lx = cx + nx * 0.45f; ly = cy + ny * 0.45f; lz = cz;
    }
    float r = t->neon_rgb[0] * area, g = t->neon_rgb[1] * area, b = t->neon_rgb[2] * area;
    neon *N = g_neon[g_gcur];
    for (int i = 0; i < g_nneon[g_gcur]; i++) {   /* one light per sign: a sign spans several tiles */
        float dx = N[i].x - lx, dy = N[i].y - ly, dz = N[i].z - lz;
        if (dx * dx + dy * dy + dz * dz < 1.1f * 1.1f) {
            float k = N[i].area / (N[i].area + area);
            N[i].x = N[i].x * k + lx * (1 - k);
            N[i].y = N[i].y * k + ly * (1 - k);
            N[i].z = N[i].z * k + lz * (1 - k);
            N[i].r += r; N[i].g += g; N[i].b += b; N[i].area += area;
            return;
        }
    }
    if (g_nneon[g_gcur] >= (int)(sizeof g_neon[0] / sizeof g_neon[0][0]))
        return;
    N[g_nneon[g_gcur]++] = (neon){ lx, ly, lz, r, g, b, area };
}

/* ---- the port's ground decals (MORE BLOOD: bloody tyre tracks, gta2_bloodtracks.c) ----------------------------- */

/* map -> screen with this frame's fit (the inverse of glow_at's); 0 = no fit yet */
static int map_to_screen(float wx, float wy, float wz, gvert *o)
{
    if (!(fabs(g_az[0]) > 1e-9))
        return 0;
    double iv = (wz - g_az[1]) / g_az[0];
    if (!(iv > 1e-6) || !(fabs(g_ax[0]) > 1e-12) || !(fabs(g_ay[0]) > 1e-12))
        return 0;
    o->x = (float)((wx - g_ax[1] * iv - g_ax[2]) / (g_ax[0] * iv));
    o->y = (float)((wy - g_ay[1] * iv - g_ay[2]) / (g_ay[0] * iv));
    o->w = (float)iv;
    return 1;
}

/* map -> screen pixels with this frame's fit (gta2_radar.c: NAVIGATION ARROWS SCREEN EDGE); 0 = no fit */
int gbh_map_to_screen(float x, float y, float z, float *sx, float *sy)
{
    gvert o;
    if (g_fit_frame != g_gfx.frames || !fit_solve() || !map_to_screen(x, y, z, &o))
        return 0;
    *sx = o.x;
    *sy = o.y;
    return 1;
}

/* the ground tile just drawn: its screen = map transform (top-down: x and y each linear), for the decals on it */
static struct { int on; float kx, ox, ky, oy, w; } g_tile;
static uint32_t g_blood_rgba;   /* the blood pool sprite's main colour (RGBA bytes), 0 = not drawn yet */

uint32_t gbh_blood_rgba(void) { return g_blood_rgba; }
int gbh_port_tex_colours(uint32_t va, uint32_t *fill, uint32_t *edge);

/* The game's own skid mark sprites as the tyre print (maintainer 2026-12-02: use the original skid marks, coloured):
 * 1067..1070 = one 4 x 24 strip in four stages, solid to worn out. Their shape (opaque texels) as a white mask, so
 * the vertex colour paints it; made from the style's pixels at first use, again after a level change. */
#define SKID_FIRST 1067
#define DRIFT_FIRST 1075   /* the skid marks the game draws while a car drifts: 1075..1078 (capture 2026-12-03) */
static wr_vk_texture *g_skid[12];   /* 0..3 = 1067.., 8..11 = 1075.. */
static uint32_t g_skid_style;

static wr_vk_texture *skid_tex(int stage)
{
    uint32_t st = wr_rd32(0x00670684u);
    if (!st || !wr_mem_valid(st, 0x24))
        return NULL;
    if (st != g_skid_style) {
        for (int i = 0; i < 12; i++)
            if (g_skid[i]) {
                wr_vk_texture_destroy(g_skid[i]);
                g_skid[i] = NULL;
            }
        g_skid_style = st;
    }
    if (g_skid[stage])
        return g_skid[stage];
    uint32_t rec = wr_rd32(st + 0x20) + 8u * (uint32_t)(stage < 8 ? SKID_FIRST + stage : DRIFT_FIRST + stage - 8);
    if (!wr_mem_valid(rec, 8) || !pipes_init())
        return NULL;
    uint32_t px = wr_rd32(rec), w = wr_rd8(rec + 4), h = wr_rd8(rec + 5);
    if (!w || !h || w > 64 || h > 64 || !wr_mem_valid(px, (h - 1) * 256u + w))
        return NULL;
    uint32_t img[64 * 64];
    for (uint32_t y = 0; y < h; y++)
        for (uint32_t x = 0; x < w; x++)
        {   /* the drift marks (8..): grainy as the bloody tracks (maintainer 2026-12-03: solid, they shone) */
            int keep = 1;
            if (stage >= 8) {
                uint32_t hh = (x * 73856093u) ^ (y * 19349663u) ^ (uint32_t)stage * 83492791u;
                hh ^= hh >> 13;
                keep = hh % 10u < 6u;
            }
            img[y * w + x] = wr_rd8(px + y * 256u + x) && keep ? 0xFFFFFFFFu : 0x00FFFFFFu;
        }
    g_skid[stage] = wr_vk_texture_create(w, h, img, g_gfx.linear);
    return g_skid[stage];
}

/* the game's next draws as a silhouette in this colour (RGBA bytes, 0 = off): gta2_manual.c, the outline of the
 * navigation arrows on the minimap */
static uint32_t g_force_rgba;
void gbh_force_colour(uint32_t rgba) { g_force_rgba = rgba; }
/* the game's next draws this much as solid (1 = as the game draws them): gta2_manual.c, GANG ARROWS (issue #24) */
static float g_alpha_scale = 1.0f;
void gbh_alpha_scale(float s) { g_alpha_scale = s < 0.0f ? 0.0f : s > 1.0f ? 1.0f : s; }

/* colour c (RGBA bytes) x blood colour b per channel; with_alpha: the alpha x b's alpha too */
static uint32_t tint_rgb(uint32_t c, uint32_t b, int with_alpha)
{
    uint32_t o = 0;
    for (int k = 0; k < 3; k++)
        o |= ((c >> (8 * k) & 0xFFu) * (b >> (8 * k) & 0xFFu) / 255u) << (8 * k);
    uint32_t a = c >> 24;
    if (with_alpha)
        a = a * (b >> 24) / 255u;
    return o | a << 24;
}

/* a port quad on the map in the night's light like the ground (maintainer 2026-12-02: unlit, the bloody tracks shone
 * pale at night): colour x (lights + ambient), as the game's ground texels */
static void pick_lights(const float wp[4][3], int n, uint16_t out[32]);
static void light_quad(gvert q[4], const float wp[4][3], uint32_t rgba)
{
    int dn = g_dn && g_dn_frame == g_gfx.frames;
    if (!dn && g_ambient == 255.0f)
        return;
    float a[3] = { g_ambient, g_ambient, g_ambient };
    if (dn)
        memcpy(a, g_dn_amb, sizeof a);
    for (int c = 0; c < 3; c++)
        a[c] = (a[c] < 0 ? 0 : a[c] > 255 ? 255 : a[c]) / 255.0f;
    uint32_t r = rgba & 0xFF, g = rgba >> 8 & 0xFF, b = rgba >> 16 & 0xFF;
    uint32_t amb = 0xFF000000u | (uint32_t)((float)b * a[2]) << 16 | (uint32_t)((float)g * a[1]) << 8 |
                   (uint32_t)((float)r * a[0]);
    if (gbh_lighting_enhanced()) {
        /* (maintainer 2026-12-03: by day the lamps, headlights and the sun on top of the full daylight made the tracks
         * glow) the lights only where it is dark: none at full ambient, all at night */
        float dark = 1.0f - (a[0] + a[1] + a[2]) / 3.0f;
        dark = dark < 0 ? 0 : dark > 1 ? 1 : dark;
        uint32_t lr = (uint32_t)((float)r * dark), lg = (uint32_t)((float)g * dark), lb = (uint32_t)((float)b * dark);
        uint16_t l[32];
        pick_lights(wp, 4, l);
        for (int i = 0; i < 4; i++) {
            q[i].wx = wp[i][0];
            q[i].wy = wp[i][1];
            q[i].wz = wp[i][2];
            q[i].base = 0xFF000000u | lb << 16 | lg << 8 | lr;   /* blue in the high byte, as lit_base */
            q[i].amb = amb;
            memcpy(q[i].l, l, sizeof l);
        }
    } else
        for (int i = 0; i < 4; i++)
            q[i].rgba = (rgba & 0xFF000000u) | (amb & 0xFFFFFFu);
}

/* a strip of skid mark from map point a to b (blocks), width w, the sprite's rows v0..v1 (0..1), stage 0..3, colour
 * rgba (RGBA bytes, alpha = strength) */
void gbh_ground_strip(float ax, float ay, float az, float bx, float by, float bz, float w, float v0, float v1,
                      int stage, uint32_t rgba)
{
    if (g_mod_r) {   /* a renderer mod draws it in its world */
        if (g_mod_r->fx_ground_strip)
            g_mod_r->fx_ground_strip(ax, ay, az, bx, by, bz, w, v0, v1, stage < 0 ? 0 : stage > 3 ? 3 : stage, rgba);
        return;
    }
    wr_vk_texture *t = skid_tex(stage < 0 ? 0 : stage > 3 ? 3 : stage);
    if (!t || (!g_tile.on && g_fit_ok <= 0))
        return;
    float dx = bx - ax, dy = by - ay, l = sqrtf(dx * dx + dy * dy);
    if (!(l > 1e-4f))
        return;
    float nx = -dy / l * w * 0.5f, ny = dx / l * w * 0.5f;
    gvert q[4];
    memset(q, 0, sizeof q);
    if (g_tile.on) {   /* on the tile just drawn: exactly its projection */
        const float mx[4] = { ax + nx, ax - nx, bx - nx, bx + nx }, my[4] = { ay + ny, ay - ny, by - ny, by + ny };
        for (int i = 0; i < 4; i++) {
            q[i].x = g_tile.ox + g_tile.kx * mx[i];
            q[i].y = g_tile.oy + g_tile.ky * my[i];
            q[i].w = g_tile.w;
        }
    } else if (!map_to_screen(ax + nx, ay + ny, az, &q[0]) || !map_to_screen(ax - nx, ay - ny, az, &q[1]) ||
               !map_to_screen(bx - nx, by - ny, bz, &q[2]) || !map_to_screen(bx + nx, by + ny, bz, &q[3]))
        return;
    const float u[4] = { 0, 1, 1, 0 }, v[4] = { v0, v0, v1, v1 };
    for (int i = 0; i < 4; i++) {
        q[i].u = u[i];
        q[i].v = v[i];
        q[i].rgba = rgba;
        memset(q[i].l, 0xFF, sizeof q[i].l);
    }
    float wp[4][3] = { { ax + nx, ay + ny, az }, { ax - nx, ay - ny, az }, { bx - nx, by - ny, bz },
                       { bx + nx, by + ny, bz } };
    light_quad(q, wp, rgba);
    gvert gv[6] = { q[0], q[1], q[2], q[0], q[2], q[3] };
    emit(t->set, BLEND_ALPHA, gv, 6);
}

/* a smoke puff (the port's car fire smoke, gta2_carfire.c): a soft, cloudy disc, white with alpha; the vertex colour
 * paints it */
static wr_vk_texture *g_puff;

static wr_vk_texture *puff_tex(void)
{
    if (g_puff || !pipes_init())
        return g_puff;
    enum { S = 32 };
    uint32_t img[S * S], h = 0x9E3779B9u;
    float nz[8][8];
    for (int y = 0; y < 8; y++)
        for (int x = 0; x < 8; x++) {
            h ^= h << 13; h ^= h >> 17; h ^= h << 5;
            nz[y][x] = (float)(h >> 8) / 16777216.0f;
        }
    for (int y = 0; y < S; y++)
        for (int x = 0; x < S; x++) {
            float u = ((float)x + 0.5f) / S * 2 - 1, v = ((float)y + 0.5f) / S * 2 - 1, d = sqrtf(u * u + v * v);
            /* soft edge, a little lumpy inside (bilinear value noise) */
            float fx = ((float)x + 0.5f) / S * 7, fy = ((float)y + 0.5f) / S * 7;
            int ix = (int)fx, iy = (int)fy;
            float tx = fx - (float)ix, ty = fy - (float)iy;
            float n = (nz[iy][ix] * (1 - tx) + nz[iy][ix + 1] * tx) * (1 - ty) +
                      (nz[iy + 1][ix] * (1 - tx) + nz[iy + 1][ix + 1] * tx) * ty;
            float e = 1.0f - d;
            if (e < 0) e = 0;
            float al = e * e * (3 - 2 * e) * (0.65f + 0.35f * n);
            img[y * S + x] = (uint32_t)(al * 255.0f) << 24 | 0xFFFFFFu;
        }
    g_puff = wr_vk_texture_create(S, S, img, g_gfx.linear);
    return g_puff;
}

/* a puff at map x, y, z: size (blocks across), turned by rot (radians), colour rgba (RGBA bytes, alpha = density) */
void gbh_puff(float x, float y, float z, float size, float rot, uint32_t rgba)
{
    if (g_mod_r) {
        if (g_mod_r->fx_puff)
            g_mod_r->fx_puff(x, y, z, size, rot, rgba);
        return;
    }
    wr_vk_texture *t = puff_tex();
    if (!t || g_fit_ok <= 0)
        return;
    gvert c;
    memset(&c, 0, sizeof c);
    if (!map_to_screen(x, y, z, &c) || !(fabs(g_ax[0]) > 1e-12))
        return;
    float px = (float)(size * 0.5 / (fabs(g_ax[0]) * c.w));   /* half size in screen pixels */
    float cs = cosf(rot) * px, sn = sinf(rot) * px, hb = size * 0.5f;
    const float cu[4] = { -1, 1, 1, -1 }, cv[4] = { -1, -1, 1, 1 }, u[4] = { 0, 1, 1, 0 }, v[4] = { 0, 0, 1, 1 };
    gvert q[4];
    float wp[4][3];
    for (int i = 0; i < 4; i++) {
        q[i] = c;
        q[i].x = c.x + cu[i] * cs - cv[i] * sn;
        q[i].y = c.y + cu[i] * sn + cv[i] * cs;
        q[i].u = u[i];
        q[i].v = v[i];
        q[i].rgba = rgba;
        memset(q[i].l, 0xFF, sizeof q[i].l);
        wp[i][0] = x + cu[i] * hb;
        wp[i][1] = y + cv[i] * hb;
        wp[i][2] = z;
    }
    light_quad(q, wp, rgba);
    gvert gv[6] = { q[0], q[1], q[2], q[0], q[2], q[3] };
    emit(t->set, BLEND_ALPHA, gv, 6);
}

/* a glowing streak (the port's sparks and embers, gta2_fx.c): a soft line from map point a to b, width in game screen
 * pixels, added (ONE, ONE) in colour rgba (RGBA bytes; alpha unused) - bright enough, it blooms */
static wr_vk_texture *g_streak;

void gbh_streak(float ax, float ay, float az, float bx, float by, float bz, float width, uint32_t rgba)
{
    if (g_mod_r) {
        if (g_mod_r->fx_streak)
            g_mod_r->fx_streak(ax, ay, az, bx, by, bz, width, rgba);
        return;
    }
    if (!pipes_init() || g_fit_ok <= 0)
        return;
    if (!g_streak) {
        enum { S = 16 };
        uint32_t img[S * S];
        for (int y = 0; y < S; y++)
            for (int x = 0; x < S; x++) {
                float u = ((float)x + 0.5f) / S * 2 - 1, v = ((float)y + 0.5f) / S * 2 - 1;
                float a = expf(-u * u * 3.5f) * (1.0f - v * v * v * v);   /* soft across, rounded ends */
                img[y * S + x] = (uint32_t)(a * 255.0f) << 24 | 0xFFFFFFu;
            }
        g_streak = wr_vk_texture_create(S, S, img, g_gfx.linear);
        if (!g_streak)
            return;
    }
    gvert pa, pb;
    memset(&pa, 0, sizeof pa);
    memset(&pb, 0, sizeof pb);
    if (!map_to_screen(ax, ay, az, &pa) || !map_to_screen(bx, by, bz, &pb))
        return;
    float dx = pb.x - pa.x, dy = pb.y - pa.y, l = sqrtf(dx * dx + dy * dy);
    float h = width * 0.5f;
    if (l < 1e-3f) {
        dx = 1;
        dy = 0;
        l = 1;
    }
    dx /= l;
    dy /= l;
    /* the caps reach half a width past the ends */
    float ex = dx * h, ey = dy * h, nx = -dy * h, ny = dx * h;
    gvert q[4];
    const float u[4] = { 0, 1, 1, 0 }, v[4] = { 0, 0, 1, 1 };
    for (int i = 0; i < 4; i++) {
        q[i] = i < 2 ? pa : pb;
        float sgn = (i == 0 || i == 3) ? 1.0f : -1.0f, end = i < 2 ? -1.0f : 1.0f;
        q[i].x += nx * sgn + ex * end;
        q[i].y += ny * sgn + ey * end;
        q[i].u = u[i];
        q[i].v = v[i];
        q[i].rgba = rgba | 0xFF000000u;
        q[i].base = 0x40000000u;   /* gbh.frag: unlit, the colour x the texel's alpha */
        q[i].amb = 0;
        memset(q[i].l, 0xFF, sizeof q[i].l);
    }
    gvert gv[6] = { q[0], q[1], q[2], q[0], q[2], q[3] };
    emit(g_streak->set, BLEND_ADD, gv, 6);
}

/* ENHANCED LIGHTING heat haze (2026-12-02, "1-3 autonomous"): over each fire the picture shimmers - a grid over the
 * fire samples a copy of the world drawn so far (bloom.c gbh_scene_copy) a little shifted, the shift waving in time,
 * strongest in the middle and nothing at the edge. src: n x (map x, y, z, radius in blocks, strength 0..1). */
VkDescriptorSet gbh_scene_copy(void);   /* bloom.c */

void gbh_haze(const float (*src)[5], int n)
{
    if (n <= 0 || getenv("GTA2_NOHAZE") || g_fit_ok <= 0 || !(fabs(g_ax[0]) > 1e-12))
        return;
    VkDescriptorSet set = gbh_scene_copy();
    if (!set)
        return;
    float W = (float)g_gfx.w, H = (float)g_gfx.h, t = (float)(wr_time_ms() % 100000u) * 0.001f;
    enum { G = 8 };
    for (int k = 0; k < n; k++) {
        gvert c;
        memset(&c, 0, sizeof c);
        if (!map_to_screen(src[k][0], src[k][1], src[k][2] + 0.4f, &c))
            continue;
        float R = (float)(src[k][3] / (fabs(g_ax[0]) * c.w)), amp = 1.3f * src[k][4];
        if (R < 2.0f || R > 400.0f)
            continue;
        gvert v[G + 1][G + 1];
        for (int j = 0; j <= G; j++)
            for (int i = 0; i <= G; i++) {
                float u = (float)i / G * 2 - 1, w = (float)j / G * 2 - 1, d2 = u * u + w * w;
                float f = d2 < 1.0f ? (1.0f - d2) * (1.0f - d2) : 0.0f;
                gvert *g = &v[j][i];
                *g = c;
                g->x = c.x + u * R;
                g->y = c.y + w * R * 1.15f - R * 0.15f;   /* a little taller, leaning up the screen */
                float ox = amp * f * sinf(t * 7.0f + g->y * 0.35f + (float)k * 1.7f);
                float oy = amp * f * cosf(t * 5.3f + g->x * 0.29f + (float)k * 2.3f) * 1.4f;
                g->u = (g->x + ox + 0.5f) / W;
                g->v = (g->y + oy + 0.5f) / H;
                g->rgba = (uint32_t)(f * 255.0f) << 24 | 0xFFFFFFu;
                g->base = g->amb = 0;
                memset(g->l, 0xFF, sizeof g->l);
            }
        for (int j = 0; j < G; j++)
            for (int i = 0; i < G; i++) {
                gvert q[6] = { v[j][i], v[j][i + 1], v[j + 1][i + 1], v[j][i], v[j + 1][i + 1], v[j + 1][i] };
                emit(set, BLEND_ALPHA, q, 6);
            }
    }
}

/* a small short light from the port's effects (a burst of sparks): lit in the next world draw, as the game's glows */
void gbh_fx_light(float x, float y, float z, float r, float g, float b, float rad)
{
    if (g_mod_r) {
        if (g_mod_r->fx_light)
            g_mod_r->fx_light(x, y, z, r, g, b, rad, GTA2MOD_FX_EMBER);
        return;
    }
    glow_push(x, y, z, r, g, b, rad, 0.1f, 2);
}

void gta2_bloodtracks_tile(uint64_t frame, int bx, int by, float z);   /* gta2_bloodtracks.c */
void gta2_bloodtracks_pool(float x, float y, float z, float r);
void gta2_footprints_person(uint64_t frame, uint32_t obj, float x, float y, float z);   /* gta2_footprints.c */
void gta2_footprints_tile(uint64_t frame, int bx, int by, float z);

/* a blood pool sprite drawn: its centre, and its radius as drawn - the map size of its quad, times the port's scale
 * (GORE > BIGGER POOLS draws some 1.6x); the blood covers about 0.7 of the quad's half width */
static void pool_report(uint32_t verts, int n)
{
    float x = 0, y = 0, z = 0, vx[8], vy[8];
    if (n > 8)
        n = 8;
    for (int i = 0; i < n; i++) {
        vx[i] = rdf(verts + 0x80u + 0x20u * (uint32_t)i);
        vy[i] = rdf(verts + 0x84u + 0x20u * (uint32_t)i);
        x += vx[i];
        y += vy[i];
        z += rdf(verts + 0x88u + 0x20u * (uint32_t)i);
    }
    x /= (float)n;
    y /= (float)n;
    float half = 0.0f;
    for (int i = 0; i < n; i++) {
        float h = fmaxf(fabsf(vx[i] - x), fabsf(vy[i] - y));
        if (h > half)
            half = h;
    }
    gta2_bloodtracks_pool(x, y, z / (float)n, 0.7f * half * g_port_quad_scale);
}
uint32_t gta2_bloodtracks_skid(float x, float y, float z);   /* DRIFT BLOOD: a skid mark's blood colour, 0 = none */
void gta2_carfire_note(float x, float y, float z, int big);      /* gta2_carfire.c */
int gta2_carfire_on_car(float x, float y, float z);
void gta2_carfire_explosion(float x, float y, float z);
void gta2_blast_car_paint(uint32_t car, uint32_t rgba);         /* gta2_blast.c */
void gta2_blast_tile(uint64_t frame, int bx, int by, float z);
void gta2_blast_draw(void);
void gta2_carfire_draw(void);
void gta2_fx_draw(void);

void gta2_lights_world(void);   /* gta2_lights.c: headlights, brake lights */

/* gbh_ResetLights = the start of a world draw: the port's lights for it */
static void synth_begin(void)
{
    g_nsynth = 0;
    if (!gbh_lighting_enhanced())
        return;
    if (getenv("GTA2_NOSYNTH"))   /* dev: the game's lights only */
        return;
    if (g_sun > 0.01f)   /* directional (gbh.frag spot.w < -15); reaches everything, the sun's colour x strength */
        gbh_synth_add(128.0f, 128.0f, 0.0f, g_sun_rgb[0], g_sun_rgb[1], g_sun_rgb[2], 0.52f * g_sun, 100000.0f,
                      g_sun_dir[0], g_sun_dir[1], g_sun_dir[2], -20.0f);
    gta2_lights_world();
    const glow *G = g_glow[g_gcur];
    for (int i = 0; i < g_nglow[g_gcur]; i++) {
        float m = G[i].r > G[i].g ? G[i].r : G[i].g;
        if (G[i].b > m) m = G[i].b;
        float k = m > 0 ? 1.0f / m : 0;   /* colour normalised; the strength goes into the intensity */
        float in = m * 0.9f;
        if (in > 1.4f) in = 1.4f;
        float cr = G[i].r * k, cg = G[i].g * k, cb = G[i].b * k, gx = G[i].x, gy = G[i].y, rad = G[i].rad;
        if (G[i].fire == 2) {   /* fixed: as the port set it */
            gbh_synth_add(gx, gy, G[i].z + 0.4f, cr, cg, cb, m, rad, 0, 0, 0, -3.0f);
            continue;
        }
        if (G[i].fire) {
            /* fire: warm orange light that flickers - two waves, each fire its own phase (from its place) */
            float t = (float)((double)wr_time_ns() * 1e-9);
            float h = G[i].x * 12.9898f + G[i].y * 78.233f;
            float fl = 0.8f + 0.13f * sinf(t * 11.0f + h) + 0.07f * sinf(t * 23.7f + h * 2.3f);
            /* small fires (a burning person) light as much as their flames suggest, not as little as the few
             * flame pixels: at least a warm pool of 1.6 blocks */
            /* (maintainer 2026-12-02: a tiny glowing remnant lit a big pool) the minimum grows with the flames' size:
             * full from a quarter block (a burning person), nothing extra for embers */
            float big = G[i].size / 0.25f;
            if (big > 1.0f) big = 1.0f;
            float imin = 0.6f * big, rmin = 0.4f + 0.5f * big;
            in = (in < imin ? imin : in) * 1.2f;
            if (in > 1.3f)
                in = 1.3f;
            in *= fl;
            if (rad < rmin)
                rad = rmin;
            /* the light dances a little, as flames do */
            gx += 0.04f * sinf(t * 7.3f + h * 1.7f);
            gy += 0.04f * sinf(t * 8.9f + h * 0.6f);
            cr = cr * 0.5f + 0.5f;
            cg = cg * 0.5f + 0.27f;
            cb = cb * 0.5f + 0.05f;
        }
        /* -3: a point light with the soft (squared) fall-off */
        gbh_synth_add(gx, gy, G[i].z + (G[i].fire ? 0.3f : 0.6f), cr, cg, cb, in, rad, 0, 0, 0, -3.0f);
    }
    if (!getenv("GTA2_NONEON")) {   /* dev: signs without their light */
        const neon *N = g_neon[g_gcur];
        for (int i = 0; i < g_nneon[g_gcur]; i++) {
            float m = N[i].r > N[i].g ? N[i].r : N[i].g;
            if (N[i].b > m) m = N[i].b;
            if (!(m > 0))
                continue;
            /* the colour normalised; brighter and further for big signs (area in blocks^2, share of glowing texels
             * already in r / g / b) */
            float k = 1.0f / m, in = 0.35f + m * 1.2f, rad = 1.3f + sqrtf(N[i].area) * 0.6f;
            if (in > 0.8f) in = 0.8f;
            if (rad > 2.6f) rad = 2.6f;
            gbh_synth_add(N[i].x, N[i].y, N[i].z, N[i].r * k, N[i].g * k, N[i].b * k, in, rad, 0, 0, 0, -3.0f);
        }
    }
    g_gcur ^= 1;
    g_nglow[g_gcur] = 0;
    g_nneon[g_gcur] = 0;
}

#define NPICK 32   /* lights per polygon (the vertex carries 32 indices; maintainer 2026-12-02: with 16 a traffic
                    * jam's headlights + the lamps were more, and neighbouring polygons dropped different ones: squares) */
typedef struct pick { float s; light *L; } pick;

static void pick_one(pick *best, int *nb, light *L, const float mn[3], const float mx[3])
{
    if ((L->packed & 0x30000u) != 0x10000u || L->intensity <= 0.0f)
        return;
    float dx = L->x < mn[0] ? mn[0] - L->x : L->x > mx[0] ? L->x - mx[0] : 0.0f;
    float dy = L->y < mn[1] ? mn[1] - L->y : L->y > mx[1] ? L->y - mx[1] : 0.0f;
    float dz = L->z < mn[2] ? mn[2] - L->z : L->z > mx[2] ? L->z - mx[2] : 0.0f;
    float d2 = dx * dx + dy * dy + dz * dz;
    if (d2 >= L->radius2)
        return;
    float sc = L->intensity * (L->r + L->g + L->b + 0.05f) * (1.0f - sqrtf(d2) * L->inv_radius);
    int k;
    if (*nb < NPICK) {
        k = (*nb)++;
    } else {
        if (best[NPICK - 1].s >= sc)
            return;
        k = NPICK - 1;
    }
    while (k > 0 && best[k - 1].s < sc) {
        best[k] = best[k - 1];
        k--;
    }
    best[k] = (pick){ sc, L };
}

/* up to 16 lights that reach the polygon (its world box), the strongest first */
static void pick_lights(const float wp[4][3], int n, uint16_t out[32])
{
    float mn[3] = { wp[0][0], wp[0][1], wp[0][2] }, mx[3] = { wp[0][0], wp[0][1], wp[0][2] };
    for (int i = 1; i < n; i++)
        for (int a = 0; a < 3; a++) {
            if (wp[i][a] < mn[a]) mn[a] = wp[i][a];
            if (wp[i][a] > mx[a]) mx[a] = wp[i][a];
        }
    pick best[NPICK];
    memset(best, 0, sizeof best);
    int nb = 0;
    for (int i = 0; i < g_nlights; i++)
        pick_one(best, &nb, &g_lights[i], mn, mx);
    for (int i = 0; i < g_nsynth; i++)
        pick_one(best, &nb, &g_synth[i], mn, mx);
    for (int i = 0; i < NPICK; i++) {
        int g = i < nb ? light_gpu(best[i].L) : -1;
        out[i] = g < 0 ? 0xFFFFu : (uint16_t)g;
    }
}

static void trace_draw(const char *what, uint32_t flags, uint32_t texva, uint32_t verts, int n)
{
    gtex *t = texva ? tex_find(texva) : NULL;
    char b[512];
    size_t o = (size_t)snprintf(b, sizeof b, "%s f=%05X tex=%ux%u dn=%d", what, flags, t ? t->w : 0, t ? t->h : 0,
                                g_dn && g_dn_frame == g_gfx.frames);
    for (int i = 0; i < n && o < sizeof b; i++) {
        uint32_t v = verts + 0x20u * (uint32_t)i;
        float x, y, z, u, vv;
        uint32_t a = wr_rd32(v), bb = wr_rd32(v + 4), c = wr_rd32(v + 8), d = wr_rd32(v + 0x18), e = wr_rd32(v + 0x1C);
        memcpy(&x, &a, 4); memcpy(&y, &bb, 4); memcpy(&z, &c, 4); memcpy(&u, &d, 4); memcpy(&vv, &e, 4);
        o += (size_t)snprintf(b + o, sizeof b - o, " (%.1f,%.1f z%.3f uv %.2f,%.2f)", x, y, z, u, vv);
    }
    wr_log("%s", b);
}

/* ENHANCED LIGHTING per sprite (numbers as in the .sty, tex_sprite; found with GTA2_FIRE_LOG and the F12 sprite
 * list, maintainer play test 2026-12-02) */
#define SPR_PHONE_LIT 1063   /* mission phone, its lit frame (1061 / 1062 the dark ones) */
enum { SC_GLOW, SC_NONE, SC_BULLET, SC_MUZZLE, SC_ROCKET_TRAIL, SC_PHONE };

static int sprite_class(int sp)
{
    if (sp >= 1054 && sp <= 1060)
        return SC_BULLET;          /* bullets / pellets in flight (orange streaks): no light, no glare */
    if ((sp >= 953 && sp <= 958) || (sp >= 1020 && sp <= 1024))
        return SC_MUZZLE;          /* muzzle flashes (bright first frame, then fading) */
    if (sp >= 1004 && sp <= 1017)
        return SC_NONE;            /* the rocket's exhaust puffs (also a damaged engine's smoke): stock, as the
                                    * game draws them, no light (maintainer 2026-12-02: "Raketenwerfer soll stock sein") */
    if (sp >= 960 && sp <= 966)
        return SC_NONE;            /* impact dust / smoke */
    if ((sp >= 983 && sp <= 985) || sp == 568)
        return SC_NONE;            /* sparks, ejected shells */
    if (sp >= 1061 && sp <= 1063)
        return SC_PHONE;
    return SC_GLOW;
}

static void scale_rgb(gvert *gv, uint32_t nv, float k)
{
    for (uint32_t i = 0; i < nv; i++) {
        uint32_t c = gv[i].rgba;
        uint32_t r = (uint32_t)((float)(c & 0xFF) * k), g = (uint32_t)((float)(c >> 8 & 0xFF) * k),
                 b = (uint32_t)((float)(c >> 16 & 0xFF) * k);
        gv[i].rgba = (c & 0xFF000000u) | b << 16 | g << 8 | r;
    }
}

static void sprite_special(int cls, int sp, const gvert *q, int n, gvert *gv, uint32_t nv, int *blend,
                           const gtex *t, float mx)
{
    switch (cls) {
    case SC_BULLET:
        /* (maintainer 2026-12-02: the cops' bullets glowed like lasers) a bullet gives no light; drawn dim, so it
         * stays a faint streak under the bloom threshold */
        if (*blend == BLEND_ADD)
            scale_rgb(gv, nv, 0.4f);
        break;
    case SC_MUZZLE: {
        /* a muzzle flash is a very short white-yellow blink: light from the bright frames only, falling with the
         * square of the frame's brightness (the fading frames give next to nothing) */
        float br = (t->avg[0] + t->avg[1] + t->avg[2]) / 3.0f * mx;
        /* (maintainer 2026-12-02: far too strong - a shotgun does not light a room) small and concentrated at the
         * muzzle: a hand's breadth of light on the ground around the gun */
        /* (2026-12-02 next test: now too small to be seen) about a car's width of light, bright at the muzzle */
        /* (2026-12-02 third test: may be brighter) the same size, 1.6x as bright */
        float in = 1.45f * (br / 0.37f) * (br / 0.37f);
        if (in > 1.45f) in = 1.45f;
        if (in > 0.08f)
            /* (2026-12-02: may light a small glow round the shooter, not a big one) a little wider */
            glow_fixed(q, n, 1.0f, 0.88f, 0.65f, in, 1.15f);
        break;
    }
    case SC_ROCKET_TRAIL: {
        /* (maintainer 2026-12-02: the rocket's trail was a white laser) the newest puffs are the motor's flame -
         * orange, they light; the older ones turn into grey-brown smoke that thins out (alpha, not added up) */
        /* (maintainer 2026-12-02: the grey smoke looked odd; a rocket drags no flame that lights the street) the
         * game's own puffs, but they do not add up to white: the newest (the motor's flame) a little dimmed, the
         * older ones fading out quickly; only a tiny light right at the nozzle */
        int k = sp - 1004;
        if (*blend == BLEND_ADD)
            /* (2026-12-02 later: still too much bloom) the flame 0.5, the older puffs 0.22 down to nothing */
            scale_rgb(gv, nv, k <= 2 ? 0.5f : 0.22f * (1.0f - (float)(k - 3) / 12.0f));
        if (k == 0)
            glow_fixed(q, n, 1.0f, 0.6f, 0.25f, 0.45f, 0.35f);
        break;
    }
    case SC_PHONE:
        /* the mission phone's lit frame: its handset glows orange-yellow and lights the pavement around it; the
         * game's blinking switches the frame and so the light */
        if (sp == SPR_PHONE_LIT)
            glow_fixed(q, n, 1.0f, 0.65f, 0.25f, 0.7f, 1.3f);
        break;
    default:
        break;
    }
}

/* ENHANCED LIGHTING: a car's or a person's shading on the ground, drawn just before its lit sprite (maintainer
 * 2026-12-02, "1-3 autonomous": shadows, ambient occlusion):
 *  - contact shade: its own silhouette, black, a little bigger and soft (four copies) - the ground darkens right
 *    under and around it, day and night;
 *  - at night, a shadow away from each of the two strongest lights on it (street lamps, headlights of other cars,
 *    fires): the silhouette pushed away from the light, longer the further the light, soft (three copies along
 *    the way), as dark as the light is strong there. The object's own lamps (headlights, a fire on it) cast none.
 * The silhouette = the sprite's texture with a black vertex colour (gbh.frag unlit: texel x colour). */
static void shade_copy(VkDescriptorSet set, const gvert *q, int n, float ox, float oy, float sc, float a)
{
    if (a <= 0.004f)
        return;
    float cx = 0, cy = 0;
    for (int i = 0; i < n; i++) {
        cx += q[i].x;
        cy += q[i].y;
    }
    cx /= (float)n;
    cy /= (float)n;
    gvert c[4];
    uint32_t col = (uint32_t)(a * 255.0f) << 24;
    for (int i = 0; i < n; i++) {
        c[i] = q[i];
        c[i].x = cx + (q[i].x - cx) * sc + ox;
        c[i].y = cy + (q[i].y - cy) * sc + oy;
        c[i].rgba = col;
        c[i].base = c[i].amb = 0;
        memset(c[i].l, 0xFF, sizeof c[i].l);
    }
    gvert g[6] = { c[0], c[1], c[2], c[0], c[2], c[3] };
    emit(set, BLEND_ALPHA, g, n == 4 ? 6 : 3);
}

static void obj_shade(VkDescriptorSet set, const gvert *q, int n, uint32_t verts, int car, int night)
{
    if (n != 4 || getenv("GTA2_NOSHADOW"))
        return;
    /* the object's map position and size (its draw carries them, +0x80) */
    float x = 0, y = 0, z = 0, x0 = 1e9f, x1 = -1e9f, y0 = 1e9f, y1 = -1e9f;
    for (int i = 0; i < 4; i++) {
        uint32_t wp = verts + 0x80u + 0x20u * (uint32_t)i;
        float wx = rdf(wp), wy = rdf(wp + 4);
        x += wx;
        y += wy;
        z += rdf(wp + 8);
        if (wx < x0) x0 = wx;
        if (wx > x1) x1 = wx;
        if (wy < y0) y0 = wy;
        if (wy > y1) y1 = wy;
    }
    x *= 0.25f;
    y *= 0.25f;
    z *= 0.25f;
    float half = ((x1 - x0) > (y1 - y0) ? (x1 - x0) : (y1 - y0)) * 0.5f;
    /* screen pixels per block here (the corners' spread over their map spread) */
    float sx0 = 1e9f, sx1 = -1e9f;
    for (int i = 0; i < 4; i++) {
        if (q[i].x < sx0) sx0 = q[i].x;
        if (q[i].x > sx1) sx1 = q[i].x;
    }
    float ppb = x1 - x0 > 0.05f ? (sx1 - sx0) / (x1 - x0) : 0.0f;
    if (!(ppb > 1.0f) || ppb > 2000.0f)
        return;
    /* contact shade: soft, close */
    float ca = car ? 0.13f : 0.10f, cs = car ? 1.06f : 1.10f, cd = ppb * 0.025f;
    shade_copy(set, q, 4, cd, cd, cs, ca);
    shade_copy(set, q, 4, -cd, cd, cs, ca);
    shade_copy(set, q, 4, cd, -cd, cs, ca);
    shade_copy(set, q, 4, -cd, -cd, cs, ca);
    /* no sun shadow by day: the game draws its own drop shadow (down-right), a second one doubled it (2026-12-03) */
    if (!night || g_dark < 0.05f)
        return;
    /* the two strongest lights on it */
    light *best[2] = { NULL, NULL };
    float bs[2] = { 0, 0 };
    for (int pass = 0; pass < 2; pass++) {
        light *arr = pass ? g_synth : g_lights;
        int cnt = pass ? g_nsynth : g_nlights;
        for (int i = 0; i < cnt; i++) {
            light *L = &arr[i];
            if ((L->packed & 0x30000u) != 0x10000u || L->intensity <= 0.0f || L->cosc < -15.0f)
                continue;   /* (not the sun) */
            float dx = x - L->x, dy = y - L->y, d = sqrtf(dx * dx + dy * dy);
            if (d >= L->radius || d < half * 0.9f + 0.1f)
                continue;   /* out of reach, or its own lamp / a fire on it */
            if (L->cosc >= -1.0f || L->cosc < -8.0f) {   /* a spot (headlights): only in front of it */
                float l2 = sqrtf(L->dx * L->dx + L->dy * L->dy);
                if (l2 > 1e-4f && (dx * L->dx + dy * L->dy) / (d * l2) < 0.5f)
                    continue;
            }
            float s = L->intensity * (L->r + L->g + L->b) / 3.0f * (1.0f - d * L->inv_radius);
            if (s > bs[0]) {
                bs[1] = bs[0];
                best[1] = best[0];
                bs[0] = s;
                best[0] = L;
            } else if (s > bs[1]) {
                bs[1] = s;
                best[1] = L;
            }
        }
    }
    for (int k = 0; k < 2; k++) {
        light *L = best[k];
        if (!L)
            continue;
        float dx = x - L->x, dy = y - L->y, d = sqrtf(dx * dx + dy * dy);
        float a = bs[k] * 0.55f;
        if (a > 0.42f) a = 0.42f;
        a *= g_dark;   /* the lamps' shadows fade in with the dusk */
        if (a < 0.03f)
            continue;
        /* the further from the light, the longer: a lamp right above makes a short one */
        float len = (0.12f + 0.55f * d * L->inv_radius) * (car ? 1.0f : 0.7f);
        float ux = dx / d * len * ppb, uy = dy / d * len * ppb;
        /* one smear, not copies apart: three copies at 45 / 75 / 100 % stood as three people side by side, a
         * person being far narrower than the shadow is long (maintainer 2026-12-05). Ten close copies, fading out */
        for (int c = 1; c <= 10; c++) {
            float t = (float)c / 10.0f;
            shade_copy(set, q, 4, ux * t, uy * t, 1.0f + 0.08f * t, a * 0.16f * (1.0f - 0.7f * t));
        }
    }
    (void)z;
}

/* a renderer mod draws (no Vulkan here): what the port's own effects learn from the game's draws still has to be
 * learnt - the blood pools that start bloody tyre tracks, the flames of burning cars and people, the explosions -
 * so the effects (gta2_bloodtracks.c, gta2_carfire.c, gta2_fx.c) run and reach the mod through gbh_ground_strip,
 * gbh_puff, gbh_streak and gbh_fx_light. A burning person's flames get a fire light of their own here: the mod's
 * fire lights come from the game's particles, and a person on fire has none. */
static void mod_fx_detect(gtex *t, const gvert *q, int n, uint32_t flags, uint32_t verts)
{
    int sp = tex_sprite(t);
    if (sp < 0)
        return;
    if (sp >= 1048 && sp <= 1053 && (flags & 0x8000u) && wr_mem_valid(verts + 0x80, 0x20u * (uint32_t)n))
        pool_report(verts, n);
    if (!gbh_lighting_enhanced())
        return;
    float fx, fy, fz, fs;
    if (sp >= 877 && sp <= 896 && glow_at(q, n, &fx, &fy, &fz, &fs))
        gta2_carfire_explosion(fx, fy, fz);
    if (((sp >= 953 && sp <= 958) || (sp >= 821 && sp <= 828)) && glow_at(q, n, &fx, &fy, &fz, &fs)) {
        gta2_carfire_note(fx, fy, fz, sp <= 828);
        if (sp <= 828 && !gta2_carfire_on_car(fx, fy, fz) && g_mod_r->fx_light)   /* a person on fire */
            g_mod_r->fx_light(fx, fy, fz + 0.15f, 1.0f, 0.5f, 0.14f, 2.2f, GTA2MOD_FX_FIRE);
    }
}

static void draw_core(uint32_t flags, uint32_t texva, uint32_t verts, uint32_t shade, int n, int quad)
{
    if (g_trace < 0) {
        const char *e = getenv("WR_GBH_TRACE");
        g_trace = e && *e ? atoi(e) : 0;
    }
    if (g_trace && (uint32_t)g_trace == (uint32_t)g_gfx.frames && wr_mem_valid(verts, 0x80))
        trace_draw(quad ? "quad" : "tri", flags, texva, verts, n);
    if (g_trace && (uint32_t)g_trace == (uint32_t)g_gfx.frames && (flags & 0x10000u) && rdf(verts) > 420.0f &&
        rdf(verts + 4) < 60.0f) {
        char b[256];
        size_t o = 0;
        for (uint32_t k = 0; k < 64 && o < sizeof b - 12; k++) {
            uint32_t w = MEM32(g_wr_main_ctx->r_esp + 4 * k);
            if (w >= 0x401000 && w < 0x56E000)
                o += (size_t)snprintf(b + o, sizeof b - o, " %08X", w);
        }
        wr_log("HUD sprite at %.1f,%.1f, guest stack code words:%s", rdf(verts), rdf(verts + 4), b);
    }
    if (!wr_mem_valid(verts, 0x20u * (uint32_t)n))
        return;
    if (rdf(verts + 8) <= 0.0f)
        return;
    /* issue #9: a sprite's shadow (sub_004BE060: flags 0x2180, all colours 0xA0000000, moved 5 x the HUD scale right and
     * down) keeps its distance in proportion to the sprite under MANUAL CAMERA (gta2_shadow_scale) */
    if (quad && flags == 0x2180u && wr_rd32(verts + 0x10) == 0xA0000000u) {
        float s = gta2_shadow_scale();
        uint32_t cam = wr_rd32(0x005E3CC4u);
        if (s < 1.0f && cam && wr_mem_valid(cam + 0xA8, 4)) {
            float d = 5.0f * (float)(int32_t)wr_rd32(cam + 0xA8) / 16384.0f, k = d * (s - 1.0f);
            static int logged;
            if (!logged++)
                wr_log("shadow: offset %.2f px, scale %.3f -> moved back %.2f (MANUAL CAMERA)", d, s, -k);
            for (int i = 0; i < 4; i++) {
                uint32_t v = verts + 0x20u * (uint32_t)i;
                wrf(v, rdf(v) + k);
                wrf(v + 4, rdf(v + 4) + k);
            }
        }
    }
    float minx = 1e30f, maxx = -1e30f, miny = 1e30f, maxy = -1e30f;
    for (int i = 0; i < n; i++) {
        float x = rdf(verts + 0x20u * (uint32_t)i), y = rdf(verts + 0x20u * (uint32_t)i + 4);
        if (x < minx) minx = x;
        if (x > maxx) maxx = x;
        if (y < miny) miny = y;
        if (y > maxy) maxy = y;
    }
    /* quad: sprite vertices are generated below; the original tests the
     * caller's array as it is (v1..v3 may be stale) - same here */
    if (minx > g_win[2] || maxx < g_win[0] || miny > g_win[3] || maxy < g_win[1])
        return;
    if (quad && (flags & 0x10000u))
        flags |= 0x20000u;
    int blend = !(flags & 0x380u) ? BLEND_OPAQUE : (flags & 0x200u) ? BLEND_ADD : BLEND_ALPHA;
    int nearest = (flags & 0x20000u) != 0;

    gtex *t = texva ? tex_find(texva) : NULL;
    if (t)
        tex_sync(t);
    float inv = t ? t->inv_size : 1.0f;

    if (quad && (flags & 0x10000u) && t) {
        float x0 = rdf(verts), y0 = rdf(verts + 4), z0 = rdf(verts + 8);
        float w = (float)t->w, h = (float)t->h, e1 = 0.001f, e2 = 0.001f;
        float px[4] = { x0, x0 + w - e1, x0 + w - e1, x0 };
        float py[4] = { y0, y0, y0 + h - e1, y0 + h - e1 };
        float pu[4] = { 0, w - e2, w - e2, 0 };
        float pv[4] = { 0, 0, h - e2, h - e2 };
        for (int i = 0; i < 4; i++) {
            uint32_t v = verts + 0x20u * (uint32_t)i;
            if (i) {
                wrf(v, px[i]);
                wrf(v + 4, py[i]);
                wrf(v + 8, z0);
            }
            wrf(v + 0x18, pu[i]);
            wrf(v + 0x1C, pv[i]);
        }
    }
    for (int i = 0; i < n; i++) {
        uint32_t v = verts + 0x20u * (uint32_t)i;
        wr_wr32(v + 0x0C, wr_rd32(v + 0x08));          /* rhw = z */
        wrf(v + 0x18, rdf(v + 0x18) * inv);
        wrf(v + 0x1C, rdf(v + 0x1C) * inv);
        if (!(flags & 0x2000u)) {
            uint32_t s = shade & 0xFF;
            wr_wr32(v + 0x10, 0xFF000000u | s << 16 | s << 8 | s);
        }
        wr_wr32(v + 0x14, 0);
    }
    /* ENHANCED LIGHTING: the light formula runs per pixel on the GPU; the CPU path below still writes the
     * vertex colours back as the original does (the game may read them) */
    /* every lit draw carries its map position (+0x80): the screen <-> map fit, in any light, any LIGHTING */
    if ((flags & 0x8000u) && g_fit_frame == g_gfx.frames && wr_mem_valid(verts + 0x80, 0x20u * (uint32_t)n))
        for (int i = 0; i < n; i++) {
            uint32_t v = verts + 0x20u * (uint32_t)i, wp = verts + 0x80u + 0x20u * (uint32_t)i;
            fit_add(rdf(v), rdf(v + 4), rdf(v + 8), rdf(wp), rdf(wp + 4), rdf(wp + 8));
        }
    int lit = 0;
    uint32_t lit_base[4] = { 0 }, lit_amb = 0;
    float lit_wp[4][3];
    uint16_t lit_l[32];
    if ((flags & 0x8000u) && gbh_lighting_enhanced() && wr_mem_valid(verts + 0x80, 0x20u * (uint32_t)n)) {
        int dn = g_dn && g_dn_frame == g_gfx.frames;
        if ((dn || g_ambient != 255.0f) && pipes_init() && gfx_begin_drawing()) {
            lit = 1;
            float k = (float)(shade & 0xFF) / 255.0f, a[3] = { g_ambient, g_ambient, g_ambient };
            if (dn)
                memcpy(a, g_dn_amb, sizeof a);
            for (int c = 0; c < 3; c++)
                a[c] = a[c] < 0 ? 0 : a[c] > 255 ? 255 : a[c];
            lit_amb = 0xFF000000u | (uint32_t)a[2] << 16 | (uint32_t)a[1] << 8 | (uint32_t)a[0];
            if (g_split)
                lit_amb &= 0xFEFFFFFFu;   /* dev split screen: the left half shows the original colours */
            for (int i = 0; i < n; i++) {
                uint32_t v = verts + 0x20u * (uint32_t)i, wp = verts + 0x80u + 0x20u * (uint32_t)i;
                uint32_t c = wr_rd32(v + 0x10);   /* ARGB before the lights */
                uint32_t r = (uint32_t)((float)((c >> 16) & 255) * k), g = (uint32_t)((float)((c >> 8) & 255) * k),
                         b = (uint32_t)((float)(c & 255) * k);
                /* base alpha: 0xFF lit, 0xC0 lit + its neon texels glow (gbh.frag) */
                lit_base[i] = (t && (t->neon || (quad && tex_sprite(t) == SPR_PHONE_LIT)) && !getenv("GTA2_NONEON") ? 0xC0000000u : 0xFF000000u) | b << 16 | g << 8 | r;
                lit_wp[i][0] = rdf(wp);
                lit_wp[i][1] = rdf(wp + 4);
                lit_wp[i][2] = rdf(wp + 8);
            }
            pick_lights(lit_wp, n, lit_l);
        }
    }
    if (flags & 0x8000u) {
        if (g_dn && g_dn_frame == g_gfx.frames)
            apply_lights_dn(verts, n, shade);
        else if (g_ambient != 255.0f)
            apply_lights(verts, n, shade);
    }

    gvert gv[6];
    gvert q[4];
    for (int i = 0; i < n; i++) {
        uint32_t v = verts + 0x20u * (uint32_t)i;
        float rhw = rdf(v + 0x0C);
        uint32_t c = wr_rd32(v + 0x10);
        q[i].x = rdf(v);
        q[i].y = rdf(v + 4);
        q[i].w = rhw > 0 ? 1.0f / rhw : 1.0f;
        q[i].u = rdf(v + 0x18);
        q[i].v = rdf(v + 0x1C);
        q[i].rgba = (c & 0xFF00FF00u) | ((c >> 16) & 0xFFu) | ((c & 0xFFu) << 16);   /* ARGB -> RGBA bytes */
        q[i].wx = q[i].wy = q[i].wz = 0;
        q[i].base = q[i].amb = 0;
        memset(q[i].l, 0xFF, sizeof q[i].l);
        if (lit) {
            q[i].wx = lit_wp[i][0];
            q[i].wy = lit_wp[i][1];
            q[i].wz = lit_wp[i][2];
            q[i].base = lit_base[i];
            q[i].amb = lit_amb;
            memcpy(q[i].l, lit_l, sizeof lit_l);
        }
    }
    if (lit && t && t->neon && n == 4)
        neon_add(t, lit_wp, q, n);
    if (g_port_quad_tint != 1.0f || g_port_quad_alpha != 1.0f) {   /* MORE BLOOD: drying pools */
        for (int i = 0; i < n; i++) {
            uint32_t c = q[i].rgba;
            uint32_t r = (uint32_t)((float)(c & 0xFF) * g_port_quad_tint);
            uint32_t g = (uint32_t)((float)(c >> 8 & 0xFF) * g_port_quad_tint);
            uint32_t b = (uint32_t)((float)(c >> 16 & 0xFF) * g_port_quad_tint);
            uint32_t a = (uint32_t)((float)(c >> 24) * g_port_quad_alpha);
            q[i].rgba = r | g << 8 | b << 16 | a << 24;
        }
        if (g_port_quad_alpha < 1.0f && blend == BLEND_OPAQUE)
            blend = BLEND_ALPHA;
    }
    if (g_port_quad_scale != 1.0f && n == 4) {   /* the port draws this sprite bigger (MORE BLOOD) */
        float cx = (q[0].x + q[1].x + q[2].x + q[3].x) * 0.25f, cy = (q[0].y + q[1].y + q[2].y + q[3].y) * 0.25f;
        for (int i = 0; i < 4; i++) {
            q[i].x = cx + (q[i].x - cx) * g_port_quad_scale;
            q[i].y = cy + (q[i].y - cy) * g_port_quad_scale;
        }
    }
    uint32_t nv;
    if (n == 3) {
        gv[0] = q[0]; gv[1] = q[1]; gv[2] = q[2];
        nv = 3;
    } else {   /* fan v0 v1 v2 v3 */
        gv[0] = q[0]; gv[1] = q[1]; gv[2] = q[2];
        gv[3] = q[0]; gv[4] = q[2]; gv[5] = q[3];
        nv = 6;
    }
    if (g_globals)
        wr_wr32(g_globals, wr_rd32(g_globals) + (n == 3 ? 1u : 2u));
    /* everything the game can see is done; no GPU (headless, or a renderer mod draws): no drawing */
    if (!pipes_init()) {
        if (g_mod_r && quad && t)
            mod_fx_detect(t, q, n, flags, verts);
        return;
    }
    if (quad && t) {
        int sp = tex_sprite(t);
        if (sp >= 0) {
            drawn_add(sp, q, n, blend, (flags & 0x8000u) != 0, t);
            if (sp >= 1048 && sp <= 1053 && (flags & 0x8000u) && wr_mem_valid(verts + 0x80, 0x20u * (uint32_t)n))
                pool_report(verts, n);   /* a blood pool: tyre tracks, FOOTPRINTS */
            if ((flags & 0x8000u) && wr_mem_valid(verts + 0x80, 0x20u * (uint32_t)n) && g_gta2_object_drawing &&
                (sprite_type(sp) == 1 ||
                 (wr_mem_valid(g_gta2_object_drawing + 0x30, 4) && wr_rd32(g_gta2_object_drawing + 0x30) == 3))) {
                /* a person drawn (FOOTPRINTS, gta2_footprints.c): the object's centre on the map */
                float x = 0, y = 0, z = 0;
                for (int i = 0; i < n; i++) {
                    x += rdf(verts + 0x80u + 0x20u * (uint32_t)i);
                    y += rdf(verts + 0x84u + 0x20u * (uint32_t)i);
                    z += rdf(verts + 0x88u + 0x20u * (uint32_t)i);
                }
                gta2_footprints_person(g_gfx.frames, g_gta2_object_drawing, x / (float)n, y / (float)n, z / (float)n);
            }
            if (sp >= 1048 && sp <= 1053 && !g_blood_rgba) {   /* a blood pool: its colour for the tyre tracks */
                /* (maintainer 2026-12-02: the tracks looked like dirt) not the most common texel (a brown-grey
                 * one) but the reddest of the common ones: the blood's own red */
                gtex *bt = tex_find(texva);
                if (bt && bt->pal && bt->pixels &&
                    wr_mem_valid(bt->pixels, (uint32_t)(bt->h ? bt->h - 1 : 0) * 256u + bt->w)) {
                    uint32_t cnt[256] = { 0 }, most = 0;
                    for (uint32_t y = 0; y < bt->h; y++)
                        for (uint32_t x = 0; x < bt->w; x++)
                            cnt[wr_rd8(bt->pixels + y * 256u + x)]++;
                    for (int i = 1; i < 256; i++)
                        if (cnt[i] > most)
                            most = cnt[i];
                    int best = -1, red = -1000;
                    for (int i = 1; i < 256; i++) {
                        if (!cnt[i] || cnt[i] * 8u < most)
                            continue;
                        uint32_t c = bt->pal->rgba[i];
                        int r = (int)(c & 0xFF), g = (int)(c >> 8 & 0xFF), b = (int)(c >> 16 & 0xFF);
                        if (r - (g + b) / 2 > red) {
                            red = r - (g + b) / 2;
                            best = i;
                        }
                    }
                    if (best > 0 && red > 30)
                        g_blood_rgba = bt->pal->rgba[best] | 0xFF000000u;
                }
                if (g_blood_rgba)
                    wr_log("bloodtracks: blood pool colour %08X (RGBA bytes)", g_blood_rgba);
            }
        }
    }
    VkDescriptorSet set = t ? tex_set(t, nearest) : g_white->set;
    int car_flame = 0;
    if (quad && t && gbh_lighting_enhanced()) {
        uint32_t c = wr_rd32(verts + 0x10);
        float cr = (float)(c >> 16 & 255), cg = (float)(c >> 8 & 255), cb = (float)(c & 255);
        float mx = (cr > cg ? (cr > cb ? cr : cb) : (cg > cb ? cg : cb)) / 255.0f;
        int sp = tex_sprite(t), cls = sprite_class(sp);
        if (sp >= 877 && sp <= 896) {   /* an explosion: no car fire smoke in or right after it (gta2_carfire.c) */
            float fx, fy, fz, fs;
            if (glow_at(q, n, &fx, &fy, &fz, &fs))
                gta2_carfire_explosion(fx, fy, fz);
        }
        if ((sp >= 953 && sp <= 958) || (sp >= 821 && sp <= 828)) {
            /* flames: noted for the car fires (gta2_carfire.c); the small ones on a burning car are its fire, not
             * a muzzle flash (the same sprites): fire light, no flash */
            float fx, fy, fz, fs;
            if (glow_at(q, n, &fx, &fy, &fz, &fs)) {
                gta2_carfire_note(fx, fy, fz, sp <= 828);
                if (cls == SC_MUZZLE && gta2_carfire_on_car(fx, fy, fz)) {
                    cls = SC_GLOW;
                    car_flame = 1;
                }
            }
        }
        if (cls == SC_GLOW && blend == BLEND_ADD)   /* additive = ONE, ONE: the vertex colour's rgb scales it */
            glow_add(q, n, t, mx, fire_like(t));
        else if (cls == SC_GLOW && !(flags & 0x8000u) && fire_like(t))   /* flames: unlit, as opaque as the alpha */
            glow_add(q, n, t, mx * (float)(c >> 24) / 255.0f * 1.5f, 1);
        else
            sprite_special(cls, sp, q, n, gv, nv, &blend, t, mx);
    }
    if (quad && t && (flags & 0x8000u) && gbh_lighting_enhanced() && blend == BLEND_ALPHA && g_dn_end_frame != g_gfx.frames &&
        wr_mem_valid(verts + 0x80, 0x80)) {
        int sp = tex_sprite(t), ty = sp >= 0 ? sprite_type(sp) : -1;
        /* a car with a delta on (a door open: getting in or out) is drawn from a copy the game builds, which is no
         * style sprite: what it is comes from the object being drawn (sub_004BE060), or its shade dropped out for
         * as long as the door was open (maintainer 2026-12-03). One shade per object: the light layer drawn over a
         * car's body is a copy too and must not get a second one. */
        static uint32_t shaded_obj;
        static uint64_t shaded_frame;
        uint32_t obj = g_gta2_object_drawing;
        if (ty < 0 && obj && wr_mem_valid(obj + 0x30, 4)) {
            uint32_t base = wr_rd32(obj + 0x30);
            ty = base == 2 ? 0 : base == 3 ? 1 : -1;
        }
        if (ty == 0 && obj && t->mean && wr_mem_valid(obj + 8, 4))
            gta2_blast_car_paint(wr_rd32(obj + 8), t->mean);   /* DEBRIS: pieces in the car's own colour */
        if ((ty == 0 || ty == 1) && !(obj && obj == shaded_obj && shaded_frame == g_gfx.frames)) {   /* cars, people */
            obj_shade(set, q, n, verts, ty == 0, lit);
            shaded_obj = obj;
            shaded_frame = g_gfx.frames;
        }
    }
    if (quad && t && (flags & 0x8000u) && blend == BLEND_ALPHA && wr_mem_valid(verts + 0x80, 0x20u * (uint32_t)n)) {
        int sp = tex_sprite(t);
        if (sp >= DRIFT_FIRST && sp <= DRIFT_FIRST + 3) {
            /* DRIFT BLOOD (maintainer 2026-12-03): the game's skid mark under a bloody car's wheel in blood - its shape
             * as a white mask, painted with the blood's colour, its light kept */
            float x = 0, y = 0, z = 0;
            for (int i = 0; i < n; i++) {
                x += rdf(verts + 0x80u + 0x20u * (uint32_t)i);
                y += rdf(verts + 0x84u + 0x20u * (uint32_t)i);
                z += rdf(verts + 0x88u + 0x20u * (uint32_t)i);
            }
            uint32_t bc = gta2_bloodtracks_skid(x / (float)n, y / (float)n, z / (float)n);
            wr_vk_texture *mt = bc ? skid_tex(8 + sp - DRIFT_FIRST) : NULL;   /* its own shape */
            if (mt) {
                set = mt->set;
                for (uint32_t i = 0; i < nv; i++) {
                    gv[i].rgba = tint_rgb(gv[i].rgba, bc, 1);
                    if (gv[i].base >> 24 >= 0x80u) {   /* lit (gbh.frag: base.a >= 0.5) */
                        gv[i].base = tint_rgb(gv[i].base, bc, 0);
                        gv[i].amb = tint_rgb(gv[i].amb, bc, 0);
                    }
                }
            }
        }
    }
    if (g_force_rgba)   /* gbh_force_colour: a silhouette in one colour (the minimap arrows' outline) */
        for (uint32_t i = 0; i < nv; i++) {
            gv[i].rgba = g_force_rgba;
            gv[i].base = 0;
        }
    if (g_alpha_scale < 1.0f)   /* gbh_alpha_scale: the vertices' alpha (the top byte) scaled */
        for (uint32_t i = 0; i < nv; i++) {
            uint32_t al = (uint32_t)lroundf((float)(gv[i].rgba >> 24) * g_alpha_scale);
            gv[i].rgba = (gv[i].rgba & 0x00FFFFFFu) | (al << 24);
        }
    emit(set, blend, gv, nv);
    /* (maintainer 2026-12-02: burning people's fire looked dull and flat - glow like the flame thrower) the game's
     * flame sprites (alpha blended) get their own colours added once more: the flame's core shines and blooms */
    if (quad && t && blend == BLEND_ADD && !car_flame && gbh_lighting_enhanced() &&
        sprite_class(tex_sprite(t)) == SC_MUZZLE) {
        /* (maintainer 2026-12-02: the gun's muzzle flash with some bloom, like the burning people) the flash
         * added once more: its bright core passes the bloom's threshold */
        scale_rgb(gv, nv, 0.8f);
        emit(set, BLEND_ADD, gv, nv);
    }
    if (quad && t && blend == BLEND_ALPHA && !(flags & 0x8000u) && gbh_lighting_enhanced()) {
        int sp = tex_sprite(t);
        if (sp >= 821 && sp <= 828) {
            scale_rgb(gv, nv, 0.55f);
            for (uint32_t i = 0; i < nv; i++)
                gv[i].base = 0x40000000u;   /* gbh.frag: unlit, the colour x the texel's alpha (no colour-key box) */
            emit(set, BLEND_ADD, gv, nv);
        }
    }
}

static void swap_uv(uint32_t a, uint32_t b)
{
    uint32_t u = wr_rd32(a + 0x18), v = wr_rd32(a + 0x1C);
    wr_wr32(a + 0x18, wr_rd32(b + 0x18));
    wr_wr32(a + 0x1C, wr_rd32(b + 0x1C));
    wr_wr32(b + 0x18, u);
    wr_wr32(b + 0x1C, v);
}

static void tile_uvs(uint32_t *pflags, uint32_t verts)
{
    uint32_t flags = *pflags;
    uint32_t v0 = verts, v1 = verts + 0x20, v2 = verts + 0x40, v3 = verts + 0x60;
    if (!(flags & 0x4000u)) {
        const float d[4][2] = { { 0.5f, 0.5f }, { 63.4999f, 0.5f }, { 63.4999f, 63.4999f }, { 0.5f, 63.4999f } };
        for (int i = 0; i < 4; i++) {
            wrf(verts + 0x20u * (uint32_t)i + 0x18, d[i][0]);
            wrf(verts + 0x20u * (uint32_t)i + 0x1C, d[i][1]);
        }
    }
    uint32_t rot = flags & 0x60u;
    if (rot == 0x20u) {          /* v0<-v3, v3<-v2, v2<-v1, v1<-v0_old */
        swap_uv(v0, v3); swap_uv(v3, v2); swap_uv(v2, v1);
    } else if (rot == 0x60u) {   /* v0<-v1, v1<-v2, v2<-v3, v3<-v0_old */
        swap_uv(v0, v1); swap_uv(v1, v2); swap_uv(v2, v3);
    } else if (rot == 0x40u) {
        flags ^= 0x18u;
    }
    if (flags & 0x08u) { swap_uv(v0, v1); swap_uv(v3, v2); }
    if (flags & 0x10u) { swap_uv(v0, v3); swap_uv(v1, v2); }
    *pflags = flags;
}

/* ---- exports: drawing -------------------------------------------------------------------------- */

WR_HANDLER(gbh_DrawTriangle)
{
    (void)base;
    if (g_mod_r && g_mod_r->draw_triangle)
        g_mod_r->draw_triangle(WR_ARG(0), WR_ARG(1), WR_ARG(2), WR_ARG(3));
    draw_core(WR_ARG(0), WR_ARG(1), WR_ARG(2), WR_ARG(3), 3, 0);
    WR_RET(0, 4);
}

/* a quad to the renderer mod, with what the port changes on the way (GORE: bigger, drying pools - g_port_quad_*):
 * the game's own 4 vertices are changed in place for the call and put back, so the mod sees what the port draws */
static void mod_draw_quad(uint32_t flags, uint32_t tex, uint32_t verts, uint32_t shade, uint32_t ret)
{
    if ((g_port_quad_scale == 1.0f && g_port_quad_tint == 1.0f && g_port_quad_alpha == 1.0f) ||
        !wr_mem_valid(verts, 0x80)) {
        g_mod_r->draw_quad(flags, tex, verts, shade, ret);
        return;
    }
    uint8_t saved[0x80];
    memcpy(saved, wr_ptr(verts), sizeof saved);
    float cx = 0, cy = 0;
    for (int i = 0; i < 4; i++) {
        cx += rdf(verts + 0x20u * (uint32_t)i) * 0.25f;
        cy += rdf(verts + 0x20u * (uint32_t)i + 4) * 0.25f;
    }
    for (int i = 0; i < 4; i++) {
        uint32_t v = verts + 0x20u * (uint32_t)i;
        float x = rdf(v), y = rdf(v + 4);
        x = cx + (x - cx) * g_port_quad_scale;
        y = cy + (y - cy) * g_port_quad_scale;
        memcpy(wr_ptr(v), &x, 4);
        memcpy(wr_ptr(v + 4), &y, 4);
        uint32_t c = wr_rd32(v + 0x10);   /* ARGB */
        uint32_t b = (uint32_t)((float)(c & 0xFF) * g_port_quad_tint);
        uint32_t g = (uint32_t)((float)(c >> 8 & 0xFF) * g_port_quad_tint);
        uint32_t r = (uint32_t)((float)(c >> 16 & 0xFF) * g_port_quad_tint);
        uint32_t a = (uint32_t)((float)(c >> 24) * g_port_quad_alpha);
        c = a << 24 | r << 16 | g << 8 | b;
        memcpy(wr_ptr(v + 0x10), &c, 4);
    }
    g_mod_r->draw_quad(flags, tex, verts, shade, ret);
    memcpy(wr_ptr(verts), saved, sizeof saved);
}

WR_HANDLER(gbh_DrawQuad)
{
    (void)base;
    if (g_mod_r && g_mod_r->draw_quad)   /* the return address tells the object draw's world sprites from 2D */
        mod_draw_quad(WR_ARG(0), WR_ARG(1), WR_ARG(2), WR_ARG(3), MEM32(g_esp));
    draw_core(WR_ARG(0), WR_ARG(1), WR_ARG(2), WR_ARG(3), 4, 1);
    WR_RET(0, 4);
}

WR_HANDLER(gbh_DrawTile)
{
    (void)base;
    uint32_t flags = WR_ARG(0), verts = WR_ARG(2);
    if (g_mod_r && g_mod_r->draw_tile)   /* the game's own flags and UVs, before the port's fix-up */
        g_mod_r->draw_tile(flags, WR_ARG(1), verts, WR_ARG(3));
    if (wr_mem_valid(verts, 0x80))
        tile_uvs(&flags, verts);
    draw_core(flags, WR_ARG(1), verts, WR_ARG(3), 4, 1);
    /* a flat lid on the map: the bloody tyre tracks on it, right after it (gta2_bloodtracks.c) */
    if ((flags & 0x8000u) && wr_mem_valid(verts, 0x100) && (g_mod_r || pipes_init())) {
        float sx[4], sy[4], wx[4], wy[4], wz[4];
        for (int i = 0; i < 4; i++) {
            uint32_t v = verts + 0x20u * (uint32_t)i, wp = verts + 0x80u + 0x20u * (uint32_t)i;
            sx[i] = rdf(v);
            sy[i] = rdf(v + 4);
            wx[i] = rdf(wp);
            wy[i] = rdf(wp + 4);
            wz[i] = rdf(wp + 8);
        }
        int ix0 = 0, ix1 = 0, iy0 = 0, iy1 = 0, flat = 1;
        for (int i = 1; i < 4; i++) {
            if (wx[i] < wx[ix0]) ix0 = i;
            if (wx[i] > wx[ix1]) ix1 = i;
            if (wy[i] < wy[iy0]) iy0 = i;
            if (wy[i] > wy[iy1]) iy1 = i;
            if (fabsf(wz[i] - wz[0]) > 0.01f) flat = 0;
        }
        float rhw = rdf(verts + 0x0C);
        if (flat && wx[ix1] - wx[ix0] > 0.5f && wy[iy1] - wy[iy0] > 0.5f && rhw > 0) {
            g_tile.kx = (sx[ix1] - sx[ix0]) / (wx[ix1] - wx[ix0]);
            g_tile.ox = sx[ix0] - g_tile.kx * wx[ix0];
            g_tile.ky = (sy[iy1] - sy[iy0]) / (wy[iy1] - wy[iy0]);
            g_tile.oy = sy[iy0] - g_tile.ky * wy[iy0];
            g_tile.w = 1.0f / rhw;
            g_tile.on = 1;
            gta2_bloodtracks_tile(g_gfx.frames, (int)floorf(wx[ix0] + 0.01f), (int)floorf(wy[iy0] + 0.01f), wz[0]);
            /* scorch marks and debris lying on this block (gta2_blast.c): on the ground, under every sprite */
            gta2_blast_tile(g_gfx.frames, (int)floorf(wx[ix0] + 0.01f), (int)floorf(wy[iy0] + 0.01f), wz[0]);
            gta2_footprints_tile(g_gfx.frames, (int)floorf(wx[ix0] + 0.01f), (int)floorf(wy[iy0] + 0.01f), wz[0]);
            /* (wall AO at the walls' feet was tried here and dropped, maintainer 2026-12-03: squares on the tiles) */
            g_tile.on = 0;
        }
    }
    WR_RET(0, 4);
}

WR_HANDLER(gbh_DrawQuadClipped)
{
    (void)base;
    WR_ONCE("gbh_DrawQuadClipped: drawn unclipped (gta2 never calls it)");
    if (g_mod_r && g_mod_r->draw_quad)
        g_mod_r->draw_quad(WR_ARG(0), WR_ARG(1), WR_ARG(2), WR_ARG(3), MEM32(g_esp));
    draw_core(WR_ARG(0), WR_ARG(1), WR_ARG(2), WR_ARG(3), 4, 0);
    WR_RET(0, 5);
}

WR_HANDLER(gbh_DrawFlatRect)
{
    (void)base;
    uint32_t verts = WR_ARG(0), argb = WR_ARG(1);
    if (g_mod_r && g_mod_r->draw_flat_rect && wr_mem_valid(verts, 0x80))
        g_mod_r->draw_flat_rect(verts, argb);
    if (!wr_mem_valid(verts, 0x80) || !pipes_init())
        WR_RET(0, 2);
    gvert q[4], gv[6];
    uint32_t rgba = (argb & 0x0000FF00u) | ((argb >> 16) & 0xFFu) | ((argb & 0xFFu) << 16) | 0xFF000000u;
    for (int i = 0; i < 4; i++) {
        uint32_t v = verts + 0x20u * (uint32_t)i;
        float rhw = rdf(v + 8);
        q[i] = (gvert){ rdf(v), rdf(v + 4), rhw > 0 ? 1.0f / rhw : 1.0f, 0, 0, rgba };
    }
    gv[0] = q[0]; gv[1] = q[1]; gv[2] = q[2]; gv[3] = q[0]; gv[4] = q[2]; gv[5] = q[3];
    emit(g_white->set, BLEND_OPAQUE, gv, 6);
    WR_RET(0, 2);
}

/* For the port's menus over the game: a see-through rectangle in game
 * screen pixels (rgba with alpha), drawn like gbh_DrawFlatRect but blended. */
float g_port_quad_scale = 1.0f;   /* quads drawn meanwhile are scaled about their centre */
float g_port_quad_tint = 1.0f, g_port_quad_alpha = 1.0f;   /* ... and darkened / see-through */

void gbh_port_rect(float x, float y, float w, float h, uint32_t rgba)
{
    if (g_mod_r) {
        if (g_mod_r->port_rect)
            g_mod_r->port_rect(x, y, w, h, rgba);
        return;
    }
    if (!pipes_init())
        return;
    gvert q[4] = { { x, y, 1, 0, 0, rgba }, { x + w, y, 1, 0, 0, rgba }, { x + w, y + h, 1, 0, 0, rgba },
                   { x, y + h, 1, 0, 0, rgba } };
    gvert gv[6] = { q[0], q[1], q[2], q[0], q[2], q[3] };
    emit(g_white->set, BLEND_ALPHA, gv, 6);
}

/* ---- WEATHER (src/gta2_fog.c): the world <-> screen of this frame's fit ---- */
/* the camera's height (the z where the fit's depth reaches 0); 0 = no fit */
int gbh_camera_z(float *z)
{
    if (g_fit_ok <= 0 || g_fit_frame != g_gfx.frames || !(fabs(g_az[0]) > 1e-9))
        return 0;
    *z = (float)g_az[1];
    return 1;
}

/* the map rectangle the game screen shows at height z (x0, y0, x1, y1 in blocks); 0 = none */
int gbh_view_rect(float z, float r[4])
{
    if (g_fit_ok <= 0 || g_fit_frame != g_gfx.frames || !(fabs(g_az[0]) > 1e-9) || !(fabs(g_ax[0]) > 1e-12) ||
        !(fabs(g_ay[0]) > 1e-12))
        return 0;
    double iv = (z - g_az[1]) / g_az[0];
    if (!(iv > 1e-6))
        return 0;
    double sx[2] = { 0, g_gfx.w }, sy[2] = { 0, g_gfx.h };
    for (int i = 0; i < 2; i++) {
        r[0 + 2 * i] = (float)(g_ax[0] * sx[i] * iv + g_ax[1] * iv + g_ax[2]);
        r[1 + 2 * i] = (float)(g_ay[0] * sy[i] * iv + g_ay[1] * iv + g_ay[2]);
    }
    if (r[0] > r[2]) { float t = r[0]; r[0] = r[2]; r[2] = t; }
    if (r[1] > r[3]) { float t = r[1]; r[1] = r[3]; r[3] = t; }
    return 1;
}

/* the world's light now (0..1 per channel: the level's ambient, DAY / NIGHT's sky) for port things lit like it */
void gbh_world_light(float rgb[3])
{
    for (int c = 0; c < 3; c++)
        rgb[c] = g_world_light[c];
}

/* a picture lying in the map: centre x, y at height z, w x h blocks, turned by rot; tex from gbh_port_atlas_create;
 * rgba (RGBA bytes) modulates it; lit 1 = in the world's light, 0 = its colour as it is */
void gbh_map_sprite(void *tex, float x, float y, float z, float w, float h, float rot, uint32_t rgba, int lit)
{
    wr_vk_texture *t = tex;
    if (g_mod_r || !t || g_fit_ok <= 0 || !pipes_init())
        return;
    const float cu[4] = { -1, 1, 1, -1 }, cv[4] = { -1, -1, 1, 1 }, u[4] = { 0, 1, 1, 0 }, v[4] = { 0, 0, 1, 1 };
    float cs = cosf(rot), sn = sinf(rot), hw = w * 0.5f, hh = h * 0.5f;
    gvert q[4];
    float wp[4][3];
    for (int i = 0; i < 4; i++) {
        float mx = x + cu[i] * hw * cs - cv[i] * hh * sn, my = y + cu[i] * hw * sn + cv[i] * hh * cs;
        memset(&q[i], 0, sizeof q[i]);
        if (!map_to_screen(mx, my, z, &q[i]))
            return;
        q[i].u = u[i];
        q[i].v = v[i];
        q[i].rgba = rgba;
        memset(q[i].l, 0xFF, sizeof q[i].l);
        wp[i][0] = mx;
        wp[i][1] = my;
        wp[i][2] = z;
    }
    if (lit)
        light_quad(q, wp, rgba);
    gvert gv[6] = { q[0], q[1], q[2], q[0], q[2], q[3] };
    emit(t->set, BLEND_ALPHA, gv, 6);
}

/* the same with the four map corners (x, y) and their texture coordinates given (DEBRIS, scorch marks: a part of an
 * atlas, or the part of a mark over one block); additive 1 = added (a glow), else alpha blended */
void gbh_map_quad(void *tex, const float xy[4][2], float z, const float uv[4][2], uint32_t rgba, int lit, int additive)
{
    wr_vk_texture *t = tex;
    if (g_mod_r || !t || (!g_tile.on && g_fit_ok <= 0) || !pipes_init())
        return;
    gvert q[4];
    float wp[4][3];
    for (int i = 0; i < 4; i++) {
        memset(&q[i], 0, sizeof q[i]);
        if (g_tile.on) {   /* on the tile just drawn (gta2_blast_tile): exactly its projection */
            q[i].x = g_tile.ox + g_tile.kx * xy[i][0];
            q[i].y = g_tile.oy + g_tile.ky * xy[i][1];
            q[i].w = g_tile.w;
        } else if (!map_to_screen(xy[i][0], xy[i][1], z, &q[i]))
            return;
        q[i].u = uv[i][0];
        q[i].v = uv[i][1];
        q[i].rgba = rgba;
        memset(q[i].l, 0xFF, sizeof q[i].l);
        wp[i][0] = xy[i][0];
        wp[i][1] = xy[i][1];
        wp[i][2] = z;
    }
    if (lit)
        light_quad(q, wp, rgba);
    gvert gv[6] = { q[0], q[1], q[2], q[0], q[2], q[3] };
    emit(t->set, additive ? BLEND_ADD : BLEND_ALPHA, gv, 6);
}

/* FOG layer (Android #17: THICK fog doubled a phone's power): the wisps cover the screen about a dozen times over,
 * so they are drawn into a smaller picture (1 / GTA2_FOG_DIV of the size each way, default 2: a quarter of the
 * pixels) and that is laid over the game picture once, filtered. The wisps are blurry: no visible difference.
 * 0 = no layer (a renderer mod, no target): draw straight onto the picture. */
static wr_vk_target *g_fog_t;
int gbh_fog_layer_begin(void)
{
    static int div = -1;
    if (div < 0) {
        const char *e = getenv("GTA2_FOG_DIV");
        div = e && *e ? atoi(e) : 2;
        if (div > 8)
            div = 8;
        wr_log("[FOG] layer: 1/%d of the picture each way%s", div, div <= 1 ? " (off: straight onto the picture)" : "");
    }
    if (div <= 1 || g_mod_r || !g_gfx.cmd || !g_gfx.target || !g_gfx.in_target || !pipes_init())
        return 0;
    uint32_t w = (g_gfx.tw + (uint32_t)div - 1) / (uint32_t)div, h = (g_gfx.th + (uint32_t)div - 1) / (uint32_t)div;
    static uint32_t fw, fh;
    if (!g_fog_t || fw != w || fh != h) {
        if (g_fog_t)
            wr_vk_target_destroy(g_fog_t);
        g_fog_t = wr_vk_target_create(w, h, g_gfx.linear);
        fw = w;
        fh = h;
        if (!g_fog_t) {
            WR_ONCE("[FOG] layer target failed - straight onto the picture");
            return 0;
        }
    }
    gbh_flush();
    wr_vk_target_end();
    wr_vk_target_begin(g_fog_t, 1, NULL);   /* cleared to 0, 0, 0, 0 */
    g_layer_w = w;
    g_layer_h = h;
    return 1;   /* g_gfx.in_target stays 1: emit() draws into the open layer */
}

void gbh_fog_layer_end(void)
{
    if (!g_layer_w)
        return;
    gbh_flush();
    wr_vk_target_end();
    g_layer_w = g_layer_h = 0;
    g_gfx.in_target = 0;
    if (!gfx_begin_drawing())   /* the game picture's pass again (load) */
        return;
    float w = (float)g_gfx.w, h = (float)g_gfx.h;
    gvert q[4];
    memset(q, 0, sizeof q);
    const float px[4] = { 0, w, w, 0 }, py[4] = { 0, 0, h, h }, u[4] = { 0, 1, 1, 0 }, v[4] = { 0, 0, 1, 1 };
    for (int i = 0; i < 4; i++) {
        q[i].x = px[i] - 0.5f;   /* the picture's edges (D3D pixel centres at integers) */
        q[i].y = py[i] - 0.5f;
        q[i].w = 1;
        q[i].u = u[i];
        q[i].v = v[i];
        q[i].rgba = 0xFFFFFFFFu;
        memset(q[i].l, 0xFF, sizeof q[i].l);
    }
    gvert gv[6] = { q[0], q[1], q[2], q[0], q[2], q[3] };
    emit(g_fog_t->set, BLEND_PREMUL, gv, 6);
}

/* FOG: a thin veil over the whole game screen (rgba: R in the low byte, alpha = thickness) */
void gbh_fog_veil(uint32_t rgba)
{
    if (!(rgba >> 24))
        return;
    if (g_mod_r) {
        if (g_mod_r->port_rect)
            g_mod_r->port_rect(0, 0, (float)g_gfx.w, (float)g_gfx.h, rgba);
        return;
    }
    if (!pipes_init() || !g_white)
        return;
    float w = (float)g_gfx.w, h = (float)g_gfx.h;
    gvert q[4] = { { 0, 0, 1, 0, 0, rgba }, { w, 0, 1, 0, 0, rgba }, { w, h, 1, 0, 0, rgba }, { 0, h, 1, 0, 0, rgba } };
    gvert gv[6] = { q[0], q[1], q[2], q[0], q[2], q[3] };
    emit(g_white->set, BLEND_ALPHA, gv, 6);
}

/* ---- the port's glyphs (translations, src/gta2_text.c) ----
 * An RGBA atlas made once; each glyph is a quad of it, modulated by a colour, alpha blended (or
 * additive like the game's blend 2), in the same draw stream as the game's own text. */
void *gbh_port_atlas_create(const uint32_t *rgba, uint32_t w, uint32_t h)
{
    if (g_mod_r)
        return g_mod_r->port_atlas_create ? g_mod_r->port_atlas_create(rgba, w, h) : NULL;
    if (!pipes_init())
        return NULL;
    return wr_vk_texture_create(w, h, rgba, g_gfx.linear);
}

void gbh_port_atlas_free(void *atlas)
{
    if (!atlas)
        return;
    if (g_mod_r) {   /* the mod's handle, not a Vulkan texture */
        if (g_mod_r->port_atlas_free)
            g_mod_r->port_atlas_free(atlas);
        return;
    }
    wr_vk_texture_destroy((wr_vk_texture *)atlas);
}

void gbh_port_atlas_quad(void *atlas, float x, float y, float w, float h, float u0, float v0, float u1, float v1,
                         uint32_t rgba, int additive)
{
    if (g_mod_r) {
        if (g_mod_r->port_atlas_quad)
            g_mod_r->port_atlas_quad(atlas, x, y, w, h, u0, v0, u1, v1, rgba, additive);
        return;
    }
    wr_vk_texture *t = atlas;
    if (!t || !pipes_init())
        return;
    gvert q[4] = { { x, y, 1, u0, v0, rgba }, { x + w, y, 1, u1, v0, rgba }, { x + w, y + h, 1, u1, v1, rgba },
                   { x, y + h, 1, u0, v1, rgba } };
    gvert gv[6] = { q[0], q[1], q[2], q[0], q[2], q[3] };
    emit(t->set, additive ? BLEND_ADD : BLEND_ALPHA, gv, 6);
}

/* a quad with free corners xy[8] (top left, top right, bottom right, bottom left) showing the atlas part u0..v1;
 * atlas NULL = plain rgba. Returns 0 under a renderer mod (it has no such entry): the caller draws something
 * axis-aligned instead. */
int gbh_port_atlas_quad4(void *atlas, const float *xy, float u0, float v0, float u1, float v1, uint32_t rgba)
{
    if (g_mod_r)
        return 0;
    wr_vk_texture *t = atlas ? atlas : g_white;
    if (!t || !pipes_init())
        return 0;
    gvert q[4] = { { xy[0], xy[1], 1, u0, v0, rgba }, { xy[2], xy[3], 1, u1, v0, rgba },
                   { xy[4], xy[5], 1, u1, v1, rgba }, { xy[6], xy[7], 1, u0, v1, rgba } };
    gvert gv[6] = { q[0], q[1], q[2], q[0], q[2], q[3] };
    emit(t->set, BLEND_ALPHA, gv, 6);
    return 1;
}

/* a disc (centre x, y, radius rad, screen pixels) showing the atlas' disc around (uc, vc) of radius ur: a round picture
 * (the ROUND minimap); atlas NULL = a plain disc in rgba */
void gbh_port_atlas_disc(void *atlas, float x, float y, float rad, float uc, float vc, float ur, uint32_t rgba)
{
    if (g_mod_r)   /* a renderer mod: the disc's bounding square (its atlas or a plain rectangle) */
    {
        if (atlas && g_mod_r->port_atlas_quad)
            g_mod_r->port_atlas_quad(atlas, x - rad, y - rad, 2 * rad, 2 * rad, uc - ur, vc - ur, uc + ur, vc + ur, rgba, 0);
        else if (!atlas && g_mod_r->port_rect)
            g_mod_r->port_rect(x - rad, y - rad, 2 * rad, 2 * rad, rgba);
        return;
    }
    wr_vk_texture *t = atlas ? atlas : g_white;
    if (!t || !pipes_init())
        return;
    enum { N = 64 };
    gvert gv[N * 3];
    for (int i = 0; i < N; i++) {
        float a0 = (float)i * 6.2831853f / N, a1 = (float)(i + 1) * 6.2831853f / N;
        float c0 = cosf(a0), s0 = sinf(a0), c1 = cosf(a1), s1 = sinf(a1);
        gv[i * 3] = (gvert){ x, y, 1, uc, vc, rgba };
        gv[i * 3 + 1] = (gvert){ x + c0 * rad, y + s0 * rad, 1, uc + c0 * ur, vc + s0 * ur, rgba };
        gv[i * 3 + 2] = (gvert){ x + c1 * rad, y + s1 * rad, 1, uc + c1 * ur, vc + s1 * ur, rgba };
    }
    emit(t->set, BLEND_ALPHA, gv, N * 3);
}

/* The colours of a guest texture (a font glyph with its palette): the fill = the most used opaque
 * colour, the edge = the darkest colour used at least a tenth as often. 0 = not known yet. */
int gbh_port_tex_colours(uint32_t va, uint32_t *fill, uint32_t *edge)
{
    gtex *t = tex_find(va);
    if (!t || !t->pal || !t->pixels || !wr_mem_valid(t->pixels, (uint32_t)(t->h ? t->h - 1 : 0) * 256u + t->w))
        return 0;
    uint32_t n[256] = { 0 };
    for (uint32_t y = 0; y < t->h; y++)
        for (uint32_t x = 0; x < t->w; x++)
            n[wr_rd8(t->pixels + y * 256u + x)]++;
    int best = -1;
    for (int i = 1; i < 256; i++)
        if (n[i] && (best < 0 || n[i] > n[best]))
            best = i;
    if (best < 0)
        return 0;
    int dark = best;
    uint32_t lum_d = 0xFFFFFFFFu;
    for (int i = 1; i < 256; i++) {
        if (n[i] * 10u < n[best])
            continue;
        uint32_t c = t->pal->rgba[i];
        uint32_t lum = (c & 0xFF) * 3u + (c >> 8 & 0xFF) * 6u + (c >> 16 & 0xFF);
        if (lum < lum_d) {
            lum_d = lum;
            dark = i;
        }
    }
    *fill = t->pal->rgba[best] | 0xFF000000u;
    *edge = t->pal->rgba[dark] | 0xFF000000u;
    return 1;
}

/* A picture of the port's own (RGBA, made once per pixel buffer) over the
 * given game screen rectangle - the SHADERS page's test picture. */
void gbh_port_image(const uint32_t *rgba, uint32_t iw, uint32_t ih, float x, float y, float w, float h)
{
    static const uint32_t *src;
    static wr_vk_texture *tex;
    if (g_mod_r) {
        if (g_mod_r->port_image)
            g_mod_r->port_image(rgba, iw, ih, x, y, w, h);
        return;
    }
    if (!pipes_init() || !rgba)
        return;
    if (src != rgba || !tex) {
        if (tex)
            wr_vk_texture_destroy(tex);
        tex = wr_vk_texture_create(iw, ih, rgba, g_gfx.nearest);
        src = rgba;
        if (!tex)
            return;
    }
    uint32_t c = 0xFFFFFFFFu;
    gvert q[4] = { { x, y, 1, 0, 0, c }, { x + w, y, 1, 1, 0, c }, { x + w, y + h, 1, 1, 1, c }, { x, y + h, 1, 0, 1, c } };
    gvert gv[6] = { q[0], q[1], q[2], q[0], q[2], q[3] };
    emit(tex->set, BLEND_OPAQUE, gv, 6);
}

/* ---- exports: textures / palettes --------------------------------------------------------------- */

WR_HANDLER(gbh_RegisterTexture)
{
    (void)base;
    uint32_t w = WR_ARG(0) & 0xFFFFu, h = WR_ARG(1) & 0xFFFFu, pixels = WR_ARG(2), pal = WR_ARG(3);
    uint32_t va = wr_heap_alloc(0x20, 1);
    if (!va)
        WR_RET(0, 5);
    wr_wr16(va + 0x00, g_serial++);
    wr_wr16(va + 0x0E, (uint16_t)w);
    wr_wr16(va + 0x10, (uint16_t)h);
    wr_wr8(va + 0x12, 1);
    wr_wr32(va + 0x14, pixels);
    gtex *t = (gtex *)calloc(1, sizeof *t);
    t->va = va;
    t->sprite = -2;
    t->w = (uint16_t)w;
    t->h = (uint16_t)h;
    t->pixels = pixels;
    t->pal = pal < MAX_PALS ? g_pals[pal] : NULL;
    t->size = cache_size(w, h);
    t->inv_size = 1.0f / (float)t->size;
    t->dirty = 1;
    tex_insert(t);
    if (g_mod_r)   /* the untruncated palette index, where gta2dx9 (RTX Remix) keeps it */
        wr_wr16(va + 0x18, (uint16_t)pal);
    WR_RET(va, 5);
}

WR_HANDLER(gbh_FreeTexture)
{
    (void)base;
    gtex *t = tex_find(WR_ARG(0));
    if (t && g_mod_r && g_mod_r->free_texture)
        g_mod_r->free_texture(WR_ARG(0));
    if (t) {
        tex_remove(t);
        if (t->vk)
            wr_vk_texture_destroy(t->vk);
        free(t);
        wr_heap_free(WR_ARG(0));
    }
    WR_RET(0, 1);
}

WR_HANDLER(gbh_LockTexture)
{
    (void)base;
    uint32_t va = WR_ARG(0);
    gtex *t = tex_find(va);
    if (t) {
        wr_wr8(va + 0x13, wr_rd8(va + 0x13) | 1u);
        wr_wr32(va + 0x08, t->pixels);
        wr_wr16(va + 0x06, 0x100);
        t->dirty = 1;
    }
    WR_RET(0, 1);
}

WR_HANDLER(gbh_UnlockTexture)
{
    (void)base;
    uint32_t va = WR_ARG(0);
    gtex *t = tex_find(va);
    if (t) {
        wr_wr8(va + 0x13, wr_rd8(va + 0x13) & ~1u);
        wr_wr32(va + 0x08, 0);
        wr_wr16(va + 0x06, 0);
        t->dirty = 1;
        if (g_mod_r && g_mod_r->unlock_texture)
            g_mod_r->unlock_texture(va);
    }
    WR_RET(0, 1);
}

WR_HANDLER(gbh_RegisterPalette)
{
    (void)base;
    uint32_t id = WR_ARG(0), p = WR_ARG(1);
    if (id >= MAX_PALS || !wr_mem_valid(p, 255u * 256u + 4u)) {
        wr_log("gbh_RegisterPalette(%u, 0x%08X): out of range", id, p);
        WR_RET(0, 2);
    }
    /* d3ddll writes into the caller's palette: entry 0 := 0, other zero
     * entries := 0x00010000 (so black is not the colour key) */
    wr_wr32(p, 0);
    for (uint32_t i = 1; i < 256; i++)
        if (!wr_rd32(p + i * 256u))
            wr_wr32(p + i * 256u, 0x00010000u);
    /* a new palette object: textures registered with the old one keep it,
     * as the original's textures keep the old converted table */
    gpal *g = (gpal *)malloc(sizeof *g);
    for (uint32_t i = 0; i < 256; i++) {
        uint32_t e = wr_rd32(p + i * 256u);
        g->rgba[i] = ((e >> 16) & 0xFFu) | (e & 0xFF00u) | ((e & 0xFFu) << 16);
    }
    g_pals[id] = g;
    if (g_mod_r && g_mod_r->register_palette)
        g_mod_r->register_palette((int)id, p);
    WR_RET(0, 2);
}

WR_HANDLER(gbh_FreePalette)
{
    (void)base;
    uint32_t id = WR_ARG(0);
    /* kept alive: textures may still point at it (the original dangles) */
    if (id < MAX_PALS)
        g_pals[id] = NULL;
    if (g_mod_r && g_mod_r->free_palette)
        g_mod_r->free_palette((int)id);
    WR_RET(0, 1);
}

WR_HANDLER(gbh_AssignPalette)
{
    (void)base;
    gtex *t = tex_find(WR_ARG(0));
    uint32_t id = WR_ARG(1);
    if (t && id < MAX_PALS) {
        t->pal = g_pals[id];
        t->dirty = 1;
        if (g_mod_r)
            wr_wr16(WR_ARG(0) + 0x18, (uint16_t)id);
    }
    WR_RET(0, 2);
}

/* ---- exports: image table (frontend backgrounds) ------------------------------------------------ */

typedef struct gimg { int used; uint32_t w, h; wr_vk_texture *vk; } gimg;
static gimg *g_imgs;
static int g_nimgs;

WR_HANDLER(gbh_InitImageTable)
{
    (void)base;
    int n = (int)WR_ARG(0);
    if (g_mod_r && g_mod_r->init_image_table)
        g_mod_r->init_image_table(n);
    free(g_imgs);
    g_imgs = (gimg *)calloc((size_t)(n > 0 ? n : 1), sizeof *g_imgs);
    g_nimgs = n > 0 ? n : 0;
    WR_RET(g_imgs ? 0u : 0xFFFFFFFFu, 1);
}

WR_HANDLER(gbh_FreeImageTable)
{
    (void)base;
    if (g_mod_r && g_mod_r->free_image_table)
        g_mod_r->free_image_table();
    for (int i = 0; i < g_nimgs; i++)
        if (g_imgs[i].vk)
            wr_vk_texture_destroy(g_imgs[i].vk);
    free(g_imgs);
    g_imgs = NULL;
    g_nimgs = 0;
    WR_RET(0, 0);
}

WR_HANDLER(gbh_LoadImage)
{
    (void)base;
    uint32_t tga = WR_ARG(0);
    if (!tga || !wr_mem_valid(tga, 18))
        WR_RET(0xFFFFFFFEu, 1);
    if (g_mod_r && g_mod_r->load_image)
        WR_RET((uint32_t)g_mod_r->load_image(tga), 1);
    const uint8_t *h = (const uint8_t *)wr_ptr(tga);
    if (h[1] != 0 || h[2] != 2 || h[16] != 16)
        WR_RET(0xFFFFFFFEu, 1);
    uint32_t w = (uint32_t)(h[12] | h[13] << 8), ht = (uint32_t)(h[14] | h[15] << 8);
    uint32_t px = tga + 18u + h[0];
    if (!wr_mem_valid(px, w * ht * 2u))
        WR_RET(0xFFFFFFFEu, 1);
    int slot = -1;
    for (int i = 0; i < g_nimgs; i++)
        if (!g_imgs[i].used) {
            slot = i;
            break;
        }
    if (slot < 0)
        WR_RET(0xFFFFFFFFu, 1);
    uint32_t *rgba = (uint32_t *)malloc((size_t)w * ht * 4);
    const uint8_t *src = (const uint8_t *)wr_ptr(px);
    for (uint32_t y = 0; y < ht; y++) {
        const uint8_t *row = src + (size_t)(ht - 1 - y) * w * 2;   /* bottom-up */
        for (uint32_t x = 0; x < w; x++) {
            uint32_t c = (uint32_t)(row[2 * x] | row[2 * x + 1] << 8);
            uint32_t r = (c >> 10) & 31, g = (c >> 5) & 31, b = c & 31;
            r = r << 3 | r >> 2;
            g = g << 3 | g >> 2;
            b = b << 3 | b >> 2;
            rgba[(size_t)y * w + x] = 0xFF000000u | b << 16 | g << 8 | r;
        }
    }
    gimg *im = &g_imgs[slot];
    im->used = 1;
    im->w = w;
    im->h = ht;
    if (pipes_init())
        im->vk = wr_vk_texture_create(w, ht, rgba, g_gfx.nearest);
    free(rgba);
    WR_RET((uint32_t)slot, 1);
}

WR_HANDLER(gbh_BlitImage)
{
    (void)base;
    int img = (int)WR_ARG(0);
    int sl = (int)WR_ARG(1), st = (int)WR_ARG(2), sr = (int)WR_ARG(3), sb = (int)WR_ARG(4);
    int dx = (int)WR_ARG(5), dy = (int)WR_ARG(6);
    if (g_mod_r && g_mod_r->blit_image)
        WR_RET((uint32_t)g_mod_r->blit_image(img, sl, st, sr, sb, dx, dy), 7);
    if (img < 0 || img >= g_nimgs || !g_imgs[img].used)
        WR_RET(0xFFFFFFFFu, 7);
    gimg *im = &g_imgs[img];
    if (sl < 0 || st < 0 || sr < 0 || sb < 0 || sl > (int)im->w || sr > (int)im->w || st > (int)im->h || sb > (int)im->h)
        WR_RET(0xFFFFFFFEu, 7);
    if (dx < 0 || dy < 0 || dx + (sr - sl) > (int)g_gfx.w || dy + (sb - st) > (int)g_gfx.h)
        WR_RET(0xFFFFFFFDu, 7);
    if (!im->vk || !pipes_init())
        WR_RET(0, 7);
    float x0 = (float)dx - 0.5f, y0 = (float)dy - 0.5f;   /* pixel edges: centres are at integers */
    float x1 = x0 + (float)(sr - sl), y1 = y0 + (float)(sb - st);
    float u0 = (float)sl / im->w, v0 = (float)st / im->h, u1 = (float)sr / im->w, v1 = (float)sb / im->h;
    gvert gv[6] = {
        { x0, y0, 1, u0, v0, 0xFFFFFFFFu }, { x1, y0, 1, u1, v0, 0xFFFFFFFFu }, { x1, y1, 1, u1, v1, 0xFFFFFFFFu },
        { x0, y0, 1, u0, v0, 0xFFFFFFFFu }, { x1, y1, 1, u1, v1, 0xFFFFFFFFu }, { x0, y1, 1, u0, v1, 0xFFFFFFFFu },
    };
    emit(im->vk->set, BLEND_OPAQUE, gv, 6);
    WR_RET(0, 7);
}

WR_HANDLER(gbh_BlitBuffer) { (void)base; WR_RET(0, 6); }
WR_HANDLER(gbh_PrintBitmap) { (void)base; WR_ONCE("gbh_PrintBitmap called (not used by gta2)"); WR_RET(0, 1); }

/* ---- exports: frame / state --------------------------------------------------------------------- */

WR_HANDLER(gbh_InitDLL)
{
    (void)base;
    /* d3ddll: FPU control word := (cw & ~0xF00) | 0x400 - 24-bit precision,
     * round toward -inf - for the rest of the process (gta2's own float
     * code runs on it). */
    g_saved_cw = ctx->fp_control_word;
    ctx->fp_control_word = (uint16_t)((ctx->fp_control_word & ~0xF00u) | 0x400u);
    if (!g_globals)
        g_globals = wr_galloc(0xA0);
    for (int i = 0; i < 12; i++) {
        static const uint32_t base_slots[12] = { 10, 62, 62, 88, 1, 0, 110, 126, 126, 40, 10, 0 };
        wr_wr32(g_globals + 0x10 + 4u * (uint32_t)i, 2u * base_slots[i]);
        wr_wr32(g_globals + 0x40 + 4u * (uint32_t)i, 2u * base_slots[i]);
    }
    wr_log("gbh_InitDLL(state 0x%08X): FPU control word 0x%04X -> 0x%04X", WR_ARG(0), g_saved_cw,
           ctx->fp_control_word);
    WR_RET(0, 1);
}

WR_HANDLER(gbh_Init)
{
    (void)base;
    if (g_mod_r && g_mod_r->gbh_init)
        g_mod_r->gbh_init();
    pipes_init();
    WR_RET(0, 1);
}

WR_HANDLER(gbh_CloseDLL)
{
    (void)base;
    gbh_flush();
    ctx->fp_control_word = g_saved_cw;
    WR_RET(0, 0);
}

WR_HANDLER(gbh_CloseScreen)
{
    (void)base;
    gbh_flush();
    wr_wr32(WR_ARG(0) + VS_MODE, 0);
    WR_RET(0, 1);
}

WR_HANDLER(gbh_GetGlobals)
{
    (void)base;
    if (!g_globals)
        g_globals = wr_galloc(0xA0);
    WR_RET(g_globals, 0);
}

WR_HANDLER(gbh_GetUsedCache) { (void)base; WR_RET(0, 1); }

WR_HANDLER(gbh_SetWindow)
{
    (void)base;
    for (int i = 0; i < 4; i++)
        g_win[i] = rdf(g_esp + 4u + 4u * (uint32_t)i);
    if (g_mod_r && g_mod_r->set_window)
        g_mod_r->set_window(g_win[0], g_win[1], g_win[2], g_win[3]);
    WR_RET(0, 4);
}

WR_HANDLER(gbh_SetCamera)
{
    (void)base;
    if (g_mod_r && g_mod_r->set_camera)
        g_mod_r->set_camera(rdf(g_esp + 4), rdf(g_esp + 8), rdf(g_esp + 12), rdf(g_esp + 16));
    WR_RET(0, 4);
}
WR_HANDLER(gbh_SetColourDepth) { (void)base; WR_RET(0, 0); }

WR_HANDLER(gbh_BeginScene)
{
    (void)base;
    if (g_globals) {
        wr_wr32(g_globals + 0, 0);
        wr_wr32(g_globals + 4, 0);
        wr_wr32(g_globals + 8, 0);
    }
    if (g_mod_r && g_mod_r->begin_scene)
        g_mod_r->begin_scene();
    gfx_begin_drawing();
    WR_RET(0, 0);
}

WR_HANDLER(gbh_EndScene) { (void)base; if (g_mod_r && g_mod_r->end_scene) g_mod_r->end_scene(); WR_RET(0, 0); }
WR_HANDLER(gbh_BeginLevel) { (void)base; if (g_mod_r && g_mod_r->begin_level) g_mod_r->begin_level(); WR_RET(0, 0); }
WR_HANDLER(gbh_EndLevel) { (void)base; if (g_mod_r && g_mod_r->end_level) g_mod_r->end_level(); WR_RET(0, 0); }

WR_HANDLER(gbh_ResetLights)
{
    (void)base;
    if (g_mod_r && g_mod_r->reset_lights)
        g_mod_r->reset_lights();
    g_nlights = 0;
    synth_begin();
    /* a world draw starts: the screen <-> map fit of its lit draws (glows, the port's ground decals) */
    fit_reset();
    g_fit_frame = g_gfx.frames;
    WR_RET(0, 0);
}

WR_HANDLER(gbh_SetAmbient)
{
    (void)base;
    g_ambient = rdf(g_esp + 4) * 255.0f;
    if (g_mod_r && g_mod_r->set_ambient)
        g_mod_r->set_ambient(rdf(g_esp + 4));
    /* the world's ambient (0x00472132) only: the HUD sets its own 1.0 after the world (0x004C6DAE, sub_004C6D90) */
    g_dn = g_dn_end_frame != g_gfx.frames ? gta2_daynight_ambient(g_ambient, g_dn_amb) : 0;
    g_dn_frame = g_gfx.frames;
    g_sun = 0;
    if (g_dn && g_dn_end_frame != g_gfx.frames && gbh_lighting_enhanced()) {
        /* the sun rises in the east at 06:00, stands south at noon (high, white), sets west at 18:00 (low, warm) */
        double h = gta2_daynight_hour();
        if (h > 6.0 && h < 18.0) {
            float az = (float)((h - 6.0) / 12.0 * 3.14159265), el = sinf(az) * 1.05f;   /* 0 at the horizon .. ~1 */
            float elev = 0.25f + 0.9f * el;   /* the sun's height (radians), never flat on the ground */
            g_sun_dir[0] = cosf(az) * cosf(elev);
            g_sun_dir[1] = sinf(az) * 0.35f * cosf(elev);   /* the camera looks down: mostly east-west */
            g_sun_dir[2] = sinf(elev);
            float l = sqrtf(g_sun_dir[0] * g_sun_dir[0] + g_sun_dir[1] * g_sun_dir[1] + g_sun_dir[2] * g_sun_dir[2]);
            for (int c = 0; c < 3; c++)
                g_sun_dir[c] /= l;
            float k = el > 1 ? 1 : el;
            g_sun = sqrtf(k);
            g_sun_rgb[0] = 1.0f;   /* warm: golden low, slightly warm white high */
            g_sun_rgb[1] = 0.78f + 0.16f * k;
            g_sun_rgb[2] = 0.52f + 0.30f * k;
            /* the ambient gives way to the sun: shade sides and the ground away from it get darker, the sunny ones
             * stay as bright as before */
            /* and the sky's light in the shade is a little cool: warm sun beside cool shade */
            float keep = 1.0f - 0.40f * g_sun;
            const float sky[3] = { 1.0f - 0.07f * g_sun, 1.0f - 0.02f * g_sun, 1.0f + 0.06f * g_sun };
            for (int c = 0; c < 3; c++)
                g_dn_amb[c] *= keep * sky[c];
        }
    }
    if (g_dn_end_frame != g_gfx.frames) {
        float lum = g_dn ? (g_dn_amb[0] + g_dn_amb[1] + g_dn_amb[2]) / 3.0f : g_ambient;
        if (g_sun > 0)
            lum /= 1.0f - 0.40f * g_sun;   /* the darkness from the whole light, sun included */
        float dk = (230.0f - lum) / 150.0f;   /* daylight 255 -> 0, sunset ~150 -> 0.5, a dim level / night -> 1 */
        g_dark = dk < 0 ? 0 : dk > 1 ? 1 : dk;
    }
    if (g_trace > 0 && (uint32_t)g_trace == (uint32_t)g_gfx.frames)
        wr_log("trace: SetAmbient %.1f -> day / night %d (%.0f %.0f %.0f)", g_ambient, g_dn, g_dn_amb[0],
               g_dn_amb[1], g_dn_amb[2]);
    WR_RET(0, 1);
}

WR_HANDLER(gbh_AddLight)
{
    (void)base;
    uint32_t p = WR_ARG(0);
    if (g_mod_r && g_mod_r->add_light && wr_mem_valid(p, 0x14))
        g_mod_r->add_light(p);
    if (g_nlights < 256 && wr_mem_valid(p, 0x14)) {
        light *L = &g_lights[g_nlights++];
        L->packed = wr_rd32(p);
        L->intensity = (float)(L->packed & 0xFF) / 255.0f;
        L->radius = (float)((L->packed >> 8) & 0xFF) / 255.0f * 8.0f;
        L->radius2 = L->radius * L->radius;
        L->inv_radius = L->radius > 0 ? 1.0f / L->radius : 0.0f;
        L->x = rdf(p + 4);
        L->y = rdf(p + 8);
        L->z = rdf(p + 12);
        uint32_t c = wr_rd32(p + 16);
        L->r = (float)((c >> 16) & 255) / 255.0f;
        L->g = (float)((c >> 8) & 255) / 255.0f;
        L->b = (float)(c & 255) / 255.0f;
        L->dx = L->dy = L->dz = 0.0f;
        L->cosc = -2.0f;   /* a point light */
        L->gpu_key = 0;
    } else if (g_nlights >= 256) {
        WR_ONCE("gbh_AddLight: more than 256 lights");
    }
    WR_RET(0, 1);
}

/* unused by gta2 or no-ops in the original */
WR_HANDLER(gbh_Plot)
{
    (void)base;
    if (g_mod_r && g_mod_r->draw_line)
        g_mod_r->draw_line((int)WR_ARG(0), (int)WR_ARG(1), (int)WR_ARG(0) + 1, (int)WR_ARG(1), WR_ARG(2));
    WR_RET(0, 4);
}
WR_HANDLER(DrawLine)
{
    (void)base;
    if (g_mod_r && g_mod_r->draw_line)
        g_mod_r->draw_line((int)WR_ARG(0), (int)WR_ARG(1), (int)WR_ARG(2), (int)WR_ARG(3), WR_ARG(4));
    WR_RET(0, 5);
}
WR_HANDLER(SetShadeTableA) { (void)base; WR_RET(0, 5); }
WR_HANDLER(ConvertColourBank) { (void)base; WR_RET(0, 1); }
WR_HANDLER(MakeScreenTable) { (void)base; WR_RET(0, 3); }

WR_HANDLER(gbh_ConvertColour)
{
    (void)base;
    uint32_t r = WR_ARG(0) & 255, g = WR_ARG(1) & 255, b = WR_ARG(2) & 255;
    WR_RET((r >> 3) << 11 | (g >> 2) << 5 | (b >> 3), 3);
}

WR_HANDLER(gbh_Convert16BitGraphic)
{
    (void)base;
    uint32_t buf = WR_ARG(0), bytes = WR_ARG(1);
    if (wr_mem_valid(buf, bytes))
        for (uint32_t i = 0; i + 1 < bytes; i += 2) {
            uint16_t c = wr_rd16(buf + i);   /* X1R5G5B5 -> R5G6B5 */
            wr_wr16(buf + i, (uint16_t)(((c & 0x7C00u) << 1) | ((c & 0x03E0u) << 1) | (c & 0x1Fu)));
        }
    WR_RET(0, 2);
}

#define E(n) { #n, n }
static const wr_export k_gbh_exports[] = {
    E(ConvertColourBank), E(DrawLine), E(MakeScreenTable), E(SetShadeTableA), E(gbh_AddLight),
    E(gbh_AssignPalette), E(gbh_BeginLevel), E(gbh_BeginScene), E(gbh_BlitBuffer), E(gbh_BlitImage),
    E(gbh_CloseDLL), E(gbh_CloseScreen), E(gbh_Convert16BitGraphic), E(gbh_ConvertColour), E(gbh_DrawFlatRect),
    E(gbh_DrawQuad), E(gbh_DrawQuadClipped), E(gbh_DrawTile), { "gbh_DrawTilePart", gbh_DrawTile },
    E(gbh_DrawTriangle), E(gbh_EndLevel), E(gbh_EndScene), E(gbh_FreeImageTable), E(gbh_FreePalette),
    E(gbh_FreeTexture), E(gbh_GetGlobals), E(gbh_GetUsedCache), E(gbh_Init), E(gbh_InitDLL),
    E(gbh_InitImageTable), E(gbh_LoadImage), E(gbh_LockTexture), E(gbh_Plot), E(gbh_PrintBitmap),
    E(gbh_RegisterPalette), E(gbh_RegisterTexture), E(gbh_ResetLights), E(gbh_SetAmbient), E(gbh_SetCamera),
    E(gbh_SetColourDepth), E(gbh_SetWindow), E(gbh_UnlockTexture),
    { NULL, NULL }
};
#undef E

static wr_module k_gbh_module = { "d3ddll.dll", k_gbh_exports, 0 };

void gta2_register_renderer(void) { wr_module_register(&k_gbh_module); }
