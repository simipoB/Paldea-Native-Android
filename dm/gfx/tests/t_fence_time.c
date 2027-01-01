// The GPU's time from fences where a frame is sent in several parts (native/nr_fence_time.h), with made-up times: a queue that runs one part after the other, never before
//   it was handed over; the sum of the parts' work is what has to come out.   gcc -O2 -Wall t_fence_time.c -o t && ./t
//   Beside it the rule until 12-31 (a fence for the last part alone) and the simplest cure (the first part's hand-over to the last part's end), which each fail one of the cases
#include "../native/nr_fence_time.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static int fails;
#define CHECK(c, ...) do { int ok_ = (c); printf("%s: ", ok_ ? "ok" : "FAIL"); printf(__VA_ARGS__); puts(""); fails += !ok_; } while (0)
#define MS(x) ((uint64_t)((x) * 1e6 + 1e9))
enum { MAXP = 64 };
typedef struct { int n; double at[MAXP], work[MAXP]; } frame_t;   // the parts of a frame: when the CPU handed each over, what the GPU does for it (ms)
typedef struct { double now, old, first; } got;                   // the three rules' answers for a frame
typedef struct { double end, saw, old_end, first_end; ft_open o; ft_sum s; uint32_t sub; } queue;   // the queue's true clock, when the thread last looked, and each rule's own
// late: how long after a part's end the waiting thread gets to see it (it sees them in their order); nofence: bits of parts that found no free fence; bad: bits of parts whose fence failed
static got run(queue *q, const frame_t *f, const double *late, uint64_t nofence, uint64_t bad) {
    got g = { -1, -1, -1 }; q->sub++; double sum = 0;
    for (int i = 0; i < f->n; i++) { int last = i == f->n - 1; double b = q->end > f->at[i] ? q->end : f->at[i], e = b + f->work[i], seen = fmax(q->saw, e + (late ? late[i] : 0)); q->end = e;
        if (last) { double from = q->old_end > f->at[i] ? q->old_end : f->at[i]; g.old = seen - from; from = q->first_end > f->at[0] ? q->first_end : f->at[0]; g.first = seen - from; q->old_end = q->first_end = seen; }
        if (nofence >> i & 1) { if (!last) ft_unseen(&q->o, q->sub, MS(f->at[i])); continue; }
        q->saw = seen;
        ft_part p = ft_handed(&q->o, q->sub, 0, MS(f->at[i]), last); double w; sum += ft_end(&q->s, &p, MS(seen), !(bad >> i & 1), &w); if (last) g.now = w; }
    if (g.now > 0 && fabs(g.now - sum) > 1e-3) CHECK(0, "the parts' own times add up to the whole (%.3f, %.3f)", sum, g.now);
    return g;
}
static double work(const frame_t *f) { double w = 0; for (int i = 0; i < f->n; i++) w += f->work[i]; return w; }
static frame_t even(double start, double step, double each, int n) { frame_t f = { .n = n }; for (int i = 0; i < n; i++) { f.at[i] = start + step * i; f.work[i] = each; } return f; }
static double rnd(double a, double b) { return a + (b - a) * (rand() / (double)RAND_MAX); }
int main(void) {
    {   // as every frame was before: one part. All rules agree with the truth, to the digit
        queue q = { 0 }; double w = 0; for (int i = 0; i < 60; i++) { frame_t f = even(i * 33.3, 0, 20 + i % 7, 1); got g = run(&q, &f, NULL, 0, 0); w = fmax(w, fmax(fabs(g.now - work(&f)), fabs(g.now - g.old))); }
        CHECK(w < 1e-3, "one part a frame: the work, and the same as before (%.6f ms apart at most)", w); }
    {   // the GPU is the slow one: five parts handed over while it still works on the first
        queue q = { 0 }; got g; double t = 0; frame_t f; for (int i = 0; i < 10; i++) { f = even(t + 2, 2, 6, 5); g = run(&q, &f, NULL, 0, 0); t = q.end; }
        CHECK(fabs(g.now - 30) < 1e-3, "five parts of 6 ms, the GPU never waits: %.2f ms of 30", g.now); CHECK(g.old < 23, "  (the last part's fence alone: %.2f)", g.old); }
    {   // the CPU is the slow one: the GPU waits for every part
        queue q = { 0 }; got g; for (int i = 0; i < 10; i++) { frame_t f = even(i * 33.3 + 5, 5, 2, 5); g = run(&q, &f, NULL, 0, 0); }
        CHECK(fabs(g.now - 10) < 1e-3, "five parts of 2 ms, 5 ms apart: %.2f ms of 10, the waiting left out", g.now); CHECK(g.old < 2.01, "  (the last part's fence alone: %.2f)", g.old);
        CHECK(g.first > 21, "  (first hand-over to last end: %.2f, the CPU's time)", g.first); }
    {   // no fence free for some parts: their work is counted by the next part that has one
        queue q = { 0 }; frame_t f = even(100, 1, 6, 5); got g = run(&q, &f, NULL, 0x0e, 0); CHECK(fabs(g.now - 30) < 1e-3, "three of five parts without a fence, the GPU busy: %.2f of 30", g.now);
        f = even(200, 8, 2, 5); g = run(&q, &f, NULL, 0x0e, 0); CHECK(g.now >= 10 && g.now < 32.1, "the same with gaps: %.2f, not under the 10 it worked", g.now);
        f = even(300, 1, 6, 5); g = run(&q, &f, NULL, 0x10, 0); CHECK(g.now < 0, "the last part without one: not measured");
        f = even(400, 1, 6, 5); g = run(&q, &f, NULL, 0, 0); CHECK(fabs(g.now - 30) < 1e-3, "and nothing of it in the next frame: %.2f of 30", g.now); }
    {   // a fence that failed (the wait ran out): that submission has no number, the next has its own
        queue q = { 0 }; frame_t f = even(100, 1, 6, 5); got g = run(&q, &f, NULL, 0, 2); CHECK(g.now < 0, "a part's fence failed: not measured"); f = even(200, 1, 6, 5); g = run(&q, &f, NULL, 0, 0); CHECK(fabs(g.now - 30) < 1e-3, "the next one: %.2f of 30", g.now); }
    {   // a frame that was never finished (the driver refused its last part): its parts are not the next one's
        queue q = { 0 }; frame_t f = even(100, 1, 6, 5); q.sub++; for (int i = 0; i < 3; i++) { double w; ft_part p = ft_handed(&q.o, q.sub, 0, MS(f.at[i]), 0); q.end = 106 + 6 * i; ft_end(&q.s, &p, MS(q.end), 1, &w); }
        f = even(200, 1, 6, 5); got g = run(&q, &f, NULL, 0, 0); CHECK(fabs(g.now - 30) < 1e-3, "a frame given up halfway: the next one %.2f of 30", g.now); }
    {   // anything: 1 to 40 parts, gaps or none, the thread seeing each end up to 1 ms late. The number may be off by that lateness, never by a part's work
        srand(7); queue q = { 0 }; double t = 0, up = 0, down = 0, olds = 0, truth = 0;
        for (int i = 0; i < 20000; i++) { frame_t f = { .n = 1 + rand() % 40 }; double late[MAXP]; for (int k = 0; k < f.n; k++) { t += rnd(0, 1) < 0.5 ? rnd(0, 0.3) : rnd(0, 2); f.at[k] = t; f.work[k] = rnd(0.05, 1.5); late[k] = rnd(0, 1); }
            got g = run(&q, &f, late, 0, 0); double w = work(&f); if (g.now < 0) g.now = 0;   // (all of it over before the frame ahead was seen to end: no number)
            up = fmax(up, (g.now - w) / f.n); down = fmax(down, w - g.now); olds += g.old; truth += w; if (rnd(0, 1) < 0.5) t = fmax(t, q.end); }
        CHECK(down < 1.001 && up < 1.001, "20000 frames of 1-40 parts, each end seen up to 1 ms late: at most %.2f ms under the work, at most %.2f ms a part over it", down, up); CHECK(olds < 0.7 * truth, "  (the last part's fence alone saw %.0f %% of the work)", 100 * olds / truth); }
    printf("%s\n", fails ? "SUMMARY: FAILED" : "SUMMARY: all right"); return fails != 0;
}
