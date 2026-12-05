/*
 * GTA 2 Recompiled - the player profiles for the main menu's LOAD GAME / NEW GAME (maintainer 2026-12-05: the PLAY page
 * goes; its profile, area and bonus lines move to LOAD GAME > a profile). Everything through the game's own data and
 * functions (docs/re/frontend.md 3.2, 5):
 *   profiles  [0x66B404]: per slot (8) a record of 0xA4 bytes from +0x26A0: 12 entries of 12 bytes (area * 4 + bonus,
 *             byte 0 = unlocked; sub_004A8A90 sets them), the name u16[9] at +0x90 (+0x2730 + slot * 0xA4)
 *   setup     0x5EC070: +0x400 the area, +0x401 the bonus (area << 4 | bonus), +0x403 the profile slot, +0x43A bonus
 *   frontend  +0xD5E the PLAY page's PLAYER value (the slot the name entry / delete act on), +0x1EB3C the area count,
 *             +0x1EB3D + area the bonus count of that area
 */
#include "wr.h"
#include "recomp_types.h"
#include "gta2_profiles.h"
#include "gta2_menu.h"

#include <SDL3/SDL.h>
#include <stdio.h>
#include <string.h>

#define PROFILES_PTR   0x0066B404u
#define SETUP          0x005EC070u
#define FE_SLOT        0xD5Eu
#define FE_NAME_EDIT   0xC98Cu   /* u16[9] the name entry's buffer */
#define FN_SET_SLOT    0x0045E4C0u   /* thiscall setup, (u8 slot) */
#define FN_FE_STATS    0x00456E80u   /* thiscall fe: the PLAY page's stats for the slot */
#define FN_REG_SET     0x004B5D10u   /* thiscall 0x66C6B4, (char *key, value): Player\<key> */
#define REG_OBJ        0x0066C6B4u
#define KEY_PLYRSLOT   0x0057367Cu   /* "plyrslot" */
#define FN_NAME_DONE   0x00459540u   /* thiscall fe: the edit buffer -> the slot's name, cheat check, profile saved */
#define FN_DELETE      0x00456F80u   /* thiscall fe: the slot (fe+0xD5E) back to new, saved */
#define FN_START       0x004556A0u   /* thiscall fe, (area, bonus): the game starts there */

static uint32_t call_this(X86Ctx *ctx, uint32_t fn, uint32_t self, int n, const uint32_t *args)
{
    uint32_t ecx = ctx->r_ecx;
    ctx->r_ecx = self;
    uint32_t r = wr_call_guest(ctx, fn, n, args);
    ctx->r_ecx = ecx;
    return r;
}

static uint32_t rec(int slot)
{
    uint32_t p = wr_rd32(PROFILES_PTR);
    return p && slot >= 0 && slot < GTA2_PROFILES ? p + 0x26A0u + (uint32_t)slot * 0xA4u : 0;
}

int gta2_prof_name(int slot, char *out, size_t cap)
{
    uint32_t r = rec(slot);
    size_t n = 0;
    if (cap)
        out[0] = 0;
    if (!r || !wr_mem_valid(r + 0x90, 18))
        return 0;
    for (; n < 9 && n + 1 < cap; n++) {
        uint16_t c = wr_rd16(r + 0x90 + 2u * (uint32_t)n);
        if (!c)
            break;
        out[n] = c < 0x80 ? (char)SDL_toupper((int)c) : '#';
    }
    out[n] = 0;
    while (n && out[n - 1] == ' ')
        out[--n] = 0;
    return (int)n;
}

int gta2_prof_used(int slot)
{
    char n[16];
    return gta2_prof_name(slot, n, sizeof n) > 0;
}

int gta2_prof_current(void) { return wr_rd8(SETUP + 0x403); }

int gta2_prof_unlocked(int slot, int area, int bonus)
{
    uint32_t r = rec(slot);
    if (!r || area < 0 || area > 2 || bonus < 0 || bonus > 3)
        return 0;
    return wr_rd8(r + (uint32_t)(area * 4 + bonus) * 12u) != 0;
}

int gta2_prof_area_count(uint32_t fe) { return fe ? SDL_min((int)wr_rd8(fe + 0x1EB3C), 3) : 0; }
int gta2_prof_bonus_count(uint32_t fe, int area)
{
    return fe && area >= 0 && area < 3 ? SDL_min((int)wr_rd8(fe + 0x1EB3D + (uint32_t)area), 3) : 0;
}

/* as Left / Right on the PLAY page's PLAYER line (0x459D20): the slot everywhere, its stats, the registry */
void gta2_prof_select(X86Ctx *ctx, uint32_t fe, int slot)
{
    if (!fe || slot < 0 || slot >= GTA2_PROFILES)
        return;
    wr_wr16(fe + FE_SLOT, (uint16_t)slot);
    uint32_t a = (uint32_t)slot;
    call_this(ctx, FN_SET_SLOT, SETUP, 1, &a);
    call_this(ctx, FN_FE_STATS, fe, 0, NULL);
    uint32_t r[2] = { KEY_PLYRSLOT, (uint32_t)slot };
    call_this(ctx, FN_REG_SET, REG_OBJ, 2, r);
    gta2_menu_apply_cheats();   /* the cheats are the profile's own */
    wr_log("profiles: slot %d selected", slot);
}

/* the name, as the game's name entry ends (sub_00459540: cheats are names too) */
void gta2_prof_rename(X86Ctx *ctx, uint32_t fe, int slot, const char *name)
{
    if (!fe || slot < 0 || slot >= GTA2_PROFILES || !name || !name[0])
        return;
    gta2_prof_select(ctx, fe, slot);
    int i = 0;
    for (; name[i] && i < 8; i++)
        wr_wr16(fe + FE_NAME_EDIT + 2u * (uint32_t)i, (uint16_t)(unsigned char)SDL_toupper((unsigned char)name[i]));
    for (int k = i; k < 9; k++)
        wr_wr16(fe + FE_NAME_EDIT + 2u * (uint32_t)k, 0);
    call_this(ctx, FN_NAME_DONE, fe, 0, NULL);
    wr_log("profiles: slot %d named %s", slot, name);
}

void gta2_prof_delete(X86Ctx *ctx, uint32_t fe, int slot)
{
    if (!fe || slot < 0 || slot >= GTA2_PROFILES)
        return;
    gta2_prof_select(ctx, fe, slot);
    call_this(ctx, FN_DELETE, fe, 0, NULL);
    wr_log("profiles: slot %d deleted", slot);
}

/* a free slot for NEW GAME, -1 if all 8 have names */
int gta2_prof_free(void)
{
    for (int s = 0; s < GTA2_PROFILES; s++)
        if (!gta2_prof_used(s))
            return s;
    return -1;
}

/* START AREA / a bonus stage, as the PLAY page's 0x108 / 0x109 (0x4599B7, 0x4599D5) */
void gta2_prof_start(X86Ctx *ctx, uint32_t fe, int area, int bonus)
{
    if (!fe)
        return;
    if (bonus) {
        wr_wr8(SETUP + 0x401, (uint8_t)(area << 4 | bonus));
        uint32_t a[2] = { (uint32_t)area, (uint32_t)bonus };
        call_this(ctx, FN_START, fe, 2, a);
        wr_wr8(SETUP + 0x43A, 1);
    } else {
        wr_wr8(SETUP + 0x400, (uint8_t)area);
        uint32_t a[2] = { (uint32_t)area, 0 };
        call_this(ctx, FN_START, fe, 2, a);
    }
    wr_wr8(fe + 0xEDF4, 0x10);
    wr_wr32(fe + 0x110, 2);
    wr_log("profiles: start area %d bonus %d (slot %d)", area, bonus, gta2_prof_current());
}

/* the church save of the current slot, as RESUME SAVED STATUS (0x104, 0x45997A) does when the file is there */
int gta2_prof_load_church(X86Ctx *ctx, uint32_t fe)
{
    uint32_t slot = (uint32_t)gta2_prof_current();
    if (!fe || !(call_this(ctx, 0x00452940u, fe, 1, &slot) & 0xFF))
        return 0;
    call_this(ctx, 0x00455850u, fe, 0, NULL);
    wr_wr8(fe + 0xEDF4, 0x10);
    wr_wr32(fe + 0x110, 2);
    wr_log("profiles: church save of slot %u loaded", slot);
    return 1;
}

/* the church save's line value: the district and when (as the save slots' values) */
void gta2_prof_church_info(int slot, char *out, size_t cap)
{
    char p[1200], gmp[26] = "";
    SDL_PathInfo pi;
    snprintf(p, sizeof p, "%s/player/plyslot%d.svg", g_wr_paths.saves, slot);
    if (!SDL_GetPathInfo(p, &pi) || pi.type != SDL_PATHTYPE_FILE) {
        snprintf(out, cap, "EMPTY");
        return;
    }
    FILE *f = fopen(p, "rb");
    if (f) {
        if (fread(gmp, 1, 25, f) != 25)
            gmp[0] = 0;
        fclose(f);
    }
    gmp[25] = 0;
    const char *area = !SDL_strncasecmp(gmp, "wil", 3) ? "DOWNTOWN" : !SDL_strncasecmp(gmp, "ste", 3) ? "RESIDENTIAL"
                     : !SDL_strncasecmp(gmp, "bil", 3) ? "INDUSTRIAL" : "";
    static const char *const mon[12] = { "JAN", "FEB", "MAR", "APR", "MAY", "JUN", "JUL", "AUG", "SEP", "OCT", "NOV", "DEC" };
    SDL_DateTime dt;
    if (SDL_TimeToDateTime(pi.modify_time, &dt, true) && dt.month >= 1 && dt.month <= 12)
        snprintf(out, cap, "%s%s%s %02d %02d:%02d", area, *area ? "  " : "", mon[dt.month - 1], dt.day, dt.hour, dt.minute);
    else
        snprintf(out, cap, "%s", *area ? area : "USED");
}

/* the church save of a slot: player\plyslotN.svg */
int gta2_prof_church(int slot)
{
    char p[1200];
    SDL_PathInfo pi;
    snprintf(p, sizeof p, "%s/player/plyslot%d.svg", g_wr_paths.saves, slot);
    return SDL_GetPathInfo(p, &pi) && pi.type == SDL_PATHTYPE_FILE;
}
