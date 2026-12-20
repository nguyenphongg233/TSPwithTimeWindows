# Dữ liệu Benchmark Open-TSPTW — Nhóm 8 (IT4663)

Toàn bộ số liệu chạy thống nhất trên cùng một cấu hình máy ảo **Google Colab Pro** (`AMD EPYC 7B12`, 8 vCPU, 50 GB RAM, Ubuntu Linux, `g++ 13.3.0 -O3`, `seed = 42`, chuẩn hàm mục tiêu `open_travel_v2`).

## Danh sách file CSV

1. **`summary_overview.csv`** *(nên mở trước để làm bảng/slide)*
   - Bảng tổng hợp sẵn theo từng nhóm/bộ dữ liệu cho cả 3 pha (`exact_small_30`, `generated_75`, `literature_465`).
   - Gồm: `total`, `feasible`, `feas_rate_pct`, `match_bks_or_opt`, `beat_bks`, `bks_rate_pct`, `avg_cost`, `avg_gap_pct`, `avg_runtime_sec`, `avg_ttb_sec`.

2. **`generated_75_compare.csv`** *(bảng ngang — 75 dòng = 75 bài tự sinh `N ≤ 1000`)*
   - Mỗi cột là một bộ giải (`alns`, `grts_pr_v2`, `grts_pr_v1`, `gvns`, `ts`, `sa`, `heuristic`, `cpsat`, `beam_w256`, `beam_w64`) kèm `astar_opt` (cho `N ≤ 50`) và `best_cost`.
   - Ô **để trống** nghĩa là không tìm thấy nghiệm khả thi (giúp dùng trực tiếp `AVERAGE()`, `COUNT()`, `MIN()` trong Excel / Google Sheets mà không bị lệch bởi số 0).

3. **`literature_465_compare.csv`** *(bảng ngang — 465 dòng = 465 bài chuẩn Quốc tế)*
   - Gồm `suite`, `instance`, `n_customers`, `window_width`, `bks_cost` và 3 cột `*_cost`, `*_gap_pct`, `*_ttb_sec` cho 6 bộ giải (`alns`, `grts_pr_v2`, `gvns`, `grts_pr_v1`, `ts`, `sa`).

4. **`all_runs.csv`** *(1 file duy nhất dạng chuẩn long/tidy — 3.650 lượt chạy)*
   - Gộp toàn bộ kết quả thô của tất cả các pha & bộ giải, tiện đọc trực tiếp bằng `pandas.read_csv()` để vẽ biểu đồ (`matplotlib` / `seaborn`) hoặc tạo Pivot Table.

## Quy ước tên bộ giải
- `alns`: ALNS 7-Ops + 4-VND (tự đề xuất — `60s`)
- `grts_pr_v2`: GRTS-PR Tabu Search bản nâng cấp cửa sổ rộng (tự đề xuất — `60s`)
- `grts_pr_v1`: GRTS-PR Tabu Search bản ban đầu trước nâng cấp (`60s`, giữ lại để so sánh ablation)
- `gvns`: General VNS (`baseline/`, `60s`)
- `ts` / `sa`: Tabu Search / Simulated Annealing (`metaheuristics/`, `60s`)
- `heuristic`: Heuristic kiến tạo + cục bộ (`60s`)
- `cpsat`: Google OR-Tools CP-SAT (`60s`)
- `beam_w64` / `beam_w256`: Beam Search độ rộng 64 / 256 (`10s`)
- `astar`, `bnb`, `dp`, `milp`: Các bộ giải chính xác trên 30 bài nhỏ `N ≤ 50` (`5s`, `dp` chạy `N ≤ 20`)
