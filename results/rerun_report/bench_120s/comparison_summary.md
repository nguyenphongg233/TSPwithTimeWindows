# TSPTW Benchmark Comparison Summary

Generated at: `2026-12-17 21:25:29` | Output dir: `results/rerun_report/bench_120s`

## AFG (50 instances)

| Solver | Evaluated | Feasible | <= Ref/BKS | Avg Gap (%) | Avg TTB (s) | Avg Peak RAM (MB) |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| `alns_v2_120s` | 50 | 50/50 | 50/50 | -0.0001% | 0.46s | 2.80 |
| `alns_v1_60s` | 50 | 50/50 | 47/50 | +0.0008% | 2.54s | – |
| `gvns_120s` | 50 | 50/50 | 49/50 | +0.0001% | 120.01s | 1.97 |
| `gvns_60s` | 50 | 50/50 | 49/50 | +0.0001% | 1.35s | – |
| `ortools_gls_120s` | 50 | 50/50 | 32/50 | +0.1504% | 120.20s | 48.36 |

**Head-to-Head (`alns_v2_120s` vs `alns_v1_60s`)**: Win=3, Tie=47, Loss=0

| Instance | `alns_v1_60s` | `alns_v2_120s` | Ref/BKS | Outcome |
| --- | ---: | ---: | ---: | --- |
| `rbg193` | 12536 | 12535 | 12535 | **WIN** |
| `rbg233` | 14994 | 14992 | 14992 | **WIN** |
| `rbg233.2` | 14495 | 14491 | 14492 | **WIN** |

## SilvaUrrutia (125 instances)

| Solver | Evaluated | Feasible | <= Ref/BKS | Avg Gap (%) | Avg TTB (s) | Avg Peak RAM (MB) |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| `alns_v2_120s` | 125 | 125/125 | 125/125 | -0.0002% | 0.27s | 3.65 |
| `alns_v1_60s` | 125 | 125/125 | 125/125 | -0.0002% | 1.01s | – |
| `gvns_120s` | 125 | 125/125 | 119/125 | +0.0027% | 120.02s | 2.48 |
| `gvns_60s` | 125 | 125/125 | 118/125 | +0.0031% | 2.85s | – |
| `ortools_gls_120s` | 125 | 25/125 | 5/125 | +1.6815% | 120.27s | 57.84 |

**Head-to-Head (`alns_v2_120s` vs `alns_v1_60s`)**: Win=0, Tie=125, Loss=0

## Dumas (135 instances)

| Solver | Evaluated | Feasible | <= Ref/BKS | Avg Gap (%) | Avg TTB (s) | Avg Peak RAM (MB) |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| `alns_v2_120s` | 135 | 135/135 | 135/135 | +0.0000% | 0.00s | 2.74 |
| `alns_v1_60s` | 135 | 135/135 | 135/135 | +0.0000% | 0.01s | – |
| `gvns_120s` | 135 | 135/135 | 135/135 | +0.0000% | 120.01s | 2.00 |
| `gvns_60s` | 135 | 135/135 | 135/135 | +0.0000% | 0.01s | – |
| `ortools_gls_120s` | 135 | 134/135 | 116/135 | +0.0348% | 120.23s | 48.99 |

**Head-to-Head (`alns_v2_120s` vs `alns_v1_60s`)**: Win=0, Tie=135, Loss=0

## GendreauDumasExtended (130 instances)

| Solver | Evaluated | Feasible | <= Ref/BKS | Avg Gap (%) | Avg TTB (s) | Avg Peak RAM (MB) |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| `alns_v2_120s` | 130 | 130/130 | 129/130 | +0.0083% | 0.79s | 2.75 |
| `alns_v1_60s` | 130 | 130/130 | 130/130 | +0.0000% | 0.39s | – |
| `gvns_120s` | 130 | 130/130 | 130/130 | +0.0000% | 120.01s | 1.98 |
| `gvns_60s` | 130 | 130/130 | 130/130 | +0.0000% | 0.12s | – |
| `ortools_gls_120s` | 130 | 130/130 | 117/130 | +0.0337% | 120.23s | 48.35 |

**Head-to-Head (`alns_v2_120s` vs `alns_v1_60s`)**: Win=0, Tie=129, Loss=1

| Instance | `alns_v1_60s` | `alns_v2_120s` | Ref/BKS | Outcome |
| --- | ---: | ---: | ---: | --- |
| `n40w180.003` | 279 | 282 | 279 | **LOSS** |

## OhlmannThomas (25 instances)

| Solver | Evaluated | Feasible | <= Ref/BKS | Avg Gap (%) | Avg TTB (s) | Avg Peak RAM (MB) |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| `alns_v2_120s` | 25 | 25/25 | 25/25 | +0.0000% | 0.67s | 3.15 |
| `alns_v1_60s` | 25 | 25/25 | 25/25 | +0.0000% | 1.90s | – |
| `gvns_120s` | 25 | 25/25 | 25/25 | +0.0000% | 120.02s | 2.13 |
| `gvns_60s` | 25 | 25/25 | 25/25 | +0.0000% | 0.28s | – |
| `ortools_gls_120s` | 25 | 25/25 | 0/25 | +1.6014% | 120.24s | 52.64 |

**Head-to-Head (`alns_v2_120s` vs `alns_v1_60s`)**: Win=0, Tie=25, Loss=0

## Generated_N1000 (15 instances)

| Solver | Evaluated | Feasible | <= Ref/BKS | Avg Gap (%) | Avg TTB (s) | Avg Peak RAM (MB) |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| `alns_v2_120s` | 15 | 15/15 | 15/15 | -10.3789% | 6.33s | 9.10 |
| `alns_v1_60s` | 15 | 15/15 | 15/15 | -10.3810% | 13.91s | – |
| `gvns_120s` | 15 | 10/15 | 10/15 | -8.4160% | 120.08s | 6.81 |
| `gvns_60s` | 15 | 10/15 | 10/15 | -8.3788% | 10.47s | – |
| `ortools_gls_120s` | 15 | 0/15 | 0/15 | +0.0000% | 0.00s | 128.20 |
| `cpsat_60s` | 15 | 0/15 | 0/15 | +0.0000% | 0.00s | – |

**Head-to-Head (`alns_v2_120s` vs `alns_v1_60s`)**: Win=0, Tie=14, Loss=1

| Instance | `alns_v1_60s` | `alns_v2_120s` | Ref/BKS | Outcome |
| --- | ---: | ---: | ---: | --- |
| `n1000_wide_03` | 46561 | 46580 | 60222 | **LOSS** |

## Generated_Other (60 instances)

| Solver | Evaluated | Feasible | <= Ref/BKS | Avg Gap (%) | Avg TTB (s) | Avg Peak RAM (MB) |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| `alns_v2_120s` | 60 | 60/60 | 60/60 | -5.7633% | 2.00s | 3.16 |
| `alns_v1_60s` | 60 | 60/60 | 60/60 | -5.7633% | 1.35s | – |
| `gvns_120s` | 60 | 60/60 | 60/60 | -5.7350% | 120.02s | 2.31 |
| `gvns_60s` | 60 | 60/60 | 60/60 | -5.7326% | 3.35s | – |
| `ortools_gls_120s` | 60 | 44/60 | 44/60 | -4.4263% | 120.25s | 55.51 |
| `cpsat_60s` | 60 | 45/60 | 45/60 | -1.7306% | 12.49s | – |

**Head-to-Head (`alns_v2_120s` vs `alns_v1_60s`)**: Win=0, Tie=60, Loss=0

## XL-TSPTW (45 instances)

| Solver | Evaluated | Feasible | <= Ref/BKS | Avg Gap (%) | Avg TTB (s) | Avg Peak RAM (MB) |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| `gvns_120s` | 45 | 9/45 | 9/45 | -4.5068% | 120.02s | 479.10 |
| `ortools_gls_120s` | 45 | 0/45 | 0/45 | +0.0000% | 0.00s | 335.49 |

### XL-TSPTW Per-Instance Breakdown

| Instance | N | Ref | `gvns_120s` | `ortools_gls_120s` |
| --- | ---: | ---: | ---: | ---: |
| `xl_n1000_med_01` | 1000 | 51,127 | 47,517 (-7.06%) | INFEAS |
| `xl_n1000_med_02` | 1000 | 54,683 | INFEAS | INFEAS |
| `xl_n1000_med_03` | 1000 | 53,376 | 49,024 (-8.15%) | INFEAS |
| `xl_n1000_tight_01` | 1000 | 54,641 | 53,830 (-1.48%) | INFEAS |
| `xl_n1000_tight_02` | 1000 | 53,093 | 52,560 (-1.00%) | INFEAS |
| `xl_n1000_tight_03` | 1000 | 53,112 | 52,310 (-1.51%) | INFEAS |
| `xl_n1000_wide_01` | 1000 | 54,328 | INFEAS | INFEAS |
| `xl_n1000_wide_02` | 1000 | 53,762 | INFEAS | INFEAS |
| `xl_n1000_wide_03` | 1000 | 54,132 | 44,477 (-17.84%) | INFEAS |
| `xl_n2500_med_01` | 2500 | 136,910 | INFEAS | INFEAS |
| `xl_n2500_med_02` | 2500 | 136,002 | INFEAS | INFEAS |
| `xl_n2500_med_03` | 2500 | 140,283 | INFEAS | INFEAS |
| `xl_n2500_tight_01` | 2500 | 136,616 | 135,081 (-1.12%) | INFEAS |
| `xl_n2500_tight_02` | 2500 | 138,980 | 137,383 (-1.15%) | INFEAS |
| `xl_n2500_tight_03` | 2500 | 140,331 | 138,591 (-1.24%) | INFEAS |
| `xl_n2500_wide_01` | 2500 | 134,941 | INFEAS | INFEAS |
| `xl_n2500_wide_02` | 2500 | 136,149 | INFEAS | INFEAS |
| `xl_n2500_wide_03` | 2500 | 135,873 | INFEAS | INFEAS |
| `xl_n5000_med_01` | 5000 | 276,499 | INFEAS | INFEAS |
| `xl_n5000_med_02` | 5000 | 276,011 | INFEAS | INFEAS |
| `xl_n5000_med_03` | 5000 | 279,192 | INFEAS | INFEAS |
| `xl_n5000_tight_01` | 5000 | 282,297 | INFEAS | INFEAS |
| `xl_n5000_tight_02` | 5000 | 275,464 | INFEAS | INFEAS |
| `xl_n5000_tight_03` | 5000 | 275,427 | INFEAS | INFEAS |
| `xl_n5000_wide_01` | 5000 | 283,183 | INFEAS | INFEAS |
| `xl_n5000_wide_02` | 5000 | 279,009 | INFEAS | INFEAS |
| `xl_n5000_wide_03` | 5000 | 279,971 | INFEAS | INFEAS |
| `xl_n10000_med_01` | 10000 | 560,189 | INFEAS | INFEAS |
| `xl_n10000_med_02` | 10000 | 564,224 | INFEAS | INFEAS |
| `xl_n10000_med_03` | 10000 | 571,182 | INFEAS | INFEAS |
| `xl_n10000_tight_01` | 10000 | 556,629 | INFEAS | INFEAS |
| `xl_n10000_tight_02` | 10000 | 568,247 | INFEAS | INFEAS |
| `xl_n10000_tight_03` | 10000 | 558,816 | INFEAS | INFEAS |
| `xl_n10000_wide_01` | 10000 | 566,299 | INFEAS | INFEAS |
| `xl_n10000_wide_02` | 10000 | 566,382 | INFEAS | INFEAS |
| `xl_n10000_wide_03` | 10000 | 566,415 | INFEAS | INFEAS |
| `xl_n20000_med_01` | 20000 | 1,123,485 | INFEAS | INFEAS |
| `xl_n20000_med_02` | 20000 | 1,128,598 | INFEAS | INFEAS |
| `xl_n20000_med_03` | 20000 | 1,128,582 | INFEAS | INFEAS |
| `xl_n20000_tight_01` | 20000 | 1,130,966 | INFEAS | INFEAS |
| `xl_n20000_tight_02` | 20000 | 1,126,784 | INFEAS | INFEAS |
| `xl_n20000_tight_03` | 20000 | 1,118,918 | INFEAS | INFEAS |
| `xl_n20000_wide_01` | 20000 | 1,124,850 | INFEAS | INFEAS |
| `xl_n20000_wide_02` | 20000 | 1,127,404 | INFEAS | INFEAS |
| `xl_n20000_wide_03` | 20000 | 1,142,629 | INFEAS | INFEAS |

