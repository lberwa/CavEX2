#!/bin/sh
# Builds mbedTLS 4.0.0 (the same version as the Wii build) for the ARM9 of
# the Nintendo DS(i). Result: ds_network/install/{include,lib}, which
# Makefile.ds uses. Run again after changing include/mbedtls_ds_user_config.h.
set -e

if [ -z "$DEVKITPRO" ]; then
	echo "DEVKITPRO is not set" >&2
	exit 1
fi

HERE=$(cd "$(dirname "$0")" && pwd)
SRC="$HERE/mbedtls"
BUILD="$HERE/build"
INSTALL="$HERE/install"
CONFIG="$HERE/include/mbedtls_ds_user_config.h"

cmake -S "$SRC" -B "$BUILD" \
	-DCMAKE_TOOLCHAIN_FILE="$DEVKITPRO/cmake/NDS.cmake" \
	-DCMAKE_BUILD_TYPE=MinSizeRel \
	-DCMAKE_C_FLAGS="-mthumb" \
	-DCMAKE_INSTALL_PREFIX="$INSTALL" \
	-DMBEDTLS_USER_CONFIG_FILE="$CONFIG" \
	-DTF_PSA_CRYPTO_USER_CONFIG_FILE="$CONFIG" \
	-DENABLE_PROGRAMS=OFF \
	-DENABLE_TESTING=OFF \
	-DMBEDTLS_FATAL_WARNINGS=OFF \
	-DTF_PSA_CRYPTO_FATAL_WARNINGS=OFF \
	-DUSE_SHARED_MBEDTLS_LIBRARY=OFF \
	-DUSE_STATIC_MBEDTLS_LIBRARY=ON
cmake --build "$BUILD" -j"$(nproc)"
cmake --install "$BUILD"
