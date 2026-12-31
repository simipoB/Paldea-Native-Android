// Compute shaders that count in groups of threads, made to count thread by thread (trees and fences that flash or are missing: Scarlet / Violet, Paldea #21 / #34).
//   The game's culling step (gpu_instancing_culling, eb4efa2c0ba49f2e) writes the list of what is drawn. Its threads take places in the list together: a ballot says which of them
//   want one, the last of them adds their number to a counter, and each takes its rank in the ballot. The Switch runs 32 threads together, so the shader looks at the first 32 bits only.
//   An Adreno runs 64 or 128: the threads from 32 on are not counted and all take the same place, the "last one is done" that writes how many are drawn and clears the
//   counters is missed or comes too soon, and whole trees jump, vanish or stay for a frame, their shadows with them. With 32 or fewer together (the PC, Mali) nothing shows.
//   Here every thread is a group of its own: the ballot is its own bit, its number 0, no thread is before it, a shuffle gives its own value. That is what the shader's code means for any
//   group size, and exact: each takes one place, the counter's last one still knows it is the last. The order within a list is free on the Switch too (an atomic counter gives it).
//   Before and after each counter a memory barrier, as there the groups' own order did it. DM_NR_LANES=0: the game's. Test: dm/gfx/tests/t_spv_lanes.sh
#ifndef NR_SPV_LANES_H
#define NR_SPV_LANES_H
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
// 1 a compute shader with a ballot in it, 0 anything else
static int spv_lanes_is(const uint32_t *w, size_t nw) {
    if (nw < 6 || w[0] != 0x07230203) return 0;
    int cs = 0, bal = 0; size_t i;
    for (i = 5; i < nw && w[i] >> 16 && i + (w[i] >> 16) <= nw; i += w[i] >> 16) { uint32_t op = w[i] & 0xffff;
        if (op == 15) { cs = w[i + 1] == 5; if (!cs) return 0; } else if (op == 339) bal = 1; }
    return cs && bal;
}
// The rewritten copy; NULL and why if there is something in it this does not know
static uint32_t *spv_one_lane(const uint32_t *w, size_t nw, size_t *out, const char **why) {
    *why = "not a compute shader with a ballot"; if (!spv_lanes_is(w, nw)) return NULL;
    uint32_t bound = w[3], id = bound, tu = 0, tv = 0, one = 0, vote = 0, sync = 0, nul[4], nult[4], nnul = 0; size_t i, fn = 0, k; int grow = 0;
    uint8_t *f = calloc(bound, 1); uint32_t *o = NULL; *why = "no memory"; if (!f) goto end;   // f: 1 one of the group's built-ins or a part of it, 2 the constant true
    #define EACH(from) for (i = (from); i < nw && w[i] >> 16 && i + (w[i] >> 16) <= nw; i += w[i] >> 16)
    #define OP (w[i] & 0xffff)
    #define LEN (w[i] >> 16)
    EACH(5) {
        if (OP == 71 && LEN == 4 && w[i + 2] == 11) { uint32_t b = w[i + 3];
            if (b == 41 || b == 4418 || b == 4420) f[w[i + 1]] = 1;                       // the thread's number; who is after it, who before
            else if ((b >= 36 && b <= 40) || b == 4416 || b == 4417 || b == 4419) { *why = "another built-in of the group"; goto end; } }
        else if (OP == 21 && LEN == 4 && w[i + 2] == 32 && !w[i + 3]) tu = w[i + 1];
        else if (OP == 23 && tu && w[i + 2] == tu && w[i + 3] == 4) tv = w[i + 1];
        else if (OP == 41) f[w[i + 2]] = 2;
        else if (OP == 54 && !fn) fn = i;
        else if (OP == 65 && f[w[i + 3]] == 1) f[w[i + 2]] = 1;
        else if (OP == 339) { if (!tv || w[i + 1] != tv || f[w[i + 4]] != 2) { *why = "a ballot of its own kind"; goto end; } grow += 2; }
        else if (OP == 345 || OP == 61) grow += 1;
        else if (OP == 234) grow += 6;
        else if (OP == 224) { *why = "threads that wait for each other"; goto end; }
        else if ((OP >= 333 && OP <= 366) || (OP >= 4421 && OP <= 4432)) { *why = "another instruction of the group"; goto end; }
    }
    *why = "broken off"; if (i != nw || !fn) goto end;
    // (a null of each type the built-ins are read as)
    EACH(fn) if (OP == 61 && f[w[i + 3]] == 1) { uint32_t j = 0; while (j < nnul && nult[j] != w[i + 1]) j++; if (j == nnul) { if (nnul == 4) { *why = "too many types"; goto end; } nult[nnul] = w[i + 1]; nul[nnul++] = id++; } }
    *why = "no memory"; o = malloc((nw + (size_t)grow + 64) * 4); if (!o) goto end;
    memcpy(o, w, fn * 4); k = fn; one = id++; vote = id++; sync = id++; uint32_t zero = id++;
    o[k++] = 4u << 16 | 43; o[k++] = tu; o[k++] = one; o[k++] = 1;
    o[k++] = 4u << 16 | 43; o[k++] = tu; o[k++] = zero; o[k++] = 0;
    o[k++] = 4u << 16 | 43; o[k++] = tu; o[k++] = vote; o[k++] = 2;                       // the scope: the threads of one dispatch group
    o[k++] = 4u << 16 | 43; o[k++] = tu; o[k++] = sync; o[k++] = 0x48;                    // acquire + release, buffers
    for (uint32_t j = 0; j < nnul; j++) { o[k++] = 3u << 16 | 46; o[k++] = nult[j]; o[k++] = nul[j]; }
    EACH(fn) {
        if (OP == 339) { o[k++] = 7u << 16 | 80; o[k++] = w[i + 1]; o[k++] = w[i + 2]; o[k++] = one; o[k++] = zero; o[k++] = zero; o[k++] = zero; }
        else if (OP == 345) { o[k++] = 4u << 16 | 83; o[k++] = w[i + 1]; o[k++] = w[i + 2]; o[k++] = w[i + 4]; }
        else if (OP == 61 && f[w[i + 3]] == 1) { uint32_t j = 0; while (nult[j] != w[i + 1]) j++; o[k++] = 4u << 16 | 83; o[k++] = w[i + 1]; o[k++] = w[i + 2]; o[k++] = nul[j]; }
        else if (OP == 234) { for (int s = 0; s < 2; s++) { o[k++] = 3u << 16 | 225; o[k++] = vote; o[k++] = sync; if (!s) { memcpy(o + k, w + i, LEN * 4); k += LEN; } } }
        else { memcpy(o + k, w + i, LEN * 4); k += LEN; }
    }
    #undef EACH
    #undef OP
    #undef LEN
    o[3] = id; *out = k; *why = NULL;
end: free(f); return o;
}
#endif
