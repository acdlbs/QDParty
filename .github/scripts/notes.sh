#!/usr/bin/env bash
# Prints one version's section of CHANGELOG.md, and fails if there is none. Usage: notes.sh <version>
set -euo pipefail
notes=$(tr -d '\r' < CHANGELOG.md | awk -v h="## $1" '$0 == h { on = 1; next } /^## / { on = 0 } on' | sed '/./,$!d')
[ -n "$notes" ] || { echo "CHANGELOG.md has no section \"## $1\"" >&2; exit 1; }
printf '%s\n' "$notes"
