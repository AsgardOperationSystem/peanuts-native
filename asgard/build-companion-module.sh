#!/bin/sh
# Build a companion's native module (github.com/igawa6/eden-duo-companions, native/modules) for the Thor: linux-aarch64, the platform the
# host's companion runtime asks a package for (dm/peanuts/rt/mods/mod_module.cpp Platform(); peanuts_rt is built without __ANDROID__).
# Released packages ship android-arm64-v8a and linux-x86_64 only. Built in Asgard's pinned build container against Eden Duo's tree from the
# Asgard build (the same module ABI headers as dm/peanuts/rt/mods), with fmt and nlohmann_json from its CPM cache and zstd/lz4 from build/sources.
#   asgard/build-companion-module.sh <companions checkout at the release tag> <cmake target> <out dir>
#   e.g. asgard/build-companion-module.sh /tmp/edc dsmod-totk-purahpad /tmp/out   -> /tmp/out/<TITLE>.so (stripped)
# Then add it to the package: dualscreen/modules/linux-aarch64/<TITLE>.so, and module.libraries["linux-aarch64"] = {path, sha256} in its manifest.
set -e
SRC="$(cd "$1" && pwd)"; TARGET=$2; OUT=$(mkdir -p "$3" && cd "$3" && pwd)
HERE="$(cd "$(dirname "$0")/.." && pwd)"
ASGARD="$(cd "${ASGARD:-$HERE/../asgardos}" && pwd)"
IMAGE=$(sed -n 's/^docker-%: DOCKER_IMAGE := "\(.*\)"/\1/p' "$ASGARD/Makefile")
EDEN=$(cd "$ASGARD" && ls -d build/AsgardOS-SM8550.aarch64/build/eden-duo-sa-* | head -1)
[ -n "$EDEN" ] || { echo "no Eden Duo build in $ASGARD (build the image first)" >&2; exit 1; }
W=$(mktemp -d); trap 'rm -rf "$W"' EXIT
mkdir -p "$W/cpm/zstd" "$W/cpm/lz4"
cp -a "$ASGARD/$EDEN/.cache/cpm/fmt" "$ASGARD/$EDEN/.cache/cpm/nlohmann_json" "$ASGARD/$EDEN/.cache/cpm/boost" "$W/cpm/"
tar --zstd -xf "$ASGARD"/build/sources/zstd/zstd-*.tar.zst -C "$W/cpm/zstd"
tar -xzf "$ASGARD"/build/sources/lz4/lz4-*.tar.gz -C "$W/cpm/lz4"
# The port's toolchain file, but headers and libraries also found outside the sysroot (the CPM folders above)
sed 's/_MODE_INCLUDE ONLY/_MODE_INCLUDE BOTH/; s/_MODE_LIBRARY ONLY/_MODE_LIBRARY BOTH/' "$HERE/asgard/toolchain.cmake" > "$W/toolchain.cmake"
docker run --rm -u "$(id -u):$(id -g)" -e HOME=/tmp -v "$ASGARD:/work:ro" -v "$HERE:/port:ro" -v "$SRC:/src:ro" -v "$W:/pp" -v "$OUT:/out" -w /pp "$IMAGE" sh -c '
set -e
T=/work/build/AsgardOS-SM8550.aarch64/toolchain
export PATH=$T/bin:$PATH
cmake -S /src/native/modules -B out -G Ninja -DCMAKE_TOOLCHAIN_FILE=/pp/toolchain.cmake -DEDEN_SOURCE_ROOT=/work/'"$EDEN"' -DEDEN_CPM_CACHE=/pp/cpm \
  -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=OFF >/dev/null
ninja -C out '"$TARGET"'
for so in $(find out -name "*.so"); do $T/bin/llvm-strip -o /out/$(basename $so) $so; done
'
ls -l "$OUT"
