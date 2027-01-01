// The refresh period and the frame's place on the vsyncs (native/vsync_period.h), the rule before 12-31 (DM_NR_VSYNC_RATE=0) beside it.
//   cc -O1 -Wall dm/gfx/tests/t_vsync_period.c && ./a.out
#include "../native/vsync_period.h"
#include <stdio.h>
#include <string.h>
static int bad, all; static void check(int c, const char *s) { all++; if (!c) bad++; printf("%s %s\n", c ? "ok  " : "FAIL", s); }
#define HZ(h) (1000000000ull / (h))
static vsync_period v; static uint64_t t, started, started_n, vn, longest, shortest; static int frames, quick = 1; static unsigned rnd = 7;
static uint64_t jit(void) { rnd = rnd * 1103515245u + 12345u; return (rnd >> 16) % 300000u; }
static void run(double secs, int hz, uint64_t iv) {   // each vsync: noted; the game starts a frame when due
    uint64_t base = t, e = t + (uint64_t)(secs * 1e9), last = t; frames = 0; longest = 0; shortest = UINT64_MAX; uint64_t ticks = v.period ? vp_refreshes(iv, v.period, 0) : 1;
    for (uint64_t i = 1; base + i * HZ(hz) <= e; i++) { uint64_t n = base + i * HZ(hz) + jit(); vp_note(&v, n - last, quick); last = n; vn++;
        if (quick ? vp_due(n, started, iv, v.period) : !started_n || vn >= started_n + ticks) {
            if (started) { if (n - started > longest) longest = n - started; if (n - started < shortest) shortest = n - started; }
            started = n; started_n = vn; frames++; ticks = vp_refreshes(iv, v.period, 0); } }   // (the old rule counts vsyncs, by the period known when the wait begins)
    t = last; }
static void fresh(int q) { quick = q; memset(&v, 0, sizeof v); started = started_n = vn = 0; t = 1000000000ull; }
static int near(uint64_t a, uint64_t b) { return a > b ? a - b < b / 20 : b - a < b / 20; }
int main(void) {
    char b[160];
    fresh(0); run(1, 120, HZ(30)); check(frames >= 29 && frames <= 31, "before: 30 fps at 120 Hz"); run(0.5, 60, HZ(30)); snprintf(b, sizeof b, "before: 120 -> 60 Hz: %d frames in half a second, %.1f ms apart (the fault: 15 are due)", frames, longest / 1e6);
    check(frames <= 9 && longest > 60000000ull, b);
    { int one = 0, two = 0; fresh(0); for (int i = 0; i < 20; i++) { run(0.5, 90, HZ(60)); one += shortest < 13000000ull; two += longest > 20000000ull; } check(one > 2 && two > 2, "before: 60 fps at 90 Hz: a frame every refresh or every second, by chance (the fault)"); }
    fresh(1); run(1, 120, HZ(30)); run(0.5, 60, HZ(30)); snprintf(b, sizeof b, "120 -> 60 Hz: %d frames in half a second, none over %.1f ms", frames, longest / 1e6); check(frames >= 14 && longest < 51000000ull, b);
    fresh(1); run(1, 120, HZ(60)); check(near(v.period, HZ(120)) && frames >= 59 && frames <= 61, "120 Hz: the period, 60 frames a second");
    run(0.1, 60, HZ(60)); check(near(v.period, HZ(60)), "to 60 Hz: noticed within 6 vsyncs"); check(longest < 26000000ull, "at the change at most one frame on a refresh that comes 25 ms on, none waiting two (33 ms)"); check(frames >= 5, "and no frames lost after it");
    run(1, 60, HZ(60)); check(frames >= 59 && frames <= 61, "60 Hz: 60 frames a second");
    run(0.05, 120, HZ(60)); check(near(v.period, HZ(120)), "back to 120 Hz: at once"); check(longest < 19000000ull && longest > 14000000ull, "the frames stay 16.7 ms apart");
    run(1, 120, HZ(30)); check(frames >= 29 && frames <= 31, "30 fps at 120 Hz: every 4th vsync"); run(1, 120, HZ(40)); check(frames >= 39 && frames <= 41, "40 fps at 120 Hz: every 3rd");
    run(1, 60, HZ(30)); check(frames >= 29 && frames <= 31, "30 fps at 60 Hz: every 2nd"); run(2, 60, HZ(40)); check(frames >= 59 && frames <= 61 && longest > 30000000ull, "40 fps at 60 Hz: every 2nd, evenly"); run(1, 90, HZ(45)); check(frames >= 44 && frames <= 46, "45 fps at 90 Hz");
    run(1, 90, HZ(30)); check(frames >= 29 && frames <= 31, "30 fps at 90 Hz: every 3rd"); run(1, 144, HZ(30)); check(frames >= 28 && frames <= 30, "30 fps at 144 Hz: every 5th, evenly");
    fresh(1); run(1, 90, HZ(60)); run(10, 90, HZ(60)); check(shortest > 20000000ull && longest < 24000000ull, "60 fps at 90 Hz: every 2nd, never a frame on the next refresh");
    fresh(1); run(1, 120, HZ(30)); for (int i = 0; i < 40; i++) vp_note(&v, HZ(120), 1);
    vp_note(&v, 2 * HZ(120), 1); vp_note(&v, 3 * HZ(120), 1); vp_note(&v, 2 * HZ(120), 1); check(near(v.period, HZ(120)), "skipped vsyncs of different lengths: not a new rate");
    // the gate's number of refreshes (nr_api.c vsync_gate) is the one the wait comes to, at every rate a phone has
    { static const int hz[] = { 48, 60, 72, 90, 96, 120, 144, 165 }, fps[] = { 30, 60 }; int same = 1; for (int i = 0; i < 8; i++) for (int j = 0; j < 2; j++) for (int d = -2; d <= 2; d++) {
          uint64_t r = HZ(hz[i]) + (int64_t)d * (int64_t)HZ(hz[i]) / 1000, k = 1; while (!vp_due(1000000000ull + k * r, 1000000000ull, HZ(fps[j]), r)) k++;
          if (k != vp_refreshes(HZ(fps[j]), r, 1)) { same = 0; printf("     %d Hz, %d fps: the wait %d, the gate %d\n", hz[i], fps[j], (int)k, (int)vp_refreshes(HZ(fps[j]), r, 1)); } }
      check(same, "the wait and the gate come to the same refresh at 48 .. 165 Hz"); }
    printf("%d of %d passed\n", all - bad, all); return bad != 0;
}
