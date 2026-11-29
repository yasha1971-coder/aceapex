[written by ChatGPT (AI) at the author's request; checked by the author]

# CROWN-2 research

The owner-authorized goal and forecasts are in [CALIBRATION.md](CALIBRATION.md).
The first task commit is `5a3d21d6b9765dc8cf7f00090e135f71a6324b8d` and contains
only the preregistration. No production ACEAPEX code or format is changed.

H2.1 is complete: **MISS**, best geometric phase ratio 0.797615311 (K=32,
prefetch on). See [the numerical report](evidence/h21/RESULTS.md) and
[70-row table](evidence/h21/TABLE.csv). Full logs and inventories are retained
in private yasha-context at `crown2-bwt/evidence/h21/`; only the table,
forecast/fact, scripts and identical [artifact manifest](evidence/h21/MANIFEST.json)
belong in this public PR. The private storage commit is
`8549dbb819a135e3a212ca103334731d4fc3922b`.

H2.1 implements an independently written packed-Psi inverse
with K=1/4/8/16/32, optionally prefetching independent next rows. libsais supplies
only suffix-array construction for our encoder; the inverse is our code.
The comparison reference is the unchanged pinned libbsc BWT API isolated in its
own DSO. See [DEPENDENCIES.md](DEPENDENCIES.md) for source isolation and build.

`CRN2BWT1` is an integrity-protected research representation, not an entropy-coded
archive. Little-endian fields: 8-byte magic; u32 kind, length, requested K,
primary row, index count; count u32 indices; n BWT bytes; u32 CRC32 of all preceding
bytes. Complete size is n+32+4*count. Kind 0 is our virtual-sentinel transform;
kind 1 preserves reference API bytes/indices. Length must be below 2^24 and match
the exact remaining payload before allocation. The container protects metadata
and payload; its negative controls are exercised in cloud correctness probes.

Cloud execution is explicit, after the source is committed, on ace-core:

```sh
python3 research/crown2-bwt/run_cloud.py --source-sha FULL_SOURCE_COMMIT
```

This creates exactly one labelled C4 SPOT VM with a two-hour DELETE limit,
verifies locked DEV-2 inputs, builds on Ubuntu 22.04, runs correctness/negative
controls, saves SHA-bound packet/restored-byte logs and optional instruction
availability, retrieves the evidence, and deletes only this task's VM. It does
not run the speed subcommand. Private inputs, packets, keys and transient build
data stay under the ignored `_local/` attempt directory. The controller records
compute-list-price estimates separately from disk/network/taxes; none is an
actual invoice. Its cloud resource operations use the already-authorized Ubuntu
GCP configuration; it never modifies IAM or shared firewall rules.

`cloud_job.py` saves failed methods/builds too. A failed method is a stop for
diagnosis, not permission to silently retune and rerun. A build/environment
failure is recorded separately from a codec correctness failure. No performance
claim follows from a C4 probe. All speed measurements require ace-core, the OVH
flock, pinned CPU0 and the preregistered admission and comparison controls.

`crown2_probe bench` additionally checks hostname `ace-core`. It times complete
inverse calls, with equal mutable-output preparation before the timer, one
verified warmup and a fixed decoded-byte repeat budget. SHA and byte checks are
outside the timer. H2.1 representation bytes must not be labelled compressed
archive bytes or compared as the final density axis.

## H2.2 result

**BYTE_GATE_MISS**: best complete entropy packet ratio is 1.108948578 versus
QLFC. See [the table and forecast/fact](evidence/h22/RESULTS.md),
[49-row CSV](evidence/h22/TABLE.csv) and [shared manifest](evidence/h22/MANIFEST.json).
No ace-core entropy speed was measured. Full logs/source are retained in private
yasha-context/crown2-bwt/evidence/h22, commit aa735392b0f29352653b5399e39faaba575c0905.
For full archived-data verification, use its frozen source bundle at fd7b2a1;
public LOCK paths are portable identifiers and differ from the operational LOCK.

## H2.2 entropy experiment

`entropy.cpp` implements our adaptive four-lane rANS over MTF/RUNA/RUNB. The six
configurations and all gates must be registered in CALIBRATION before the first
H2.2 build/probe. The pinned QLFC_FAST API is a separate reference-only wrapper.
Own complete RAW/ANS payload selection uses bytes alone, with RAW winning ties.

After the sole-file H2.2 calibration commit and reviewed source commit:

```sh
python3 research/crown2-bwt/run_cloud.py --stage h22 \
  --source-sha FULL_SOURCE_COMMIT --calibration-commit H22_CALIBRATION_COMMIT
```

This C4 SPOT job verifies 66 small own cases, 11 reference cases and 18 explicit
adaptive-ANS controls, then all 49 DEV-2 representations. Each entropy packet
must restore the same BWT and original SHA256. It records per-decode user
instructions with no wall-clock speed ranking. Common `C2EP0001` framing is
32 bytes plus payload on both sides; it excludes shared BWT indices retained in
`bwt-metadata.json`. The phase packets are not complete BWT archives.

Pure saved-data audit (directory or streaming private tar, no codec execution):

```sh
python3 research/crown2-bwt/analyze_entropy_cloud.py \
  --artifacts PRIVATE_ARTIFACT --output NEW_CLOUD_REPORT
```

The byte gate uses exact `200*sum(own_packet_bytes) <= 201*sum(QLFC_packet_bytes)`.
If no configuration passes, record the joint hypothesis's density MISS and run
no entropy speed timer. Otherwise `run_entropy_host.py` validates the private
artifact, reuses the retained H2.1 known-answer control without opening Silesia,
runs seven entropy A/A controls, and pairs only admitted configurations under
the unchanged OVH lock/admission/load/retry rules. Pass its required artifact,
fresh work, H2.1 known-answer work, cloud source and calibration SHA arguments.
All decoding work, model construction and workspace release are timed; output
preparation, outer integrity and byte comparison are outside both phase timers.
Phase throughput and cloud instruction counts do not establish a crown.

`make_cloud_cost.py` calculates allocation hours and a componentized price
estimate from retained lifecycle/transport receipts. It makes no cloud/API call
and records quote sources and limitations, including unmetered full network
traffic. A cost estimate is not a billing invoice.

## H22b result and evidence privacy

**BYTE_GATE_MISS**: the rank/run context model's best entropy packet total is
13,346,222 B versus 12,265,603 B QLFC (+8.8101580%). All 63 restorations passed;
all 63 C4 instruction cells were available. No ace-core entropy timer ran.
See [table and forecast/fact](evidence/h22b/RESULTS.md),
[CSV](evidence/h22b/TABLE.csv) and [shared manifest](evidence/h22b/MANIFEST.json).
Full logs and inventories are private yasha-context/crown2-bwt/evidence/h22b/,
commit 02a259f. VM and boot disk were deleted. Final Silesia remains unevaluated.

For every checkpoint, the open PR carries curated tables, forecasts, scripts
and relative path/size/SHA256 manifests. Full operational logs, inventories and
host layouts are retained only in private yasha-context. Historical commits may
retain initial exports; this current-tree cleanup does not rewrite that history.

Host-local paths are configured outside Git: CROWN2_GCLOUD,
CROWN2_GCLOUD_CONFIG, CROWN2_DEV2_BLOCKS, CROWN2_DEV2_ROOT,
CROWN2_TURBOBENCH and CROWN2_SILESIA. DEV-2 blocks must be an absolute,
canonical existing directory. Frozen hashes, source identities, lock, byte gates
and timed work stay unchanged. Historical runs use their retained source bytes;
path configuration does not retrospectively alter any result.

## H22c result

**BYTE_GATE_MISS**: best complete entropy packet total 12,861,691 B versus
12,265,603 B QLFC (+4.8598344%). All 35 restorations and method controls pass;
35 real PMU counts are available. No ace-core entropy timing was launched.
See [table and forecast/fact](evidence/h22c/RESULTS.md),
[35-row CSV](evidence/h22c/TABLE.csv), [shared manifest](evidence/h22c/MANIFEST.json).
Full logs/inventories are private yasha-context/crown2-bwt/evidence/h22c/,
commit b507903a232db0de748197004738bcf48e195de9. VM and boot disk were deleted.
The best packet ratio and instruction interval forecasts hit; byte/joint forecasts
missed. Conditional speed was not evaluated. Candidate Silesia remains closed.

H2.1 remains MISS; bsc inverse BWT is unchanged. H22c tests a new own binary
rANS12 model with per-bit updates, four fixed front-group/update-shift variants,
and no transmitted CDFs. Sole-file preregistration:
488f5dad1ed74c9eeb8c50294256c4f555ce17bb, before any H22c build/probe.
Byte admission 15%; conditional ace-core speed HIT 20%; joint event 3%.

After the reviewed source commit, C4 SPOT-only bytes/roundtrips/instructions:

```sh
python3 research/crown2-bwt/run_cloud.py --stage h22c \
  --source-sha FULL_SOURCE_SHA --calibration-commit 488f5dad1ed74c9eeb8c50294256c4f555ce17bb
```

Host-local environment supplies the existing SDK and frozen DEV-2 paths.
Native method gate requires 44 own / 11 QLFC / 12 ANS controls plus the model
known answers and RAW-tie control. Saved-data audit validates all 35 actual
representations; exact QLFC total remains 12,265,603 B. If no configuration
passes `200*own<=201*QLFC`, no ace-core entropy timing is launched.

`analyze_entropy_v3_cloud.py` audits retained data without codec execution.
`run_entropy_v3_host.py` conditionally runs only byte-admitted configurations,
reusing the SHA-bound H21 known answer without reopening Silesia. Public history
cleanup is handled through exact frozen-source proof rather than old ancestry;
new calibration/cloud/harness ancestry remains mandatory. All timing still
requires the unchanged OVH lock, quiet admission, CPU0 and nice0.

Full H22c logs/inventories remain private; only curated tables, forecast/fact
and the shared relative path/size/SHA256 manifest enter draft PR #62.

## H23 baseline and reversible preprocessing calibration

Sole-file preregistration ff15aeb168e54c5b2ca9e3201474c51169349886 precedes all
H23-S0 builds/probes. This stage establishes complete bsc 0e0 bytes on locked
DEV-2 and verifies the MIT TRINITY dictionary/E8-E9 transforms. It runs no own
compressed candidate or speed measurement. Reference-only Silesia must reproduce
50,266,774 B; no own candidate sees that input. The H23 target uses permitted
libsais in both directions and does not link the historical crown2_core.

After the explicit source commit, run_cloud.py --stage h23-s0 runs one owned
C4 SPOT attempt with source/calibration arguments. Its private environment also
sets CROWN2_SILESIA for the fixed bsc known answer. Full logs/artifacts stay
private. A later separate main H23 forecast will use these baseline facts before
any main candidate build/probe. Archive selection compares full stored bytes
across the three exclusive filters, not the transformed-buffer length.

H23-S0 fact: full bsc DEV-2 total **12,266,900 B**; minimum transformed-length
sum 32,930,272 B is diagnostic only. All method/roundtrip controls pass; fixed
reference-only Silesia is exactly 50,266,774 B. See
[evidence/h23-s0/RESULTS.md](evidence/h23-s0/RESULTS.md), TABLE.csv and MANIFEST.json.
Full logs are private context commit 5f873613a5fbbd406421b5ac9e7751b35dd02162.
VM and disk were deleted; no own candidate or speed measurement ran in S0.

## Main H23 complete archives

Sole-file main preregistration 2adc227bf3381ffc6f48a1bdfc6f341c5c5625eb precedes
all main builds/probes. Full bsc baseline 12,266,900 B and per-piece packet
SHA256 are fixed in H23_REFERENCE_LOCK.json. Full-byte admission ceiling is
12,328,234 B. Forecast any admitted family 60%, conditional ace-core speed 20%,
joint 12%; no automatic probability discount is used.

The two own families are fixed V3(256/5) and own QF future-frequency-class entropy.
Each encoder tries Plain, E8/E9 and Dictionary and selects minimum complete-frame
bytes, ties lower Filter ID. The 64-byte header, all libsais indexes and every
entropy/dictionary/alphabet/chunk byte are charged. Historical own inverse is
not linked by crown2_h23_probe. Both directions call permitted libsais.

run_cloud.py --stage h23 uses DEV-2 only, with source and main-calibration SHAs.
The native method verifies all branches and retains 21 selected archives plus
42 actual candidate packets/skip receipts. analyze_h23_cloud.py checks saved
bytes, CRC32C, complete-frame minima/ties, restored SHA256 and S0 reference
identity without running a codec. No own candidate Silesia is opened.

Only full-byte-admitted families may run_h23_host.py on ace-core. That judge
uses kind=archive/archive_ns, complete integrity+entropy+libsais+undo+workspace
release inside time, matched warmed output buffers, the unchanged OVH lock/load
rules, full bsc A/A controls and three paired passes. C4 instruction counts are
diagnostic. Full raw logs and inventories stay private; PR #62 remains draft.

H23 cloud checkpoint: QF full archives 11,955,053 B / bsc 12,266,900 B (-2.5422%)
pass the exact byte gate. V3 full 12,423,248 B (+1.2746%) does not. All 21 selected
restorations and 42 physical candidate/skip bindings pass. Only QF proceeds to the
registered ace-core whole-decoder judge; speed remains NOT RUN at this checkpoint.
See [evidence/h23/RESULTS.md](evidence/h23/RESULTS.md). Full cloud logs are private
context commit 69cb81e. VM and disk were deleted; no own Silesia candidate ran.

## H23 final result

**BYTE_PASS / SPEED_MISS**. Own QF full archives 11,955,053 B versus full bsc
12,266,900 B (-2.5422%). On ace-core EPYC 4344P, CPU0/one thread/RAM/three paired
passes, geometric own/bsc throughput 0.577137517, minimum 0.512854254.
Original-volume own/bsc 48.993012/86.735387 MB/s. A/A 2.596767%; 84 CLEAN commands,
no timed retakes. V3 byte FAIL was not timed. No own Silesia candidate or crown.

The independent [complete report](evidence/h23/RESULTS.md),
[per-piece table](evidence/h23/TABLE.csv) and [safe manifest](evidence/h23/MANIFEST.json)
are public; raw logs/inventories and both auditor outputs are private yasha-context,
commit 5773de294ae0385068a6e0248bb347dcb44ad736. The PID0 format-check correction
in the read-only auditor changed no measurements or registered thresholds.
[FORECAST_LEDGER.json](FORECAST_LEDGER.json) records 25 forecasts, 21 resolved,
Brier 0.084185714286. The bsc/lib and all original inputs remain pinned.
Keep PR #62 draft; no production format/default or merge is part of this work.
