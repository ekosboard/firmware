#!/bin/sh
# Prints the notes of one version from CHANGELOG.md (the lines under "## [X.Y.Z]", up to the next "## [" heading).
#
#   ci/release-notes.sh <X.Y.Z> [CHANGELOG.md]
#
# Used by the CI: `check:version` fails when the section is missing or empty, `release:github` puts it at the top of the
# release. The EKOS app shows the start of that text ("What's new"), so keep a section short and written for users.
set -eu
VERSION=${1:?usage: release-notes.sh <X.Y.Z> [CHANGELOG.md]}
FILE=${2:-CHANGELOG.md}
[ -f "$FILE" ] || { echo "release-notes: $FILE not found" >&2; exit 1; }

awk -v v="$VERSION" '
    index($0, "## [" v "]") == 1 { on = 1; next }
    /^## \[/                    { on = 0 }
    on                          { line[++n] = $0 }
    END {
        first = 1; last = n
        while (first <= last && line[first] ~ /^[ \t]*$/) first++
        while (last >= first && line[last] ~ /^[ \t]*$/) last--
        for (i = first; i <= last; i++) print line[i]
    }' "$FILE"
