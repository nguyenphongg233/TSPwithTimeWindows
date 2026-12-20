# TSPTW Benchmark Comparison Summary

Generated at: `2026-12-20 15:44:23` | Output dir: `results/rerun_post_audit_j12/bench_120s`

## AFG (50 instances)

| Solver | Evaluated | Feasible | <= Ref/BKS | Avg Gap (%) | Avg TTB (s) | Avg Peak RAM (MB) |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| `alns_v2_120s` | 50 | 50/50 | 50/50 | -0.0001% | 0.46s | 2.78 |
| `alns_v1_60s` | 50 | 50/50 | 47/50 | +0.0008% | 2.54s | – |
| `gvns_120s` | 50 | 50/50 | 49/50 | +0.0001% | 120.09s | 1.98 |
| `gvns_60s` | 50 | 50/50 | 49/50 | +0.0001% | 1.35s | – |
| `ortools_gls_120s` | 50 | 50/50 | 32/50 | +0.1504% | 120.24s | 48.25 |

**Head-to-Head (`alns_v2_120s` vs `alns_v1_60s`)**: Win=3, Tie=47, Loss=0

| Instance | `alns_v1_60s` | `alns_v2_120s` | Ref/BKS | Outcome |
| --- | ---: | ---: | ---: | --- |
| `rbg193` | 12536 | 12535 | 12535 | **WIN** |
| `rbg233` | 14994 | 14992 | 14992 | **WIN** |
| `rbg233.2` | 14495 | 14491 | 14492 | **WIN** |

## SilvaUrrutia (125 instances)

| Solver | Evaluated | Feasible | <= Ref/BKS | Avg Gap (%) | Avg TTB (s) | Avg Peak RAM (MB) |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| `alns_v2_120s` | 125 | 125/125 | 125/125 | -0.0002% | 0.30s | 3.62 |
| `alns_v1_60s` | 125 | 125/125 | 125/125 | -0.0002% | 1.01s | – |
| `gvns_120s` | 125 | 125/125 | 119/125 | +0.0027% | 120.02s | 2.47 |
| `gvns_60s` | 125 | 125/125 | 118/125 | +0.0031% | 2.85s | – |
| `ortools_gls_120s` | 125 | 26/125 | 5/125 | +1.5978% | 120.22s | 57.83 |

**Head-to-Head (`alns_v2_120s` vs `alns_v1_60s`)**: Win=0, Tie=125, Loss=0

## Dumas (135 instances)

| Solver | Evaluated | Feasible | <= Ref/BKS | Avg Gap (%) | Avg TTB (s) | Avg Peak RAM (MB) |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| `alns_v2_120s` | 135 | 135/135 | 135/135 | +0.0000% | 0.00s | 2.74 |
| `alns_v1_60s` | 135 | 135/135 | 135/135 | +0.0000% | 0.01s | – |
| `gvns_120s` | 135 | 135/135 | 135/135 | +0.0000% | 120.01s | 2.01 |
| `gvns_60s` | 135 | 135/135 | 135/135 | +0.0000% | 0.01s | – |
| `ortools_gls_120s` | 135 | 134/135 | 116/135 | +0.0348% | 120.19s | 48.91 |

**Head-to-Head (`alns_v2_120s` vs `alns_v1_60s`)**: Win=0, Tie=135, Loss=0

## GendreauDumasExtended (130 instances)

| Solver | Evaluated | Feasible | <= Ref/BKS | Avg Gap (%) | Avg TTB (s) | Avg Peak RAM (MB) |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| `alns_v2_120s` | 130 | 130/130 | 129/130 | +0.0083% | 1.10s | 2.73 |
| `alns_v1_60s` | 130 | 130/130 | 130/130 | +0.0000% | 0.39s | – |
| `gvns_120s` | 130 | 130/130 | 130/130 | +0.0000% | 120.01s | 1.98 |
| `gvns_60s` | 130 | 130/130 | 130/130 | +0.0000% | 0.12s | – |
| `ortools_gls_120s` | 130 | 130/130 | 117/130 | +0.0322% | 120.20s | 48.34 |

**Head-to-Head (`alns_v2_120s` vs `alns_v1_60s`)**: Win=0, Tie=129, Loss=1

| Instance | `alns_v1_60s` | `alns_v2_120s` | Ref/BKS | Outcome |
| --- | ---: | ---: | ---: | --- |
| `n40w180.003` | 279 | 282 | 279 | **LOSS** |

## OhlmannThomas (25 instances)

| Solver | Evaluated | Feasible | <= Ref/BKS | Avg Gap (%) | Avg TTB (s) | Avg Peak RAM (MB) |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| `alns_v2_120s` | 25 | 25/25 | 25/25 | +0.0000% | 0.42s | 3.14 |
| `alns_v1_60s` | 25 | 25/25 | 25/25 | +0.0000% | 1.90s | – |
| `gvns_120s` | 25 | 25/25 | 25/25 | +0.0000% | 120.01s | 2.13 |
| `gvns_60s` | 25 | 25/25 | 25/25 | +0.0000% | 0.28s | – |
| `ortools_gls_120s` | 25 | 25/25 | 0/25 | +1.5141% | 120.23s | 52.62 |

**Head-to-Head (`alns_v2_120s` vs `alns_v1_60s`)**: Win=0, Tie=25, Loss=0

## Generated_N1000 (15 instances)

| Solver | Evaluated | Feasible | <= Ref/BKS | Avg Gap (%) | Avg TTB (s) | Avg Peak RAM (MB) |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| `alns_v2_120s` | 15 | 15/15 | 15/15 | -10.3810% | 6.34s | 8.97 |
| `alns_v1_60s` | 15 | 15/15 | 15/15 | -10.3810% | 13.91s | – |
| `gvns_120s` | 15 | 10/15 | 10/15 | -8.4475% | 120.07s | 6.80 |
| `gvns_60s` | 15 | 10/15 | 10/15 | -8.3788% | 10.47s | – |
| `ortools_gls_120s` | 15 | 0/15 | 0/15 | +0.0000% | 0.00s | 130.05 |
| `cpsat_60s` | 15 | 0/15 | 0/15 | +0.0000% | 0.00s | – |

**Head-to-Head (`alns_v2_120s` vs `alns_v1_60s`)**: Win=0, Tie=15, Loss=0

## Generated_Other (60 instances)

| Solver | Evaluated | Feasible | <= Ref/BKS | Avg Gap (%) | Avg TTB (s) | Avg Peak RAM (MB) |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| `alns_v2_120s` | 60 | 60/60 | 60/60 | -5.7633% | 0.49s | 3.12 |
| `alns_v1_60s` | 60 | 60/60 | 60/60 | -5.7633% | 1.35s | – |
| `gvns_120s` | 60 | 60/60 | 60/60 | -5.7351% | 120.02s | 2.32 |
| `gvns_60s` | 60 | 60/60 | 60/60 | -5.7326% | 3.35s | – |
| `ortools_gls_120s` | 60 | 44/60 | 44/60 | -4.4275% | 120.20s | 55.46 |
| `cpsat_60s` | 60 | 45/60 | 45/60 | -1.7306% | 12.49s | – |

**Head-to-Head (`alns_v2_120s` vs `alns_v1_60s`)**: Win=0, Tie=60, Loss=0

