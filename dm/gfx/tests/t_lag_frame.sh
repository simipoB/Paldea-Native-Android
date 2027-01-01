#!/bin/bash
# t_lag_frame.c on nvn_frame.c's own sync waits and the frame job's own order of calls (gr_api_pal_gfx5.c palk_frame_job); run from dm/gfx/tests
set -u; o=$(mktemp -d); trap 'rm -r "$o"' EXIT; f=${1:-../nvn/nvn_frame.c}; g=${2:-../gr/gr_api_pal_gfx5.c}
awk '/^_Atomic uint64_t g_wait_sync_ns/{p=1} /^\/\/ \(hle_nvn.c lines 787-787/{p=0} p{print}' "$f" > $o/cut.inc
job=$(awk '/^palk_ret palk_frame_job/{p=1} p&&/^}/{exit} p{print}' "$g" | grep -oE 'nvn_lag_site\([01]\);|nvnSyncWait|PK_CALL\(0x(cd1a74|cd1c54|cd268c)\);|nvnWindowAcquireTexture|nvn_lag_finish\(\);|L_cd0f64: MON_A' |
    sed 's/nvn_lag_site(1);/on/; s/nvn_lag_site(0);/off/; s/nvnSyncWait/wait/; s/.*cd1a74.*/submit/; s/.*cd1c54.*/fence/; s/.*cd268c.*/present/; s/nvnWindowAcquireTexture/acquire/; s/nvn_lag_finish.*/finish/; s/L_cd0f64.*/release/' | tr '\n' ' ')
own="wait wait submit fence present acquire release"; plain=$(echo $job | tr ' ' '\n' | grep -v '^on$\|^off$\|^finish$' | tr '\n' ' ')
[ "$(echo $plain)" = "$own" ] || { echo "the frame job's calls read as: $job"; exit 1; }
grep -q '^void nvn_lag_finish' $o/cut.inc && old= || old=-DOLD
${CC:-gcc} -O1 -Wall -Wno-unused-function -Wno-misleading-indentation -Wno-maybe-uninitialized $old -I../nvn -I../nvn/include -DCUT="\"$o/cut.inc\"" t_lag_frame.c -o $o/t && $o/t "$job" "$own"
