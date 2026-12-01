# Kết quả Ablation Study (Leave-One-Out 7 Toán tử) trên 15 bài lớn N = 1000 (Budget 60s)

- **Cấu hình chạy:** `N = 1000` (15 bài: `5 tight + 5 med + 5 wide`), song song `12` job/lượt, `TimeLimit = 60.0s`/bài, `seed = 42`.

| Thư mục | Cấu hình Ablation | Nhóm | Feasible | Avg Cost (`60s`) | $\Delta$ vs Full (%) | `wide` Avg | $\Delta$ tại `3s` | $\Delta$ tại `10s` | $\Delta$ tại `30s` | Thua / Thắng Full | Avg TTB (s) |
| :--- | :--- | :---: | :---: | :---: | :---: | :---: | :---: | :---: | :---: | :---: | :---: |
| `00_full_7ops` | **Full ALNS (All 7 Ops)** | Baseline | 15/15 | `54,089.0` | `+0.000%` | `46,204.0` | `+0.00` | `+0.00` | `+0.00` | `0 / 0` | `12.92s` |
| `01_no_random_removal` | **w/o Random Removal** | Destroy | 15/15 | `54,089.5` | `+0.001%` | `46,205.6` | `+16.87` | `+1.27` | `+0.13` | `1 / 0` | `9.31s` |
| `02_no_segment_removal` | **w/o Segment Removal** | Destroy | 15/15 | `54,097.7` | `+0.018%` | `46,230.0` | `+78.40` | `+30.40` | `+19.00` | `5 / 0` | `16.88s` |
| `03_no_related_removal` | **w/o Related (Shaw) Removal** | Destroy | 15/15 | `54,089.7` | `+0.001%` | `46,206.0` | `+4.33` | `+2.73` | `+0.67` | `2 / 0` | `11.82s` |
| `04_no_elite_edge_removal` | **w/o Elite Edge Removal** | Destroy | 15/15 | `54,093.7` | `+0.010%` | `46,218.0` | `+38.20` | `+17.73` | `+5.73` | `5 / 0` | `21.87s` |
| `05_no_greedy_insertion` | **w/o Greedy Insertion** | Repair | 15/15 | `54,090.1` | `+0.002%` | `46,207.4` | `+6.07` | `+4.07` | `+0.67` | `2 / 0` | `13.86s` |
| `06_no_two_regret_insertion` | **w/o Two-Regret Insertion** | Repair | 15/15 | `54,089.8` | `+0.002%` | `46,206.4` | `+4.53` | `+1.20` | `+0.40` | `2 / 0` | `9.07s` |
| `07_no_three_regret_insertion` | **w/o Three-Regret Insertion** | Repair | 15/15 | `54,089.5` | `+0.001%` | `46,205.6` | `+4.87` | `+1.07` | `-0.60` | `1 / 0` | `7.06s` |
