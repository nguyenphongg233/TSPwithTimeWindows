# High-Performance Open-TSPTW Solver (`ALNS 7-Ops + 4-VND`)

Bộ giải **C++20** hiệu năng cao cho bài toán **Open Traveling Salesman Problem with Time Windows and Service Times (`open_travel_v2`, $N \le 1000$)**, kết hợp kiến trúc **Adaptive Large Neighborhood Search (ALNS 7-Ops)**, **Elite Pool (Top-20)**, **Variable Neighborhood Descent 4 láng giềng (`4-VND`)**, tiền xử lý **Time-Window Tightening** (*Dumas et al., 1995*) và mảng kiểm tra hậu tố **$O(1)$** (*Savelsbergh, 1985*).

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

*(Các bộ chuẩn quốc tế Closed-TSPTW được quy đổi tương đương tuyệt đối 1–1 sang Open-TSPTW thông qua đỉnh đích giả `sink = N + 1` đại diện cho Depot cuối tuyến).*

---

## 2. Kiến trúc Thuật toán Đề xuất (`ALNS 7-Ops + 4-VND`)

### 2.1. Tiền xử lý & Đánh giá Hậu tố $O(1)$
1. **Time-Window Tightening (*Dumas et al., 1995*):** Thu hẹp chính xác khoảng $[e_u, l_u]$ dựa trên tập tiền nhiệm/hậu nhiệm tương thích mà bảo toàn 100% tập nghiệm khả thi Open-TSPTW, từ đó xây dựng ma trận tương thích `compatible(u, v)` và danh sách láng giềng gần `Candidate List` ($K = 40$ khi $N > 300$).
2. **Mảng hậu tố `maxLatestStart[k]` (*Savelsbergh, 1985*):** Duy trì thời điểm bắt đầu muộn nhất cho phép tại mỗi vị trí $k$, giúp kiểm tra tính khả thi của toàn bộ phần đuôi lộ trình trong **$O(1)$** thay vì quét $O(N)$ — tăng tốc các phép chèn Regret và VND lên tới **~500 lần** ở $N = 1000$ (~`165,000` vòng lặp ALNS / `60s`).

### 2.2. Khởi tạo Đa điểm có Nhìn trước (`buildInitialSolution`)
- Kết hợp **Lookahead Nearest Feasible Neighbor** (kiểm tra an toàn đối với 25 đỉnh hạn gấp nhất) và **Randomized Multi-Start Greedy + Ejection Repair** trong ngân sách thích nghi `clamp(0.15 * T, 0.02s, 0.35s)`.

### 2.3. Tổ hợp 7 Toán tử Tinh gọn (`4 Destroy × 3 Repair` — Chọn lọc qua Ablation Study)
- **4 Toán tử Phá hủy (`Destroy`, tháo $q \in [2, 45]$ khách hàng):**
  1. **`Random Removal`:** Đa dạng hóa ngẫu nhiên giúp thoát bẫy cực trị địa phương.
  2. **`Segment Removal`:** Cắt nguyên một đoạn hành trình liên tiếp để tái cấu trúc cục bộ cụm thời gian xoắn.
  3. **`Related (Shaw) Removal`:** Tháo nhóm khách hàng tương đồng đồng thời về khoảng cách địa lý $t_{ij}$ và khung thời gian $|e_i - e_j| + |l_i - l_j|$.
  4. **`Elite Edge Removal` (*Path-Relinking*):** Đối chiếu với nghiệm mẫu lấy từ **`ElitePool` (Top-20)**, bảo toàn các cung chung ưu tú và tháo các cung lệch để lắp ghép lại.
- **3 Toán tử Sửa chữa (`Repair`, tích hợp nhiễu có kiểm soát kiểu *Ropke & Pisinger, 2006*):**
  1. **`Greedy Insertion`:** Chèn tham lam tốc độ cao kết hợp điểm phạt đẩy trễ (`pushedDelay`).
  2. **`Two-Regret Insertion` (`2-Regret`):** Ưu tiên chèn đỉnh có độ hối tiếc $\Delta_{1,2}$ lớn nhất trước khi khe thời gian bị đóng.
  3. **`Three-Regret Insertion` (`3-Regret`):** Nhìn trước đồng thời 3 vị trí tốt nhất ($\Delta_{1,2} + \Delta_{1,3}$), chống tắc nghẽn ở quy mô lớn $N = 500..1000$.

### 2.4. Hậu tối ưu `4-VND`, `ElitePool` & Trọng số Thích nghi
- **`4-VND` (`LocalSearchEngine`):** Tuần tự khai thác 4 láng giềng bảo toàn khả thi: `Relocate (1-shift)` $\rightarrow$ `Or-opt (khối 2, 3)` $\rightarrow$ `2-opt` ($O(1)$ tiền tố xuôi/ngược) $\rightarrow$ `Swap (2-exchange)`.
- **`ElitePool` (Top-20) & Simulated Annealing:** Lưu 20 nghiệm khả thi phân biệt tốt nhất; khi trì trệ, thực hiện **30% Restart khai thác sâu từ `ElitePool`** và **70% Restart đa dạng hóa**, kết hợp cập nhật trọng số Roulette Wheel sau mỗi 50 vòng lặp.

---

## 3. Kết quả Thực nghiệm Toàn diện (Ngân sách đồng nhất `60.0s` / bài — Tổng `540` bài test)

### 3.1. Đối sánh 4 Bộ Giải trên `75` Bài Open-TSPTW Dự án ($N \in \{10, 20, 50, 200, 500, 1000\}$)
Chi tiết từng bài tại [`results/comparison_detailed.md`](results/comparison_detailed.md):

| Nhóm Test | Số bài | `OR-Tools CP-SAT (60s)` | `Heuristic (60s)` | `GVNS Baseline (60s)` | **`ALNS 7-Ops (60s)` (`Avg TTB`)** |
| :--- | :---: | :---: | :---: | :---: | :---: |
| **Small (`N=10, 20, 50`)** | 30 | **30/30** (`OPTIMAL`) | 30/30 | **30/30** (khớp Opt) | **30/30** (khớp `30/30` Opt, `0.00s`) |
| **`N=200` (`tight / med / wide`)** | 15 | 10/15 (`0/5 wide`) | 15/15 | 15/15 (`24,502.4`) | **15/15 (`24,502.3`, `0.04s`)** |
| **`N=500` (`tight / med / wide`)** | 15 | 5/15 (`5/5 tight`) | 11/15 | 15/15 (`38,831.7`) | **15/15 (`38,778.9`, `5.36s`)** |
| **`N=1000 tight`** | 5 | 0/5 (—) | 5/5 (`60,352.2`) | 5/5 (`60,203.2`) | **5/5 (`60,203.2`, `0.18s`)** |
| **`N=1000 med`** | 5 | 0/5 (—) | 0/5 (—) | 2/5 (`56,957.5`) | **5/5 (`55,859.8`, `6.20s`)** |
| **`N=1000 wide`** | 5 | 0/5 (—) | 0/5 (—) | 3/5 (`46,922.7`) | **5/5 (`46,204.0`, `35.34s`)** |
| **TỔNG HỢP (`75` bài)** | **75** | **45/75 (`60.0%`)** | **61/75 (`81.3%`)** | **70/75 (`93.3%`)** | **`75/75 (100.0%)` — Avg `26,876.4`** |

- **Khớp `100%` nghiệm tối ưu đã chứng minh:** Đạt chính xác `38/38` nghiệm `OPTIMAL` toàn cục của `CP-SAT`.
- **Áp đảo `GVNS Baseline` (*da Silva & Urrutia, 2010*) ở quy mô lớn:** Trên 70 bài chung khả thi, `ALNS 7-Ops` **thắng `11` bài, hoà `59` bài, thua `0` bài** (tiết kiệm `1,709` đơn vị) và giải trọn 5 bài `N = 1000 med/wide` mà `GVNS` thất bại.

### 3.2. Đối sánh trên `465` Bài Benchmark Chuẩn Quốc tế (`5` Bộ — `60.0s` / bài)
Chi tiết tại [`results/literature_extra_60s/comparison_all_465_literature_60s.md`](results/literature_extra_60s/comparison_all_465_literature_60s.md):

| Bộ dữ liệu Quốc tế | Quy mô $N$ | Số bài | `CP-SAT (60s)` Feas / BKS | `GVNS (60s)` Feas / `#Opt-BKS` (`Gap%`) | **`ALNS 7-Ops (60s)` Feas / `#Opt-BKS` (`Gap%`, `TTB`)** | Đối đầu `ALNS vs GVNS` |
| :--- | :---: | :---: | :---: | :---: | :---: | :---: |
| **`Dumas` (1995)** | `20..200` | 135 | 71/135 (`47` BKS) | 135/135 — **135/135** (`0.0000%`) | **135/135 — 135/135 (`0.0000%`, `0.01s`)** | `0 / 135 / 0` |
| **`GendreauDumasExtended` (1998)** | `20..100` | 130 | 52/130 (`18` BKS) | 130/130 — **130/130** (`0.0000%`) | **130/130 — 130/130 (`0.0000%`, `0.39s`)** | `0 / 130 / 0` |
| **`OhlmannThomas` (2007)** | `150..200` | 25 | 0/25 (`0` BKS) | 25/25 — **25/25** (`0.0000%`) | **25/25 — 25/25 (`0.0000%`, `1.90s`)** | `0 / 25 / 0` |
| **`AFG / Ascheuer` (Công nghiệp, $t_{ij} \ne t_{ji}$)** | `10..231` | 50 | — | 50/50 — **49/50** (`0.0001%`) | **50/50 — 47/50 (`0.0008%`, `2.54s`)** | `0 / 47 / 3` |
| **`SilvaUrrutia` (Cỡ lớn, 2010)** | `200..400` | 125 | — | 125/125 — 118/125 (`0.0031%`) | **125/125 — 125/125 (`-0.0002%`, `1.01s`)** | **`7 / 118 / 0`** |
| **TỔNG QUỐC TẾ (`5` Bộ)** | `10..400` | **465** | — | **465/465 — 457/465** (`0.0008%`) | **`465/465` — `462/465` (`99.35%`, `0.0000%` gap)** | **`7 Thắng / 455 Hoà / 3 Thua`** |

### 3.3. Ablation Study Leave-One-Out `7-Ops` trên `N = 1000` (`15` bài, `60.0s`)
Chi tiết tại [`results/ablation_n1000/ablation_summary.md`](results/ablation_n1000/ablation_summary.md):
- **`00_full_7ops`** đạt hạng **#1 tuyệt đối (`AvgCost = 54,089.0`, `wide = 46,204.0`, `0` trận thua)**; loại bỏ bất kỳ 1 toán tử nào trong 7 toán tử đều làm tăng chi phí trung bình (`54,089.5` đến `54,097.7`), khẳng định tính tối giản không dư thừa của tổ hợp 7 toán tử.

### 3.4. Biểu đồ Trực quan (`300 DPI` — `results/figures/`)
- [`results/figures/fig1_convergence.png`](results/figures/fig1_convergence.png): Quỹ đạo hội tụ theo thời gian thực (`ALNS 7-Ops` vs `GVNS Baseline`).
- [`results/figures/fig2_operator_weights.png`](results/figures/fig2_operator_weights.png): Đóng góp kỷ lục & trọng số thích nghi của 7 toán tử.
- [`results/figures/fig3_scalability.png`](results/figures/fig3_scalability.png): Khả năng mở rộng từ $N = 10 \to 1000$ và trên bộ `SilvaUrrutia` ($N = 200 \to 400$).
- [`results/figures/fig4_ablation.png`](results/figures/fig4_ablation.png): Phân tích Leave-One-Out 7 toán tử trên $N = 1000$.

### 3.5. Thực nghiệm Bộ giải Chính xác & Cầu nối (Nhóm 1 & Nhóm 2)

Bên cạnh `ALNS 7-Ops`, `CP-SAT`, `GVNS` và `SA/TS`, dự án tích hợp thêm **5 bộ giải Nhóm 1 & Nhóm 2** ([`include/exact_search.hpp`](include/exact_search.hpp), [`src/exact_search.cpp`](src/exact_search.cpp), [`src/milpsolver.py`](src/milpsolver.py); mô tả thuật toán chi tiết tại [`EXACT_BRIDGE_ALGORITHMS.md`](EXACT_BRIDGE_ALGORITHMS.md)):

- **Nhóm 1 (Chính xác cho quy mô nhỏ):**
  1. **Branch and Bound (`bnb`):** Tìm kiếm DFS cắt tỉa nhánh cận với đường đi ngắn nhất mọi cặp đỉnh `spTravel` (Lookahead Feasibility đúng cả khi vi phạm bất đẳng thức tam giác) và cận dưới tuyến mở hợp lệ $\max(\text{LB}_{\text{in}}, \text{LB}_{\text{out}})$.
  2. **Dominance Bitmask DP (`dp`):** Quy hoạch động theo từng tầng (*Held–Karp / Dumas et al., 1995*) lưu danh sách nhãn Pareto không bị trội `(finishTime, travelCost)` cho $N \le 22$.
  3. **MILP (`src/milpsolver.py`):** Công thức MTZ với Big-$M$ chặt theo từng cung $M_{i,j} = \max(0, l_i + t_{i,j} - e_j)$, chạy bằng backend **SciPy HiGHS** (`scipy 1.18.1`, có hỗ trợ fallback sang OR-Tools SCIP/CBC).
- **Nhóm 2 (Cầu nối Chính xác – Heuristic):**
  4. **Best-First A\* Search (`astar`):** Hàng đợi ưu tiên cực tiểu theo $f = g + h$ kết hợp bảng đóng Pareto `closedPareto[(mask, u)]`, đảm bảo trạng thái đích đầu tiên bật ra là tối ưu toàn cục ($N \le 60$).
  5. **Beam Search (`beam`):** Tìm kiếm phân tầng giới hạn độ rộng chùm $W = 64$ dùng bitset gọn, Zobrist khử trùng và Lookahead 25 đỉnh gấp nhất, chạy được trên toàn bộ $N = 10 \dots 1000$.

#### Kết quả `60.0s` / bài trên toàn bộ `75` bài Tự sinh (`data/input/`, $N = 10 \dots 1000$)
Chi tiết tổng hợp tại [`results/exact_bridge_60s/summary_60s.md`](results/exact_bridge_60s/summary_60s.md) và các file CSV [`generated_bnb.csv`](results/exact_bridge_60s/generated_bnb.csv), [`generated_dp.csv`](results/exact_bridge_60s/generated_dp.csv), [`generated_milp.csv`](results/exact_bridge_60s/generated_milp.csv), [`generated_astar.csv`](results/exact_bridge_60s/generated_astar.csv), [`generated_beam.csv`](results/exact_bridge_60s/generated_beam.csv):

| Bộ giải | `N=10` (10) | `N=20` (10) | `N=50` (10) | `N=200` (15) | `N=500` (15) | `N=1000` (15) | Tổng Khả thi (`75`) | `Avg Gap` vs Ref | `Avg Time` |
| :--- | :---: | :---: | :---: | :---: | :---: | :---: | :---: | :---: | :---: |
| **`Branch & Bound` (`bnb`)** | 10/10 (`4,869.1`) | 10/10 (`7,386.7`) | 10/10 (`13,266.4`) | **15/15** (`25,344.9`) | **10/15** (`41,831.0`) | **9/15** (`59,744.6`) | **64/75** | +1.523% | 30.198s |
| **`MILP` (`SciPy HiGHS`)** | 10/10 (`4,869.1`) | 10/10 (`7,386.7`) | **10/10** (`13,261.6`) | 9/15 (`26,334.6`) | 5/15 (`42,515.2`) | 1/15 (`59,455.0`) | **45/75** (`44` OPT) | +0.004% | 31.996s |
| **`Beam Search` (`W = 64`)** | 10/10 (`4,869.1`) | 9/10 (`7,456.9`) | 10/10 (`13,262.3`) | 7/15 (`26,264.1`) | 3/15 (`42,417.0`) | 2/15 (`59,586.5`) | **41/75** | +0.002% | 0.257s |
| **`A* Search` (`astar`, $N \le 60$)** | 10/10 (`4,869.1`) | 10/10 (`7,386.7`) | **10/10** (`13,261.6`) | — *(vượt cap)* | — | — | **30/75** | **+0.000%** | 0.100s |
| **`Dominance DP` (`dp`, $N \le 22$)** | 10/10 (`4,869.1`) | 10/10 (`7,386.7`) | — *(vượt cap)* | — | — | — | **20/75** | **+0.000%** | 0.097s |

#### Kết quả `60.0s` / bài trên toàn bộ `465` bài Chuẩn Quốc tế (`data/lit_inp/closed/`, `5` Bộ)
Chi tiết CSV tại [`literature_bnb.csv`](results/exact_bridge_60s/literature_bnb.csv), [`literature_dp.csv`](results/exact_bridge_60s/literature_dp.csv), [`literature_milp.csv`](results/exact_bridge_60s/literature_milp.csv), [`literature_astar.csv`](results/exact_bridge_60s/literature_astar.csv), [`literature_beam.csv`](results/exact_bridge_60s/literature_beam.csv):

| Bộ giải | `Dumas` (135) | `Gendreau` (130) | `Ohlmann` (25) | `AFG` (50) | `SilvaUrrutia` (125) | Tổng Khả thi (`465`) | Khớp BKS | `Avg Gap` vs BKS | `Avg Time` |
| :--- | :---: | :---: | :---: | :---: | :---: | :---: | :---: | :---: | :---: |
| **`Branch & Bound` (`bnb`)** | **135/135** | **130/130** | **25/25** | **50/50** | **125/125** | **465/465** | 81/465 | +8.238% | 51.642s |
| **`Beam Search` (`W = 64`)** | 124/135 | 117/130 | 15/25 | 45/50 | 73/125 | **374/465** | 146/374 | +3.621% | 0.084s |
| **`MILP` (`SciPy HiGHS`)** | 65/135 | 27/130 | 0/25 | 26/50 | 52/125 | **170/465** (`142` OPT) | 144/170 | +0.471% | 50.618s |
| **`A* Search` (`astar`, $N \le 60$)** | 50/135 | 39/130 | 0/25 | 26/50 | 0/125 | **115/465** | **115/115** | **+0.000%** | 0.286s |
| **`Dominance DP` (`dp`, $N \le 22$)** | 25/135 | 25/130 | 0/25 | 20/50 | 0/125 | **70/465** | **70/70** | **+0.000%** | 0.309s |

- **Nhận xét chính:**
  - Trên cỡ nhỏ ($N \le 60$), **`A* Search`** đạt `100%` tối ưu toàn cục trên toàn bộ `30/30` bài `Small` và khớp `115/115` BKS trên các bài quốc tế giải được (`0.000%` gap, `0.286s`/bài trung bình).
  - **`Dominance DP`** chứng minh tối ưu tuyệt đối (`20/20` `Small` và `70/70` quốc tế với `0.000%` gap, `< 0.31s`/bài), nhưng bị chặn bởi độ phức tạp không gian $O(2^N)$ khi $N > 22$.
  - **`MILP (SciPy HiGHS)`** chứng minh `OPTIMAL` toàn cục cho `44/75` bài tự sinh (gồm `30/30` `Small`, `5/5` `N=200 tight`, `5/5` `N=500 tight`, `1/5` `N=1000 tight`) và `142` bài quốc tế (gồm `47` bài `SilvaUrrutia`), nhưng suy giảm khi cửa sổ mở rộng (`wide`, `OhlmannThomas`).
  - **`Branch & Bound`** đạt độ phủ khả thi cao nhất (`64/75` tự sinh, `465/465` quốc tế) nhờ warm-start + DFS, nhưng thường chạm giới hạn `60s` ở $N \ge 60$ (`+8.238%` gap trên 465 bài quốc tế).
  - **`Beam Search` (`W = 64`)** đạt tốc độ siêu nhanh (`0.084s–0.257s`/bài) và `0.000%` gap trên các bài `tight` tìm được nghiệm, nhưng thiếu backtracking nên tỷ lệ khả thi giảm trên các bài `med/wide` cỡ lớn — khẳng định vai trò cần thiết của `ALNS 7-Ops + 4-VND` ở quy mô $N = 500 \dots 1000$.

---

## 4. Cấu trúc Thư mục

```text
TSPTW/
├── CMakeLists.txt                       # Build C++20 (-O3 -Wall -Wextra) & CTest
├── EXACT_BRIDGE_ALGORITHMS.md           # Tài liệu kỹ thuật 5 bộ giải Nhóm 1 & 2 (BnB, DP, MILP, A*, Beam)
├── GRTS_PR_ALGORITHM.md                 # Tài liệu kỹ thuật GRTS-PR Tabu Search
├── include/                             # Header-only English docblocks (problem, solution, evaluator,
│                                        #   heuristic, local_search, alns, exact_search, utils)
├── src/                                 # Cài đặt C++20 ALNS 7-Ops + 4-VND, Exact/Bridge (BnB, DP, A*, Beam),
│                                        #   cpsolver.py, milpsolver.py, compare_results.py
├── baseline/                            # Cài đặt đối chứng GVNS (da Silva & Urrutia, 2010) & quy đổi dữ liệu
├── tests/                               # Unit tests: evaluator_test, heuristic_test, alns_test, exact_search_test
├── scripts/                             # Orchestrator chạy thực nghiệm 60s & xuất biểu đồ 300 DPI:
│   ├── run_all_60s_benchmarks.py        #   Pipeline 6 Phase (Ablation + 75 tự sinh + 290 quốc tế)
│   ├── run_afg_silva_60s.py             #   Benchmark 60s trên AFG (50) & SilvaUrrutia (125)
│   ├── run_ablation_n1000.py            #   Leave-One-Out 7-Ops Ablation trên 15 bài N=1000
│   ├── run_exact_bridge_60s.py          #   Benchmark 60s cho 5 bộ giải Exact & Bridge trên 540 bài
│   └── plot_charts.py                   #   Xuất 4 biểu đồ 300 DPI vào results/figures/
├── data/
│   ├── input/                           # 75 bài Open-TSPTW tự sinh (N = 10..1000) + reference_costs.csv
│   ├── lit_raw/ & lit_inp/              # 465 bài chuẩn quốc tế (5 bộ) gốc & đã quy đổi .inp
│   └── output/                          # Toàn bộ nghiệm .out tốt nhất đã kiểm chứng độc lập
└── results/
    ├── ablation_n1000/                  # Kết quả & log 8 cấu hình Ablation 7-Ops (60s)
    ├── exact_bridge_60s/                # Kết quả 60s của 5 bộ giải Exact & Bridge trên 540 bài
    ├── generated_60s/                   # Kết quả & log 4 bộ giải trên 75 bài tự sinh (60s)
    ├── literature_closed_60s/           # Kết quả & log 4 bộ giải trên 290 bài cổ điển (60s)
    ├── literature_extra_60s/            # Kết quả & log ALNS vs GVNS trên AFG (50) & SilvaUrrutia (125)
    ├── figures/                         # 4 biểu đồ phân tích thực nghiệm chuẩn 300 DPI
    └── comparison_detailed.{csv,md}     # Bảng đối chiếu chi tiết tổng hợp 75 bài
```

---

## 5. Hướng dẫn Build & Tái lập Thực nghiệm

### 5.1. Biên dịch & Chạy toàn bộ Unit Tests
```bash
cmake -B build && cmake --build build && ctest --test-dir build --output-on-failure
cmake -S baseline -B baseline/build && cmake --build baseline/build
```

### 5.2. Chạy giải bài lẻ hoặc chạy các Pipeline Benchmark `60s`
```bash
# Giải 1 bài lẻ N = 1000 bằng ALNS 7-Ops (60s, seed 42)
./build/tsptw data/input/n1000_wide_01.inp data/output/alns/n1000_wide_01.out alns -t 60.0 --seed 42

# Chạy các bộ giải Nhóm 1 & Nhóm 2 (BnB, Dominance DP, A*, Beam Search, MILP) trên 540 bài (60s)
python3 scripts/run_exact_bridge_60s.py --solvers beam dp astar bnb milp -t 60.0 -j 12
python3 src/milpsolver.py data/input/n20_01.inp 60.0   # yêu cầu `pip install scipy` hoặc `ortools`

# Chạy toàn bộ chiến dịch 60s (Ablation + 75 bài tự sinh + 290 bài quốc tế trên 4 bộ giải)
python3 scripts/run_all_60s_benchmarks.py -t 60.0 -j 12

# Chạy bổ sung 60s trên bộ công nghiệp AFG (50) & cỡ lớn SilvaUrrutia (125)
python3 scripts/run_afg_silva_60s.py -t 60.0 -j 12

# Cập nhật bảng đối chiếu chi tiết & vẽ lại bộ 4 biểu đồ 300 DPI
python3 src/compare_results.py
python3 scripts/plot_charts.py
```
