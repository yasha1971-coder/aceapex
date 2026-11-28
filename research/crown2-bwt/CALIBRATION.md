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
