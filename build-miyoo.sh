#!/bin/bash
# Cross-compile green for the Miyoo Mini (Plus) against the libraries OnionOS ships.
#
# Needs:
#   TOOLCHAIN   unpacked https://github.com/shauninman/miyoomini-toolchain-buildroot (v0.0.3)
#   ONION_LIBS  OnionOS' .tmp_update/lib directory (has libpoppler-glib and lib/parasyte/)
#   GLIBCONFIG  directory holding a 32-bit glibconfig.h (e.g. from libglib2.0-dev:i386)
#   plus the glib / poppler / cairo development headers of the build machine
#   (they are architecture independent apart from glibconfig.h)
set -eu
: "${TOOLCHAIN:?}" "${ONION_LIBS:?}" "${GLIBCONFIG:?}"
CC=$TOOLCHAIN/bin/arm-linux-gnueabihf-gcc
HERE=$(cd "$(dirname "$0")" && pwd)
OUT=${OUT:-$HERE/build-arm}
mkdir -p "$OUT/libs"
for f in "$ONION_LIBS"/*.so* "$ONION_LIBS"/parasyte/*.so*; do ln -sf "$f" "$OUT/libs/$(basename "$f")"; done

ARCH=(-mcpu=cortex-a7 -mfpu=neon-vfpv4 -mfloat-abi=hard)
INC=(-I"$GLIBCONFIG" -I/usr/include/glib-2.0 -I/usr/include/poppler -I/usr/include/cairo
     -I/usr/include/pixman-1 -I/usr/include/freetype2 -I/usr/include/libpng16
     -I"$TOOLCHAIN"/arm-linux-gnueabihf/libc/usr/include/SDL)
for f in main green sdl state; do
	"$CC" "${ARCH[@]}" -Os -Wall -c "$HERE/$f.c" "${INC[@]}" -D_GNU_SOURCE=1 -D_REENTRANT \
		'-DGREEN_SYSCONFIG_FILE="/usr/local/etc/green.conf"' '-DGREEN_USERCONFIG_FILE=".green.conf"' \
		-o "$OUT/$f.o"
done
"$CC" "${ARCH[@]}" -o "$OUT/green" "$OUT"/{main,green,sdl,state}.o \
	-L"$OUT/libs" -Wl,-rpath-link,"$OUT/libs" -Wl,--as-needed -Wl,--unresolved-symbols=ignore-in-shared-libs \
	-lpoppler-glib -l:libgobject-2.0.so.0 -l:libglib-2.0.so.0 -l:libcairo.so.2 -l:libSDL-1.2.so.0 -lpthread
"$TOOLCHAIN"/bin/arm-linux-gnueabihf-strip "$OUT/green"
echo "built $OUT/green"
