#!/bin/sh
# Build portal64ds.nds. BLOCKSDS must point at a built BlocksDS SDK.
set -e
: "${BLOCKSDS:=/opt/blocksds/core}"; : "${PREFIX:=arm-none-eabi-}"
export BLOCKSDS
L=$BLOCKSDS/libs/libnds
# NEED_STUBS=1 is only for a partial SDK built with a distro GCC (no filesystem code).
S9=; S7=
if [ "$NEED_STUBS" = 1 ]; then S9="arm9/stubs.c -Wl,-u,__sync_synchronize_none"; S7="arm7/stubs.c -Wl,-u,__sync_synchronize_none"; fi
CF="-mthumb-interwork -O2 -ffunction-sections -fdata-sections -ffast-math -I$L/include -std=gnu2x -Wall -Wno-unused-function"
${PREFIX}gcc -specs=$BLOCKSDS/sys/crts/ds_arm9.specs $CF -marm -march=armv5te -mtune=arm946e-s arm9/main.c arm9/levels_data.c $S9 -L$L/lib -lnds9 -lm -o build/arm9.elf
${PREFIX}gcc -specs=$BLOCKSDS/sys/crts/ds_arm7.specs $CF -mthumb -mcpu=arm7tdmi arm7/main.c $S7 -L$L/lib -lnds7 -o build/arm7.elf
$BLOCKSDS/tools/ndstool/ndstool -c portal64ds.nds -9 build/arm9.elf -7 build/arm7.elf -b $BLOCKSDS/sys/icon.bmp "Portal64 DS;Test chambers;DS / DS Lite / DSi"
ls -l portal64ds.nds
