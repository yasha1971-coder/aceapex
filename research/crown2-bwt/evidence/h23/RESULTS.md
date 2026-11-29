[written by ChatGPT (AI) at the author's request; checked by the author]

# CROWN-2 H23: independent saved whole-reader host audit

STATUS: COMPLETE

Measured scope: ace-core AMD EPYC 4344P, CPU0, one thread, RAM inputs;
seven fixed DEV-2 pieces, three paired round-robin passes. Every actual complete
decoder call includes integrity/parsing, entropy models, libsais workspace/inverse,
inverse preprocessing and release. Byte equality is outside the native timer.

| Piece | Own / bsc B | Own / bsc MB/s | Own/bsc throughput (t_bsc/t_own) | Filter |
|---|---:|---:|---:|---|
| d2_text_en | 1853579 / 1841870 | 56.822525 / 96.988143 | 0.585870840 | 2 |
| d2_text_src | 1480401 / 1479906 | 65.372587 / 122.593102 | 0.533248494 | 0 |
| d2_x86 | 3430509 / 3797446 | 33.244014 / 56.065042 | 0.592954409 | 1 |
| d2_table_sdf | 234779 / 238876 | 216.930157 / 317.914306 | 0.682354186 | 0 |
| d2_table_db | 1422247 / 1422800 | 46.439371 / 83.879056 | 0.553646797 | 0 |
| d2_image | 2814483 / 2778514 | 24.723591 / 48.207830 | 0.512854254 | 0 |
| d2_xml | 719055 / 707488 | 86.445885 / 145.471734 | 0.594245237 | 0 |

QF geometric own/bsc throughput ratio (t_bsc/t_own): **0.577137517**; minimum piece: **0.512854254**; verdict **MISS**.
Selection uses the exact product and every-piece >=19/20 guard before rounding.

| Aggregate | Own MB/s | bsc MB/s |
|---|---:|---:|
| Seven equal 64-MiB original-byte batches | 49.598060 | 88.619748 |
| Original 41,943,040-byte piece volume | 48.993012 | 86.735387 |

A/A maximum relative difference: 2.596767%; strict <5% PASS.
| Preregistered event | Probability | Fact |
|---|---:|---|
| ace-core speed HIT conditional on byte admission | 20% | MISS |
| joint full-byte and ace-core speed HIT | 12% | MISS |
| largest byte-admitted geometric speed ratio in [0.70,1.15] | 60% | MISS |

Attempts retained: {"CLEAN": 84, "ERROR": 0, "LOADED": 0, "WAITING": 0}; timed attempts 84. Only CLEAN receipts are selected.
All native streams, boundaries, source identities and actual external OVH FLOCK records are checked.
Other-core utilization is observational and never decides inclusion.
The H21 known-answer proof is reused through its original SHA-bound logs; no Silesia rerun.
This DEV-2 result establishes no whole-Silesia crown. Full raw logs/inventories stay private.
Host source 63487dfade159733e0d142fd00ca168548d9fa69; cloud source 41c9dea60f9fd8046467b6346411e17392a37a7e; calibration 2adc227bf3381ffc6f48a1bdfc6f341c5c5625eb.


Complete-byte family comparison:

| Family | Complete own B | Complete bsc B | Own/bsc | Byte gate | Ace-core speed |
|---|---:|---:|---:|---|---|
| Fixed V3 256/5 | 12423248 | 12266900 | 1.012745518 | MISS | NOT RUN |
| Own future-frequency-class QF | 11955053 | 12266900 | 0.974578174 | PASS | MISS |

All bytes include complete headers, libsais auxiliary indexes, dictionary and
entropy metadata/checksums. The byte-admission 60% and best-byte-interval 65%
forecasts HIT; conditional-speed 20%, joint 12% and geometric-interval 60%
forecasts MISS. No probability discount was applied. Original owner forecasts
remain recorded without reassignment.

The actual full-byte selector produced 38,344,191 B of BWT input, a 8.580325%
reduction, versus the S0 minimum-length diagnostic 32,930,272 B. It selected the
dictionary only for text_en, E8/E9 for x86, and Plain for the other five pieces.
The speed model assumed 10--21.49% input reduction; the actual 8.580325%
is outside that assumption. The whole-reader ratio also missed its registered
interval. These data do not isolate which decode phase caused the slowdown.

The x86 E8/E9 block saves 366,937 B; the net total saving is 311,847 B.
Other pieces together add 55,090 B versus bsc. This byte result does
not show a general compression benefit from the dictionary.

Forecast cadence: 25 unique ChatGPT probability events, 21 resolved (10 HIT,
11 MISS), 3 conditional NOT EVALUATED, 1 original Crown event pending. Exact
Brier sum 17679/10000, mean 5893/70000 = 0.084185714286. See FORECAST_LEDGER.json; related
component/joint events are not independent. Owner Claude forecasts are separate.

H23 S0 and main cloud allocations total 0.130905943611111111 VM-hours; partial
quoted-price infrastructure+artifact-payload estimate US$0.05097939396025268.
This is not an invoice/full network meter. Both owned VMs and boot disks were
deleted. Full raw logs/inventories/candidate packets remain private.

The first read-only auditor's PID0 sentinel check was corrected in b577b9c;
its ERROR output is retained privately. The corrected independent audit is
COMPLETE and agrees with the controller. No measurement was repeated.
No own Silesia candidate or whole-Silesia crown is established.
