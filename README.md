# Open-TSPTW Exact & Bridge Solvers (`BnB`, `Dominance DP`, `MILP`, `A*`, `Beam Search`)

Bộ giải **C++20** và **Python (SciPy HiGHS)** cho bài toán **Open Traveling Salesman Problem with Time Windows and Service Times (`open_travel_v2`, $N \le 1000$)**, tập trung vào **5 thuật toán Chính xác & Cầu nối** được triển khai trong [`include/exact_search.hpp`](include/exact_search.hpp), [`src/exact_search.cpp`](src/exact_search.cpp) và [`src/milpsolver.py`](src/milpsolver.py).

> Tài liệu giải thích chi tiết mô hình toán học, cơ chế cắt tỉa, cấu trúc dữ liệu và tham số của 5 thuật toán xem tại [`EXACT_BRIDGE_ALGORITHMS.md`](EXACT_BRIDGE_ALGORITHMS.md).

---

## 1. Phát biểu Bài toán (`Open-TSPTW`)

- **Đỉnh xuất phát (Depot):** Đỉnh `0`, xuất phát tại thời điểm $F_0 = 0$.
- **Khách hàng:** $N$ khách hàng ($1 \le N \le 1000$), mỗi khách hàng $u \in \{1, \dots, N\}$ được phục vụ đúng 1 lần với:
  - $[e_u, l_u]$: Khung thời gian (sớm nhất được phép bắt đầu $e_u$, muộn nhất phải **hoàn thành** phục vụ $l_u$).
  - $s_u$: Thời gian phục vụ tại khách hàng $u$.
- **Ma trận di chuyển:** $t_{u, v} \ge 0$ kích thước $(N+1) \times (N+1)$ (hỗ trợ cả đồ thị đối xứng và bất đối xứng $t_{u,v} \ne t_{v,u}$).

Trên lộ trình hoán vị $\pi = (\pi_1, \pi_2, \dots, \pi_N)$ với $\pi_0 = 0$:

$$
A_k = F_{k-1} + t_{\pi_{k-1}, \pi_k}, \qquad B_k = \max(A_k, e_{\pi_k}), \qquad F_k = B_k + s_{\pi_k} \le l_{\pi_k} \quad (\forall k = 1, \dots, N)
$$

**Hàm mục tiêu (Tuyến mở — không quay về Depot `0`):**

$$
\min \text{travelCost}(\pi) = \sum_{k=1}^{N} t_{\pi_{k-1}, \pi_k}
$$

*(Các bộ chuẩn quốc tế Closed-TSPTW trong `data/lit_inp/closed/` được quy đổi tương đương 1–1 sang Open-TSPTW thông qua đỉnh đích giả đại diện cho Depot cuối tuyến.)*

---

## 2. Tổng quan 5 Thuật toán (Nhóm 1 & Nhóm 2)

- **Nhóm 1 — Bộ giải Chính xác (`Exact Solvers`):**
  1. **Branch and Bound (`bnb`):** Tìm kiếm DFS cắt tỉa nhánh cận kết hợp warm-start heuristic, kiểm tra khả thi nhìn trước `spTravel` (Floyd–Warshall khi $N \le 200$) và cận dưới tuyến mở hợp lệ $\max(\text{LB}_{\text{in}}, \text{LB}_{\text{out}})$.
  2. **Dominance Bitmask DP (`dp`):** Quy hoạch động theo từng tầng (*Held–Karp / Dumas et al., 1995*) duy trì danh sách nhãn Pareto không bị trội `(finishTime, travelCost)` cho $N \le 22$.
  3. **MILP (`src/milpsolver.py`):** Mô hình MTZ tuyến mở với tập cung tương thích và Big-$M$ chặt theo từng cung $M_{i,j} = \max(0, l_i + t_{i,j} - e_j)$, giải bằng **SciPy HiGHS** (`scipy 1.18.1`, có fallback sang OR-Tools SCIP/CBC).
- **Nhóm 2 — Bộ giải Cầu nối Chính xác – Heuristic (`Bridge Solvers`):**
  4. **Best-First A\* Search (`astar`):** Hàng đợi ưu tiên cực tiểu theo $f = g + h$ kết hợp bảng đóng Pareto `closedPareto[(mask, node)]`, đảm bảo trạng thái đích đầu tiên bật ra là tối ưu toàn cục ($N \le 60$).
  5. **Beam Search (`beam`):** Tìm kiếm phân tầng giới hạn độ rộng chùm $W = 64$, dùng bitset gọn, khử trùng trạng thái bằng Zobrist 64-bit và lookahead 25 đỉnh hạn gấp nhất, mở rộng được tới $N = 1000$.

---

## 3. Kết quả Thực nghiệm Toàn diện (`60.0s` / bài — Tổng `540` bài test)

Toàn bộ thực nghiệm được chạy bằng [`scripts/run_exact_bridge_60s.py`](scripts/run_exact_bridge_60s.py) với ngân sách đồng nhất **`60.0s` / bài** và kiểm chứng độc lập toàn bộ nghiệm `.out` (`0` lỗi `VERIFY_FAIL`). Báo cáo tổng hợp lưu tại [`results/exact_bridge_60s/summary_60s.md`](results/exact_bridge_60s/summary_60s.md).

### 3.1. Bộ Tự sinh Open-TSPTW (`data/input/`, `75` bài, $N \in \{10, 20, 50, 200, 500, 1000\}$)

Chi tiết CSV: [`generated_bnb.csv`](results/exact_bridge_60s/generated_bnb.csv), [`generated_dp.csv`](results/exact_bridge_60s/generated_dp.csv), [`generated_milp.csv`](results/exact_bridge_60s/generated_milp.csv), [`generated_astar.csv`](results/exact_bridge_60s/generated_astar.csv), [`generated_beam.csv`](results/exact_bridge_60s/generated_beam.csv).

| Thuật toán | `N=10` (10) | `N=20` (10) | `N=50` (10) | `N=200` (15) | `N=500` (15) | `N=1000` (15) | Tổng Khả thi (`75`) | Avg Gap vs Ref | Avg Time |
| :--- | :---: | :---: | :---: | :---: | :---: | :---: | :---: | :---: | :---: |
| **`bnb`** | 10/10 (`4,869.1`) | 10/10 (`7,386.7`) | 10/10 (`13,266.4`) | **15/15** (`25,344.9`) | **10/15** (`41,831.0`) | **9/15** (`59,744.6`) | **64/75** | +1.523% | 30.198s |
| **`milp`** (HiGHS) | 10/10 (`4,869.1`) | 10/10 (`7,386.7`) | **10/10** (`13,261.6`) | 9/15 (`26,334.6`) | 5/15 (`42,515.2`) | 1/15 (`59,455.0`) | **45/75** (`44` OPT) | +0.004% | 31.996s |
| **`beam`** (`W=64`) | 10/10 (`4,869.1`) | 9/10 (`7,456.9`) | 10/10 (`13,262.3`) | 7/15 (`26,264.1`) | 3/15 (`42,417.0`) | 2/15 (`59,586.5`) | **41/75** | +0.002% | 0.257s |
| **`astar`** ($N \le 60$) | 10/10 (`4,869.1`) | 10/10 (`7,386.7`) | **10/10** (`13,261.6`) | — *(vượt cap)* | — | — | **30/75** | **+0.000%** | 0.100s |
| **`dp`** ($N \le 22$) | 10/10 (`4,869.1`) | 10/10 (`7,386.7`) | — *(vượt cap)* | — | — | — | **20/75** | **+0.000%** | 0.097s |

- **Trên `30` bài `Small` ($N \in \{10, 20, 50\}$):** `astar` (`0.054s`/bài trung bình) và `milp` (HiGHS, `30/30 OPTIMAL`) đều đạt `100%` tối ưu toàn cục (`4,869.1` / `7,386.7` / `13,261.6`); `dp` đạt `20/20` tối ưu cho $N \le 20$; `bnb` đạt `30/30` khả thi (`+0.046%` gap ở `N=50`); `beam` đạt `29/30` (`+0.007%` ở `N=50`).
- **Trên `45` bài cỡ lớn ($N \in \{200, 500, 1000\}$):**
  - `bnb` đạt tỷ lệ khả thi cao nhất (`34/45`: `15/15` ở `N=200`, `10/15` ở `N=500`, `9/15` ở `N=1000`), trong đó giải rất nhanh nhóm `tight` (`0.087s` ở `N=200`, `15.787s` ở `N=500`), nhưng `gap` tăng trên nhóm `med/wide` (`+10.824%` ở `N=200 wide`).
  - `milp` chứng minh `OPTIMAL` cho toàn bộ `N=200 tight` (`5/5`, `4.293s`), `N=500 tight` (`5/5`, `13.510s`), `3/5` `N=200 med` và `1/5` `N=1000 tight` (`59,455.0`), nhưng không tìm được nghiệm khả thi trên các bài `wide` cỡ lớn trong `60s`.
  - `beam` (`W=64`) chạy dưới `0.45s`/bài ở mọi kích thước và giữ `0.000%` gap trên các bài `tight/med` tìm được nghiệm (`5/5` `N=200 tight`, `2/5` `N=200 med`, `3/5` `N=500 tight`, `2/5` `N=1000 tight`).

### 3.2. Bộ Chuẩn Quốc tế Closed-TSPTW (`data/lit_inp/closed/`, `465` bài — `60.0s`/bài)

Chi tiết CSV: [`literature_bnb.csv`](results/exact_bridge_60s/literature_bnb.csv), [`literature_dp.csv`](results/exact_bridge_60s/literature_dp.csv), [`literature_milp.csv`](results/exact_bridge_60s/literature_milp.csv), [`literature_astar.csv`](results/exact_bridge_60s/literature_astar.csv), [`literature_beam.csv`](results/exact_bridge_60s/literature_beam.csv).

| Thuật toán | `Dumas` (135) | `Gendreau` (130) | `Ohlmann` (25) | `AFG` (50) | `SilvaUrrutia` (125) | Tổng Khả thi (`465`) | Khớp BKS | Avg Gap vs BKS | Avg Time |
| :--- | :---: | :---: | :---: | :---: | :---: | :---: | :---: | :---: | :---: |
| **`bnb`** | **135/135** | **130/130** | **25/25** | **50/50** | **125/125** | **465/465** | 81/465 | +8.238% | 51.642s |
| **`beam`** (`W=64`) | 124/135 | 117/130 | 15/25 | 45/50 | 73/125 | **374/465** | 146/374 | +3.621% | 0.084s |
| **`milp`** (HiGHS) | 65/135 | 27/130 | 0/25 | 26/50 | 52/125 | **170/465** (`142` OPT) | 144/170 | +0.471% | 50.618s |
| **`astar`** ($N \le 60$) | 50/135 | 39/130 | 0/25 | 26/50 | 0/125 | **115/465** | **115/115** | **+0.000%** | 0.286s |
| **`dp`** ($N \le 22$) | 25/135 | 25/130 | 0/25 | 20/50 | 0/125 | **70/465** | **70/70** | **+0.000%** | 0.309s |

- **Nhận xét chính:**
  - `dp` và `astar` đạt độ chính xác tuyệt đối **`100%` khớp BKS (`0.000%` gap)** trên toàn bộ các bài nằm trong ngưỡng hỗ trợ ($N \le 22$ cho `dp`, $N \le 60$ cho `astar`).
  - `milp` (HiGHS) chứng minh tối ưu (`OPTIMAL`) cho `142` bài quốc tế (gồm cả `47` bài trên bộ cỡ lớn `SilvaUrrutia` $N=200..400$) và khớp BKS `144/170` bài khả thi.
  - `bnb` đạt `465/465` khả thi nhờ warm-start + DFS, nhưng thường chạm ngưỡng `60s` trên các bài $N \ge 60$ (`+8.238%` gap trung bình).
  - `beam` (`W=64`) chỉ mất `0.084s`/bài trung bình, giải được `374/465` bài và khớp BKS `146/374` bài.

---

## 4. Cấu trúc Thư mục

```text
TSPwithTimeWindows/
├── CMakeLists.txt                       # Build C++20 (-O3 -Wall -Wextra) & CTest
├── EXACT_BRIDGE_ALGORITHMS.md           # Tài liệu kỹ thuật chi tiết 5 thuật toán (BnB, DP, MILP, A*, Beam)
├── include/
│   └── exact_search.hpp                 # Cấu hình ExactSearchConfig, ExactSearchStats & khai báo 4 bộ giải C++
├── src/
│   ├── exact_search.cpp                 # Cài đặt C++20 cho BnB, Dominance DP, A* Search & Beam Search
│   ├── milpsolver.py                    # Cài đặt MILP (Tight Big-M MTZ) dùng SciPy HiGHS / OR-Tools
│   └── main.cpp                         # CLI đơn lẻ & benchmark (--bench)
├── tests/
│   └── exact_search_test.cpp            # Unit tests kiểm chứng tính đúng đắn cho BnB, DP, A*, Beam
├── scripts/
│   └── run_exact_bridge_60s.py          # Orchestrator chạy benchmark 60s trên 540 bài & kiểm chứng .out
├── data/
│   ├── input/                           # 75 bài Open-TSPTW tự sinh (N = 10..1000) + reference_costs.csv
│   ├── lit_inp/closed/                  # 465 bài chuẩn quốc tế (5 bộ) + lit_bks_reference.csv
│   └── output/                          # Nghiệm .out khả thi đã kiểm chứng cho từng bộ giải
└── results/
    └── exact_bridge_60s/                # 10 file CSV kết quả (540 bài × 5 bộ giải) & summary_60s.md
```

---

## 5. Hướng dẫn Build & Tái lập Thực nghiệm

### 5.1. Biên dịch & Chạy Unit Tests
```bash
cmake -B build
cmake --build build
ctest --test-dir build --output-on-failure
```

### 5.2. Cài đặt môi trường Python cho MILP (`SciPy HiGHS`)
```bash
python -m venv .venv
.venv/Scripts/python.exe -m pip install scipy   # trên Linux/macOS: .venv/bin/python -m pip install scipy
```

### 5.3. Chạy giải bài lẻ hoặc chạy Benchmark `60.0s`
```bash
# Giải 1 bài lẻ bằng từng bộ giải C++20
./build/tsptw data/input/n20_01.inp out.out bnb -t 60.0
./build/tsptw data/input/n20_01.inp out.out dp -t 60.0
./build/tsptw data/input/n50_01.inp out.out astar -t 60.0
./build/tsptw data/input/n200_tight_01.inp out.out beam -t 60.0 --beam-width 64

# Giải 1 bài lẻ bằng MILP (SciPy HiGHS)
.venv/Scripts/python.exe src/milpsolver.py data/input/n20_01.inp 60.0

# Chạy toàn bộ benchmark 60s trên 540 bài (75 tự sinh + 465 quốc tế) cho cả 5 thuật toán
.venv/Scripts/python.exe scripts/run_exact_bridge_60s.py --solvers beam dp astar bnb milp -t 60.0 -j 12
```
