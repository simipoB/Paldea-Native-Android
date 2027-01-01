// The display's refresh period from its vsyncs (nr_vsync.c), and when the game's next frame is due on them. Pure, tests/t_vsync_period.c.
// The period: the mean of the last 32 gaps that are not a skipped vsync (within 1.5x of the smallest). 12-31 (quick): three gaps in a row that agree and are longer
//   are a new rate, taken at once. Phones move an app between 120 and 60 Hz by themselves (a touch, a menu); going down took 32 vsyncs to notice, and the game, which
//   counted vsyncs, waited for four of 16.7 ms at each 30 fps frame meanwhile: half a second at 15 fps at every such change.
#pragma once
#include <stdint.h>
typedef struct { uint64_t d[32], period; int n; } vsync_period;
static inline void vp_note(vsync_period *v, uint64_t gap, int quick) {
    v->d[v->n++ % 32] = gap;
    if (quick && v->period && v->n >= 3) { uint64_t a = v->d[(v->n - 1) % 32], b = v->d[(v->n - 2) % 32], c = v->d[(v->n - 3) % 32], mx = a > b ? a : b, mn = a < b ? a : b;
        if (c > mx) mx = c;
        if (c < mn) mn = c;
        if (mn > v->period + v->period / 4 && mx - mn < mn / 8) { v->d[0] = a; v->d[1] = b; v->d[2] = c; v->n = 3; } }
    if (v->n > 1 << 30) v->n = 32 + v->n % 32;
    uint64_t mn = UINT64_MAX, s = 0; int n = v->n < 32 ? v->n : 32, c = 0;
    for (int i = 0; i < n; i++) if (v->d[i] < mn) mn = v->d[i];
    for (int i = 0; i < n; i++) if (v->d[i] < mn + mn / 2) { s += v->d[i]; c++; }
    if (c) v->period = s / (uint64_t)c;
}
// 1: the vsync at vs is an interval (iv) or more after the one the last frame started on; by time, so it is right at any rate, just changed or not.
//   Under half a refresh early (7/16): 60 fps at 90 Hz lies between one refresh and two, and jitter must not pick (two, as nr_api.c's gate)
static inline int vp_due(uint64_t vs, uint64_t started, uint64_t iv, uint64_t period) { return !started || vs + period / 16 * 7 >= started + iv; }
// the refreshes to a frame, the same choice for the gate. Not quick: the nearest, so 60 fps at 90 Hz was one or two by chance
static inline uint64_t vp_refreshes(uint64_t frame, uint64_t r, int quick) { uint64_t k = (frame + (quick ? r / 16 * 9 : r / 2)) / r; return k ? k : 1; }
