[written by ChatGPT (AI) at the author's request; checked by the author]

# CROWN-2 H2.1 saved-data report

| Scope | Status |
|---|---|
| Saved-data audit | COMPLETE |
| H2.1 inverse BWT | MISS |
| H2.2 entropy | NOT RUN |
| H2.3 block/chain tuning | NOT RUN |
| Whole-codec crown | NOT ESTABLISHED |

Measured scope: ace-core EPYC 4344P, one pinned CPU, RAM inputs; complete inverse phase. BWT packet bytes include the container and side indices, but contain an **uncompressed** BWT. These are neither final compressed-archive bytes nor whole-codec speeds.

Selection uses exact fractions before rounding: product of the seven ratios of three-pass reference/candidate lane medians. Threshold: product ≥ (3/2)^7 and every piece ≥ 0.95. Exact ties use total packet bytes, then K, then prefetch off.

Method gates: cloud PASS; known-answer PASS; A/A PASS.

Known-answer trial 1: 50266774 B; median 74.635295 MB/s; accepted=true.

Maximum A/A relative difference: 0.957860%.

| K | Prefetch | BWT packet B: own / bsc | Fixed-batch MB/s: own / bsc | Geometric phase ratio | Minimum piece ratio |
|---:|---:|---:|---:|---:|---:|
| 1 | 0 | 41943292 / 41943460 | 71.921964 / 268.315769 | 0.250278206 | 0.141896 |
| 1 | 1 | 41943292 / 41943460 | 68.227381 / 270.847133 | 0.233134730 | 0.127619 |
| 4 | 0 | 41943376 / 41943460 | 157.328078 / 270.470759 | 0.566643203 | 0.373757 |
| 4 | 1 | 41943376 / 41943460 | 155.542338 / 269.700654 | 0.559663341 | 0.346601 |
| 8 | 0 | 41943488 / 41943460 | 191.310990 / 269.019272 | 0.716817279 | 0.508282 |
| 8 | 1 | 41943488 / 41943460 | 187.977117 / 268.675684 | 0.721419601 | 0.544940 |
| 16 | 0 | 41943712 / 41943460 | 197.519797 / 269.108434 | 0.731902165 | 0.514851 |
| 16 | 1 | 41943712 / 41943460 | 196.067526 / 270.303260 | 0.691944768 | 0.448297 |
| 32 | 0 | 41944160 / 41943460 | 196.424888 / 268.995892 | 0.698070964 | 0.456560 |
| 32 | 1 | 41944160 / 41943460 | 230.404130 / 268.212243 | 0.797615311 | 0.474972 |

Aggregate MB/s = (7 × 64 MiB) / sum of the seven lane median times. All 70 piece/configuration rows and native pass times are in `TABLE.csv`.

| K | Prefetch | Original DEV-2 volume MB/s: own / bsc |
|---:|---:|---:|
| 1 | 0 | 66.053201 / 233.207755 |
| 1 | 1 | 62.928390 / 234.732933 |
| 4 | 0 | 137.945524 / 234.877759 |
| 4 | 1 | 136.257638 / 234.123265 |
| 8 | 0 | 163.812941 / 233.487336 |
| 8 | 1 | 159.172687 / 233.371990 |
| 16 | 0 | 170.310080 / 233.926376 |
| 16 | 1 | 174.106954 / 234.627729 |
| 32 | 0 | 173.888035 / 233.234615 |
| 32 | 1 | 209.281556 / 232.737585 |

Original-volume aggregate = 41,943,040 B / sum of the seven median batch times divided by their repeat counts. This retains the original 8/4 MiB piece weights. Neither aggregate changes primary equal-piece geometric-mean selection.

Selected K=32, prefetch=1. H2.1 forecast: Claude 55%, ChatGPT 20%; fact: geometric ratio 0.797615311, minimum piece 0.474972, **MISS**.

| Piece | BWT packet B: own / bsc | MB/s: own / bsc | Phase ratio | Own table / walk µs per piece |
|---|---:|---:|---:|---:|
| d2_text_en | 8388768 / 8388668 | 167.082073 / 189.366737 | 0.882320 | 21255.886750 / 27094.614625 |
| d2_text_src | 8388768 / 8388668 | 177.764581 / 194.268355 | 0.915047 | 20242.838625 / 25093.461875 |
| d2_x86 | 8388768 / 8388668 | 172.693101 / 155.283484 | 1.112115 | 20094.123500 / 26591.539625 |
| d2_table_sdf | 4194464 / 4194364 | 313.609768 / 660.270010 | 0.474972 | 4546.521500 / 8827.631312 |
| d2_table_db | 4194464 / 4194364 | 298.335935 / 365.881514 | 0.815389 | 5198.207688 / 8863.722750 |
| d2_image | 4194464 / 4194364 | 330.511323 / 354.849692 | 0.931412 | 3846.851500 / 8849.376438 |
| d2_xml | 4194464 / 4194364 | 292.906116 / 461.921458 | 0.634104 | 5471.580062 / 8847.787500 |

Own table/walk subdivisions are diagnostic medians normalized by each cell’s fixed repeat count. They are not compared with the complete bsc phase.

Attempts: 465 timed commands; 477 receipted attempts; CLEAN 465, LOADED 0, WAITING 12, ERROR 0. 0 cells had timed retakes; 0 timed repetitions were retaken. 12 pair interruptions across 12 pairs; 4 admission-wait observations. 0 attempt folders lack final receipts.

Every LOADED/WAITING/ERROR record is retained and counted. ERROR is never reinterpreted as load or accepted data. Per-cell counts are in `analysis.json`.

Source: harness `18ee35e35528b8dd476fee6ef654f83463528b12`, cloud `408ddee4ca4f8777eef1c95c5d39e3312e85c28d`, preregistration `5a3d21d6b9765dc8cf7f00090e135f71a6324b8d`.
Source blob hashes, binary/input/packet hashes and the full saved-file SHA inventory are in `analysis.json` and `SHA256SUMS.txt`.


Instruction metadata correction: the optional H21 perf CSV says `<not supported>`
despite exit 0. Counters were UNAVAILABLE; no instruction number is claimed.
The byte/round-trip gates and ace-core timings above remain unchanged.

Cloud allocation: 0.0686773722 VM-hours. Estimated infrastructure plus artifact
payload egress: US$0.02844694, not a billing invoice or full network meter.
Full logs/inventories are retained in private yasha-context at
`crown2-bwt/evidence/h21/`; the public artifact list is `MANIFEST.json`.
