#!/usr/bin/env bash
# Usage: third-party-notices.sh --version <v> --vcpkg-installed <dir> --triplet <t> [--runtime <dir>]
#
# Writes to stdout the THIRD_PARTY_NOTICES file a binary release ships
# (THIRD_PARTY_NOTICES.md, "Third-party attribution policy"), derived from the
# trees the release was built from, not from a hand-kept list:
#   * every vcpkg port installed for <t> under <dir> (vcpkg/info/*.list), each
#     with its share/<port>/copyright text;
#   * with --runtime, every component of that runtime bundle (components.json)
#     and every license file it ships (licenses/).
# Fails when a port has no copyright file, or a runtime component has no
# license file: such a component cannot be redistributed under its terms.
set -euo pipefail

usage() { echo "usage: $0 --version <v> --vcpkg-installed <dir> --triplet <t> [--runtime <dir>]" >&2; exit 2; }
fail() { echo "third-party-notices: $*" >&2; exit 1; }

version="" installed="" triplet="" runtime=""
while [ $# -gt 0 ]; do
  case "$1" in
    --version) version="${2:-}"; shift 2 ;;
    --vcpkg-installed) installed="${2:-}"; shift 2 ;;
    --triplet) triplet="${2:-}"; shift 2 ;;
    --runtime) runtime="${2:-}"; shift 2 ;;
    *) usage ;;
  esac
done
[ -n "$version" ] && [ -n "$installed" ] && [ -n "$triplet" ] || usage
[ -d "$installed/vcpkg/info" ] || fail "no vcpkg/info in $installed"

# port<TAB>version, from vcpkg's own install records,
# <port>_<version>_<triplet>.list (port names never hold an underscore).
ports="$(find "$installed/vcpkg/info" -maxdepth 1 -type f -name "*_$triplet.list" \
  | sed "s|.*/||; s|_$triplet\.list\$||" \
  | sed 's|_|	|' \
  | LC_ALL=C sort)"
[ -n "$ports" ] || fail "no vcpkg ports installed for $triplet in $installed"
while IFS=$'\t' read -r port _; do
  [ -s "$installed/$triplet/share/$port/copyright" ] || fail "vcpkg port $port has no share/$port/copyright"
done <<<"$ports"

runtime_entries=""
runtime_licenses=""
if [ -n "$runtime" ]; then
  [ -s "$runtime/components.json" ] || fail "no components.json in $runtime"
  # One row per shipped component, fields separated by US (0x1f, not
  # whitespace, so an empty field survives `read`): name, version, license,
  # how it ships, and the license-file prefix it must have. A component's linked libraries
  # (dav1d in FFmpeg, ONNX Runtime) and the libraries sherpa-onnx's build
  # fetched and compiled in are components too; the latter are pinned by the
  # parent's version.
  runtime_entries="$(jq -r '.components[] | . as $c |
      ([$c.component, $c.version, $c.license, "", $c.component]),
      ($c.linked_libraries // [] | .[] |
        [.name, .version, .license, "linked into \($c.component)", .name]),
      ($c.fetched_build_dependencies // [] | .[] |
        [., "as pinned by \($c.component) \($c.version)", "", "compiled into \($c.component)",
         "\($c.component)-dep-\(.)"])
      | join("\u001f")' "$runtime/components.json")"
  [ -n "$runtime_entries" ] || fail "components.json in $runtime declares no components"
  runtime_licenses="$(cd "$runtime" && find licenses -type f ! -name '.DS_Store' 2>/dev/null | LC_ALL=C sort)"
  # License files are named after their component (FFmpeg-*, dav1d-*,
  # onnxruntime-*, sherpa-onnx-dep-<name>-*): each component needs one.
  shipped="$(printf '%s\n' "$runtime_licenses" | sed 's|^licenses/||' | tr '[:upper:]' '[:lower:]')"
  while IFS=$'\x1f' read -r name _ _ _ prefix; do
    lower="$(printf '%s' "$prefix" | tr '[:upper:]' '[:lower:]')"
    printf '%s\n' "$shipped" | grep -qF -- "$lower-" || fail "runtime component $name ships no license file"
  done <<<"$runtime_entries"
fi

rule() { printf '%s\n' "================================================================================"; }

printf 'SVP tools %s: third-party notices\n\n' "$version"
printf 'This release contains the third-party components below. Each is listed\n'
printf 'with its version and is followed by its license and notice text. SVP\n'
printf 'itself is under the Apache License 2.0 (LICENSE, NOTICE, LICENSES.md).\n\n'
printf 'vcpkg ports installed for the release build (%s); the SVP tools link\nthe libraries among them:\n' "$triplet"
while IFS=$'\t' read -r port port_version; do
  printf '  - %s %s\n' "$port" "$port_version"
done <<<"$ports"
if [ -n "$runtime" ]; then
  printf '\nIn the runtime bundle (libexec/svp/runtime):\n'
  while IFS=$'\x1f' read -r name entry_version license ships _; do
    line="  - $name $entry_version"
    [ -n "$license" ] && line="$line ($license)"
    [ -n "$ships" ] && line="$line, $ships"
    printf '%s\n' "$line"
  done <<<"$runtime_entries"
  printf '\nThe corresponding source of the runtime bundle components, including\n'
  printf "FFmpeg's (LGPL-2.1-or-later), is published with this release as\n"
  printf 'svp-%s-third-party-source.tar.gz, together with the scripts and flags\n' "$version"
  printf 'that build them.\n'
fi

while IFS=$'\t' read -r port port_version; do
  printf '\n'; rule
  printf '%s %s (vcpkg port)\n' "$port" "$port_version"
  rule
  cat "$installed/$triplet/share/$port/copyright"
done <<<"$ports"

if [ -n "$runtime" ]; then
  while IFS= read -r file; do
    printf '\n'; rule
    printf 'runtime bundle: %s\n' "${file#licenses/}"
    rule
    cat "$runtime/$file"
  done <<<"$runtime_licenses"
fi
