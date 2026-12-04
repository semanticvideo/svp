#!/usr/bin/env bash
# Prints the tools' version, SVP_TOOL_VERSION in cmake/SvpVersion.cmake (its
# one owner; configure checks every copy against it).
set -euo pipefail

repo_root="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
version="$(sed -n 's/^set(SVP_TOOL_VERSION "\([^"]*\)")$/\1/p' "$repo_root/cmake/SvpVersion.cmake")"
[ -n "$version" ] || { echo "no SVP_TOOL_VERSION in cmake/SvpVersion.cmake" >&2; exit 1; }
[ "$(printf '%s\n' "$version" | wc -l | tr -d ' ')" = 1 ] \
  || { echo "more than one SVP_TOOL_VERSION in cmake/SvpVersion.cmake" >&2; exit 1; }
printf '%s\n' "$version"
