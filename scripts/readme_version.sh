#!/usr/bin/env bash
# readme_version.sh - the release version in README.md's install block (V=x.y.z) from src/aceapex.h (ACEAPEX_VERSION_*).
# A step of the release commands (README-TOP-1, Yakiv 18.12): the version is not edited by hand.
# Usage: bash scripts/readme_version.sh [--check]   (--check: exit 1 if README differs from src/aceapex.h)
set -euo pipefail
cd "$(dirname "$0")/.."
v=$(awk '/#define ACEAPEX_VERSION_(MAJOR|MINOR|PATCH) /{x=x (x?".":"") $3} END{print x}' src/aceapex.h)
[[ $v =~ ^[0-9]+\.[0-9]+\.[0-9]+$ ]] || { echo "no version in src/aceapex.h" >&2; exit 2; }
cur=$(sed -n 's/^V=\([0-9.]*\) .*/\1/p' README.md | head -1)
if [ "${1:-}" = --check ]; then
    if [ "$cur" = "$v" ]; then echo "README V=$cur == src/aceapex.h"; exit 0; fi
    echo "README V=$cur != src/aceapex.h $v"; exit 1
fi
sed -i "s/^V=[0-9.]* /V=$v /" README.md && echo "README V=$cur -> $v"
