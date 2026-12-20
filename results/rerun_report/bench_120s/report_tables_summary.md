# Report Tables Summary (Generated from comparison_merged.csv)

## Table 2a: Quality Metrics (Feas, <= BKS/Ref, Avg Gap%)

| Suite | N | Cases | ALNS-4VND-EP Feas / Hits / Gap% | GVNS Feas / Hits / Gap% | OR-Tools GLS Feas / Hits / Gap% |
| :--- | :---: | :---: | :---: | :---: | :---: |
| AFG | | 50 | 50/50 / 50/50 / -0.0001% | 50/50 / 49/50 / +0.0001% | 50/50 / 32/50 / +0.1504% |
| SilvaUrrutia | | 125 | 125/125 / 125/125 / -0.0002% | 125/125 / 119/125 / +0.0027% | 25/125 / 5/125 / +1.6815% |
| Dumas | | 135 | 135/135 / 135/135 / +0.0000% | 135/135 / 135/135 / +0.0000% | 134/135 / 116/135 / +0.0348% |
| GendreauDumasExtended | | 130 | 130/130 / 129/130 / +0.0083% | 130/130 / 130/130 / +0.0000% | 130/130 / 117/130 / +0.0337% |
| OhlmannThomas | | 25 | 25/25 / 25/25 / +0.0000% | 25/25 / 25/25 / +0.0000% | 25/25 / 0/25 / +1.6014% |
| Generated_Other | | 60 | 60/60 / 60/60 / -5.7633% | 60/60 / 60/60 / -5.7350% | 44/60 / 44/60 / -4.4263% |
| Generated_N1000 | | 15 | 15/15 / 15/15 / -10.3789% | 10/15 / 10/15 / -8.4160% | 0/15 / 0/15 / --- |

## Table 2b: Avg TTB & Peak Process RAM (C++20 Binary vs Python Process)

| Suite | ALNS-4VND-EP Avg TTB (s) | ALNS-4VND-EP RAM (MB) | GVNS Avg TTB (s) | GVNS RAM (MB) | OR-Tools GLS RAM (MB) |
| :--- | :---: | :---: | :---: | :---: | :---: |
| AFG | 0.46 | 2.8 | 120.01 | 2.0 | 48.4 |
| SilvaUrrutia | 0.27 | 3.6 | 120.02 | 2.5 | 57.8 |
| Dumas | 0.00 | 2.7 | 120.01 | 2.0 | 49.0 |
| GendreauDumasExtended | 0.79 | 2.8 | 120.01 | 2.0 | 48.3 |
| OhlmannThomas | 0.67 | 3.1 | 120.02 | 2.1 | 52.6 |
| Generated_Other | 2.00 | 3.2 | 120.02 | 2.3 | 55.5 |
| Generated_N1000 | 6.33 | 9.1 | 120.08 | 6.8 | 128.2 |

## Table 3: Head-to-Head Split on 540 Instances

| Pair | Total | Win (Opponent Infeasible) | Win (Lower Cost) | Total Win | Tie | Loss |
| :--- | :---: | :---: | :---: | :---: | :---: | :---: |
| ALNS-4VND-EP vs GVNS | 540 | 5 | 18 | 23 | 516 | 1 |
| ALNS-4VND-EP vs OR-Tools GLS | 540 | 132 | 100 | 232 | 307 | 1 |
