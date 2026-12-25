# Contributing

## Build and test

    make            # CLI and library (needs libzstd)
    make test       # the judge: ./verify.sh HEAD, one verdict per claim, results/HEAD.json

A change is accepted with `make test` at 0 fail and every CI job green (`.github/workflows/ci.yml`: build and
round trips, API fuzzing under ASan+UBSan, portability, ARM, decoder source check; ClusterFuzzLite on pull requests).

## The judge is bit-perfect

Every decode is compared byte for byte with the original; fixture archives are compared with pinned sha256 (`verify/fixtures/`).
A new feature or a fixed bug comes with a claim in `verify/judges/HEAD.sh` (a script printing `name<TAB>pass|fail<TAB>
detail`) and, when it is about corrupt input, a negative control that shows the check can fail.

## The format is frozen

ACEPX2 (`docs/FORMAT_ACEPX2.md`, `docs/FORMAT_FAST.md`) does not change in a pull request. A format change starts as an
issue and ships only as a new header version. Changes to the bytes the encoder writes at
an existing level are format-level too: issue first.

## Pull requests

- one topic per pull request; CI green before review;
- no force-push to a branch under review: add commits, merges are not squashed;
- commit subject: `area: what changed (numbers)`, e.g. `CLI d: atomic --out FILE (200/200 corrupt archives leave no
  FILE)`; the body says how it was measured and where the log is (`results/`).

Performance guard pairs the PR and its `dev` merge-base on one Ubuntu x86 runner per level. Its job summary shows
archive sizes, the first compression of each build and the paired decompression change. Compression throughput is
informational. The same generated archive is reused for the timed decode rounds. Attached receipts include the archive
SHA-256 and worker SHA-256, decompression A/A and its failure limit. When worker bytes, archive bytes and invocation
match, the summary labels the decode comparison `IDENTICAL` and retains the measured delta and observed verdict.
For an approved archive change, the coordinator adds the `bytes-change` label and the PR description lists the levels
on a line such as `PERFGUARD-ARCHIVE-CHANGES: 1, 3`. A changed archive at a listed level is accepted only if the size
increases by at most 0.05% and the latest stable release restores the original bytes exactly. Remaining levels require
the same archive SHA-256. Decompression speed and round-trip checks still apply. When the decompression A/A gap
exceeds 5%, the summary reports noise and the archive check still runs.
An accepted decode slowdown (a decision of the maintainer, e.g. zstd content checksums in 2.10) is declared the same way:
the `speed-change` label and one line such as `PERFGUARD-SPEED-CHANGES: 13 D -6.5% reason=zstd-content-checksum`
(several levels separated by `;`). A listed level passes as `DECLARED` only while its paired decode change stays within
the declared percent plus that run's A/A gap; a larger loss, or a slowdown at an unlisted level, fails as before
(max(3%, 2 x A/A)). The limit itself does not change. Judge: claim `head_perfguard_speed` (+ control: -3% declared for a
-6.13% loss fails).
An accepted archive growth above 0.05% (a decision of the maintainer, e.g. a faster encoder) is declared the same way: the
`size-change` label and one line such as `PERFGUARD-SIZE-CHANGES: 22 +0.12% reason=encoder-2x` (at most +0.5% per level,
several levels separated by `;`), next to the level in `PERFGUARD-ARCHIVE-CHANGES`. The archive then passes only within the
declared percent and only if the latest stable release still restores the original bytes; without the label, at an
undeclared level or above the declared percent it fails as before (TRINITY-PERFGUARD-SIZE-1).

## License

Contributions are accepted under the MIT license of this repository (`LICENSE`). Code taken from elsewhere keeps its
license and is listed in `THIRD_PARTY_LICENSES`.
