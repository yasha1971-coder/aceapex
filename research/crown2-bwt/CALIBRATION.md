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
