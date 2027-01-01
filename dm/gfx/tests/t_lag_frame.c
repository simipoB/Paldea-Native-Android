// The fence lag (DM_NVN_SYNC_LAG) through the engine's own code: nvn_frame.c's nvnSyncWait, sync_wait_ and what belongs to them, cut out by t_lag_frame.sh, called in the
//   order the frame job makes its calls: "ours" is read by the .sh from gr_api_pal_gfx5.c palk_frame_job, "the game's own" is the same job without our marks (the older
//   engine, Scarlet's Switch 2 program). A made-up GPU draws one frame after another on the test's clock; a wait moves the clock. The game keeps two copies of a frame's
//   data, picked by frame & 1, and writes frame n + 1 from the job's "release" on. Checked: nothing written over while a queued or drawing frame reads it; every other
//   wait of the game (a picture read back) ends only when its work is done; the time slept is counted as sync waits (nvn_work.h takes it out of the frame's work);
//   put off is faster than waiting in full. DM_NVN_LAG_SAFE=0 must show the old fault, else the test would find nothing
#define _GNU_SOURCE 1
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>
#include "nvn_obj.h"
#define DM_PORT_GALAR 0
#define DM_PORT_ARCEUS 0
#define DM_PORT_LUMIOSE 0
#define DM_PORT_PALDEA 1
enum { NF = 3000, SUBS = 2, NIMG = 2 };   // (frames, submissions a frame, window images)
static uint64_t T, slept, done[NF * SUBS + 2], last; static int early;
uint64_t now_ns(void) { return T; } uint64_t mtl_last_fence(void) { return last; }
int mtl_wait(uint64_t f, uint64_t to) { if (f > last) { early++; return 1; } if (done[f] <= T) return 1; if (!to) return 0; if (to != UINT64_MAX && T + to < done[f]) { slept += to; T += to; return 0; } slept += done[f] - T; T = done[f]; return 1; }
static int g_verbose; static struct { char name[8]; void *base; } g_mod[1]; static int g_nmod;
#define LOG(...) do { if (g_verbose) { printf("     "); printf(__VA_ARGS__); putchar('\n'); } } while (0)
#define NVN(name, ret, ...) ret h_##name(__VA_ARGS__)
#define NVN_WHERE() ((void)0)
static void rq_drain(void) {} static int rq_present_fence(uint64_t p, uint64_t t, uint64_t *f) { (void)p; (void)t; (void)f; return 0; } static int rq_sync_fence(const sync_t *s, uint64_t t, uint64_t *f) { (void)s; (void)t; (void)f; return 0; }   // (the replay on the game's thread)
static _Atomic uint64_t t_sync_ns;
#include CUT
#ifdef OLD   // (before there was a safe lag: nothing to mark)
static void nvn_lag_site(int on) { (void)on; } static void nvn_lag_finish(void) {}
#endif
typedef struct { int over, early, other; double fps; uint64_t slept, counted; } res;
static res frames(const char *job, int gpu, int cpu, int replay, int verbose) {
    static sync_t fr, img; uint64_t gfree = 0, pf[NIMG] = { 0 }, fence_of[NF + 2] = { 0 }; int over = 0, other = 0, im = 0; T = slept = last = 0; done[0] = 0; early = 0; g_verbose = verbose; memset(&fr, 0, sizeof fr); memset(&img, 0, sizeof img);
    for (int n = 1; n <= NF; n++) {
        if (n > 2 && done[fence_of[n - 2]] > T) over++;   // (frame n goes into frame n - 2's copy from here on)
        T += (uint64_t)cpu * 1000; int nw = 0;
        char j[256]; snprintf(j, sizeof j, "%s", job);
        for (char *w = strtok(j, " "); w; w = strtok(NULL, " ")) {
            if (!strcmp(w, "on")) nvn_lag_site(1); else if (!strcmp(w, "off")) nvn_lag_site(0); else if (!strcmp(w, "finish")) nvn_lag_finish();
            else if (!strcmp(w, "wait")) { sync_t *s = nw++ ? &fr : &img; if (n > 1 && s->fenced) h_nvnSyncWait((const NVNsync *)s, UINT64_MAX); }   // (the acquired image's sync, then the frame before's)
            else if (!strcmp(w, "submit")) for (int k = 0; k < SUBS; k++) { uint64_t at = T + (uint64_t)replay * 1000; if (at < gfree) at = gfree; done[++last] = gfree = at + (uint64_t)gpu * 1000 / SUBS; }
            else if (!strcmp(w, "fence")) { fr.fenced = 1; fr.fence = fence_of[n] = last; } else if (!strcmp(w, "present")) pf[im] = last;
            else if (!strcmp(w, "acquire")) { im = (im + 1) % NIMG; if (pf[im]) { img.fenced = 1; img.fence = pf[im]; } }
            else if (strcmp(w, "release")) { fprintf(stderr, "job: %s?\n", w); exit(2); } }
        if (n % 50 == 0) { sync_t x = { 0 }; x.fenced = 1; x.fence = last; h_nvnSyncWait((const NVNsync *)&x, UINT64_MAX); if (done[last] > T) other++; }   // (a picture read back: the CPU looks at it now)
    }
    return (res){ over, early, other, 1e9 * NF / (double)done[last], slept, t_sync_ns }; }
static res run(const char *lag, const char *safe, const char *job, int gpu, int verbose) {   // (in a process of its own: the switches are read once)
    int p[2]; res r; if (pipe(p)) exit(2); fflush(stdout); pid_t c = fork(); if (!c) { if (lag) setenv("DM_NVN_SYNC_LAG", lag, 1); else unsetenv("DM_NVN_SYNC_LAG"); if (safe) setenv("DM_NVN_LAG_SAFE", safe, 1); else unsetenv("DM_NVN_LAG_SAFE");
        r = frames(job, gpu, 5000, 3500, verbose); fflush(stdout); if (write(p[1], &r, sizeof r) != sizeof r) _exit(2); _exit(0); }
    int st; if (read(p[0], &r, sizeof r) != sizeof r) exit(2); waitpid(c, &st, 0); close(p[0]); close(p[1]); return r; }
static int bad, cnt; static void ok(int c, const char *w) { cnt++; if (!c) bad++; printf("%s %s\n", c ? "ok  " : "FAIL", w); }
static void say(const char *w, res r) { printf("     %-46s %5.1f frames a second, %d written over, %d other waits ended early, %.0f ms slept, %.0f counted\n", w, r.fps, r.over, r.other, r.slept / 1e6, r.counted / 1e6); }
int main(int argc, char **argv) {
    if (argc < 3) return 2; const char *ours = argv[1], *game = argv[2]; printf("the frame job: %s\n", ours);
    static const int gpu[] = { 11700, 15000, 25000 };
    for (int i = 0; i < 3; i++) { res a = run(NULL, NULL, ours, gpu[i], 0), b = run("1", NULL, ours, gpu[i], !i), c = run("1", NULL, game, gpu[i], !i), d = run("1", "0", ours, gpu[i], 0);
        printf("GPU %.1f ms a frame\n", gpu[i] / 1000.0); say("no lag", a); say("lag, the job ours", b); say("lag, the game's own job", c); say("DM_NVN_LAG_SAFE=0", d);
        ok(!a.over && !a.other, "no lag: every wait in full"); ok(!b.over, "lag: no frame's data written over while the GPU reads it"); ok(!b.other, "lag: a wait outside the job ends with its work done");
        ok(b.fps > a.fps * 1.05, "lag: faster than waiting in full"); ok(!c.over && !c.other, "lag, a job that is not ours (the older engine): never early"); ok(c.fps > a.fps * 0.999, "  and no slower than without the lag");
        ok(d.over > NF / 2 && d.other > 0, "DM_NVN_LAG_SAFE=0: the old lag, written over and read too early"); ok(!a.early && !b.early && !c.early, "no wait for work not yet sent");
        ok(a.slept == a.counted && b.slept == b.counted && c.slept == c.counted, "all of the time slept counted as sync waits"); }
    printf("%d of %d\n", cnt - bad, cnt); return bad != 0;
}
