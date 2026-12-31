// nr_spv_lanes.h on files: t_spv_lanes <in.spv> <out.spv>
#include <stdio.h>
#include "../native/nr_spv_lanes.h"
int main(int argc, char **argv) {
    static uint32_t b[1 << 20]; FILE *f = argc == 3 ? fopen(argv[1], "rb") : NULL; if (!f) return 2;
    size_t n = fread(b, 4, sizeof b / 4, f), m = 0; fclose(f); const char *why; uint32_t *c = malloc(n * 4 + 4); if (!c) return 2;
    memcpy(c, b, n * 4); uint32_t *o = spv_one_lane(c, n, &m, &why); free(c);   // (a copy of just its size: reads past the end show)
    if (!o) { printf("not made: %s\n", why); return 1; }
    f = fopen(argv[2], "wb"); if (!f || fwrite(o, 4, m, f) != m || fclose(f)) return 2;
    free(o); return 0;
}
