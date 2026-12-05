/* GTA 2 Recompiled - the on-screen keyboard for typing with a controller (gta2_osk.h) */
#include "gta2_osk.h"

#include <string.h>

/* the keys: a keyboard's order (maintainer 2026-12-05: letters and digits, the digits a row of their own, '.' and
 * ':' for addresses; no DELETE / OK keys - those are the pad's buttons, shown in the corner) */
static const char *const k_rows[GTA2_OSK_ROWS] = {
    "1234567890",
    "QWERTYUIOP",
    "ASDFGHJKL:",
    "ZXCVBNM.",
};

static int g_row = 1, g_col;

static int row_len(int r) { return (int)strlen(k_rows[r]); }

static int usable(int mode, char k)
{
    return mode == GTA2_OSK_CODE || (k != '.' && k != ':');
}

void gta2_osk_reset(void)
{
    g_row = 1;
    g_col = 0;
}

static void clamp(int mode)
{
    if (g_col >= row_len(g_row))
        g_col = row_len(g_row) - 1;
    while (g_col > 0 && !usable(mode, k_rows[g_row][g_col]))   /* never on a key this entry cannot use */
        g_col--;
}

char gta2_osk_step(int mode, int up, int down, int left, int right, int press)
{
    if (up || down) {
        g_row = (g_row + (down ? 1 : GTA2_OSK_ROWS - 1)) % GTA2_OSK_ROWS;
        clamp(mode);
    }
    if (left || right) {
        int n = row_len(g_row);
        for (int t = 0; t < n; t++) {
            g_col = (g_col + (right ? 1 : n - 1)) % n;
            if (usable(mode, k_rows[g_row][g_col]))
                break;
        }
    }
    if (!press)
        return 0;
    char k = k_rows[g_row][g_col];
    return usable(mode, k) ? k : 0;
}

void gta2_osk_draw(int mode, float x, float y, float w, float key_h, gta2_osk_text_fn text, gta2_osk_rect_fn rect,
                   void *user, uint32_t cell, uint32_t sel)
{
    float kw = w / GTA2_OSK_COLS, pad = 2;
    for (int r = 0; r < GTA2_OSK_ROWS; r++)
        for (int c = 0; c < row_len(r); c++) {
            char k = k_rows[r][c];
            int hi = r == g_row && c == g_col, off = !usable(mode, k);
            float kx = x + c * kw, ky = y + r * key_h;
            rect(kx + pad, ky + pad, kw - 2 * pad, key_h - 2 * pad, hi ? sel : cell);
            char lab[2] = { k, 0 };
            text(user, lab, kx + kw / 2, ky + key_h / 2, hi, off);
        }
}
