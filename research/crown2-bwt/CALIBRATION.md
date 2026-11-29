[written by ChatGPT (AI) at the author's request; checked by the author]

# CROWN-2 — public calibration and H2.1 fact

Yakov authorized CROWN-2 on 2026-11-28. First preregistration commit:
`5a3d21d6b9765dc8cf7f00090e135f71a6324b8d`, sole file CALIBRATION.md,
before all probes. This public summary retains the forecasts, method and facts.
Operational logs and inventories are retained in private yasha-context under
`crown2-bwt/evidence/h21/`. Both repositories carry the identical artifact
[evidence/h21/MANIFEST.json](evidence/h21/MANIFEST.json).

Crown requires a complete own BWT-class archive <=50,266,774 B AND decompression
>75.48 decimal MB/s, one pinned CPU on ace-core EPYC 4344P, three paired pass
medians. Fixed Silesia is 211,947,520 B, SHA256
`a667bac80089b3d04d5496772149e632f0758974b0579d743cd8d6e5e0d63eb2`.
Candidate Silesia remains closed to selection; only the seven locked DEV-2 pieces
select the design. No production format change, merge or external post.

| Original event | Claude, owner-supplied | ChatGPT |
|---|---:|---:|
| H2.1 inverse phase >=1.5x bsc | 55% | 20%; expected geometric ratio 0.75–1.20 |
| H2.2 entropy faster than QLFC, <=+0.5% bytes | 30% | 15% |
| Both final crown axes within three weeks | 15% | 8% |

All forecasts above remain unchanged. TurboBench pin:
`4aa97c8c37311e399ea3e7782c18c652c5bdb69f`; libbsc pin:
`6542faafd0c235975e77e219c77f8227f770fe91`. The full baseline uses one outer
1-GiB block, effectively the entire final input. An 8-MiB block archive is not
assumed to have the same bytes. libsais is an allowed Apache-2.0 library; no
libbsc implementation is copied. The reference already has sampled-chain inverse
BWT, about eight chains at 4/8 MiB: no serial-baseline or novelty claim is made.

H2.1 grid: K={1,4,8,16,32}, prefetch off/on, one original DEV-2 piece per block.
Packed links require n<2^24. Full inverse timing includes validation, histogram,
permutation construction, workspace allocation/release and traversal/output.
Both sides have equal mutable-output preparation outside the timer; the reference
uses its true in-place inverse. One verified warmup and exactly 64 MiB decoded
per cell. Three passes: forward/reverse/rotate-half; alternating pair order.
Every decode is byte-equal, with deterministic and corrupt/truncated/index controls.

Select by the exact product of seven reference/own ratios of three-pass median
times; ties: fewer full packet bytes, lower K, prefetch off. HIT needs product
>=(3/2)^7 AND every piece ratio >=0.95. Show both original-volume and fixed-batch
aggregates. Comparison is before rounding. Packets contain uncompressed BWT and
all index/header bytes; they are not final compressed archives or whole-codec speeds.

C4 SPOT is for correctness/bytes/instructions; speed is ace-core only, CPU0,
one thread, RAM inputs, OVH-BENCH flock. Admission requires load1<=1 and no
foreign process >10%; timed boundary load1>2 is LOADED. Keep every attempt;
retake only a LOADED cell, at most three attempts. ERROR is not relabelled load.
CLEAN cells are unchanged. Seven A/A controls must be <5%; known-answer bsc must
have 50,266,774 B and median in [70,82] MB/s before the grid.

H2.1 fact (2026-11-28): complete audit PASS, all 210 primary pairs; 465 CLEAN
commands, zero LOADED/ERROR/timed retakes. Twelve WAITING attempts retained.
Known-answer median 74.635295 MB/s; seven A/A PASS, maximum 0.957860%.
Selected K=32/prefetch on, geometric ratio **0.797615311**, minimum **0.474972000**:
**MISS**. Own/reference original-volume speed: 209.281556/232.737585 MB/s;
fixed-batch 230.404130/268.212243. Packet totals 41,944,160/41,943,460 B.

[RESULTS.md](evidence/h21/RESULTS.md) contains the table and forecast/fact;
[TABLE.csv](evidence/h21/TABLE.csv) contains all 70 rows. Measurements concern
this host with RAM inputs. Whole-codec crown is NOT ESTABLISHED.

Optional H21 instruction metadata is corrected to UNAVAILABLE: perf CSV contains
`<not supported>` despite exit 0. No instruction value is inferred. This changes
no byte gate, timing, forecast, selection or verdict; no H21 timer was rerun.
Cloud allocation was 0.0686773722 VM-hours; estimated infrastructure plus artifact
payload egress $0.02844694, not a billing invoice or full network meter.

The own inverse negative result is retained. H2.2 requires a new pre-run
registration before probes. Local `research/crown2-bwt` maps to remote
`research-crown2-bwt` because the existing remote `research` ref blocks that
namespace; existing refs are unchanged. The PR stays draft.

## H2.2 registration and fact

The sole-file pre-run calibration commit is
`678fe32d2ef683d978d724390527381b34bca999`; measured source is
`fd7b2a132244fe4bf90736e58bf91ce750172b98`. Its frozen source bundle and original
registration are retained in private yasha-context with the shared manifest.
This public synopsis does not substitute for that original pre-run record.

Own four-lane adaptive rANS over MTF/RUNA/RUNB, precision 16, previous-chunk
models, token chunks {4096,16384,65536} and contexts {1,2}. Complete RAW/ANS
payload selection uses bytes, with RAW winning exact ties. Each entropy packet
has a common 32-byte frame plus all payload/model/chunk/state bytes; common BWT
indices are retained separately. These are phase representations, not archives.

Pre-run forecasts: original joint Claude 30% / ChatGPT 15% unchanged. For this
six-configuration family, ChatGPT assigned 25% to passing the byte gate and 60%
to passing speed conditional on byte admission, joint 15%. Expected best byte
ratio 1.03–1.12, not a confidence interval. Exact byte gate:
`200*sum(own_packet_bytes) <= 201*sum(QLFC_packet_bytes)` over seven DEV-2 pieces.
If no configuration passes, no ace-core entropy timer starts.

Fact: method PASS (66 own, 11 reference, 18 ANS controls; all 49 representations
restore BWT and original SHA). Best configuration is chunk 16384/context 1,
13,601,923 versus 12,265,603 B, ratio **1.108948578**: **BYTE_GATE_MISS**.
All six fail, and none of the seven individual pieces meets +0.5% in that best
row. Original joint and 25% byte-gate forecasts missed; conditional speed is not
evaluated. No ace-core entropy speed was measured. The expected ratio range
contains the observation; it is not an event probability or confidence claim.

All 49 C4 instruction attempts were UNAVAILABLE at counter setup, after verified
warmups; no counted repeat ran. The decoded-byte budget is planned, not observed
counter coverage. No unavailable result is zero. PMU was not enabled in this VM.
Future C4 instruction attempts will explicitly request ARCHITECTURAL PMU and
require a real positive hardware-counter control before the instruction grid.

Cloud allocation 0.0704639025 VM-hours, estimated infrastructure plus artifact
payload egress $0.0441869989, not an invoice/full network meter; own VM/disk were
deleted. See [H2.2 results](evidence/h22/RESULTS.md), [CSV](evidence/h22/TABLE.csv)
and [identical private/public manifest](evidence/h22/MANIFEST.json). H2.3 and
candidate Silesia remain NOT RUN; crown NOT ESTABLISHED.

## H2.2b — preregistration before build/probe

This section is committed alone before any H22b code is built or executed.
Source preparation and static reviews have occurred; no H22b measurement exists.
H21 and the first H22 family's MISS results and original forecasts stay unchanged.

Decision: whether a richer, independently written entropy model can close the
first family's +10.8948578% byte gap while retaining a path to faster decoding.
DEV-2 inputs, forward BWT, four lanes, QLFC_FAST pin and 32-byte outer framing
stay unchanged. Candidate Silesia is still closed. No libbsc model/code is copied.

New own payload magic C2ENT002. Grid is exactly 8 configurations:
token_chunk={16384,65536}, contexts={16,32}, prior_tokens={0,64}.
The context combines the previous non-run MTF rank bucket floor(log2(rank))
(eight buckets) with consecutive RUN-digit stage (two or four capped stages).
Context, MTF and pending RLE state cross chunk boundaries. Local models use the
previous decoded chunk; empty history directly uses the transmitted global model.

For prior=64, token weight is previous_count*65536 + global_frequency*64;
ESC weight is max(1,global_ESC_frequency*64). Prior=0 uses raw previous counts
and ESC weight one. Normalize positive weights deterministically to 65536 by
reserve-one/largest-remainder, ties symbol ID. All global models are serialized
and charged. A 256-entry coarse hint and sorted active CDF intervals replace the
65536-entry decode lookup; the exact 16-bit probability precision is unchanged.
All normalization, hint construction, parsing, MTF/RLE, allocation and release
belong to the full entropy decode. Complete RAW/ANS selection remains byte-only,
ties RAW. RAW rows are identified separately.

### New forecasts, before probes

Only ChatGPT supplies this new-family forecast; the original Claude probabilities
are not reused as a new forecast. At least one byte-admitted configuration:
20%. Passing registered speed conditional on that event: 50%; joint H22b HIT: 10%.
Best packet ratio in [1.02,1.08]: 60%. This range follows the explicit model
assumption that richer context removes 30–80% of the first family's excess:
the observed excess 1,336,320 B would become roughly +2.18…7.63%. That reduction
is an assumption to test, not a measured fact. ARCHITECTURAL PMU positive control
returning a genuine positive count: 95%.

### Method and byte gates

One new c4-standard-4 SPOT VM in aceapex-bench, europe-west1-b, pinned Ubuntu
22.04 image, no service account/scopes, <=2h DELETE limit, auto-deleting 30-GiB
boot disk, estimated <=US$2 for this attempt. Explicitly request ARCHITECTURAL
PMU and verify advancedMachineFeatures.performanceMonitoringUnit before probes.
PMU has no additional charge per the official GCP documentation. Keep owner-token
checks and preserve receipts before deleting only this VM; confirm disk/VM absence.

Counters require a CPU0 positive control with actual integer instructions>0,
known_answer=true, iterations=1048576 and checksum=549755289600. Exit 0 alone
does not pass. Missing/zero/unsupported/read/setup counters are UNAVAILABLE;
do not launch the instruction grid if admission fails. Such cells are SKIPPED
with null actual decoded bytes/counts and separately labelled planned budget.
Checksum/codec failure is a method failure, not counter unavailability.

Small method gate: 88 own cases, 11 reference cases, 24 explicit ANS controls;
deterministic encodes; outer corruption/truncation/excess-length rejection and
inner invalid-prior/CDF/state/RAW-tail controls after refreshed outer CRC.
ESC coverage is required under prior=0. Prior=64 supports every globally seen
valid token and therefore does not need ESC on encoder-produced data. Cross-chunk
RLE and empty-history fallback controls remain. Any codec gate failure stops for
diagnosis; do not silently retune or rerun a method failure that day.

Then all 63 actual DEV-2 packets must restore identical BWT and original SHA.
The QLFC seven-piece total must remain exactly 12,265,603 B; otherwise stop for
reference/input/build drift. Charge every actual packet/payload/model byte.
Byte admission is exact 200*sum(own_packet_bytes)<=201*sum(QLFC_packet_bytes),
before rounding. If none pass, BYTE_GATE_MISS and no ace-core entropy timer.
No raw logs, environment inventories, corpora, packets or ELF enter the open PR;
logs/source checkpoints go to private yasha-context with a shared safe manifest.

If PMU admission passes, count complete entropy decodes for all 63 packets:
CPU0, one verified warmup, fixed 64-MiB budget (8 or 16 whole-piece repeats),
byte equality outside the counter. Counter failures remain null with diagnostics;
decoder failure is fatal. C4 counts are diagnostic and are not speed measurements.

### Conditional ace-core speed stage

Only byte-admitted configurations proceed. Reuse the completed H21 known-answer
evidence, verifying source/binary and host identity without opening Silesia again.
Seven QLFC A/A controls, three passes, strict <5%, precede main pairs.
CPU0, nice0, one thread, RAM inputs and the unchanged OVH flock/load rules apply.
Three round-robin passes forward/reverse/rotate-half, alternating pair order;
each cell one verified warmup and fixed 64 MiB. Full decoder work is timed;
output preparation, outer integrity and byte comparison are outside both timers.
Keep every attempt and CLEAN cell; retake only LOADED cells, at most three.

Among byte-admitted configurations with no piece ratio<0.95, maximize the exact
product of seven QLFC/own ratios of three-pass median times. Ties: total packet
bytes, smaller chunk, fewer contexts, lower prior. HIT needs selected product>1;
otherwise SPEED_MISS (also if no eligible row). Show both fixed-batch and original
DEV-2 volume aggregates. No phase result establishes a complete-archive crown.

Full block/chain tuning and final Silesia remain NOT RUN at this registration.

## H22b fact — saved-data checkpoint, 2026-11-28

Source c688ace4cd7b47e9696e4696dff826ccecce971e followed the sole-file
192d4caf3604234329d83508ebf1619736c2d8a5 preregistration. All 63 actual
representations and controls 88/11/24 passed. QLFC remained 12,265,603 B.
Best own full entropy packet sum was 13,346,222 B, ratio 1.088101580:
BYTE_GATE_MISS; no ace-core entropy timer. Byte/joint/range forecasts
20%/10%/60% missed; conditional speed 50% was not evaluated. Genuine PMU
admission 95% hit: all 63 instruction cells had real positive counts.
Best-density own/QLFC 135.100631/98.024767 instructions/B are C4 diagnostics,
not ace-core speed. H2.1 and original H2.2 forecasts stay unchanged.
Allocation 0.098334551111111111 VM-hours; partial cost estimate US$0.0564369441.
Owned VM and boot disk deletion were confirmed. Candidate Silesia remains closed.
Public evidence is only RESULTS.md, TABLE.csv and the safe shared MANIFEST.json;
full raw logs/inventories are private yasha-context/crown2-bwt/evidence/h22b/.

## H22c preregistration — adaptive binary entropy, before all builds/probes

Yakov's next instruction accepts H2.1 as MISS and leaves bsc's inverse BWT
unchanged. PR #62 is the working draft. This is a new H2.2 entropy family,
not a rerun or retuning of H2.1. No inverse-BWT implementation, input, pinned
dependency or original forecast changes. Selection still uses the seven frozen
DEV-2 pieces in LOCK.json (41,943,040 B). Candidate Silesia stays closed.

### Mechanism and fixed grid

Own C2ENT003 payload: four balanced contiguous BWT lanes, MTF/RUNA/RUNB,
65536-token chunks, adaptive binary rANS12. MTF/context/model state persists
across chunks; only the ANS state resets. No CDF/model tables are serialized.
Each binary probability starts at p1=2048 out of 4096 and is clamped to
[1,4095]. For bit1 add ceil((4096-p1)/2^shift); for bit0 subtract
ceil(p1/2^shift). The encoder records each OLD probability before updating,
then codes that event stream backwards. The decoder updates forwards per bit.

Exactly four configurations: front_char_groups={16,256}, update_shift={5,7}.
Groups use MTF[0] before the token: upper nibble or the full byte. RUN type is
conditioned on group and consecutive RUN stage capped at 7; RUN digit adds
the preceding RUN digit. NonRUN rank bucket is unary-coded from the previous
nonRUN bucket; lower rank bits use its binary tree. Models are allocated and
initialized inside every complete decode and released there. RAW/ANS compares
complete payload bytes, with RAW on ties. Outer C2E3P001 is 32 bytes for both
readers. Common BWT indices are recorded separately and are not entropy bytes.

### Numerical model and forecasts

Saved H22b best own/QLFC totals are 13,346,222/12,265,603 B: excess 1,080,619 B.
Exact admission permits at most floor(201*12,265,603/200)=12,326,931 B.
This family must remove at least 1,019,291 B, about 94.32% of that excess.
Removing table lag and serialized CDFs alone does not establish that gain.

Central model assumptions: adaptation removes 0--60% of H22b excess, while
binary factorization/finite precision may add 0--3% of reference bytes. This
gives roughly 1.035--1.118 own/QLFC; these are assumptions, not observations.
The new decoder removes model normalization/sorting but adds 2--15 binary
events per token. A diagnostic 0.9--1.8 times the prior 135.100631 own
instructions/B gives roughly 122--243, not an ace-core timing prediction.

New-family ChatGPT forecasts, registered before any H22c build or probe:

| Event | Probability |
|---|---:|
| At least one exact aggregate +0.5% byte PASS | 15% |
| Registered ace-core speed HIT conditional on byte admission | 20% |
| Joint byte and speed HIT | 3% |
| Best complete entropy packet ratio in [1.03,1.12] | 60% |
| Best-by-bytes own instructions/B in [120,240], if fully available | 60% |
| Genuine positive architectural-PMU admission | 95% |

The original owner-supplied Claude 30% and ChatGPT 15% H2.2 forecasts are
preserved, not reassigned as forecasts of each new family.

### Method, cloud and exact byte gates

One owned c4-standard-4 SPOT VM in aceapex-bench/europe-west1-b, pinned Ubuntu
22.04 image, ARCHITECTURAL PMU verified from the actual VM resource, no service
account/scopes, <=2h DELETE limit, auto-deleting 30-GiB boot disk. Estimated
attempt budget <=US$2; retain hours/component estimates, then confirm VM/disk
absence. No build or cloud probe on ace-core; only orchestration there.

First small native method gate: 44 own cases, 11 QLFC cases, 12 explicit ANS
controls. Require deterministic packets; byte-equal restoration; outer corrupted
archive/truncation/excess rejection; inner corruptions with refreshed outer CRC;
strict ANS state/count/length/consumption controls; cross-chunk RUN and rare-rank
fixtures; actual RAW-tie control. Model selftest must check fixed updates
110 -> 2106 (shift5) / 2063 (shift7), clamp endpoints and adaptive bit roundtrips.
Any correctness/method failure stops for diagnosis, with no silent same-day
retuning or rerun. A build/environment failure is recorded separately.

Then require all 35 actual packet representations to restore identical BWT
and original input SHA256. QLFC seven-piece total must remain exactly
12,265,603 B; drift is a method error. Charge all actual complete entropy packet
bytes. Admit only exact 200*sum(own_bytes)<=201*sum(QLFC_bytes), before rounding.
If none pass, BYTE_GATE_MISS and no ace-core entropy timer.

PMU admission requires known_answer=true, iterations=1048576,
checksum=549755289600 and an actual positive integer retired-instruction count;
exit0 alone is insufficient. If unavailable, skip the entire instruction grid
with null actual counts/decoded bytes and a separately labelled planned budget.
If admitted, count full decodes for all 35 representations on C4 CPU0, one
verified warmup, fixed 64-MiB budget, byte comparison outside the counter.
Codec/checksum failures take priority over counter failures. C4 counts are
diagnostic; no cloud wall-clock measurement ranks speed candidates.

### Conditional ace-core judge and history transition

Only byte-admitted configurations proceed. Reuse the unchanged H21 known-answer
evidence without reading or retiming Silesia. Public history cleanup intentionally
breaks ancestry to the old harness: reuse therefore requires exact frozen source
18ee35e35528b8dd476fee6ef654f83463528b12, old calibration
5a3d21d6b9765dc8cf7f00090e135f71a6324b8d, and old run_host.py SHA256
e77c9feade4e27bc6eaf634cd1b89c54a93dedf2379100d47fd33d8d11e9e312.
Its original private Git object, source/status binding, binary SHA, complete
CLEAN receipts, commands and host identity must all verify. This is an exact
retained-proof check, not a new known-answer run. For prospective work require
clean base c06876eeeda95a969ddc68026583448c24541072 -> this sole-file calibration
commit -> cloud source -> current harness ancestry. No old research ancestry
is added back to the public branch. Default old-helper behavior stays unchanged.

Seven QLFC A/A controls in three passes must be strictly <5%. Then the unchanged
OVH flock/admission/boundary/3-attempt LOADED rules apply: CPU0, nice0, one thread,
RAM inputs, three round-robin passes forward/reverse/rotate-half, alternating
pair order. Each cell has one verified warmup and a fixed 64-MiB decode budget.
Full parsing/model setup/allocation/MTF/RLE/ANS/release is timed; equal output
preparation, outer integrity and byte comparisons stay outside both timers.
Keep all attempts; do not retake CLEAN cells or use timing to decide load.

Among byte-admitted configurations with every piece ratio>=0.95, maximize the
exact product of seven QLFC/own ratios of three-pass median times. Ties: complete
packet bytes, fewer groups, smaller update shift. HIT needs selected product>1;
otherwise SPEED_MISS, including no eligible row. Show fixed-batch and original
DEV-2-volume aggregates. These are entropy phases, not a complete-archive crown.

Public PR #62 gets curated tables, forecast/fact, source scripts and relative
path/size/SHA256 manifests only. Full logs/inventories go to private yasha-context
under crown2-bwt/evidence/h22c/, with the identical safe manifest. Keep PR draft;
no merge, external post, inverse-BWT tuning or candidate Silesia run here.

## H22c fact — retained-data checkpoint, 2026-11-28 UTC

Sole-file preregistration 488f5dad1ed74c9eeb8c50294256c4f555ce17bb preceded
source 817538d1b17664595dae0f2e8b8d43fb6f335095 and every H22c build/probe.
Method controls 44 own / 11 QLFC / 12 explicit ANS PASS; all 35 complete
representations restore identical BWT and original SHA256. QLFC stays
12,265,603 B. Best groups256/shift5 is 12,861,691 B (+4.8598344%): BYTE_GATE_MISS,
534,760 B above the exact admission ceiling 12,326,931 B. No ace-core entropy
timer ran; conditional speed is NOT EVALUATED, not a measured speed MISS.
New-family byte15% / joint3% forecasts MISS. Best ratio [1.03,1.12] at 60% HIT;
best-by-bytes own instructions/B [120,240] at 60% HIT; real PMU admission95% HIT.
All 35 counters available. Best own/QLFC 226.411448/98.024767 instructions/B
are C4 diagnostics, not ace-core timing. Original H2.2 forecasts stay unchanged.

Owned C4 VM and boot disk deletion confirmed. Allocation 265.54796 seconds /
0.073763322222222222 VM-hours; partial retained-price estimate US$0.0342339243,
not an invoice/full network meter. Artifact SHA256:
ff706e8440c2c8a6de9b0195f1febcd71c42c42197ece3622be120a54ddce8df.
Full logs/inventories are private yasha-context/crown2-bwt/evidence/h22c/,
commit b507903a232db0de748197004738bcf48e195de9. Public safe manifest SHA256:
d3b200a72c65d869df54efa8ae5a7c5c5735770899b8ae65c1871ee14af06a36.
H2.1 remains MISS; bsc inverse BWT and candidate Silesia were not touched.

## H23-S0 preregistration — full baseline and preprocessing calibration

Yakov authorizes H2.3: reduce the BWT input with the dictionary/E8-E9 transforms
from evolve-fast TRINITY; use libsais for both BWT directions; compare own
256/5 entropy and a clean own future-frequency-class idea. The Claude automatic
minus-15-percentage-point rule is removed. New ChatGPT probabilities below are
direct estimates, not discounted owner forecasts. H2.1 remains MISS; no new own
inverse-BWT work is authorized or performed.

Consumer/decision: Yakov, CROWN-2. Establish the correct complete bsc 0e0 DEV-2
baseline and reversible preprocessing before forecasting complete own archives.
This S0 run does not select an own entropy variant or measure speed. The main
H23 archive/density/speed forecast will be committed separately AFTER S0 and
BEFORE any main H23 candidate build/probe. Confirmed negative H21/H22 families
remain recorded; no replay of their CLEAN measurements is needed.

Anchors checked: CALIBRATION H21/H22/H22b/H22c and their saved tables; ROADMAP
and project rules; live dev 9931ad0 and working draft PR #62 head 1630e2f.
The pinned source is yasha1971-coder/xqbpb at
95c51e9915b988eb472aa362c191e7abd2c88349, fast/evolve_fast.cpp rev14,
MIT fast/LICENSE (copyright 2026 yasha1971-coder). Its DEV-2 LOCK/checksum
hashes and all seven piece SHAs equal our LOCK. Use the adaptive in-band
dictionary defaults DX_SCHEME=3, DMAX=8192, THR=16, HYB=1; no trained fixed
dictionary. Pin source/license hashes in PREPROCESS_SOURCES.md.

Upstream considers three exclusive alternatives: plain, E8/E9, dictionary.
Keep that grid; do not introduce an unregistered combined transform. The
dictionary gets one charged in-band subtype byte for its absent-byte/escape
grammars. Adapt the unsafe source parser with canonical bounded varints,
bounded word IDs/lengths and exact restored length/consumption. Dictionary
not-applicable is explicitly false with an empty error, distinct from a real
format/allocation failure; only that case may be skipped. Inputs and usable
transformed outputs must be strictly smaller than 2^24 bytes for the existing
256/5 entropy interface. An expanded output beyond that bound is inapplicable,
not silently truncated. Final archive selection will compare complete bytes,
not the shortest transformed buffer.

### S0 numerical model and forecasts, before any S0 build/probe

Saved matching-DEV-2 TRINITY records give dictionary lengths text_en 4,789,758,
text_src 6,034,304, xml 2,268,648 B; other historically selected modes were plain
or size-preserving E8/E9. That yields 34,064,230 B versus 41,943,040 B, -18.78%,
before our additional subtype bytes. Those were evolve-fast entropy choices,
not predictions of BWT/full-archive winners. With possible further dictionary
applicability and adaptation differences, forecast diagnostic sum of the minimum
usable transformed lengths in [30,000,000,36,000,000] B: 75%. This diagnostic
must never stand in for the later minimum-full-archive selector.

No saved complete bsc DEV-2 baseline exists. Prior bare-BWT QLFC packets sum to
12,265,603 B; bsc 0e0 additionally uses LZP15/72. A deliberately broad model
allows about 0--43% reduction plus full headers: complete seven-piece bsc total
in [7,000,000,12,500,000] B, probability 65%. This range is an assumption to
calibrate, not a method-validity condition. The fixed reference-only Silesia
known answer must be exactly 50,266,774 B, probability 99%; mismatch invalidates
the baseline/method and stops before main H23. All reversibility controls PASS:
95%. No speed forecast is inferred from transformed length or cloud clocks.

### Frozen full reference and method

DEV-2: the same seven frozen 4/8-MiB pieces, each one complete block. Full bsc
reference calls exactly bsc_compress(in,out,n,15,72,BWT=1,QLFC_FAST=3,FASTMODE=1)
and bsc_decompress(...,FASTMODE=1), pinned libbsc 6542faa and TurboBench4aa97c8.
Charge the actual 28-byte bsc header and every byte returned; a single TB block
has no additional chunk prefix. On the seven pieces require a positive return;
LIBBSC_NOT_COMPRESSIBLE is a recorded STOP, not an implicit store fallback.
Explicit bsc_store is allowed only as a separately labelled small raw control.
Validate bsc_block_info, full packet length and expected output bound before
decompress. The full reference's internal checksums are retained.

Reference-only Silesia input remains 211,947,520 B, SHA256
a667bac80089b3d04d5496772149e632f0758974b0579d743cd8d6e5e0d63eb2.
It is used ONLY for the fixed bsc known-answer bytes/roundtrip, never for an own
candidate, transform selection, entropy tuning or speed in this cloud step.
Candidate Silesia remains closed. Keep its reference packet/SHA receipt;
the large restored control can be hashed and excluded from transport.

Small controls precede corpus work: deterministic double encodes; tiny known
inputs; E8/E9 known operand conversion and exact size; dictionary applicability,
malformed dictionary and length rejection; libsais roundtrip and invalid index
metadata; full bsc corruption rejection and explicit raw-store roundtrip.
No new target links the old crown2_core/own inverse. Use pinned standalone
libsais b1aa1fd public bwt_aux/unbwt_aux, fs=0, freq=NULL; inverse workspace
(n+1) int32 is inside the decoder. Fixed sampling r is the smallest power of
two >=ceil(n/8), minimum2; <=8 indices, all charged once in the future archive.
Provenance names its Apache-2.0 WITH LLVM-exception license accurately.

On DEV-2 retain all full bsc packets and restored SHA proofs, all usable
preprocessing outputs and roundtrips, all skipped-mode reasons, transform
lengths, source/binary/input hashes and commands. No own entropy compression,
no instructions/speed ranking and no wall-clock performance claims in S0.
Any correctness/method/known-answer failure stops for diagnosis; no silent
same-day retuning/retest. Build/environment failures are identified separately.

One owned c4-standard-4 SPOT VM in aceapex-bench/europe-west1-b, pinned Ubuntu
22.04, no service account/scopes, <=2h DELETE limit, auto-deleting 30-GiB boot
disk, attempt estimate <=US$2. Source and this sole-file calibration commit
must be durable first. Preserve artifacts before deletion, record hours and
quoted-price estimates, and confirm VM/disk absence. Cloud only; ace-core only
orchestrates. Full logs/inventories remain private in
yasha-context/crown2-bwt/evidence/h23-s0/ with a shared safe public manifest.

If S0 PASS, register the main H23 complete-format forecast and exact full-byte
selector, then probe DEV-2 own archives (256/5 and own future-frequency-class
entropy). Only configurations with exact total own<=1.005*bsc proceed to paired
whole-decoder timing on ace-core under the unchanged OVH lock/load rules.
No old entropy-only timing result is reused as whole-decoder speed. Keep PR #62
draft; no merge or outward post. The accepted refs/pull/61/head is left alone.

## H23-S0 fact — 2026-11-29 UTC

Source 9feb26cbf3005cb7f341bc8079ccf0a32af783f5 followed sole-file calibration
ff15aeb168e54c5b2ca9e3201474c51169349886. Independent saved-data audit PASS.
Full bsc DEV-2 archives sum to 12,266,900 B; diagnostic minimum transformed
buffers sum to 32,930,272/41,943,040 B. The future encoder must choose by complete
archive bytes, not this diagnostic. Reference-only bsc Silesia is exactly
50,266,774 B, packet SHA 6f199df44dbe38a5b81b8da5c0eb277eb1d3e2dc8c6740bf66baae0aa565ecff.
All 40 BWT, 39 preprocessing attempts, 3 strict bsc and 1 store controls PASS; skips
are counted. E8/dictionary known answers and negative controls PASS.
All four S0 forecasts HIT: transform interval 75%, bsc interval 65%, known 99%,
method 95%. No own archive candidate, main H23 build/probe or speed ran.

Owned VM and boot disk absence confirmed. Allocation 190.35927 seconds /
0.052877575 VM-hours; retained-price partial estimate US$0.02428414136410578,
not an invoice/full network meter. Artifact SHA256:
d4c8b0aeae2644a59c6a8693503c0af7dd3544df3295978c6759d852777c9e70.
Full logs/inventories private yasha-context/crown2-bwt/evidence/h23-s0/,
commit 5f873613a5fbbd406421b5ac9e7751b35dd02162. Public/private safe manifest SHA:
701021476913b0671924b68b6ddba7eb04dcd957be5a16005019b9c0b2185e68.
H23_REFERENCE_LOCK.json pins the seven complete baseline packet sizes/SHAs
for drift checks in the separately preregistered main H23 step.

## H23 main preregistration — complete own archives, before main builds/probes

Consumer/decision: Yakov, CROWN-2. Decide whether permitted libsais plus the
MIT TRINITY preprocessors and an own entropy reader can enter the full-codec
ace-core judge against bsc 0e0. H2.1 remains MISS; its own inverse is not used.
There is no automatic minus-15-percentage-point probability adjustment.

Anchors: S0 full bsc total 12,266,900 B, all seven actual packet sizes/SHAs and
the exact reference-only Silesia 50,266,774-B packet are frozen in
H23_REFERENCE_LOCK.json. Independent S0 audit PASS, input LOCK unchanged.
S0 source 9feb26c, preregistration ff15aeb, artifact SHA
d4c8b0aeae2644a59c6a8693503c0af7dd3544df3295978c6759d852777c9e70;
private evidence 5f873613a5fbbd406421b5ac9e7751b35dd02162. S0 did not build or
execute this main candidate. Historical 256/5 bare-BWT entropy packets sum to
12,861,691 B; their C4 count 226.411448 instructions/B was not ace-core speed.

### Fixed complete format and two families

Same seven DEV-2 original pieces, one independent complete block per piece;
sum all seven archives on both sides. Exactly two own entropy families:
V3 fixed front_groups 256 / update_shift 5, and an own future-frequency-class QF
coder. Each family's encoder tries the same three exclusive filters Plain,
E8/E9 and adaptive Dictionary. It chooses the smallest COMPLETE stored frame
per block; exact ties choose lower Filter ID (Plain0,E8/E9=1,Dictionary2).
No combined filter, external trained dictionary or time-driven choice.

Dictionary and E8/E9 are the pinned MIT xqbpb 95c51e adaptations verified by S0.
Both BWT directions use the permitted standalone libsais b1aa1fd library,
fs=0/freq=NULL. Fixed auxiliary sampling is r=pow2ceil(ceil(m/8)), minimum2;
charge every index, including the primary exactly once. Main target does not
link crown2_core or any old own inverse. Inputs and transformed m are <2^24.
Only documented dictionary inapplicability or mechanical output-cap rejection
may skip a candidate; allocation/codec/library failures stop the method.

Complete own frame C2BWT001: 64-byte header, all <=8 little-endian uint32
auxiliary indexes, then the complete own entropy payload. Header stores original
and transformed lengths, exact total/payload lengths, sampling/count/filter/
entropy IDs, original/body/header CRC32C, reserved zeros. Header CRC covers all
64 bytes with its own field zeroed. Body CRC covers indexes+payload. Every byte
is charged, including the in-band dictionary subtype and dictionary, alphabet,
model/chunk/flush metadata. Do not nest the old 32-byte entropy-phase wrapper.
RAW/entropy fallback compares complete payloads, ties RAW. No outer multiblock
envelope is claimed; candidate Silesia remains closed at this DEV-2 stage.

The clean own QF mechanism follows the future-local-frequency idea described
by Florin Ghido, DCC2005, DOI10.1109/DCC.2005.75; no libbsc algorithm source is
copied. RLE BWT into run heads/lengths, reverse-MTF the heads with first-seen
alphabet A. The forward reader knows its current symbol A_list[0] before coding
that symbol's future rank. Per-symbol Q5 mean ranks/lengths select frequency
classes. Rank uses 9x7 adaptive prefix probabilities and a global 247-node suffix
tree; lengths use 16x23 prefixes and 276 lower-bit probabilities. Fixed binary
rANS12, shift 5, four interleaved lanes, 65536-run chunks; models carry across
chunks. Means update by ceil(abs(target-mean)/32) toward rank*32/length*32.
Alphabet, lengths, final-list consistency and exact consumption are checked;
all probabilities initialize/allocate/release inside every complete decode.

### Numerical model and ChatGPT forecasts

S0 minimum transformed lengths are 32,930,272/41,943,040=0.785118866; this is
not a compression ratio or a promise of selected filters. Model assumptions:
the full-byte selector realizes 10--21.49% less BWT input; entropy bytes per
transformed byte rise 15--25%; current-symbol future ranks change V3 entropy by
0--8% downward. From 12,861,467 old V3 payload bytes, the optimistic edge is
about 12,861,467*0.785119*1.15*0.92+672=10.684M B. The Plain alternative is
retained; allow about 1% representation/model drift around its 12.86M proxy.
These assumptions, particularly per-byte inflation and QF improvement, are
untested. Forecast best complete total in [10,700,000,13,000,000] B: 65%.

At least one exact full-byte-admitted family: 60%. Exact ceiling is
floor(201*12,266,900/200)=12,328,234 B. Conditional on byte admission, a registered
speed HIT on ace-core: 20%; joint byte+speed HIT: 12%. These are this new family's
own forecasts; old Claude/ChatGPT forecasts are not reassigned or discounted.

Speed model: bsc's recorded entropy/inverse time shares were roughly 55/45.
For an assumed selected BWT-length factor 0.79--0.90, entropy relative-time
factor 1.0--2.0, library inverse factor 0.9--1.1 and inverse-filter cost 0.03--0.12
of reference time, total own/reference time is roughly 0.79--1.56. Instruction
ratios alone cannot fix these factors or establish latency. Diagnostic forecast
largest geometric bsc/own speed ratio among byte-admitted families in
[0.70,1.15]: 60%, evaluated even if a minimum-piece guard fails; no byte-admitted
family means that speed interval and conditional speed are NOT EVALUATED.

### Method and cloud byte gate

Before corpora require fixed native controls: 13 inputs x2 entropy families = 26
complete encode/roundtrips, plus 78 forced-filter attempts covering all six
filter/entropy branches (encoded/skipped counts retained). Require known BWT,
preprocessor and QF/V3 model answers, full actual ANS/RAW controls 2 each,
QF cross-chunk and rank255 controls 2, deterministic encodes and correct minimum
full-frame selection. Corrupt/truncated/trailing archives must be rejected;
fresh-CRC semantic mutations must test lengths/IDs/reserved/sampling/index and
inner-parser boundaries, not merely outer CRC rejection. Known CRC32C vector
and future-rank hand answers are mandatory. Any method/correctness failure
stops for diagnosis, no silent same-day retuning/retest. Build/environment
failures are identified separately.

Main C4 preparation produces 21 selected representations (bsc,V3,QF per piece),
their actual restored original buffers/SHA256, and all 42 physical forced-filter
candidate packets or explicit skip receipts. Independent saved-data audit must
recompute each encoder's full-byte minimum/ties from actual candidate packets,
verify selected equality and all frame/header/body checksums, and validate the
source/input/binary/packet/restoration/log bindings. Every main bsc packet must
equal its S0 size AND SHA from H23_REFERENCE_LOCK.json. Any drift stops.

Byte admission is exactly 200*sum(own_frame_bytes)<=201*sum(bsc_packet_bytes),
before rounding, independently for the two families. Report every piece and
filter choice; per-piece byte passes are diagnostic, not post-result subsets.
If no family passes, BYTE_GATE_MISS and no ace-core timed command. Full-codec
crown remains unestablished irrespective of this intermediate outcome.

One owned C4 SPOT VM with the unchanged owner-token/deletion protections,
aceapex-bench/europe-west1-b, pinned Ubuntu22.04, <=2h DELETE, 30-GiB boot disk,
no service account/scopes, attempt estimate <=US$2. Main source and this sole-file
calibration commit must be durable before any main build/probe. No own Silesia
input or speed measurement in cloud. Preserve artifacts before deleting only
this VM; confirm disk/VM absence and record allocation/cost estimate.

Optional architectural PMU uses actual known-answer positive control, checksum
549755289600/iterations1048576/count>0 before the 21-cell instruction grid.
If unavailable, skip all cells with null actual counts/decoded bytes and a
separate planned 64-MiB budget. Otherwise count all selected full readers on C4
CPU0, one verified warmup, 64-MiB ORIGINAL-byte budget per cell. All CRCs/parsing/
models/libsais workspace/inverse transforms/release are inside counts; byte
comparison outside. Codec failures take priority over counter unavailability.
Counts remain diagnostic, never a cloud speed ranking or ace-core proxy.

### Conditional whole-decoder ace-core judge

Only full-byte-admitted families proceed. Same host/CPU0/nice0/one thread/RAM,
unchanged OVH exclusive flock, quiet admission, start/end load/process/procstat
receipts and per-LOADED-repeat three-attempt rules. No build under the lock.
Reuse exact pinned H21 known-answer source/receipts through the approved legacy
proof mode, plus S0 full-reference packet bindings; do not reopen or retime
Silesia. Prospective ancestry clean base c068 -> this main CAL -> C4 source ->
current host source remains mandatory; old research ancestry is not restored.

Seven full-bsc A/A controls x3 passes must be strictly <5% before primary pairs.
Then three round-robin passes over all seven pieces and admitted families:
forward/reverse/rotate-half, alternating paired order. One verified warmup and
64-MiB ORIGINAL-byte budget per cell. Caller output is correctly sized/warmed
outside both timers; full actual reader parsing/integrity, every per-call
allocation/model/library workspace/undo/release is timed, including bsc's full
block-info/decompress/checks. Original byte comparison/SHA stays outside, while
the format's integrity checks stay inside. Never reuse entropy_ns as whole time;
use archive_ns. Retake only LOADED attempts, never CLEAN or correctness errors.

For each family take the exact ratios of three-pass median bsc/own times.
Eligible needs all seven ratios>=0.95; select maximum exact product across
eligible admitted families, ties total frame bytes then EntropyID. HIT requires
selected product>1; otherwise SPEED_MISS (including no eligible family). Report
unconstrained diagnostic geometric ratios, per-piece minima, both fixed-batch
and original-volume aggregates and absolute full-reader MB/s. No snapshot or
default ACEAPEX format change is part of this research.

Checkpoint results in working draft PR #62 only: curated table, forecast/fact,
source and relative path/size/SHA256 manifest. Full logs/inventories are private
yasha-context/crown2-bwt/evidence/h23/ with the identical safe manifest. No merge,
external post, new own inverse, or own candidate Silesia run here.

## H23 cloud fact — before ace-core judge, 2026-11-29 UTC

Preregistration 2adc227 preceded source 41c9dea and all main builds/probes.
Saved-artifact audit/method PASS: 21selected restorations, 42candidate/skip
bindings, exact full-frame choice/ties, all S0 baseline packet SHAs unchanged.
Own V3=12,423,248 B / bsc 12,266,900 (+1.2745518%): MISS. Own QF=11,955,053 B
(-2.5421826%): PASS exact 12,328,234-B ceiling. Only QF is speed-admitted.
Forecast byte admission 60% HIT; best complete-byte interval [10.7M,13.0M] at 65%
HIT. Conditional speed 20%, joint 12%, diagnostic speed interval 60% PENDING.
All 21 real C4 counts available; full-decoder own QF/bsc 203.978901/135.014692
instructions/B are diagnostics, not ace-core speed or a whole-Silesia crown.

VM and disk deletion confirmed; allocation 280.902127s / 0.078028368611111111h,
partial retained-price estimate US$0.02669525259614690. Artifact SHA256
9f8953dcd30b89631fe233392be1939c80bb290ffc7b6cfd47345a5cd2b6f3b8.
Full cloud logs private yasha-context/crown2-bwt/evidence/h23/,
commit 69cb81e919de57d16dbe0f0ecc7b3c80016bf5e8. Cloud-stage shared manifest SHA
bd4a967d9d15f1e706e237e9d2ea160a6de619eac8b3fd88c603f2bb14eedc30.
No own Silesia candidate ran. This checkpoint precedes any H23 host timer.

## H23 final fact — independent ace-core judge, 2026-11-29 UTC

QF full archives 11,955,053 B versus bsc 12,266,900 B: BYTE_PASS (-2.5421826%).
V3 full 12,423,248 B: byteMISS (+1.2745518%), never timed. On ace-core EPYC 4344P,
CPU0/nice0/one thread/RAM, three paired passes, QF geometric own/bsc throughput
(t_bsc/t_own)=0.577137517; minimum 0.512854254: SPEED_MISS. Both product>1 and
all-piece>=0.95 conditions fail. Original-volume own/bsc 48.993012/86.735387 MB/s;
seven equal 64-MiB batches 49.598060/88.619748 MB/s. This establishes no Silesia
crown. No own Silesia candidate was run.

A/A maximum 2.596767% (<5%), all 42 pairs and 84 selected timed commands verified
CLEAN; 0 LOADED/WAITING/ERROR, 0 timed retakes. Actual external OVH flock records,
start/end load and observational other-core deltas, exact source/input/binary/
packet/native stdout bindings were independently checked. Legacy H21 known answer
was reused through fixed 18ee/5a/e77 proof, not retimed. Host source 63487df;
cloud source 41c9dea; pre-run main CAL 2adc227. Auditor b577b9c COMPLETE agrees with
controller. Its initial aa1a7f0 ERROR from rejecting the collector's PID0 ancestry
sentinel is retained; only the read-only format check changed, with no new timers
or changes to foreign-positive PID/load/score criteria.

Forecasts: byte admission 60% HIT; best-byte interval [10.7M,13.0M] at 65% HIT;
conditional speed 20% MISS; joint 12% MISS; diagnostic geometric interval
[0.70,1.15] at 60% MISS. Actual selected BWT input 38,344,191 B is only 8.580325%
smaller, outside the speed model's 10--21.49% assumption. Only text_en selected
dictionary; x86 selected E8/E9; other five selected Plain. x86 saves 366,937 B of the
net 311,847 B archive saving; other pieces collectively add 55,090 B. Whole-reader
measurements do not identify a single causal phase; no decomposition is claimed.

All host/raw/failed-and-corrected analysis evidence is private context
commit 5773de294ae0385068a6e0248bb347dcb44ad736, crown2-bwt/evidence/h23/.
Shared manifest SHA256 368350d521d56ac49eb41d9f42de81e05bca2791f2b44b4c8991a66226f53088.
Both owned cloud VMs/disks absent; combined S0+main allocation 0.130905943611111111h,
partial retained-price estimate US$0.05097939396025268, not an invoice/full meter.
H2.1 MISS and old forecasts remain unchanged; main H23 target uses libsais both
ways and never links the old own inverse.

## CROWN-2 probability ledger cadence through H23

The first 20 unique ChatGPT probability events were registered by S0; 16 had
outcomes then (8 HIT / 8 MISS), Brier 1071/16000=0.0669375. Through main H23 there
are 25 registered, 21 resolved (10 HIT / 11 MISS), 3 conditional NOT_EVALUATED and 1
original three-week Crown event PENDING. Exact resolved Brier sum 17679/10000,
mean 5893/70000=0.084185714286. FORECAST_LEDGER.json records sources, probabilities,
outcomes and deduplication. Ranges without probability are not scored; the
restated original H22 joint 15% is counted once. Related events are dependent;
this small ledger is not a general calibration guarantee. Claude's owner-supplied
forecasts are separate and unchanged; no automatic minus-15-p.p. adjustment.

## H2.4 — spend the DEV-2 byte budget on a faster entropy reader

| Task | Forecast and decision |
| --- | --- |
| H2.4 | Опора: accepted H2.3 QF 11,955,053 B and 48.993 MB/s, bsc 0e0 12,266,900 B and 86.735 MB/s on DEV-2, plus H23 complete-reader instructions and H22b open-model overhead. Потолок: 311,847 extra complete bytes (2.54218% of bsc), or 0.05948 bits/original byte, and 5–15% modeled whole-reader speedup when applicable. Вероятность: 75% a portfolio using at least one new entropy frame admits, 40% conditional on new admission the chosen portfolio confirms >=5% whole-reader speedup against QF, 30% joint. Убийственный критерий: no acceptable novel portfolio or no confirmed >=5% QF speedup. Правило подсчёта: constrained minimum of the sum of original-volume median decode times, exact full bytes <=12,266,900, with independent paired confirmation against QF and bsc. |

Yakov and CROWN-2 use this gate to decide whether to keep a faster entropy path for the next DEV-2 iteration. The historical inverse BWT and reference library remain unchanged. No own Silesia work is in scope. The bsc cap refers to the seven complete bsc 0e0 packets from H23 on DEV-2. Both decode axes are published for the selected portfolio.

Fixed options per piece are retained QF, retained V3 (256/5), and QF4/QF6. QF4 and QF6 keep the QF first-seen alphabet, four lanes, lengths, rank prefixes, adaptation, chunking and outer BWT/preprocessors. For future-rank exponent q=floor(log2(rank)) >=4 or >=6 respectively, replace its q adaptive rank suffix bits with one uniform 2^q-way rANS12 symbol. Prefix and rank means still update. Lower exponents use the same adaptive binary suffix and high-exponent nodes are no longer consulted. Separate payload and complete-archive entropy IDs enforce compatibility. Every selected frame is the smallest complete one among Plain, E8/E9 and Dictionary as in H23 (filter-ID tie). Retained legacy archives/methods are SHA-bound to H23. No feasibility from a payload-only comparison or from C4 speed.

Numerical model: replacing four to seven dependent rANS binary steps with one update on selected runs may remove about 10–25% of entropy phase work if they account for that fraction of the serial updates. If entropy is about 50–60% of whole-reader time (bsc phase prior, unknown for QF), this gives about 5–15% whole-reader throughput headroom. Old suffix probabilities are unknown; if selected bits are within 0.05–0.20 bits/bit of uniform and cover 4–12M bit events, the rough penalty is 25,000–300,000 bytes. Correlation and input dependence could exceed this heuristic; exact complete bytes decide admission. One additional QF byte is charged even when it is a metadata byte. An option is speed-admitted only if its frame bytes plus the minimum bytes for every other piece fit the exact cap.

C4 SPOT, project aceapex-bench, existing controller, one owned VM, <=2h DELETE and partial estimate <=US$2. Record all controls, elapsed allocation, artifact hash and instance/disk absence. Compile and run deterministic/C4 byte and roundtrip controls only, with archived outputs and known q/rank vectors, explicit bypass thresholds, bytes at tails and corruption/truncation checks. Pin H23 retained QF/V3/bsc packets, prerequisites, source and inputs. Require at least one actual new compressed bypass-path fixture. Keep all attempts and inventories private. Every chosen frame must decode to the input byte-for-byte on C4 and on the host; malformed bounds/state and framing must reject.

On ace-core CPU0, nice0, one thread, RAM, same complete-reader scope (all real format CRCs, libsais workspace, inverse transform and release), three paired medians under OVH-BENCH, at least 64 MiB decoded per cell and unchanged load rules. Check A/A strictly <5% first, retained known Silesia bsc proof instead of a rerun. Score only feasible options. Enumerate complete seven-piece portfolios and choose minimum exact sum of medians normalized to original volume, ties fewer bytes then canonical role IDs. This is a finite tested set. Independently confirm the selected portfolio against retained QF and bsc with new paired commands. Confirm gain iff total reference QF time divided by selected time >=21/20. If selection is all QF or confirmation fails, record MISS and retain QF. Evaluate conditional forecast when new bytes admit. H2.3 remains accepted.

### H24 legacy executable confirmation, prospective diagnostic

| Task | Forecast and decision |
| --- | --- |
| H2.4-legacy | Опора: H24 exact legacy packet SHAs passed, but rebuilt QF retired 224.997 instructions/original byte versus 203.979 in the retained H23 C4 build; V3 was unchanged in that metric. Потолок: compare the selected complete DEV-2 portfolio under the original 12,266,900 B cap, against the exact H23 QF reader and the retained QF packets. Вероятность: 30% conditional on the primary H24 result being HIT that the same selected portfolio sustains at least 5% throughput gain against the exact H23 binary. Убийственный критерий: no adoption as an improvement over H23 if the independent legacy gain is <21/20. Правило подсчёта: three fresh paired 64 MiB decode batches per piece under OVH-BENCH, compare exact sums of median batch ns/repeats, reference divided by selected. |

This follow-up runs only after the primary outcome, only for a primary HIT, and uses exactly its chosen packets and source. H23 source 41c9dea, archived complete artifact SHA256 9f8953dcd30b89631fe233392be1939c80bb290ffc7b6cfd47345a5cd2b6f3b8, probe SHA256 3fafe1c38d320465d6e3bb29a47759406241cd8c52b8d479974f386161cc1e68, and the matching side-by-side baseline DSO. Match the archived artifact inventory and H24/H23 output SHA before enabling timers. This is a distinct binary comparison, with the completed primary control retained. Keep byte comparison outside the timer and the real reader checks inside. No Silesia candidate. This check preserves the primary forecast and scoring; it adds an adoption gate against mistaking a rebuilt baseline slowdown for a codec gain.

### H24 fact

Strict novel byte admission HIT. Primary speed HIT and legacy confirmation HIT. Details and saved evidence are in evidence/h24/RESULTS.md. Ledger resolves 25 events.
