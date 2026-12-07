#!/usr/bin/env bash
# Usage: check-release-tag.sh <tag>
# Succeeds when <tag> is exactly v<tools' version> (tool-version.sh), so a
# release is named by the version its binaries report.
set -euo pipefail

[ $# = 1 ] || { echo "usage: $0 <tag>" >&2; exit 2; }
tag="$1"
version="$("$(dirname "${BASH_SOURCE[0]}")/tool-version.sh")"
[ "$tag" = "v$version" ] || {
  echo "tag '$tag' does not name this version: expected 'v$version' (cmake/SvpVersion.cmake)" >&2
  exit 1
}
