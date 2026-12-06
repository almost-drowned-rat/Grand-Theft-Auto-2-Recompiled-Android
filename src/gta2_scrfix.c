/* gta2_scrfix.c - the fixes of Rockstar's patch 1.03 to the mission scripts, rebuilt as code (no game data shipped).
 *
 * The freeware GTA 2 ships the scripts without the fixes of the 1999 patch 1.03. The port applies the same changes
 * to the loaded scripts in memory, right after the game has read them, and only when the loaded file is exactly the
 * freeware one (FNV-1a 64 of the pointer table and the data as read): a modded or already patched script is left as
 * it is. docs/re/scripts.md has the format and the analysis.
 *
 * Script memory (the script manager [0x6644BC]): u16 ptr[6000] at +0x46C (record index -> offset), the data (64 KB)
 * at +0x334C. A record: u16 this, u16 opcode, u16 next, u16 return value, then its parameters. The main script fills
 * index 0..; a mission (`sub_00475E90`) loads 1536 pointers at its base (the main script's size) and its data at
 * the base's offset. New records go to indices the compiler left free (no record, referenced by nothing) and to the
 * top of the data, which no freeware script reaches (the largest mission ends at 42720).
 *
 * The fixes (district files: wil = Downtown, ste = Residential, bil = Industrial):
 *  - ste.scr, the 8 bonus cars (thread "car n" at 1228 + 46 n): on the level's start a car whose bonus is done
 *    (save counter 348 + n == 1) is deleted, its thread stopped, its garage roof marked (block sides + a light);
 *    the freeware sets only the car's graphic, so done bonuses came back after loading a save.
 *  - ste.scr, the second kill frenzy (1128 / 1129): the weapon given (28) and the weapon that counts (1) did not
 *    match, the frenzy could not be finished; both as the first frenzy (18 / 11).
 *  - ste_rm1 / bil_rm1: after the job its phone goes dead and the phone's thread stops.
 *  - 21 bil missions: "all jobs of this gang done" came after every job from the 7th on (> 6), now once (== 7).
 *  - Industrial-2P / 4P / 5P / 6P (multiplayer): two parked cars stood a level too high (z 3.0 -> 2.0).
 */
#include "wr.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SCR_MGR      0x006644BCu   /* the script manager */
#define SCR_PTR      0x46Cu        /* u16 ptr[6000] */
#define SCR_DATA     0x334Cu       /* data, 0x10000 bytes */
#define SCR_NPTR     6000u
#define MIS_NPTR     1536u

/* opcodes */
enum {
    OP_CAR_DECSET_2D = 10, OP_STOP_EXEC = 64, OP_RETURN = 68, OP_S_GREATER_I = 90, OP_S_EQUAL_I = 94, OP_IF_JUMP = 98,
    OP_HAS_CHAR_DIED = 127, OP_DELETE_ITEM = 140, OP_CLEAR_WANTED_LEVEL = 163, OP_CHANGE_BLOCK_SIDE = 185,
    OP_THREAD_DECLARE2 = 211, OP_THREAD_DECLARE4 = 213, OP_DISABLE_THREAD = 216, OP_LIGHT_DECSET1 = 218,
    OP_SET_GANG_RESPECT = 224, OP_SET_PHONE_DEAD = 245, OP_SWITCH_GENERATOR1 = 268, OP_COUNTER_SET_SAVE = 276,
    OP_START_BONUS1 = 288, OP_LIGHT_DECSET2 = 301, OP_SET_CAR_GRAPHIC = 303, OP_START_BASIC_KF = 422,
    OP_PARKED_CAR_DECSET_3D = 426, OP_DEATH_ARR_STATE = 432,
};

static uint32_t g_mgr;

static uint64_t fnv(uint64_t h, uint32_t va, uint32_t n)
{
    const uint8_t *p = (const uint8_t *)wr_ptr(va);
    for (uint32_t i = 0; i < n; i++) {
        h ^= p[i];
        h *= 0x100000001b3ull;
    }
    return h;
}
#define FNV0 0xcbf29ce484222325ull

static uint16_t ptr_of(uint16_t idx) { return wr_rd16(g_mgr + SCR_PTR + 2u * idx); }
static uint32_t rec_va(uint16_t idx) { uint16_t o = ptr_of(idx); return o ? g_mgr + SCR_DATA + o : 0; }
static uint16_t rec_op(uint16_t idx) { uint32_t r = rec_va(idx); return r ? wr_rd16(r + 2) : 0xFFFF; }
static uint16_t rec_next(uint16_t idx) { return wr_rd16(rec_va(idx) + 4); }
static void set_next(uint16_t idx, uint16_t next) { wr_wr16(rec_va(idx) + 4, next); }
static uint16_t par16(uint16_t idx, uint32_t k) { return wr_rd16(rec_va(idx) + 8 + k); }
static void set_par16(uint16_t idx, uint32_t k, uint16_t v) { wr_wr16(rec_va(idx) + 8 + k, v); }

/* a new record: index idx at data offset *off (advanced), opcode, next; returns the parameters' address */
static uint32_t new_rec(uint16_t idx, uint16_t *off, uint16_t op, uint16_t next, uint32_t plen)
{
    uint32_t r = g_mgr + SCR_DATA + *off;
    memset(wr_ptr(r), 0, 8 + plen);
    wr_wr16(r + 0, idx);
    wr_wr16(r + 2, op);
    wr_wr16(r + 4, next);
    wr_wr16(r + 6, 0);
    wr_wr16(g_mgr + SCR_PTR + 2u * idx, *off);
    *off = (uint16_t)(*off + 8 + plen);
    return r + 8;
}

/* IF (counter == value) THEN ... : S_EQUAL_I + IF_JUMP (then = first command, else = where the IF ends) */
static void new_if_equal(uint16_t i_cmp, uint16_t i_if, uint16_t *off, uint16_t var, uint16_t value,
                         uint16_t then_idx, uint16_t else_idx)
{
    uint32_t p = new_rec(i_cmp, off, OP_S_EQUAL_I, i_if, 4);
    wr_wr16(p, var);
    wr_wr16(p + 2, value);
    p = new_rec(i_if, off, OP_IF_JUMP, then_idx, 4);
    wr_wr16(p, 0);
    wr_wr16(p + 2, else_idx);
}

static uint16_t new_cmd1(uint16_t idx, uint16_t *off, uint16_t op, uint16_t next, uint16_t arg)
{
    uint32_t p = new_rec(idx, off, op, next, 4);
    wr_wr16(p, arg);
    return idx;
}

/* dev: GTA2_SCRFIX_DUMP=<folder> writes the script memory after each load (main_N.bin / mission_N.bin: the
 * pointer table then the data, as the game holds them) - to compare with patch 1.03's files */
static void dump(const char *kind)
{
    static int n;
    const char *d = getenv("GTA2_SCRFIX_DUMP");
    if (!d || !*d)
        return;
    char p[1024];
    snprintf(p, sizeof p, "%s/%s_%d.bin", d, kind, n++);
    FILE *f = fopen(p, "wb");
    if (!f)
        return;
    fwrite(wr_ptr(g_mgr + SCR_PTR), 2, SCR_NPTR, f);
    fwrite(wr_ptr(g_mgr + SCR_DATA), 1, 0x10000, f);
    fclose(f);
}

static int area_free(uint16_t off, uint32_t n)
{
    const uint8_t *p = (const uint8_t *)wr_ptr(g_mgr + SCR_DATA + off);
    for (uint32_t i = 0; i < n; i++)
        if (p[i])
            return 0;
    return 1;
}

/* ---- ste.scr (Residential) ------------------------------------------------------------------------------------ */

/* free indices of the freeware ste.scr (no record, referenced by nothing in ste.scr or its missions) */
static const uint16_t ste_free[] = {
    373, 374, 375, 376, 377, 378, 379, 380, 381, 382, 383, 384, 385, 386, 387, 388, 389, 390, 391, 392, 393, 394,
    395, 396, 397, 398, 399, 401, 402, 403, 404, 405, 406, 407, 408, 409, 410, 411, 412, 413, 414, 415, 416, 417,
    418, 419, 552, 564, 577, 589, 602, 614, 626, 639, 651, 664, 676, 688, 701, 713, 726, 775, 906,
};

static int fix_ste(void)
{
    /* what the fix relies on, as in the freeware file */
    if (rec_op(770) != OP_DEATH_ARR_STATE || rec_next(770) != 771 || rec_op(771) != OP_STOP_EXEC ||
        rec_op(1006) != OP_SWITCH_GENERATOR1 || rec_next(1006) != 1007 || rec_op(1015) != OP_SET_GANG_RESPECT ||
        rec_op(1128) != OP_START_BASIC_KF || par16(1128, 8) != 28 ||
        rec_op(1129) != OP_START_BONUS1 || par16(1129, 18) != 1)
        return 0;
    for (int n = 0; n < 8; n++)
        if (rec_op((uint16_t)(1007 + n)) != OP_SET_CAR_GRAPHIC || par16((uint16_t)(1007 + n), 0) != 166 + n ||
            rec_op((uint16_t)(348 + n)) != OP_COUNTER_SET_SAVE || rec_op((uint16_t)(356 + n)) != OP_LIGHT_DECSET1 ||
            rec_op((uint16_t)(166 + n)) != OP_CAR_DECSET_2D || rec_op((uint16_t)(1228 + 46 * n)) != OP_THREAD_DECLARE2)
            return 0;
    for (size_t k = 0; k < sizeof ste_free / sizeof ste_free[0]; k++)
        if (ptr_of(ste_free[k]))
            return 0;
    uint16_t off = 0xF000;
    if (!area_free(off, 0x1000))
        return 0;

    /* the second kill frenzy: weapon and "killed by" as the first one (1122 / 1123) */
    set_par16(1128, 8, 18);
    set_par16(1129, 18, 11);

    /* the bonus cars: the 8 SET_CAR_GRAPHIC out of the generator chain, into IF blocks after DEATH_ARR_STATE:
     *   IF (counter n == 1) DISABLE_THREAD car n's thread; DELETE_ITEM the car; the garage roof x = 200 + n,
     *   y = 125, z = 2: lid tile 0x317 + n, side 3 flags 0x1000; CREATE_LIGHT at (200.5 + n, 125.5, 2.0)
     *   ELSE SET_CAR_GRAPHIC (car n, n + 1) ENDIF */
    set_next(1006, 1015);
    const uint16_t *fi = ste_free;
    uint16_t first = 0, prev_ends[2] = {0, 0};
    for (int n = 0; n < 8; n++) {
        uint16_t i_cmp = *fi++, i_if = *fi++, i_dis = *fi++, i_del = *fi++, i_b1 = *fi++, i_b2 = *fi++, i_li = *fi++;
        uint16_t i_gr = (uint16_t)(1007 + n);
        if (!first)
            first = i_cmp;
        else {   /* the previous block's both ends continue here */
            set_next(prev_ends[0], i_cmp);
            set_next(prev_ends[1], i_cmp);
        }
        new_if_equal(i_cmp, i_if, &off, (uint16_t)(348 + n), 1, i_dis, i_gr);
        new_cmd1(i_dis, &off, OP_DISABLE_THREAD, i_del, (uint16_t)(1228 + 46 * n));
        new_cmd1(i_del, &off, OP_DELETE_ITEM, i_b1, (uint16_t)(166 + n));
        uint32_t p = new_rec(i_b1, &off, OP_CHANGE_BLOCK_SIDE, i_b2, 8);
        wr_wr8(p + 0, (uint8_t)(200 + n));
        wr_wr8(p + 1, 125);
        wr_wr8(p + 2, 2);
        wr_wr8(p + 3, 4);
        wr_wr16(p + 4, (uint16_t)(0x317 + n));
        p = new_rec(i_b2, &off, OP_CHANGE_BLOCK_SIDE, i_li, 8);
        wr_wr8(p + 0, (uint8_t)(200 + n));
        wr_wr8(p + 1, 125);
        wr_wr8(p + 2, 2);
        wr_wr8(p + 3, 3);
        wr_wr16(p + 4, 0x1000);
        p = new_rec(i_li, &off, OP_LIGHT_DECSET2, 0, 28);
        wr_wr16(p + 0, (uint16_t)(356 + n));                    /* the light's name */
        wr_wr32(p + 4, (uint32_t)(0x322000 + 0x4000 * n));      /* x 200.5 + n (Q14) */
        wr_wr32(p + 8, 0x1F6000);                               /* y 125.5 */
        wr_wr32(p + 12, 0x8000);                                /* z 2.0 */
        wr_wr32(p + 16, 0x00FFFFFF);                            /* white */
        wr_wr32(p + 20, 0x8000);                                /* radius 2.0 */
        wr_wr8(p + 24, 0xFF);                                   /* intensity */
        prev_ends[0] = i_li;
        prev_ends[1] = i_gr;
    }
    set_next(prev_ends[0], 771);
    set_next(prev_ends[1], 771);
    set_next(770, first);
    wr_log("scrfix: ste.scr - bonus cars + kill frenzy (patch 1.03), %u bytes", (unsigned)(off - 0xF000));
    return 1;
}

/* ---- Industrial-2P / 4P / 5P / 6P: two parked cars z 3.0 -> 2.0 ---------------------------------------------- */

static int fix_industrial(uint16_t i1)
{
    for (uint16_t i = i1; i < i1 + 2; i++)
        if (rec_op(i) != OP_PARKED_CAR_DECSET_3D || wr_rd32(rec_va(i) + 8 + 12) != 0xC000)
            return 0;
    for (uint16_t i = i1; i < i1 + 2; i++)
        wr_wr32(rec_va(i) + 8 + 12, 0x8000);
    wr_log("scrfix: Industrial multiplayer - parked cars %u/%u at z 2 (patch 1.03)", i1, i1 + 1);
    return 1;
}

static const struct { uint64_t hash; uint16_t idx; } industrial[] = {
    {0x3cdcff29e33ce27dull, 214},   /* Industrial-2P */
    {0x57f663d2eeb08a1aull, 216},   /* Industrial-4P */
    {0x8c0a953ebea49fb0ull, 217},   /* Industrial-5P */
    {0xf9aae6086b0e8e39ull, 218},   /* Industrial-6P */
};
#define HASH_STE 0x6a735b965dbd5f6cull

/* after the main script's load (sub_0047F280) */
void gta2_scrfix_main(void)
{
    g_mgr = wr_rd32(SCR_MGR);
    if (!g_mgr || !wr_mem_valid(g_mgr + SCR_PTR, 2 * SCR_NPTR) || !wr_mem_valid(g_mgr + SCR_DATA, 0x10000))
        return;
    uint64_t h = fnv(fnv(FNV0, g_mgr + SCR_PTR, 2 * SCR_NPTR), g_mgr + SCR_DATA, 0x10000);
    if (h == HASH_STE && !fix_ste())
        wr_log("scrfix: ste.scr - not applied (unexpected records)");
    for (size_t k = 0; k < sizeof industrial / sizeof industrial[0]; k++)
        if (h == industrial[k].hash && !fix_industrial(industrial[k].idx))
            wr_log("scrfix: Industrial multiplayer - not applied (unexpected records)");
    dump("main");
}

/* ---- missions -------------------------------------------------------------------------------------------------- */

/* bil: "all jobs of this gang done" (the gang's job counter 0x95 / 0x96 / 0x97) once at 7, not after each from 7 */
static const struct { uint32_t size; uint64_t hash; uint16_t idx, var; } bil_gang[] = {
    { 6136, 0x7fd8a22853f9a03full, 1569, 0x95 },   /* bil_ke1 */
    { 2028, 0x92aff45fb9d5a1d9ull, 1271, 0x95 },   /* bil_ke2 */
    { 12296, 0xbc53f4d7d96bf1ecull, 2085, 0x95 },  /* bil_kh1 */
    { 13628, 0x56280c9178fc22b9ull, 2138, 0x95 },  /* bil_kh2 */
    { 9180, 0x8e61bcd3901ad3f8ull, 1795, 0x95 },   /* bil_km1 */
    { 4600, 0xf6a623436a82aba9ull, 1505, 0x95 },   /* bil_km2 */
    { 10652, 0xc3ad25205b9b46acull, 1988, 0x95 },  /* bil_km3 */
    { 10792, 0xd87e0f64675a3ddaull, 1927, 0x97 },  /* bil_re1 */
    { 4344, 0x08f1c8d744296155ull, 1469, 0x97 },   /* bil_re2 */
    { 4360, 0xcbe49319ae2981d0ull, 1475, 0x97 },   /* bil_rh1 */
    { 17608, 0xdb0f30a45d18ae61ull, 2580, 0x97 },  /* bil_rh2 */
    { 2068, 0x95dcfc21c9c9f874ull, 1293, 0x97 },   /* bil_rm1 (+ the phone, below) */
    { 6520, 0x075aa35c715a31ffull, 1649, 0x97 },   /* bil_rm2 */
    { 6252, 0xd7de7cb7a02ae100ull, 1569, 0x97 },   /* bil_rm3 */
    { 8632, 0x8cbbbdb36885fd85ull, 1823, 0x96 },   /* bil_ze1 */
    { 6744, 0x4fb773667a31b5a5ull, 1671, 0x96 },   /* bil_ze2 */
    { 3084, 0xbd8547a39683109cull, 1330, 0x96 },   /* bil_zh1 */
    { 4808, 0x50e4fa3aa15eb397ull, 1422, 0x96 },   /* bil_zh2 */
    { 7056, 0x946dc70dfc454b61ull, 1676, 0x96 },   /* bil_zm1 */
    { 8008, 0xcc36a76801384f16ull, 1748, 0x96 },   /* bil_zm2 */
    { 3396, 0x726f41e8926900a7ull, 1432, 0x96 },   /* bil_zm3 */
};
#define BIL_BASE 1129u
#define STE_BASE 1596u
#define HASH_BIL_RM1 0x95dcfc21c9c9f874ull
#define HASH_STE_RM1 0xf77767adc3c8abb5ull

static uint64_t mission_hash(uint16_t base, uint32_t size)
{
    uint16_t o = ptr_of(base);
    if (!o || (uint32_t)o + size > 0x10000)
        return 0;
    return fnv(fnv(FNV0, g_mgr + SCR_PTR + 2u * base, 2 * MIS_NPTR), g_mgr + SCR_DATA + o, size);
}

/* after the job: IF (counter == 1) SET_PHONE_DEAD phone; DISABLE_THREAD the phone's thread ENDIF, between
 * `from` (its next, and the IF_JUMP `from_if`'s else if given) and `to` */
static void phone_dead(uint16_t i0, uint16_t from, uint16_t from_if, uint16_t to, uint16_t counter, uint16_t phone,
                       uint16_t thread)
{
    uint16_t off = 0xFF00;
    uint16_t i_cmp = i0, i_if = (uint16_t)(i0 + 1), i_ph = (uint16_t)(i0 + 2), i_dis = (uint16_t)(i0 + 3);
    new_if_equal(i_cmp, i_if, &off, counter, 1, i_ph, to);
    new_cmd1(i_ph, &off, OP_SET_PHONE_DEAD, i_dis, phone);
    new_cmd1(i_dis, &off, OP_DISABLE_THREAD, to, thread);
    set_next(from, i_cmp);
    if (from_if)
        set_par16(from_if, 2, i_cmp);
}

static void mission_fix(void)
{
    for (size_t k = 0; k < sizeof bil_gang / sizeof bil_gang[0]; k++) {
        if (mission_hash(BIL_BASE, bil_gang[k].size) != bil_gang[k].hash)
            continue;
        uint16_t i = bil_gang[k].idx;
        if (rec_op(i) != OP_S_GREATER_I || par16(i, 0) != bil_gang[k].var || par16(i, 2) != 6) {
            wr_log("scrfix: bil mission - not applied (unexpected records)");
            return;
        }
        int rm1 = bil_gang[k].hash == HASH_BIL_RM1;
        if (rm1 && (rec_op(1280) != OP_CLEAR_WANTED_LEVEL || rec_next(1280) != 1281 || rec_op(1281) != OP_RETURN ||
                    ptr_of(1322) || ptr_of(1323) || ptr_of(1324) || ptr_of(1325))) {
            wr_log("scrfix: bil_rm1 - not applied (unexpected records)");
            return;
        }
        wr_wr16(rec_va(i) + 2, OP_S_EQUAL_I);
        set_par16(i, 2, 7);
        if (rm1)   /* counter 126, phone 0x38, its thread 821 */
            phone_dead(1322, 1280, 0, 1281, 126, 0x38, 821);
        wr_log("scrfix: bil mission - gang jobs check%s (patch 1.03)", rm1 ? " + phone" : "");
        return;
    }
    if (mission_hash(STE_BASE, 5368) == HASH_STE_RM1) {
        if (rec_op(2009) != OP_DELETE_ITEM || rec_next(2009) != 2012 || rec_op(2011) != OP_IF_JUMP ||
            par16(2011, 2) != 2012 || rec_op(2012) != OP_HAS_CHAR_DIED || rec_op(283) != OP_COUNTER_SET_SAVE ||
            rec_op(691) != OP_THREAD_DECLARE4 || ptr_of(2050) || ptr_of(2051) || ptr_of(2052) || ptr_of(2053)) {
            wr_log("scrfix: ste_rm1 - not applied (unexpected records)");
            return;
        }
        phone_dead(2050, 2009, 2011, 2012, 283, 213, 691);   /* counter 283, phone 213, its thread 691 */
        wr_log("scrfix: ste_rm1 - phone (patch 1.03)");
    }
}

/* after a mission's load (sub_00475E90) */
void gta2_scrfix_mission(void)
{
    g_mgr = wr_rd32(SCR_MGR);
    if (!g_mgr || !wr_mem_valid(g_mgr + SCR_PTR, 2 * SCR_NPTR) || !wr_mem_valid(g_mgr + SCR_DATA, 0x10000))
        return;
    mission_fix();
    dump("mission");
}
