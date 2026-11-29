[written by ChatGPT (AI) at the author's request; checked by the author]

# CROWN-2 H2.4 — spend archive bytes for entropy speed

The strict cap is 12,266,900 B for the seven DEV-2 pieces. The independent C4 audit passed all 35 selected round trips, 84 candidate or skip bindings and all 21 retained packet SHAs. All 28 own per-piece options can belong to a feasible portfolio.

| Whole family | Full bytes | Below bsc cap | C4 instructions/original B |
| --- | ---: | --- | ---: |
| own-v3 | 12,423,248 | no | 259.473 |
| own-qf | 11,955,053 | yes | 224.997 |
| own-qf4 | 11,980,302 | yes | 209.353 |
| own-qf6 | 11,955,683 | yes | 211.418 |

The smallest possible portfolio costs 11,947,465 B. C4 counted a fixed 64 MiB original-byte budget per piece. The same QF archives retired 224.997 instructions per original byte in the H2.4 build and 203.979 in H2.3. A separate preserved-executable control checks the observed gain.

**ace-core primary status COMPLETE**
AMD EPYC 4344P, CPU0, nice0, one thread, RAM, original-volume weighted whole-reader medians. Actual format checks, BWT inverse and temporary workspace are inside the timer. Timed calls are under OVH-BENCH.

A/A maximum 0.7513%. Attempt receipts by status {'CLEAN': 252}.

Selected 11,998,301 B from 15,635 feasible portfolios among 16,384 enumerated. This adds 43,248 B over H2.3 QF, leaving a 268,599 B margin to bsc.

| DEV-2 piece | Selected entropy | Full frame B |
| --- | --- | ---: |
| d2_text_en | own-qf4 | 1,852,368 |
| d2_text_src | own-qf4 | 1,481,319 |
| d2_x86 | own-qf4 | 3,427,884 |
| d2_table_sdf | own-v3 | 236,875 |
| d2_table_db | own-qf4 | 1,424,354 |
| d2_image | own-qf4 | 2,838,483 |
| d2_xml | own-v3 | 737,018 |

| Independent confirmation reference | Selected MB/s | Reference MB/s | Selected/reference D |
| --- | ---: | ---: | ---: |
| own-qf | 54.969 | 46.029 | 1.194239× |
| bsc | 54.826 | 86.794 | 0.631679× |

Primary criterion versus rebuilt QF HIT.

Preserved H23 executable confirmation HIT. Keep the selected entropy portfolio as a DEV-2 research candidate.

The selected portfolio decoded at 54.991 MB/s against 49.137 MB/s for the exact preserved H2.3 QF executable, a 1.119126-fold gain across 21 fresh pairs. The two host series retained 294 CLEAN commands with zero retakes.

| Registered event | Probability | Fact |
| --- | ---: | --- |
| At least one new entropy option admits | 75% | HIT |
| 5% gain conditional on new byte admission | 40% | HIT |
| Joint byte and primary speed criterion | 30% | HIT |
| Legacy H23 executable control, conditional on primary HIT | 30% | HIT |

C4 allocation 736.702257 s. Partial public-price estimate US$0.052462. Deletion of the instance and boot disk confirmed.

The first launch stopped at a pre-execution shell guard that used early-exiting grep with pipefail. The private copy uses a full-read exact match. The next launch stopped before timing because the retained TurboBench path was unset in the isolated checkout. Both receipts are retained. The scored launch used the bound historical paths and committed sources.

The manifest binds retained raw logs in the private context. This result covers DEV-2.
