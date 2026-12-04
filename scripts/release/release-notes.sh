#!/usr/bin/env bash
# Usage: release-notes.sh <version>
# Prints the body of CHANGELOG.md's "## [<version>] - YYYY-MM-DD" section
# (Keep a Changelog 1.1.0). Fails when the section is missing, undated, or
# empty: a release is not published without its notes.
set -euo pipefail

[ $# = 1 ] || { echo "usage: $0 <version>" >&2; exit 2; }
version="$1"
changelog="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)/CHANGELOG.md"

heading="$(grep -F -- "## [$version]" "$changelog" || true)"
[ -n "$heading" ] || { echo "CHANGELOG.md has no '## [$version]' section" >&2; exit 1; }
[ "$(printf '%s\n' "$heading" | wc -l | tr -d ' ')" = 1 ] \
  || { echo "CHANGELOG.md has more than one '## [$version]' section" >&2; exit 1; }
printf '%s\n' "$heading" | grep -Eq -- '^## \['"${version//./\\.}"'\] - [0-9]{4}-[0-9]{2}-[0-9]{2}$' \
  || { echo "CHANGELOG.md heading must read '## [$version] - YYYY-MM-DD': $heading" >&2; exit 1; }

# The lines after the heading, up to the next release heading or the link
# references at the end, without leading or trailing blank lines.
notes="$(awk -v heading="$heading" '
  $0 == heading { inside = 1; next }
  inside && (/^## \[/ || /^\[[^]]+\]: /) { exit }
  inside { line[++count] = $0 }
  END {
    first = 1; while (first <= count && line[first] ~ /^[[:space:]]*$/) first++
    last = count; while (last >= first && line[last] ~ /^[[:space:]]*$/) last--
    for (i = first; i <= last; i++) print line[i]
  }
' "$changelog")"
[ -n "$notes" ] || { echo "CHANGELOG.md section '$version' is empty" >&2; exit 1; }
printf '%s\n' "$notes"
