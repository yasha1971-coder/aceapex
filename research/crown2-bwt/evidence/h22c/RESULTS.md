[written by ChatGPT (AI) at the author's request; checked by the author]

# CROWN-2 H22c: saved C4 entropy-v3 byte/instruction gate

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

| Token chunk | Front groups | Update shift | Own packet B | QLFC packet B | Own/QLFC | Byte gate | Pieces ≤+0.5% | Own RAW pieces | Instructions/B: own / QLFC |
|---:|---:|---:|---:|---:|---:|---|---:|---:|---:|
| 65536 | 16 | 5 | 12908520 | 12265603 | 1.052416257 | MISS | 0/7 | 0/7 | 226.422476 / 98.024767 |
| 65536 | 16 | 7 | 12908874 | 12265603 | 1.052445118 | MISS | 0/7 | 0/7 | 226.418865 / 98.024767 |
| 65536 | 256 | 5 | 12861691 | 12265603 | 1.048598344 | MISS | 1/7 | 0/7 | 226.411448 / 98.024767 |
| 65536 | 256 | 7 | 12897088 | 12265603 | 1.051484220 | MISS | 0/7 | 0/7 | 226.420551 / 98.024767 |

QLFC seven-piece reference: **12,265,603 B**; any drift is a method error.

Instructions/B, when available for all seven pairs of a configuration, use seven fixed 64 MiB cell budgets. Original-volume 41,943,040-byte weighted aggregates are also preserved as exact fractions in `analysis.json`. Partial counter coverage is not silently averaged.

All 35 packet rows, per-piece ratios, raw modes and instruction fractions are in `TABLE.csv`. Counter availability: AVAILABLE (35/35). Instruction grid: COMPLETE; skipped cells: 0. Unavailable values remain null, never zero. Skipped cells report no executed decoded-byte budget; the planned 64 MiB budget is a separate field.

Counter admission requires a native known-answer control and an actual positive instruction count. Exit status zero alone is insufficient. This cloud gate supplies no ace-core speed HIT/MISS.

Source `817538d1b17664595dae0f2e8b8d43fb6f335095`; pre-run H22c calibration `488f5dad1ed74c9eeb8c50294256c4f555ce17bb`; LOCK SHA256 `b4f7d213e947a25c244c6ec192b44b06ef85e2b27fa6559454544bd4d3f1030b`.
Packet, restoration, binary, metadata and command-log SHA256 values are audited in `analysis.json` and `SHA256SUMS.txt`. The source-archive SHA is a saved transport binding; source.tar is outside this retained artifact.


H22c forecast versus fact (sole-file registration before the first build/probe):
byte admission 15%: MISS; conditional ace-core speed 20%: NOT EVALUATED;
joint event 3%: MISS by density; best ratio in [1.03,1.12] at 60%: HIT;
best-by-bytes instructions/B in [120,240] at 60%: HIT; genuine PMU admission
at 95%: HIT. Original H2.2 Claude 30% / ChatGPT 15% forecasts stay unchanged.

Best complete entropy packet sum: 12,861,691 B versus QLFC 12,265,603 B,
+4.8598344% (groups=256, shift=5). Exact admission ceiling is 12,326,931 B:
534,760 B still separate this result from admission. The family removed
484,531 B from H22b best, approximately 44.84% of its excess; that is inside
the registered central model but insufficient for the byte gate. One piece
passes individually; no post-result subset changes the aggregate decision.

All 35 representations restored identical BWT and original SHA256. Controls
44 own / 11 QLFC / 12 explicit ANS passed, including known model arithmetic,
RAW tie and corruption rejection. All 35 instruction cells have real positive
PMU counts; the known-answer control counted 6,291,714 instructions.
Best-density own/QLFC 226.411448/98.024767 instructions/B is a C4 diagnostic,
not ace-core speed. No ace-core entropy timer ran; no speed verdict is claimed.
H2.1 remains MISS, and bsc inverse BWT was not changed or retimed.

Cloud allocation: 265.54796 seconds, 0.073763322222222222 VM-hours;
estimated infrastructure plus artifact-payload egress US$0.03423392428214691.
This uses retained quoted public prices and is not an invoice/full network meter.
VM and boot-disk absence were confirmed. Candidate Silesia remains unevaluated.
Full logs/inventories are private yasha-context/crown2-bwt/evidence/h22c/;
the open PR contains only this table/report and the identical safe MANIFEST.json.
