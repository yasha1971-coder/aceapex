[written by ChatGPT (AI) at the author's request; checked by the author]

# CROWN-2 H22b: saved C4 entropy-v2 byte/instruction gate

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

| Token chunk | Contexts | Prior tokens | Own packet B | QLFC packet B | Own/QLFC | Byte gate | Pieces ≤+0.5% | Own RAW pieces | Instructions/B: own / QLFC |
|---:|---:|---:|---:|---:|---:|---|---:|---:|---:|
| 16384 | 16 | 0 | 13884806 | 12265603 | 1.132011692 | MISS | 0/7 | 0/7 | 141.640082 / 98.024767 |
| 16384 | 16 | 64 | 13404395 | 12265603 | 1.092844355 | MISS | 0/7 | 0/7 | 151.055869 / 98.024767 |
| 16384 | 32 | 0 | 14004527 | 12265603 | 1.141772402 | MISS | 0/7 | 0/7 | 147.671829 / 98.024767 |
| 16384 | 32 | 64 | 13432380 | 12265603 | 1.095125939 | MISS | 0/7 | 0/7 | 164.580492 / 98.024767 |
| 65536 | 16 | 0 | 13501074 | 12265603 | 1.100726479 | MISS | 0/7 | 0/7 | 133.459878 / 98.024767 |
| 65536 | 16 | 64 | 13346222 | 12265603 | 1.088101580 | MISS | 0/7 | 0/7 | 135.100631 / 98.024767 |
| 65536 | 32 | 0 | 13583953 | 12265603 | 1.107483505 | MISS | 0/7 | 0/7 | 135.290798 / 98.024767 |
| 65536 | 32 | 64 | 13381791 | 12265603 | 1.091001478 | MISS | 0/7 | 0/7 | 138.779580 / 98.024767 |

QLFC seven-piece reference: **12,265,603 B**; any drift is a method error.

Instructions/B, when available for all seven pairs of a configuration, use seven fixed 64 MiB cell budgets. Original-volume 41,943,040-byte weighted aggregates are also preserved as exact fractions in `analysis.json`. Partial counter coverage is not silently averaged.

All 63 packet rows, per-piece ratios, raw modes and instruction fractions are in `TABLE.csv`. Counter availability: AVAILABLE (63/63). Instruction grid: COMPLETE; skipped cells: 0. Unavailable values remain null, never zero. Skipped cells report no executed decoded-byte budget; the planned 64 MiB budget is a separate field.

Counter admission requires a native known-answer control and an actual positive instruction count. Exit status zero alone is insufficient. This cloud gate supplies no ace-core speed HIT/MISS.

Source `c688ace4cd7b47e9696e4696dff826ccecce971e`; pre-run H22b calibration `192d4caf3604234329d83508ebf1619736c2d8a5`; LOCK SHA256 `b4f7d213e947a25c244c6ec192b44b06ef85e2b27fa6559454544bd4d3f1030b`.
Packet, restoration, binary, metadata and command-log SHA256 values are audited in `analysis.json` and `SHA256SUMS.txt`. The source-archive SHA is a saved transport binding; source.tar is outside this retained artifact.


H22b forecast versus fact (registered before the first probe): byte admission
20%: MISS; speed conditional on admission 50%: NOT EVALUATED; joint event 10%:
MISS by density; best ratio in [1.02,1.08] at 60%: MISS; genuine PMU admission
at 95%: HIT. Original H2.2 forecasts Claude 30% / ChatGPT 15% stay unchanged.
The best full entropy packet sum is 13,346,222 B versus 12,265,603 B QLFC,
+8.8101580%, above the exact +0.5% gate. No ace-core entropy timer ran.

Method controls 88 own / 11 reference / 24 explicit ANS all passed. All 63
actual packet representations restored identical BWT and original bytes.
All 63 instruction cells have real positive PMU counts. Best-density own
135.100631 versus QLFC 98.024767 instructions/B is a C4 diagnostic, not an
ace-core speed measurement. The compact model remains more expensive here.

Cloud allocation: 354.004384 seconds, 0.098334551111111111 VM-hours;
estimated infrastructure plus artifact-payload egress US$0.05643694414648245.
This is a partial public-price estimate, not an invoice or full network meter.
VM and boot-disk absence were confirmed. No candidate Silesia run occurred.
Full logs and inventories are retained only in private
yasha-context/crown2-bwt/evidence/h22b/. The public and private MANIFEST.json
are byte-identical path/size/SHA256 bindings and contain no log contents.
