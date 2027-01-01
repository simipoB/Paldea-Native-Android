// Scarlet / Violet 4.0.0: one automatic resolution instead of two
//   The game has its own (main+0x293dc08, once a frame): six levels, from the full picture down to 0.65 x 0.65 (0.5 x 0.5 with DM_PAL_DYNRES_MIN), by the GPU's time. It waits a few frames after a
//     change, adds up two frames, and goes a level down at once over 95 % of the frame's time, a level up the fifteenth time under 80 %. Up it goes without asking whether the larger picture will fit:
//     full, down, full, down, every second or two, in a scene that just does not fit. The interface stays sharp with it and nothing is made anew, so its levels are the better ones
//   The renderer has another (nr_tex.c nr_res_frame): the whole 3D drawn at 90, 80 ... %, judged every 60 frames, its images made anew each time. Both looked at the same time, and each took the
//     other's step for its own
//   Now this file judges, once a frame, and the game's function carries it out (it is still the game that changes its level, only what it reads before is laid out so that it comes to ours). The
//     renderer's stands aside while the game leaves the level to the GPU's time. It goes on below the game's lowest level, so a slow GPU keeps the room it had, and in scenes with a fixed one
//   Down: 0.2 s over 95 % of the frame's time, and straight to the level that should fit. Up: one level, when the larger picture is counted to stay under 85 %, for 3 s; if it had to come down
//     again within 10 s, the next try waits twice as long, 48 s at the most; after a minute that went well it is 3 s again. (A scene that is all pixels comes to 91 % then: no reason to go down)
//   The clocks: the phone is asked to finish a frame's work in 75 % of it (android_main.c hint_target) and slows its GPU down until it takes that long, whatever the picture. So over budget is
//     measured against the whole frame, heat takes a level (89 % of the width) or two (80 %) and no more (less to draw in the same time is what cools), and up it goes too when the GPU takes no
//     longer than it was asked to: then the clocks have room, or the try is taken back and the next one waits longer
//   DM_PAL_RES=0: both by themselves, as before 12-31. test: gfx/tests/t_pal_res.sh
#include "pal_res.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>
#ifndef LOG
#define LOG(...) do { fprintf(stderr, "[dm] " __VA_ARGS__); fputc('\n', stderr); } while (0)   // (as dm.h; this file needs nothing else of it)
#endif
static const float AREA[SR_LEVELS] = { 1.f, 0.8f, 0.64f, 0.52f, 0.4225f, 0.25f };   // of the full picture's pixels
enum { MAXW = 64 };
static struct { int lv, need, calm, settle, n, up_n, changed; double s[MAXW], up_sum, since_up, avg; int raised, heat; } R = { .need = 3 };
static int geti(const uint8_t *p, int o) { int v; memcpy(&v, p + o, 4); return v; }
static void puti(uint8_t *p, int o, int v) { memcpy(p + o, &v, 4); }
static void putd(uint8_t *p, int o, double v) { memcpy(p + o, &v, 8); }
float zr_share(int l) { return sqrtf(AREA[l < 0 ? 0 : l >= SR_LEVELS ? SR_LEVELS - 1 : l]); }
static void clear(int settle) { R.n = R.up_n = R.calm = 0; R.up_sum = 0; R.settle = settle; }
void zr_reset(float start) {
    memset(&R, 0, sizeof R); R.need = 3; if (!(start > 0)) start = 1;
    while (R.lv < SR_LEVELS - 1 && zr_share(R.lv) > start + 0.03f) R.lv++;
}
// the level the heat asks for: down at 88 % and 76 % of the budget, back at 95 % and 84 %
static int heat_level(int l, float h) {
    if (!(h > 0) || h >= 0.95f) return 0;
    if (h <= 0.76f) return 2;
    if (h <= 0.88f) return l == 2 && h < 0.84f ? 2 : 1;
    return l ? 1 : 0;
}
static void go(int lv) { R.lv = lv; R.changed++; clear(4); }
int zr_judge(const zr_in *in, int cur, int deep) {
    if (deep < 0) deep = 0;
    if (deep >= SR_LEVELS) deep = SR_LEVELS - 1;
    double b = in->budget > 1 ? in->budget : 33.3; if (R.lv > deep) go(deep);
    R.heat = heat_level(R.heat, in->heat); if (R.heat > deep) R.heat = deep;
    int least = R.heat, at = R.lv > least ? R.lv : least;
    if (in->hold || cur != at) { clear(4); return at; }               // (or the game is not there yet: these frames say nothing about this level)
    R.since_up += b;
    if (R.raised && R.since_up > 60000) { R.raised = 0; R.need = 3; }  // (a minute at the higher level)
    if (R.settle) { R.settle--; return at; }
    if (!(in->ms > 0) || in->ms > 1000) return at;
    int wd = (int)ceil(200 / b), wu = (int)ceil(1000 / b); if (wd < 3) wd = 3; if (wd > MAXW) wd = MAXW; if (wu < wd) wu = wd;
    double ms = in->ms < 2 * b ? in->ms : 2 * b; memmove(R.s + 1, R.s, sizeof R.s - sizeof *R.s); R.s[0] = ms; if (R.n < MAXW) R.n++;   // (one frame that took ever so long is one frame)
    if (R.n >= wd) {
        double sum = 0, high = 0; int over = 0; for (int i = 0; i < wd; i++) { sum += R.s[i]; if (R.s[i] > 0.9 * b) { over++; high += R.s[i]; } }
        R.avg = sum / wd;
        if (R.avg > 0.95 * b && 3 * over >= 2 * wd && at < deep) {
            high /= over; int l = at; do l++; while (l < deep && high * (0.3 + 0.7 * AREA[l] / AREA[at]) > 0.92 * b);   // (counted from the heavy frames alone; a good part of a frame does not grow with its pixels: shadow maps, vertices)
            if (R.raised && R.since_up < 10000) R.need = R.need * 2 < 48 ? R.need * 2 : 48;
            R.raised = 0; go(l); return l; } }
    R.up_sum += ms; if (++R.up_n < wu) return at;
    double avg = R.up_sum / R.up_n; R.up_sum = 0; R.up_n = 0; if (R.lv <= least) { R.calm = 0; if (R.lv > 0 && avg < 0.5 * b) R.lv--; return at; }   // (under the heat's level: ours goes up behind it)
    int met = in->target > 0 && avg <= 1.06 * in->target, up = R.lv - 1, fits = avg * (0.3 + 0.7 * AREA[up] / AREA[at]) < 0.85 * b; R.calm = fits || met ? R.calm + 1 : 0;
    if (R.calm >= R.need) { go(up); if (!fits) R.settle = (int)ceil(500 / b); R.raised = 1;   // (half a second for the clocks to follow)
        R.since_up = 0; at = up > least ? up : least; }
    return at;
}
void zr_get(zr_now *s) { *s = (zr_now){ R.lv, R.heat, R.need, R.changed, R.avg }; }
// ---- The game's side: what its function reads, +0x80 the calls it still waits, +0x5c the frames it adds up, +0x58 the times under 80 % before a step up, +0x54 its deepest level
int sr_dynamic(const uint8_t *c) { int f = geti(c, SR_FORCED), l = geti(c, SR_LEVEL); return (f < 8 ? f : geti(c, SR_FIXED)) == 1 && geti(c, SR_FRAMES) >= 2 && geti(c, SR_LOWS) >= 1 && l >= 0 && l < SR_LEVELS; }
sr_keep sr_before(uint8_t *c, int want) {
    sr_keep k = { .level = geti(c, SR_LEVEL), .deep = geti(c, SR_DEEP) }; memcpy(&k.avg, c + SR_AVG, 8); memcpy(&k.ratio, c + SR_RATIO, 8); puti(c, SR_WAIT, 0);
    if (want == k.level) { puti(c, SR_CALLS, 0); putd(c, SR_SUM, 0); return k; }           // (the first frame of its two: it only adds up)
    puti(c, SR_CALLS, geti(c, SR_FRAMES) - 1); puti(c, SR_LEVEL, want > k.level ? want - 1 : want + 1);   // (from the level next to it: then it is there in one step)
    if (want > k.level) { putd(c, SR_SUM, 1e9); if (k.deep < want) puti(c, SR_DEEP, want); }
    else { putd(c, SR_SUM, -1e9); puti(c, SR_LOW, geti(c, SR_LOWS) - 1); }
    return k;
}
void sr_after(uint8_t *c, int want, sr_keep k) {
    puti(c, SR_DEEP, k.deep); putd(c, SR_AVG, k.avg); putd(c, SR_RATIO, k.ratio);              // (our made-up times are nobody's to read)
    if (geti(c, SR_LEVEL) != want) { puti(c, SR_LEVEL, k.level); puti(c, SR_CALLS, 0); putd(c, SR_SUM, 0); }
}
// ---- Once a frame on the game's main thread, x0 its controller
extern int rsel_native(void) __attribute__((weak)); extern double nr_gpu_last_ms(void) __attribute__((weak)), dm_clock_target_ms(void) __attribute__((weak));
extern int nr_res_limits(double *) __attribute__((weak)); extern void nr_res_game(float, int) __attribute__((weak)); extern float nr_res_heat_left(void) __attribute__((weak));   // (gfx/native/nr_tex.c)
static void (*g_game_step)(uint8_t *);
static void pal_res_step(uint8_t *c) {
    static int native = -1, timed, said, stuck; if (native < 0) native = rsel_native && rsel_native();
    double ms = nr_gpu_last_ms(); if (ms > 0) timed = 1;
    if (!native || !timed || !c || !sr_dynamic(c)) { g_game_step(c); return; }          // (the older engine, no GPU times, or a level the scene has fixed: the game's own)
    zr_in in = { .ms = ms, .heat = nr_res_heat_left ? nr_res_heat_left() : 1, .target = dm_clock_target_ms ? dm_clock_target_ms() : 0 }; in.hold = !nr_res_limits(&in.budget);
    if (in.target > in.budget) in.target = 0;                                           // (60 wanted, 30 held: the clocks follow the longer frame, and to be as quick as that says nothing about 60)
    int cur = geti(c, SR_LEVEL), deep = geti(c, SR_DEEP), want = zr_judge(&in, cur, deep), now; sr_keep k = sr_before(c, want); g_game_step(c); sr_after(c, want, k);
    now = geti(c, SR_LEVEL); stuck = now == want ? 0 : stuck + 1;
    if (stuck < 30) nr_res_game(zr_share(now), now >= deep);                            // (a game that does not follow for a second does not judge: the renderer's own goes on)
    if (now != cur && said < 200) { said++; zr_now s; zr_get(&s);
        LOG("automatic resolution: the game's level %d -> %d (%.0f %% of the width; the heat's %d): GPU %.1f ms of %.1f, the clocks aim at %.1f; the next step up after %d s with room", cur, now, zr_share(now) * 100, s.heat, s.avg, in.budget, in.target, s.need); }
}
// its first four instructions (none of them reads its own address) move to a page of ours that goes on behind them, and the function starts in ours
int pal_res_install(uint8_t *code) {
    if (!nr_res_limits || !nr_res_game || !nr_gpu_last_ms) return 0;
    long pg = sysconf(_SC_PAGESIZE); if (pg <= 0) pg = 4096;
    uint32_t *t = mmap(NULL, (size_t)pg, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0); if (t == MAP_FAILED) return 0;
    uint64_t back = (uint64_t)(uintptr_t)(code + 16), to = (uint64_t)(uintptr_t)pal_res_step; static const uint32_t jump[2] = { 0x58000050u, 0xd61f0200u };   // LDR X16, #8 / BR X16 / .quad
    memcpy(t, code, 16); memcpy(t + 4, jump, 8); memcpy(t + 6, &back, 8);
    if (mprotect(t, (size_t)pg, PROT_READ | PROT_EXEC)) { munmap(t, (size_t)pg); return 0; }
    __builtin___clear_cache((char *)t, (char *)t + 32);
    const char *st = getenv("DM_NR_RES_START"); zr_reset(st ? (float)atof(st) : 1); g_game_step = (void (*)(uint8_t *))(void *)t;
    memcpy(code, jump, 8); memcpy(code + 8, &to, 8); __builtin___clear_cache((char *)code, (char *)code + 16);
    return 1;
}
