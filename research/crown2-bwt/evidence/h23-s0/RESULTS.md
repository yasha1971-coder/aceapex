[written by ChatGPT (AI) at the author's request; checked by the author]

# CROWN-2 H23-S0: saved baseline and preprocessing calibration

| Scope | Status |
|---|---|
| Saved-artifact audit | PASS |
| Reversibility/method | PASS |
| Main own H23 archive/byte gate | NOT RUN |
| Speed | NOT RUN |
| Whole-codec crown | NOT ESTABLISHED |

Complete bsc 0e0 uses each original DEV-2 piece as one full block.
Its actual header and all returned bytes are included. Transformed lengths below
are pre-BWT diagnostics, **not compressed archives**. They do not select the later
complete-archive winner, establish byte admission or predict speed.

| Piece | Original B | Full bsc B | Plain B | E8/E9 B | Dictionary B | Diagnostic minimum B |
|---|---:|---:|---:|---:|---:|---:|
| d2_text_en | 8388608 | 1841870 | 8388608 | 8388608 | 4789759 | 4789759 |
| d2_text_src | 8388608 | 1479906 | 8388608 | 8388608 | 6034305 | 6034305 |
| d2_x86 | 8388608 | 3797446 | 8388608 | 8388608 | 8144663 | 8144663 |
| d2_table_sdf | 4194304 | 238876 | 4194304 | 4194304 | 3540110 | 3540110 |
| d2_table_db | 4194304 | 1422800 | 4194304 | 4194304 | 3958796 | 3958796 |
| d2_image | 4194304 | 2778514 | 4194304 | 4194304 | 4193990 | 4193990 |
| d2_xml | 4194304 | 707488 | 4194304 | 4194304 | 2268649 | 2268649 |

Complete seven-piece bsc total: **12266900 B**.
Diagnostic sum of minimum transformed lengths: **32930272 B**.

| Preregistered event | Probability | Fact | Outcome |
|---|---:|---:|---|
| diagnostic minimum transformed total in [30000000,36000000] | 75% | 32930272 | HIT |
| complete DEV-2 bsc total in [7000000,12500000] | 65% | 12266900 | HIT |
| reference-only Silesia bsc packet exactly 50266774 | 99% | 50266774 | HIT |
| all reversibility/method controls PASS | 95% | PASS | HIT |

Reference-only Silesia: exact **50,266,774 B**, fixed original SHA256
a667bac80089b3d04d5496772149e632f0758974b0579d743cd8d6e5e0d63eb2. The full packet is retained. Restored reference bytes
were hashed and checked by the producer before their deliberate transport exclusion;
this saved-data audit validates that receipt and does not claim to rehash absent bytes.
No own Silesia archive, transform selection or speed measurement ran.

Native controls: 40 libsais BWT cases, 3 strict full bsc cases, 1 explicit store
control, 39 preprocessing attempts; dictionary skips remain separately counted.
Known BWT, E8/E9 and dictionary controls and corruption rejection passed.

Source 9feb26cbf3005cb7f341bc8079ccf0a32af783f5; calibration ff15aeb168e54c5b2ca9e3201474c51169349886.
Full logs, inventories, binaries and prepared data are private evidence. The open PR
gets only this curated table/report and a shared relative path/size/SHA256 manifest.
No cloud wall-clock or instruction value is a speed claim.

All four preregistered S0 forecasts HIT: minimum transformed total in [30M,36M]
at75%, full bsc DEV-2 total in [7M,12.5M] at65%, fixed reference-only Silesia
50,266,774 B at99%, all reversibility/method controls PASS at95%.

Full bsc DEV-2 baseline is 12,266,900 B, including all seven28-byte headers.
Minimum transformed-length diagnostic is 32,930,272/41,943,040 B; the main
encoder must still select by complete own archive bytes after BWT/entropy.
S0 has no own compressed candidate, instruction ranking or speed measurement.

Cloud allocation: 190.35927 seconds, 0.052877575 VM-hours. Estimated selected
infrastructure plus artifact-payload egress US$0.02428414136410578, using retained
quoted prices; not an invoice/full network meter. VM and boot disk absence
were confirmed. Full logs/inventories and complete reference-packet hashes
remain private in yasha-context/crown2-bwt/evidence/h23-s0/. The shared safe
MANIFEST.json is byte-identical in the open PR and private context.
