// The native renderer keeps few of these counters (no nr_args_stats, nr_use_stats, nr_bw; nr_stats since 12-31): the wrappers must answer 0, not leave the caller's variables as they were. Until 12-25
//   nvn_frame.c's loading detector took whatever its stack held for a number of draws (a player's log: "at most 18446744073709365287 draws").
//   Run by t_rsel_stats.sh, which cuts the four wrappers out of the real files
#include <stdint.h>
#include <stdio.h>
#include "rsel_cut.h"
int main(void) {
    uint64_t v[9]; for (int i = 0; i < 9; i++) v[i] = 0xdeadbeefdeadbeefull;
    mtl_stats(&v[0], &v[1]); mtl_args_stats(&v[2], &v[3]); mtl_use_stats(&v[4], &v[5]); mtl_bw(&v[6], &v[7], &v[8]);
    for (int i = 0; i < 9; i++) if (v[i]) { printf("t_rsel_stats: value %d left as it was\n", i); return 1; }
    puts("t_rsel_stats: ok"); return 0;
}
