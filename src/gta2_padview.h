/* GTA 2 recomp - CONTROLLER LAYOUT picture (gta2_padview.c) */
#ifndef GTA2_PADVIEW_H
#define GTA2_PADVIEW_H
#include <stdint.h>

enum { PV_LT, PV_LB, PV_LSTICK, PV_L3, PV_DPAD, PV_SELECT, PV_RT, PV_RB, PV_Y, PV_B, PV_A, PV_X, PV_RSTICK, PV_R3,
       PV_START, PV_N };
enum { PV_PAD_XBOX, PV_PAD_PS, PV_PAD_NIN, PV_PAD_KINDS };

/* the pad's picture (an atlas, alpha) and its width / height; NULL if it did not load */
void *gta2_pad_picture(int kind, float *aspect);
/* a control's point on the picture, 0..1 of its width / height */
void gta2_pad_anchor(int kind, int id, float *x, float *y);
/* the control's side: 1 = its label on the right */
int gta2_pad_right(int id);
#endif
