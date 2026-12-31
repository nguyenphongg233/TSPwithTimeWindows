# Open-TSPTW: Thiết kế, Cài đặt và Đối sánh 4 Nhóm Thuật toán

Đồ án môn **Tối ưu lập kế hoạch (IT4663)** — Trường Công nghệ Thông tin và Truyền thông (SOICT), Đại học Bách khoa Hà Nội.  
**GVHD:** TS. Bùi Quốc Trung · **Báo cáo:** [`report/main.pdf`](report/main.pdf) · **Slides:** [`slides/main.pdf`](slides/main.pdf)

Dự án giải quyết bài toán **Người giao hàng tuyến mở có khung thời gian và thời gian phục vụ (Open-TSPTW, $N \le 1{,}000$)** bằng 4 nhóm phương pháp từ chính xác đến metaheuristic, kiểm chứng hậu kiểm độc lập trên **540 bài toán** (75 bài tự sinh và 465 bài chuẩn quốc tế).

---

## Thành viên & Đóng góp (25% mỗi thành viên)

Cả 4 thành viên cùng thống nhất phát biểu bài toán, định dạng `.inp`/`.out`, quy trình hậu kiểm độc lập và đối chiếu trên bộ 540 bài:

| Họ và tên | MSSV | Chương | Tỷ lệ | Nội dung phụ trách chính | Mã nguồn chính |
| :--- | :---: | :---: | :---: | :--- | :--- |
| **Lương Đức Mạnh** | `20235152` | 3 (+ 2) | **25%** | Đồng bộ mô hình toán học; thiết kế, cài đặt và kiểm chứng nhóm chính xác & cầu nối (`BnB`, `DP`, `MILP`, `CP-SAT`, `A*`, `Beam`) | [`include/exact_search.hpp`](include/exact_search.hpp), [`src/exact_search.cpp`](src/exact_search.cpp), [`src/milpsolver.py`](src/milpsolver.py), [`src/cpsolver.py`](src/cpsolver.py) |
| **Vũ Tuấn Minh** | `20230053` | 4 | **25%** | Thiết kế, cài đặt và thực nghiệm `SA` & `TS` độc lập; xây dựng khung phạt *Soft Time Windows* và unit test nhóm cơ sở | [`metaheuristics/`](metaheuristics/) |
| **Nguyễn Hà Anh Tuấn** | `20230076` | 5 (+ 7) | **25%** | Thiết kế, cài đặt `GRTS-PR v1/v2` (*Time-Warp Monoid*, `Token-Ring`, *Reactive TS Zobrist*, *Path-Relinking*); thí nghiệm loại trừ `V1 → V6` và đối chiếu `v1 → v2` | [`include/time_warp_monoid.hpp`](include/time_warp_monoid.hpp), [`include/tabu_search.hpp`](include/tabu_search.hpp), [`src/tabu_search.cpp`](src/tabu_search.cpp) |
| **Nguyễn Phong** | `202400066` | 6 (+ 1, 7, 8) | **25%** | Thiết kế, cài đặt `ALNS-4VND-EP`; chuẩn bị dữ liệu 540 bài, đối chứng `GVNS`/`OR-Tools GLS` và biên tập tổng thể báo cáo/slides | [`include/alns.hpp`](include/alns.hpp), [`src/alns.cpp`](src/alns.cpp), [`include/local_search.hpp`](include/local_search.hpp), [`src/local_search.cpp`](src/local_search.cpp), [`baseline/`](baseline/) |

---

## 1. Bài toán Open-TSPTW & Bộ dữ liệu 540 bài (Chương 1–2)

Cho kho xuất phát `0` ($F_0 = 0, e_0 = s_0 = 0$), tập khách hàng $V_c = \{1, \dots, N\}$ ($N \le 1{,}000$) với khung thời gian $[e_u, l_u]$, thời gian phục vụ $s_u$ và ma trận di chuyển $t_{u,v} \ge 0$ (hỗ trợ cả đối xứng lẫn bất đối xứng $t_{u,v} \ne t_{v,u}$). Trên hoán vị $\pi = (\pi_1, \dots, \pi_N)$ với $\pi_0 = 0$:

$$
A_k = F_{k-1} + t_{\pi_{k-1},\pi_k}, \qquad B_k = \max(A_k, e_{\pi_k}), \qquad F_k = B_k + s_{\pi_k} \le l_{\pi_k} \quad (\forall k = 1, \dots, N)
$$

$$
\min \;\mathrm{travelCost}(\pi) = \sum_{k=1}^{N} t_{\pi_{k-1},\pi_k}
$$

Các bài **Closed-TSPTW** chuẩn quốc tế được quy đổi tương đương 1–1 sang **Open-TSPTW** bằng đỉnh đích giả `sink = N + 1` ($e_{\text{sink}} = s_{\text{sink}} = 0$, $l_{\text{sink}} = l_0$, $t_{u,\text{sink}} = t_{u,0}$, $t_{0,\text{sink}} = t_{\text{sink},v} = M$).

| Bộ dữ liệu | Số bài | Quy mô $N$ | Ma trận / Khung TW | Nguồn & Mục tiêu |
| :--- | :---: | :---: | :--- | :--- |
| Tự sinh (`Small`, `Large tight/med/wide`) | 75 | 10–1,000 | Đối xứng; `slack` $\in \{60, 350, 2000\}$ | [`data/input/`](data/input/) — kiểm chứng tối ưu và khả năng mở rộng |
| `Dumas` (1995) | 135 | 20–200 | Đối xứng; $W \in [20, 100]$ | Chuẩn kinh điển khung hẹp–vừa |
| `GendreauDumasExt` (1998) | 130 | 20–100 | Đối xứng; $W \in [80, 200]$ | Mở rộng từ `Dumas`, khó với `MILP`/`CP-SAT` |
| `OhlmannThomas` (2007) | 25 | 150, 200 | Đối xứng; $W \in \{120, 140, 160\}$ | Khung chồng lấp mạnh |
| `AFG` (2001) | 50 | 10–231 | **Bất đối xứng** (`rbg*`) | Bài toán cần trục công nghiệp ($t_{ij} \ne t_{ji}$) |
| `SilvaUrrutia` (2010) | 125 | 200–400 | Đối xứng; $W \in [100, 500]$ | Cỡ lớn phân tầng 5 mức $W$ |
| **Tổng cộng** | **540** | **10–1,000** | **490 đối xứng / 50 bất đối xứng** | Bộ quốc tế từ [lopez-ibanez.eu/tsptw-instances](https://lopez-ibanez.eu/tsptw-instances) |

---

## 2. Tổng quan 4 nhóm thuật toán (Chương 3–6)

### Chương 3 — Nhóm chính xác & cầu nối *(chi tiết: [`EXACT_BRIDGE_ALGORITHMS.md`](EXACT_BRIDGE_ALGORITHMS.md))*
- Dùng chung mô hình tập cung tương thích $\mathcal{A}$ và cận dưới tuyến mở hợp lệ `BoundPrecomp` ($\max(\mathrm{LB}_{\text{in}}, \mathrm{LB}_{\text{out}})$).
- **4 bộ giải tìm kiếm trạng thái (C++20):** `Branch & Bound` (DFS + lookahead), `Dominance DP` ($N \le 22$, lọc Pareto), `A* Search` ($N \le 60$, bảng đóng `closedPareto`), `Beam Search` ($W=64/256$, Zobrist 64-bit).
- **2 mô hình khai báo (Python):** `MILP` (SciPy HiGHS, Big-$M_{i,j}$ chặt theo cung + MTZ có điều kiện) và `CP-SAT` (OR-Tools 9.15, miền nguyên + `only_enforce_if`, không Big-$M$).

### Chương 4 — `SA` & `TS` độc lập *(chi tiết: [`metaheuristics/ALGORITHMS.md`](metaheuristics/ALGORITHMS.md))*
- Không gian mở rộng **Soft Time Windows** với hàm mục tiêu phạt thích nghi $f_\lambda(\pi) = C(\pi) + \lambda P(\pi)$, tự động cập nhật $\lambda \in [2, 5000]$.
- Hạ tầng dùng chung: thu hẹp Dumas, khởi tạo đa điểm, đánh giá tăng dần thoát sớm (*early-exit*).
- **`sa_solver`:** lấy mẫu ngẫu nhiên 4 láng giềng (`Relocate`, `Swap`, `2-Opt`, `Or-Opt-2`) và lịch làm nguội thời gian thực + *reheating*.
- **`tabu_solver`:** chọn nước *best-admissible*, bảng cấm thuộc tính `tabuUntil[node][pos]`, tiêu chuẩn khát vọng và đa dạng hóa khi trì trệ.

### Chương 5 — `GRTS-PR v1/v2` *(chi tiết: [`GRTS_PR_ALGORITHM.md`](GRTS_PR_ALGORITHM.md))*
- Kiến trúc hai pha trên không gian *Time-Warp* với tiền xử lý thu hẹp 8 lượt và lọc hạt hai chiều thích nghi theo độ rộng cửa sổ.
- Đại số **Time-Warp Monoid** đánh giá đoạn bất kỳ trong $O(\log N)$, cắt tỉa cận dưới $O(1)$ và lập lịch 5 họ láng giềng kiểu **`Token-Ring`**.
- **Reactive TS Zobrist** (bộ nhớ 3 tầng) + **Path-Relinking (`EliteSet` 12)** + 3 nâng cấp **`v2`** (nới $K$, *Ejection Repair*, *Double-Bridge/PR* trên khung rộng).

### Chương 6 — `ALNS-4VND-EP`
- Kiến trúc hai pha khả thi (Pha 1: *Localized Ejection* + `Destroy/Repair`; Pha 2: ALNS duy trì nghiệm khả thi), thu hẹp Dumas tuyến mở (`SpatioTemporalGraph`, $K = 48$ khi $N > 350$).
- **4 Destroy** (`Random`, `Segment`, `Shaw/Related`, `Elite Edge`) $\times$ **3 Repair** (`Greedy`, `2-Regret`, `3-Regret`) tích hợp **`Waiting-Barrier Top-3 Cache`** và kiểm tra đuôi $O(1)$ (*Savelsbergh*).
- Tinh chỉnh **`4-VND`** có DLB, bộ nhớ **`ElitePool` (20)**, lai ghép phân hoạch **`TW-PX`** ($B = 12$) và điều khiển trọng số *Roulette Wheel* ($\rho = 0.2$, thưởng $\{15, 5, 1\}$).

---

## 3. Tổng hợp kết quả thực nghiệm (Chương 7 — 60s/bài)

> Đợt chạy đồng nhất thực hiện trên Google Colab Pro (`AMD EPYC 7B12`, `g++ 13.3.0 -O3`, `seed = 42`, `60.0s`/bài; riêng `Beam` trên Colab chạy `10.0s`). Các dòng đánh dấu `†` thuộc đợt chạy `60.0s`/bài độc lập của Chương 3 (cột thời gian là `Avg Time`).

### 3.1. `75` bài Open-TSPTW tự sinh (14 bộ giải)

| Thuật toán (Chương) | Khả thi (/75) | Đạt Best/Opt | Avg Gap | TTB / Time | $N=1{,}000$ (`med · wide`) |
| :--- | :---: | :---: | :---: | :---: | :---: |
| **`ALNS-4VND-EP`** (Ch. 6) | **75/75 (100.0%)** | **75/75 (100.0%)** | **0.000%** | 5.83s | **5/5 · 5/5** |
| `GRTS-PR v2` (Ch. 5) | **75/75 (100.0%)** | 57/75 (76.0%) | +0.088% | 12.96s | 5/5 · 5/5 |
| `GVNS` (Baseline) | 68/75 (90.7%) | 58/75 (77.3%) | +0.048% | 3.57s | 3/5 · 1/5 |
| `GRTS-PR v1` (Ch. 5) | **75/75 (100.0%)** | 54/75 (72.0%) | +0.321% | 4.89s | 5/5 · 5/5 |
| `Tabu Search` (Ch. 4) | 72/75 (96.0%) | 52/75 (69.3%) | +0.256% | 60.04s | 5/5 · 2/5 |
| `Simulated Annealing` (Ch. 4) | 62/75 (82.7%) | 35/75 (46.7%) | +1.854% | 60.03s | 0/5 · 0/5 |
| `Heuristic` (Baseline) | 62/75 (82.7%) | 25/75 (33.3%) | +2.149% | 0.39s | 0/5 · 0/5 |
| `Beam Search w=256` (10s) | 45/75 (60.0%) | 40/75 (53.3%) | +0.312% | 0.03s | 0/5 · 0/5 |
| `Beam Search w=64` (10s) | 41/75 (54.7%) | 40/75 (53.3%) | +0.002% | 0.02s | 0/5 · 0/5 |
| `OR-Tools CP-SAT` (Ch. 3) | 43/75 (57.3%) | 36/75 (48.0%) | +0.219% | 14.43s | 0/5 · 0/5 |
| `Branch & Bound` (Ch. 3)$^\dagger$ | 64/75 (85.3%) | 39/75 (52.0%) | +1.523% | 30.20s | 4/5 · 0/5 |
| `MILP (HiGHS)` (Ch. 3)$^\dagger$ | 45/75 (60.0%) | 44/75 (58.7%) | +0.004% | 32.00s | 0/5 · 0/5 |
| `A* Search (N≤60)` (Ch. 3)$^\dagger$ | 30/75 (40.0%) | 30/75 (40.0%) | **0.000%** | 0.10s | — |
| `Dominance DP (N≤22)` (Ch. 3)$^\dagger$ | 20/75 (26.7%) | 20/75 (26.7%) | **0.000%** | 0.10s | — |

### 3.2. `465` bài chuẩn quốc tế (11 bộ giải)

| Thuật toán | Khả thi (/465) | ≤ BKS (Tỷ lệ) | Beat | Avg Gap | TTB / Time | `AFG` (/50) | `SilvaUrrutia` (/125) |
| :--- | :---: | :---: | :---: | :---: | :---: | :---: | :---: |
| **`ALNS-4VND-EP`** | 465/465 | **463/465 (99.57%)** | 1 | **0.0000%** | **1.35s** | **48/50** | **125/125** |
| `GVNS` | 465/465 | 456/465 (98.06%) | 1 | +0.0016% | 17.86s | 47/50 | 119/125 |
| `GRTS-PR v2` | 465/465 | 453/465 (97.42%) | 1 | +0.0031% | 3.83s | 47/50 | 116/125 |
| `GRTS-PR v1` | 465/465 | 391/465 (84.09%) | 0 | +0.1007% | 2.25s | 44/50 | 59/125 |
| `Tabu Search (TS)` | 465/465 | 304/465 (65.38%) | 0 | +0.2294% | 60.01s | 31/50 | 60/125 |
| `Simulated Annealing (SA)` | 465/465 | 74/465 (15.91%) | 0 | +7.4630% | 60.01s | 13/50 | 0/125 |
| `Branch & Bound` (Ch. 3)$^\dagger$ | 465/465 | 81/465 (17.42%) | 0 | +8.2380% | 51.64s | 15/50 | 2/125 |
| `Beam Search w=64` (Ch. 3)$^\dagger$ | 374/465 | 146/465 (31.40%) | 0 | +3.6208% | 0.08s | 13/50 | 20/125 |
| `MILP (HiGHS)` (Ch. 3)$^\dagger$ | 170/465 | 144/465 (30.97%) | 0 | +0.4710% | 50.62s | 19/50 | 46/125 |
| `A* Search (N≤60)` (Ch. 3)$^\dagger$ | 115/465 | 115/465 (24.73%) | 0 | **0.0000%** | 0.29s | 26/50 | 0/125 |
| `Dominance DP (N≤22)` (Ch. 3)$^\dagger$ | 70/465 | 70/465 (15.05%) | 0 | **0.0000%** | 0.31s | 20/50 | 0/125 |

*(Cột `AFG` và `SilvaUrrutia` đếm số bài đạt ≤ BKS. Riêng `CP-SAT` chạy trên 290 bài cổ điển đạt `123/290` khả thi, `65` BKS).*

### 3.3. Điểm nhấn thực nghiệm
- **`ALNS-4VND-EP` (120s chuyên sâu):** đạt `465/465` khả thi, **`464/465 ≤ BKS`** (0 vi phạm, TTB `0.46s`), thắng `GVNS` `23/516/1` và `OR-Tools GLS` `232/307/1` trên 540 bài; khớp cận dưới Baldacci trên **`rbg233.2` = `14,491`** (BKS `14,492`), đạt **`n400w300.001` = `16,667`** (BKS `16,672`), và khớp **`38/38` nghiệm `OPTIMAL`** của `CP-SAT` (TTB `0.0004s`).
- **`GRTS-PR v2`:** là bộ giải thứ hai đạt `540/540` khả thi, tăng **`+62` bài ≤ BKS** so với `v1` và nhanh hơn **`4.7×`** `GVNS` (`TTB 3.83s` vs `17.86s`).
- **Nhóm chính xác (Ch. 3):** `A*`/`DP` đạt `0.000%` gap tuyệt đối ở cỡ nhỏ; `MILP` (HiGHS) và `CP-SAT` khớp `100%` trên `38` nghiệm tối ưu chung, trong đó `MILP` chứng minh tối ưu tới bài `N = 1,000 tight` (`59,455`).

---

## 4. Cấu trúc dự án

```text
TSPwithTimeWindows/
├── CMakeLists.txt               # Build C++20 (-O3 -Wall -Wextra) & CTest cho tsptw
├── AGENTS.md                    # Quy ước docblock tiếng Anh & checklist CMake
├── EXACT_BRIDGE_ALGORITHMS.md   # Tài liệu kỹ thuật Chương 3 (BnB, DP, MILP, A*, Beam)
├── GRTS_PR_ALGORITHM.md         # Tài liệu kỹ thuật Chương 5 (GRTS-PR v1/v2)
├── include/ & src/              # Mã nguồn ALNS-4VND-EP, GRTS-PR, Exact/Bridge, cpsolver.py, milpsolver.py
├── metaheuristics/              # Dự án C++20 độc lập cho SA & TS (Chương 4)
├── baseline/                    # Cài đặt đối chứng GVNS (da Silva & Urrutia, 2010)
├── tests/                       # Unit tests (evaluator, heuristic, alns, tabu, exact_search, telemetry)
├── scripts/                     # Script benchmark, ablation, hậu kiểm và vẽ biểu đồ
├── data/                        # 75 bài tự sinh (input/), 465 bài quốc tế (lit_raw/, lit_inp/), nghiệm (output/)
├── results/                     # Log và CSV kết quả (unified_colab_pro_60s/, exact_bridge_60s/, bench_120s/, figures/)
├── report/                      # Báo cáo LaTeX (main.tex -> main.pdf)
└── slides/                      # Slide Beamer HUST (main.tex -> main.pdf)
```

---

## 5. Hướng dẫn Build, Test & Chạy thử

```bash
# 1. Build & test bộ giải chính (ALNS, GRTS-PR, BnB, DP, A*, Beam)
cmake -B build && cmake --build build && ctest --test-dir build --output-on-failure

# 2. Build & test SA/TS độc lập (Chương 4) và baseline GVNS
cmake -S metaheuristics -B metaheuristics/build && cmake --build metaheuristics/build && ctest --test-dir metaheuristics/build --output-on-failure
cmake -S baseline -B baseline/build && cmake --build baseline/build

# 3. Chạy thử từng nhóm thuật toán
./build/tsptw data/input/n1000_wide_01.inp out_alns.out alns -t 60.0 --seed 42
./build/tsptw data/input/n200_med_01.inp out_grts.out tabu -t 60.0 --seed 42
./build/tsptw data/input/n50_01.inp out_astar.out astar -t 60.0
python3 src/milpsolver.py data/input/n20_01.inp 60.0
python3 src/cpsolver.py data/input/n20_01.inp 60.0
./metaheuristics/build/metaheuristics data/input/n50_01.inp out_sa.out sa -t 2.0 --seed 42
./metaheuristics/build/metaheuristics data/input/n50_01.inp out_ts.out ts -t 2.0 --seed 42

# 4. Biên dịch báo cáo và slides
make -C report pdf
make -C slides pdf
```
