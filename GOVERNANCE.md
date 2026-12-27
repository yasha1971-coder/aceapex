# Governance

ACEAPEX has one maintainer: Yakiv Shavidze (@yasha1971-coder). He decides what is merged and released.

## How a change gets in

- A pull request is merged when `make test` passes with 0 fail and every CI job is green (see CONTRIBUTING.md).
- The format is frozen. A format change starts as an issue and ships only as a new header version.
- Disagreements are discussed in the issue. If no agreement is reached, the maintainer decides and writes the reason in the issue.

## Releases

- `dev` is the working branch. `main` is the default branch and the last release: it moves only by the pull request `dev` -> `main`
  right after the tag, never by a force-push. The check "main is release" compares the two trees every day.
- A release is a tag, `main` at the tree of that tag, a GitHub Release, a CHANGELOG.md entry and a Zenodo DOI.
- A release ships only when its release gates (listed in CHANGELOG.md) pass, including byte-identical archives for unchanged levels.

## Security

- Reports go through GitHub private vulnerability reporting (SECURITY.md). The maintainer is the security contact.
- Fixes ship in the next release and are named in CHANGELOG.md.

## AI tools

Most code and text in this repository is written with AI coding tools and checked by the maintainer against the bit-perfect judge (`make test`).

## If the maintainer is unavailable

The code is MIT. Anyone may fork it. There is no second maintainer yet; this file will name one when there is.
