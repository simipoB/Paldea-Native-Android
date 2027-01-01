#!/bin/bash
# The real presenter and vsync reader on a made-up phone (t_present_sim.c).   bash t_present_sim.sh      (API=<nr_api.c> VSYNC=<nr_vsync.c>: other versions of them; SAY=1: their log lines)
set -e; cd "$(dirname "$0")"; O=$(mktemp -d); trap 'rm -rf "$O"' EXIT; NR=$PWD/../native
NDK=${NDK:-$(ls -d "$HOME"/*/android-ndk-r* "$HOME"/android-ndk/android-ndk-r* 2>/dev/null | sort | tail -1)}; V=${VULKAN_INC:-$NDK/toolchains/llvm/prebuilt/linux-x86_64/sysroot/usr/include}
mkdir -p $O/inc/android $O/gen; for d in vulkan vk_video; do ln -s "$V/$d" $O/inc/$d; done
echo 'typedef struct ANativeWindow ANativeWindow; int32_t ANativeWindow_getWidth(ANativeWindow *w); int32_t ANativeWindow_getHeight(ANativeWindow *w);' > $O/inc/android/native_window.h
python3 ../../games/game.py header "${GAME:-01008F6008C5E000}" $O/gen/game_profile.h > /dev/null
F="-O1 -g -Wall -Wno-unused-function -Wno-unused-variable -Wno-unused-but-set-variable -Wno-misleading-indentation -Wno-format -no-pie -include ../../pc/compat/pc_compat.h -I../../pc/compat -I$O/inc -I$NR -I../nvn -I../nvn/include -I../tex -I$O/gen"
${CC:-cc} $F -include errno.h -D__ANDROID__ -Ddlopen=sim_dlopen -Ddlsym=sim_dlsym -c -o $O/vsync.o "${VSYNC:-$NR/nr_vsync.c}"
${CC:-cc} $F $DEFS -DAPI_FILE="\"${API:-$NR/nr_api.c}\"" -Wl,--unresolved-symbols=ignore-all -o $O/t t_present_sim.c $O/vsync.o -lpthread -lm
$O/t
