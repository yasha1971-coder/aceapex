[written by ChatGPT (AI) at the author's request; checked by the author]

# CROWN-2 H2.2: saved C4 byte/instruction gate

| Scope | Status |
|---|---|
| Artifact audit | PASS |
| Correctness/complete-packet accounting | PASS |
| Aggregate +0.5% byte gate | MISS |
| Ace-core entropy speed | NOT RUN |
| H2.3 | NOT RUN |
| Whole-codec crown | NOT ESTABLISHED |

These are entropy-only packets for identical locked DEV-2 BWT bytes. Every actual frame and payload byte is charged once; common inverse-BWT side information is retained separately. C4 instruction counts are diagnostic and do not establish ace-core speed or a complete-archive crown.

Byte decisions use exact integers **200×own ≤ 201×QLFC** before rounding. At least one complete seven-piece total must pass. Per-piece passes are diagnostic.

| Token chunk | Contexts | Own packet B | QLFC packet B | Own/QLFC | Byte gate | Pieces ≤+0.5% | Own RAW pieces | Instructions/B: own / QLFC |
|---:|---:|---:|---:|---:|---|---:|---:|---:|
| 4096 | 1 | 13720477 | 12265603 | 1.118614144 | MISS | 0/7 | 0/7 | unavailable |
| 4096 | 2 | 13863602 | 12265603 | 1.130282955 | MISS | 0/7 | 0/7 | unavailable |
| 16384 | 1 | 13601923 | 12265603 | 1.108948578 | MISS | 0/7 | 0/7 | unavailable |
| 16384 | 2 | 13636824 | 12265603 | 1.111794015 | MISS | 0/7 | 0/7 | unavailable |
| 65536 | 1 | 13663830 | 12265603 | 1.113995782 | MISS | 0/7 | 0/7 | unavailable |
| 65536 | 2 | 13650148 | 12265603 | 1.112880304 | MISS | 0/7 | 0/7 | unavailable |

Instructions/B above use seven fixed 64 MiB cell budgets. Original-volume 41,943,040-byte weighted aggregates are also preserved as exact fractions in `analysis.json`. Partial counter coverage is not silently averaged.

All 49 packet rows, per-piece ratios, raw modes and instruction fractions are in `TABLE.csv`. Counter availability: UNAVAILABLE (0/49). Unavailable values remain null, never zero.

H2.2 forecasts remain Claude 30%, ChatGPT 15% for the combined density/speed event. This cloud gate alone supplies no H2.2 speed HIT/MISS.

Source `fd7b2a132244fe4bf90736e58bf91ce750172b98`; pre-run H2.2 calibration `678fe32d2ef683d978d724390527381b34bca999`; LOCK SHA256 `fecb7fb0c505dc761edd209b5fc3b60bcb0fe645581ba88df150cc9df53a3250`.
Packet, restoration, binary, metadata and command-log SHA256 values are audited in `analysis.json` and `SHA256SUMS.txt`.


H2.2 joint outcome: **MISS by density**. The best complete entropy total is
13,601,923/12,265,603 B (16384 tokens, one context), +10.8948578%, above +0.5%.
Original joint forecasts Claude 30% / ChatGPT 15% remain unchanged. The separate
25% byte-gate forecast missed; the conditional speed forecast was not evaluated.
No ace-core entropy timer ran. The best ratio is within the registered expected
1.03–1.12 range; that range is not a confidence interval.

All 49 representation round trips and controls 66/11/18 passed. The 49 instruction
attempts were UNAVAILABLE at counter setup. The old record's decoded_bytes budget
is planned: no counted repeat ran; each command completed its verified warmup.
No unavailable count is reported as zero. GCE PMU was not enabled in this attempt.

Cloud allocation: 0.0704639025 VM-hours, estimated infrastructure plus artifact
payload egress US$0.0441869989, not an invoice/full network meter. VM and boot
disk deletion were confirmed. Private C4 artifact and frozen source are retained.
Full logs/inventories are in private yasha-context/crown2-bwt/evidence/h22/.
