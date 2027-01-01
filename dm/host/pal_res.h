// Scarlet / Violet 4.0.0: one automatic resolution instead of two (pal_res.c has the story)
#ifndef PAL_RES_H
#define PAL_RES_H
#include <stdint.h>
enum { SR_LEVELS = 6, SR_FIXED = 0x28, SR_SUM = 0x38, SR_AVG = 0x40, SR_CALLS = 0x48, SR_LOW = 0x4c, SR_FORCED = 0x50, SR_DEEP = 0x54, SR_LOWS = 0x58, SR_FRAMES = 0x5c, SR_LEVEL = 0x6c, SR_RATIO = 0x78, SR_WAIT = 0x80 };   // the game's controller object ([main+0x4734f58])
typedef struct { double ms, budget, target; float heat; int hold; } zr_in;   // the GPU's time of the last frame, what a frame may take, the time the clocks aim at (0: nobody asks), ms; heat: what the phone's heat leaves of
                                                                             //   the budget (1: all); hold: nothing is judged (the renderer is on its way back to the settings' scale)
typedef struct { int level, heat, need, changed; double avg; } zr_now;       // (level: what the GPU's time asks for; heat: what the heat asks for; the larger one is drawn)
void zr_reset(float start);                      // the first level, from a share of the full width (1: full)
int zr_judge(const zr_in *in, int cur, int deep);   // once a frame: the level wanted; cur: the level the game draws at, deep: its deepest
float zr_share(int level);                       // a level's share of the full width and height, as one number
void zr_get(zr_now *s);
typedef struct { int level, deep; double avg, ratio; } sr_keep;
int sr_dynamic(const uint8_t *ctl);              // the game leaves the level to the GPU's time now (not a fixed one)
sr_keep sr_before(uint8_t *ctl, int want);       // the game's function goes straight to want, in one call, up or down
void sr_after(uint8_t *ctl, int want, sr_keep k);
int pal_res_install(uint8_t *code);              // the game's function at code goes through ours from now on. 1: done
#endif
