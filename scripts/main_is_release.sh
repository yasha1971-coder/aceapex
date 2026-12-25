#!/usr/bin/env bash
# main_is_release.sh - is main the last release? Compares the tree of <ref> with the tree of the last release tag (MAIN-GUARD-1).
# main is the default branch: a submodule without `branch =` (TurboBench) follows it, so it must hold a release and nothing else.
# The last release is the highest tag vX.Y.Z by version; vN.0 and paperN-v1 are paper tags (ADR-013) and do not count.
# Usage: main_is_release.sh [ref=origin/main] [tag]     exit 0: equal, 1: different, 2: a ref is missing. Needs the tags fetched.
set -euo pipefail
REF=${1:-origin/main}
TAG=${2:-$(git tag --list 'v*' | { grep -E '^v[0-9]+\.[0-9]+\.[0-9]+$' || true; } | sort -V | tail -1)}
[ -n "$TAG" ] || { echo "main-is-release: no release tag vX.Y.Z here (tags not fetched?)"; exit 2; }
rc=$(git rev-parse -q --verify "$REF^{commit}") || { echo "main-is-release: no commit $REF"; exit 2; }
tc=$(git rev-parse -q --verify "$TAG^{commit}") || { echo "main-is-release: no tag $TAG"; exit 2; }
rt=$(git rev-parse "$rc^{tree}"); tt=$(git rev-parse "$tc^{tree}")
echo "$REF  commit $rc  tree $rt"
echo "$TAG  commit $tc  tree $tt"
if [ "$rt" = "$tt" ]; then echo "main-is-release: EQUAL"; exit 0; fi
echo "main-is-release: DIFFERENT"; git diff --shortstat "$tc" "$rc"
exit 1
