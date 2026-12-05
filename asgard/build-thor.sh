#!/bin/sh
# Build Peanuts Native's host for Asgard OS on the AYN Thor (Linux aarch64, glibc) in Asgard's pinned build container, with the Asgard tree at /work
# (its clang, sysroot, SDL3, FFmpeg, Vulkan loader) and this repository at /port. GAME: the title the host is built for (its profile in dm/games).
#   ASGARD=~/projects/asgardos/asgardos GAME=0100F2C0115B6000 asgard/build-thor.sh     -> build-thor/<GAME>/peanuts-linux, libnxhost.so
# jni.h: the JNI glue is compiled with the Android sources (never called here).
set -e
HERE="$(cd "$(dirname "$0")/.." && pwd)"
ASGARD="$(cd "${ASGARD:-$HERE/../asgardos}" && pwd)"
GAME=${GAME:-0100F2C0115B6000}
IMAGE=$(sed -n 's/^docker-%: DOCKER_IMAGE := "\(.*\)"/\1/p' "$ASGARD/Makefile")
B=build-thor/$GAME
mkdir -p "$HERE/$B/jni"
# jni.h: AOSP's (libnativehelper include_jni, Apache-2.0, self-contained), fetched once
[ -f "$HERE/$B/jni/jni.h" ] || curl -sfL "https://android.googlesource.com/platform/libnativehelper/+/refs/heads/main/include_jni/jni.h?format=TEXT" | base64 -d > "$HERE/$B/jni/jni.h"
[ -s "$HERE/$B/jni/jni.h" ] || { echo "build-thor: no jni.h" >&2; rm -f "$HERE/$B/jni/jni.h"; exit 1; }
exec docker run --rm -u "$(id -u):$(id -g)" -e HOME=/tmp -v "$ASGARD:/work" -v "$HERE:/port" -w /port "$IMAGE" sh -c '
set -e
T=/work/build/AsgardOS-SM8550.aarch64/toolchain
export PATH=$T/bin:$PATH
[ -f '"$B"'/build.ninja ] || cmake -S asgard -B '"$B"' -G Ninja -DCMAKE_TOOLCHAIN_FILE=/port/asgard/toolchain.cmake -DGAME='"$GAME"' \
  -DPython3_EXECUTABLE=$T/bin/python3 -DCMAKE_BUILD_TYPE=RelWithDebInfo
ninja -C '"$B"' '"$*"'
'
