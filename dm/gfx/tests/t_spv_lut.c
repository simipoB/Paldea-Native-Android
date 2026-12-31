// nr_spv_lut.h on one module: t_spv_lut <in.spv> <key> <out.spv>
#include <stdio.h>
#include "../native/nr_spv_lut.h"
int main(int c, char **v) {
    if (c != 4) return 2;
    FILE *f = fopen(v[1], "rb"); if (!f) return 2; fseek(f, 0, SEEK_END); size_t n = (size_t)ftell(f); rewind(f); uint32_t *w = malloc(n); if (fread(w, 1, n, f) != n) return 2; fclose(f);
    size_t nw = 0; int k = spv_lut_final(v[2]); uint32_t *o = k ? spv_lut_end(w, n / 4, &nw) : NULL; free(w);
    if (!o) { printf("%s: nothing\n", v[2]); return k; }
    f = fopen(v[3], "wb"); if (!f || fwrite(o, 4, nw, f) != nw) return 2; fclose(f); free(o); printf("%s: limited\n", v[2]); return 0;
}
