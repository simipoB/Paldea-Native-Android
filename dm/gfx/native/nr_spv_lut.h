// Scarlet / Violet: the sun (a black disc in the middle of it: Paldea #48, the opening film). The final picture looks its colours up in a 32 x 32 x 32 table whose layers sit one
//   further on than the colour asked for (layer 0 is for a blue under 0: black), so a blue over 43.4 asks for a place past the middle of the last layer. The table is
//   read as if it repeats: from there on it is mixed with layer 0, and from 58.9 up it is layer 0 alone, black. Recorded on an Adreno 840 12-29: blue 49 came out 0.800
//   (0.797 worked out), 51 0.716, 59 and up black.
//   So the third coordinate of that read ends at the middle of the last layer (63/64) in the 16 versions of the final picture. Everything up to there comes out as before, bit for
//   bit, and a NaN stays one. DM_PAL_SUN=0: the game's shaders. Test: dm/gfx/tests/t_spv_lut.sh
#ifndef NR_SPV_LUT_H
#define NR_SPV_LUT_H
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
static int spv_lut_final(const char *hex) {
    static const char fin[] = "3b7636a1ac912d3d 430995fdfd11ebe4 ebb913f3a0bdcd8f 22c07ef8f4aef24e da643a47f19756c0 94cb926756b44f7f fd5696bbf61c1f28 5dc4f02f3500ab8d a5c1d132d651a43e 43ba12e11eb91cdb "
                "521813e014e982f2 53ee738eb44319cb 32bc41eb80f17285 ca1a2421743e3559 8a078668fa6c5a91 4565ce9c2e2b1044";
    return hex && strlen(hex) == 16 && strstr(fin, hex) != NULL;
}
// The copy with the limit, NULL if the module is not as expected (exactly one x + 1/32)
static uint32_t *spv_lut_end(const uint32_t *w, size_t nw, size_t *out) {
    if (nw < 6 || w[0] != 0x07230203) return NULL;
    const float step = 0.03125f, last = 0.984375f; uint32_t sb, tf = 0, tb = 0, c32 = 0, id = w[3]; size_t fn = 0, at = 0, i, k; int n = 0; memcpy(&sb, &step, 4);
    #define EACH(from) for (i = (from); i < nw && w[i] >> 16 && i + (w[i] >> 16) <= nw; i += w[i] >> 16)
    #define OP (w[i] & 0xffff)
    #define LEN (w[i] >> 16)
    EACH(5) {
        if (OP == 22 && LEN >= 3 && w[i + 2] == 32) tf = w[i + 1];
        else if (OP == 20) tb = w[i + 1];
        else if (OP == 43 && LEN == 4 && tf && w[i + 1] == tf && w[i + 3] == sb) c32 = w[i + 2];
        else if (OP == 54 && !fn) fn = i;
        else if (OP == 129 && LEN == 5 && c32 && (w[i + 3] == c32 || w[i + 4] == c32)) { at = i; n++; } }
    if (i != nw || !fn || n != 1) return NULL;
    uint32_t *o = malloc((nw + 32) * 4); if (!o) return NULL;
    memcpy(o, w, fn * 4); k = fn;
    if (!tb) { tb = id++; o[k++] = 2u << 16 | 20; o[k++] = tb; }
    uint32_t cap = id++, sum = id++, over = id++; o[k++] = 4u << 16 | 43; o[k++] = tf; o[k++] = cap; memcpy(o + k++, &last, 4);
    memcpy(o + k, w + fn, (at - fn) * 4); k += at - fn;
    memcpy(o + k, w + at, 20); o[k + 2] = sum; k += 5;
    o[k++] = 5u << 16 | 186; o[k++] = tb; o[k++] = over; o[k++] = sum; o[k++] = cap;                                  // over = sum > last
    o[k++] = 6u << 16 | 169; o[k++] = tf; o[k++] = w[at + 2]; o[k++] = over; o[k++] = cap; o[k++] = sum;              // over ? last : sum
    memcpy(o + k, w + at + 5, (nw - at - 5) * 4); k += nw - at - 5;
    #undef EACH
    #undef OP
    #undef LEN
    o[3] = id; *out = k; return o;
}
#endif
