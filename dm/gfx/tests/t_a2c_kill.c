// nr_spv_alpha.h as nr_shader.c a2c_kill uses it: t_a2c_kill <in.spv> <out.spv>
#include <stdio.h>
#include "../native/nr_spv_alpha.h"
int main(int c, char **v) {
    if (c != 3) return 2;
    FILE *f = fopen(v[1], "rb"); if (!f) return 2; fseek(f, 0, SEEK_END); size_t n = (size_t)ftell(f); rewind(f); uint32_t *w = malloc(n); if (fread(w, 1, n, f) != n) return 2; fclose(f);
    size_t nw = 0; uint32_t *o = spv_alpha_test(w, n / 4, 7, &nw); free(w); if (!o) { puts("not made"); return 1; }
    f = fopen(v[2], "wb"); if (!f || fwrite(o, 4, nw, f) != nw) return 2; fclose(f); free(o); return 0;
}
