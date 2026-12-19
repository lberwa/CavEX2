#!/bin/sh
# Builds the ARM7 core of the DS build: devkitPro's default-arm7 (features
# of ds7_maine: SD, Wi-Fi, sound, Maxmod) with our arm7_main.c, which starts
# the sound server below the Wi-Fi threads. With the stock priority, sound
# on the DSi breaks the Wi-Fi driver until the console is restarted.
# Only arm7_main.c is in git; the rest of default-arm7 is fetched here.
# Result: ds_network/install/bin/ds7_maine.elf (Makefile.ds packs it).
set -e

if [ -z "$DEVKITPRO" ]; then
	echo "DEVKITPRO is not set" >&2
	exit 1
fi

HERE=$(cd "$(dirname "$0")" && pwd)

if [ ! -f "$HERE/default-arm7/CMakeLists.txt" ]; then
	mkdir -p "$HERE/default-arm7"
	# --skip-old-files keeps our arm7_main.c
	curl -sSL https://github.com/devkitPro/default-arm7/archive/90736cff9026e8f45b87c1b2edd59e197a09828a.tar.gz \
		| tar xz --strip-components=1 --skip-old-files -C "$HERE/default-arm7"
fi

cmake -S "$HERE/default-arm7" -B "$HERE/build-arm7-game" \
	-DCMAKE_TOOLCHAIN_FILE="$DEVKITPRO/cmake/NDS.cmake" \
	-DCMAKE_SYSTEM_PROCESSOR=armv4t -DCMAKE_BUILD_TYPE=MinSizeRel \
	-DENABLE_BLKDEV=ON -DENABLE_WLMGR=ON -DENABLE_SOUND=ON -DENABLE_MAXMOD=ON
cmake --build "$HERE/build-arm7-game" -j"$(nproc)"
mkdir -p "$HERE/install/bin"
cp "$HERE/build-arm7-game/default_arm7.elf" "$HERE/install/bin/ds7_maine.elf"
