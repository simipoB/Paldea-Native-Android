// The recording table with threads (t_rec_table.sh cuts the real cb_list / cb_set out of gr/gr_rec.c): recording threads look their command buffers up, once a record, while others begin
//   new ones and one is given another list between its recordings (the hold). Each must find its own list, always, and a command buffer nobody began finds none
#include <pthread.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#define LOG(...) (atomic_fetch_add(&logged, 1), getenv("SAY") ? (printf("  " __VA_ARGS__), puts("")) : 0)
enum { GR_LIST_MAGIC = 0x4c475247, CHUNK = 64 };
typedef struct { uint32_t magic; int recording; uint8_t *first; uint32_t n; } gr_list;
static _Atomic int logged; static uint8_t *chunk_new(void) { return calloc(1, CHUNK); }
#include "table.inc"
static int bad; static void ck(int c, const char *s) { printf("%s %s\n", c ? "ok  " : "FAIL", s); bad += !c; }
enum { TH = 4, OWN = 700 }; static uint8_t arena[TH + 2][OWN * 2][16] __attribute__((aligned(16))); static _Atomic int go, wrong; static int rounds = 3000; static double ns[TH];
static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1e9 + t.tv_nsec; }
static void *recorder(void *p) {   // a render thread: begins its command buffers, then records into each many times (a lookup a record)
    int me = (int)(intptr_t)p; gr_list *mine[OWN]; for (int i = 0; i < OWN; i++) { mine[i] = cb_list(arena[me][i], 1); if (!mine[i] || mine[i]->magic != GR_LIST_MAGIC) wrong++; else mine[i]->recording = me + 1; }
    atomic_fetch_add(&go, 1); while (atomic_load(&go) < TH) ;
    double t0 = now(); for (int r = 0; r < rounds; r++) { const void *cb = arena[me][r % OWN]; for (int k = 0; k < 200; k++) { gr_list *l = cb_list(cb, 0); if (l != mine[r % OWN] || l->recording != me + 1) wrong++; else l->n++; } }
    ns[me] = (now() - t0) / rounds / 200; return NULL; }
static _Atomic int stop; static void *beginner(void *p) { (void)p; int i = 0;   // others: new command buffers all the time, and ones nobody began
    while (!atomic_load(&stop)) { if (i < OWN * 2) { gr_list *l = cb_list(arena[TH][i], 1); if (!l || cb_list(arena[TH][i], 0) != l) wrong++; i++; } if (cb_list(arena[TH + 1][i % OWN], 0)) wrong++; if (i >= OWN * 2) { struct timespec s = { 0, 20000 }; nanosleep(&s, NULL); } } return NULL; }
static uint8_t handed[16] __attribute__((aligned(16))); static gr_list other[2]; static pthread_mutex_t hand = PTHREAD_MUTEX_INITIALIZER; static int which;
static void *holder(void *p) { (void)p; while (!atomic_load(&stop)) { pthread_mutex_lock(&hand); which ^= 1; cb_set(handed, &other[which]); if (cb_list(handed, 0) != &other[which]) wrong++; pthread_mutex_unlock(&hand); struct timespec s = { 0, 5000 }; nanosleep(&s, NULL); } return NULL; }
int main(void) {
    if (getenv("QUICK")) rounds = 150; pthread_t t[TH], b, h[2]; cb_list(handed, 1); cb_set(handed, &other[0]);
    pthread_create(&b, NULL, beginner, NULL); for (int i = 0; i < 2; i++) pthread_create(&h[i], NULL, holder, NULL); for (intptr_t i = 0; i < TH; i++) pthread_create(&t[i], NULL, recorder, (void *)i);
    for (int i = 0; i < TH; i++) pthread_join(t[i], NULL); stop = 1; pthread_join(b, NULL); for (int i = 0; i < 2; i++) pthread_join(h[i], NULL);
    double a = 0; for (int i = 0; i < TH; i++) a += ns[i] / TH; const char *e = getenv("DM_GR_REC_LOCK"); printf("     %s: %.1f ns a lookup with %d recording threads\n", e && *e == '1' ? "with the lock" : "as it is", a, TH);
    ck(!wrong, "each command buffer finds its own list, one nobody began finds none");
    int full = logged; if (!getenv("QUICK")) for (long i = 0; i < (1 << 15) + 10; i++) cb_list((void *)(uintptr_t)(0x70000000 + i * 16), 1); if (!getenv("QUICK")) ck(!cb_list((void *)(uintptr_t)0x60000000, 1) && logged > full, "a full table: the rest record as before, said once");
    printf("t_rec_table: %s\n", bad ? "WRONG" : "all right"); return bad != 0;
}
