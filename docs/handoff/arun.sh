#!/bin/bash
# arun.sh <tag> <env lines...>: the user's Arceus env (backup) + these lines, start, load the save, screenshot to arc/<tag>.png
A="${ADB:-adb}"; F=/sdcard/Android/data/com.nxnative.arceus/files
SC=${SC:-$HOME/arceus-shots}
tag=$1; shift
$A shell "am force-stop com.nxnative.arceus; cp /data/local/tmp/arceus_env_backup.txt $F/env.txt"
for e in "$@"; do $A shell "echo $e >> $F/env.txt"; done
$A shell "monkey -p com.nxnative.arceus -c android.intent.category.LAUNCHER 1" >/dev/null 2>&1
sleep 55; for i in 1 2 3; do $A shell input tap 2710 767; sleep 4; done; sleep 28
$A exec-out screencap -p > $SC/arc/$tag.png
python -c "
import cv2; i=cv2.imread(r'$(cygpath -m $SC)/arc/$tag.png'); c=i[760:860,1500:2400]
import numpy as np; b,g,r=[float(x) for x in c.reshape(-1,3).mean(0)]; print('$tag ground under tents rgb %.0f %.0f %.0f  (purple if g well below r,b)'%(r,g,b))"
