#!/usr/bin/env bash
# Usage: third-party-source.sh --work-dir <runtime-bundle work dir> --out <file.tar.gz>
#
# Packs the corresponding source of the runtime bundle a release ships, from
# the work directory its build scripts used (distribution/runtime-bundle):
#   * the FFmpeg, dav1d and sherpa-onnx source archives, as downloaded and
#     hash-checked against distribution/runtime-bundle/versions.env;
#   * the source trees of the build dependencies sherpa-onnx fetched and
#     compiled into its library (sherpa-onnx/build/_deps/*-src).
#   * the scripts, configure flags and pins that build them
#     (distribution/runtime-bundle, and the ONNX Runtime pin they read).
# FFmpeg's LGPL requires its source to be offered with the binaries; the
# others are included so every compiled-in component can be rebuilt. ONNX
# Runtime ships as Microsoft's unmodified prebuilt package (MIT) and is not
# repacked here.
set -euo pipefail

usage() { echo "usage: $0 --work-dir <dir> --out <file.tar.gz>" >&2; exit 2; }
fail() { echo "third-party-source: $*" >&2; exit 1; }

work="" out=""
while [ $# -gt 0 ]; do
  case "$1" in
    --work-dir) work="${2:-}"; shift 2 ;;
    --out) out="${2:-}"; shift 2 ;;
    *) usage ;;
  esac
done
[ -n "$work" ] && [ -n "$out" ] || usage

repo_root="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
# shellcheck source=../../distribution/runtime-bundle/versions.env
source "$repo_root/distribution/runtime-bundle/versions.env"

name="$(basename "$out" .tar.gz)"
stage="$(mktemp -d)"
trap 'rm -rf "$stage"' EXIT
mkdir -p "$stage/$name/archives" "$stage/$name/sherpa-onnx-build-dependencies"

check_and_copy() {
  local file="$1" expected="$2"
  [ -f "$work/downloads/$file" ] || fail "missing $work/downloads/$file"
  [ "$(shasum -a 256 "$work/downloads/$file" | awk '{print $1}')" = "$expected" ] \
    || fail "$file does not match its pinned SHA-256"
  cp "$work/downloads/$file" "$stage/$name/archives/"
}
check_and_copy "ffmpeg-$FFMPEG_VERSION.tar.xz" "$FFMPEG_SHA256"
check_and_copy "dav1d-$DAV1D_VERSION.tar.bz2" "$DAV1D_SHA256"
check_and_copy "sherpa-onnx-$SHERPA_ONNX_VERSION.tar.gz" "$SHERPA_ONNX_SHA256"

deps=0
while IFS= read -r dep_src; do
  dep="$(basename "$dep_src" -src)"
  # The fetched tree without version-control metadata.
  mkdir -p "$stage/$name/sherpa-onnx-build-dependencies/$dep"
  rsync -a --exclude .git "$dep_src/" "$stage/$name/sherpa-onnx-build-dependencies/$dep/"
  deps=$((deps + 1))
done < <(find "$work/sherpa-onnx/build/_deps" -mindepth 1 -maxdepth 1 -type d -name '*-src' | LC_ALL=C sort)
[ "$deps" -gt 0 ] || fail "no sherpa-onnx build dependencies in $work/sherpa-onnx/build/_deps"

mkdir -p "$stage/$name/build-scripts/distribution" "$stage/$name/build-scripts/cmake/vcpkg-ports/onnxruntime"
rsync -a --exclude work --exclude .DS_Store "$repo_root/distribution/runtime-bundle" "$stage/$name/build-scripts/distribution/"
cp "$repo_root/cmake/vcpkg-ports/onnxruntime/package.env" "$stage/$name/build-scripts/cmake/vcpkg-ports/onnxruntime/"

cat > "$stage/$name/README.txt" <<EOF
Corresponding source of the third-party components in the SVP runtime bundle
(libexec/svp/runtime) of the matching SVP release.

archives/                         FFmpeg $FFMPEG_VERSION, dav1d $DAV1D_VERSION and sherpa-onnx $SHERPA_ONNX_VERSION,
                                  as published upstream (URLs and SHA-256 in
                                  distribution/runtime-bundle/versions.env)
sherpa-onnx-build-dependencies/   the libraries sherpa-onnx's build fetched and
                                  compiled into libsherpa-onnx-c-api.dylib
build-scripts/                    the scripts, configure flags and pins that
                                  build them, as in the SVP source at the
                                  release tag (distribution/runtime-bundle/README.md)
EOF

mkdir -p "$(dirname "$out")"
COPYFILE_DISABLE=1 /usr/bin/tar --no-mac-metadata --no-xattrs -czf "$out" -C "$stage" "$name"
