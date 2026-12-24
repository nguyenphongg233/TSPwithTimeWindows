# Mô tả Thuật toán: Nhóm Bộ giải Chính xác & Cầu nối (`BnB`, `Dominance DP`, `MILP`, `A*`, `Beam Search`) cho Open-TSPTW

Tài liệu này trình bày chi tiết mô hình toán học, cấu trúc dữ liệu, chiến lược cắt tỉa/thống trị và kết quả thực nghiệm của **5 bộ giải Nhóm 1 (Chính xác) & Nhóm 2 (Cầu nối Chính xác – Heuristic)** cài đặt tại [`include/exact_search.hpp`](include/exact_search.hpp), [`src/exact_search.cpp`](src/exact_search.cpp) và [`src/milpsolver.py`](src/milpsolver.py).

---

## 1. Mô hình Bài toán & Tiền xử lý Chung (`BoundPrecomp`)

### 1.1. Biểu diễn Nghiệm & Hàm Mục tiêu (`open_travel_v2`)
Xét bài toán **Open-TSPTW** gồm depot `0` (xuất phát tại thời điểm $F_0 = 0$, không quay về depot) và $N$ khách hàng $\{1, \dots, N\}$ với khung thời gian $[e_u, l_u]$, thời gian phục vụ $s_u$ và ma trận chi phí di chuyển bất đối xứng $t_{u,v} \ge 0$.

Một lộ trình hợp lệ là hoán vị $\pi = (\pi_1, \dots, \pi_N)$ với $\pi_0 = 0$, thỏa mãn:

$$
A_k = F_{k-1} + t_{\pi_{k-1}, \pi_k}, \qquad B_k = \max(A_k, e_{\pi_k}), \qquad F_k = B_k + s_{\pi_k} \le l_{\pi_k} \quad (\forall k = 1, \dots, N)
$$

Hàm mục tiêu tối thiểu hóa tổng chi phí di chuyển tuyến mở:

$$
C(\pi) = \sum_{k=1}^{N} t_{\pi_{k-1}, \pi_k}
$$

### 1.2. Tiền xử lý Cận dưới & Đường đi Ngắn nhất (`BoundPrecomp`)
Trước khi tìm kiếm, cấu trúc `BoundPrecomp` tiền tính trong `src/exact_search.cpp`:
- **Cận cạnh vào/ra tối thiểu:**
  - $\text{minIn}[v] = \min_{u \in \{0,\dots,N\} \setminus \{v\}} t_{u,v}$ với mọi khách hàng $v \in \{1,\dots,N\}$.
  - $\text{minOut}[u] = \min_{v \in \{1,\dots,N\} \setminus \{u\}} t_{u,v}$ với mọi đỉnh $u \in \{0,\dots,N\}$.
- **Thứ tự khẩn cấp (`deadlineOrder`):** Sắp xếp $1 \dots N$ theo $l_v$ tăng dần (hòa thì theo $e_v$ tăng dần) để ưu tiên kiểm tra các đỉnh dễ vi phạm hạn trước khi cắt tỉa.
- **Đường đi ngắn nhất mọi cặp đỉnh (`spTravel`, khi $N \le 200$):** Chạy Floyd–Warshall có tính cả thời gian phục vụ trung gian $s_k$ (`duk + s[k] + dkv`), giúp kiểm tra lookahead hợp lệ ngay cả khi ma trận $t_{u,v}$ **vi phạm bất đẳng thức tam giác**. Khi $N > 200$, `minTimeTo(u, v)` dùng trực tiếp $t_{u,v}$.

### 1.3. Các Phép Kiểm tra & Cận dưới Hợp lệ (`Admissible Lower Bound`)
- **`stepFeasible(curNode, curTime, nextNode)`:** Tính $F_{\text{next}} = \max(\text{curTime} + t_{\text{cur}, \text{next}}, e_{\text{next}}) + s_{\text{next}}$ và trả về `false` ngay nếu $F_{\text{next}} > l_{\text{next}}$.
- **`lookaheadFeasible64(curNode, curTime, mask)`:** Quét theo `deadlineOrder` các đỉnh $v$ chưa thăm; nếu tồn tại $v$ mà $\max(\text{curTime} + \text{minTimeTo}(\text{curNode}, v), e_v) + s_v > l_v$, nhánh hiện tại chắc chắn vô nghiệm và bị cắt bỏ.
- **`computeAdmissibleLB64(n, curNode, mask)`:** Tính cận dưới tuyến mở hợp lệ từ tập đỉnh chưa thăm $U$:

$$
\text{LB}_{\text{in}}(U) = \sum_{v \in U} \text{minIn}[v], \qquad
\text{LB}_{\text{out}}(\text{cur}, U) = \text{minOut}[\text{cur}] + \sum_{v \in U} \text{minOut}[v] - \max_{v \in U} \text{minOut}[v]
$$

$$
\text{LB}(\text{cur}, U) = \max\bigl(\text{LB}_{\text{in}}(U),\; \text{LB}_{\text{out}}(\text{cur}, U)\bigr)
$$

*(Trừ $\max_{v \in U} \text{minOut}[v]$ vì đỉnh cuối cùng của tuyến mở không phải đi ra khỏi nó.)*

---

## 2. Nhóm 1 — Các Bộ giải Chính xác (`Exact Solvers`)

### 2.1. Branch and Bound DFS (`solveBranchAndBound`)
Tìm kiếm theo chiều sâu (DFS) trên cây hoán vị tuyến mở kết hợp cận trên ban đầu và cắt tỉa đa tầng:
1. **Warm-Start Upper Bound:** Nếu `cfg.useWarmStart = true`, gọi `buildInitialSolution` với ngân sách `min(0.05s, 0.1 * timeLimitSec)` để có ngay `bestCost` khả thi ban đầu.
2. **Cắt tỉa tại nút `(depth, curNode, curTime, curCost)`:**
   - Khi `depth == n`: cập nhật `bestSol` nếu `curCost < bestCost`.
   - Kiểm tra Lookahead trên mọi đỉnh chưa thăm (dùng `curTime + minTimeTo` khi `hasSP = true`, hoặc `curTime` khi `hasSP = false` để đảm bảo tính hợp lệ).
   - Tính $\text{LB} = \max(\text{remMinIn},\; \text{lbOut})$; cắt nhánh nếu `curCost + lb >= bestCost`.
3. **Sắp xếp Nhánh (`Branching Order`):** Các ứng viên bước tiếp theo vượt qua `stepFeasible` và `curCost + stepCost + nextLbIn < bestCost` được sắp xếp tăng dần theo:

$$
\text{score}(v) = 2 \cdot t_{\text{cur}, v} + \frac{l_v - F_v}{4}
$$

nhằm cân bằng giữa chi phí cạnh ngắn và độ gấp của khung thời gian, giúp nhanh chóng hạ `bestCost` để tăng hiệu quả cắt tỉa.

### 2.2. Dominance Bitmask Dynamic Programming (`solveDominanceDP`)
Quy hoạch động theo từng tầng `layer = 1..n` (*Held–Karp / Dumas et al., 1995*) cho quy mô nhỏ ($N \le \text{cfg.maxDpN}$, mặc định `22`, chặn cứng tối đa `30`):
- **Trạng thái & Nhãn:** Mỗi khóa `(mask, node)` được mã hóa thành `uint64_t` `(mask << 6) | node`, lưu danh sách các nhãn Pareto `Label{time, cost, parentIdx, node}`.
- **Cắt tỉa trước khi sinh nhãn:** Kiểm tra `newCost + nextLb >= upperBound` (với `upperBound` có thể được warm-start), `stepFeasible`, và `lookaheadFeasible64`.
- **Lọc Thống trị Pareto (`Pareto Dominance`):** Trong mỗi bucket `(nextMask, v)` ở tầng `layer + 1`, các nhãn được sắp xếp theo `time` tăng dần (hòa thì `cost` tăng dần). Một nhãn $(t_2, c_2)$ bị nhãn $(t_1, c_1)$ trước đó **thống trị** nếu $t_1 \le t_2$ và $c_1 \le c_2$; chỉ giữ lại chuỗi nhãn có `cost` giảm nghiêm ngặt (`cand.cost < minCostSeen`).
- **Truy vết:** Chọn nhãn có `cost` nhỏ nhất tại `layers[n]` và lần ngược `parentIdx` về tầng `1`.

### 2.3. Mixed-Integer Linear Programming (`src/milpsolver.py`)
Mô hình hóa bài toán Open-TSPTW bằng công thức **MTZ Big-$M$ chặt theo từng cung**:
- **Tập cung tương thích:** Chỉ tạo biến nhị phân $x_{i,j} \in \{0, 1\}$ cho các cặp $(i, j)$ ($i \ne j$, $j \ge 1$) thỏa mãn:
  $$e_i + s_i + t_{i,j} + s_j \le l_j$$
- **Biến thời điểm hoàn thành:** $f_i \in [e_i + s_i, l_i]$ liên tục với mọi $i \in \{1, \dots, N\}$ ($f_0 = 0$).
- **Ràng buộc bậc (Open Path):**
  $$\sum_{j: (0,j) \in A} x_{0,j} = 1, \qquad \sum_{i: (i,j) \in A} x_{i,j} = 1 \quad (\forall j \ge 1), \qquad \sum_{j: (i,j) \in A} x_{i,j} \le 1 \quad (\forall i \ge 1)$$
- **Ràng buộc khung thời gian & khử chu trình con (Tight Big-$M$):**
  - Từ depot ($i = 0$): $f_j - M_{0,j} x_{0,j} \ge t_{0,j} + s_j - M_{0,j}$ với $M_{0,j} = \max(0, t_{0,j} - e_j)$ (chỉ thêm khi $M_{0,j} > 0$).
  - Giữa hai khách hàng ($i \ge 1$): $f_j - f_i - M_{i,j} x_{i,j} \ge t_{i,j} + s_j - M_{i,j}$ với $M_{i,j} = \max(0, l_i + t_{i,j} - e_j)$.
  - **Biến thứ tự MTZ bổ sung (`need_mtz_order`):** Nếu tồn tại cung $(i, j)$ ($i > 0$) mà $t_{i,j} + s_j \le 0$ (có khả năng sinh chu trình chi phí/thời gian $0$), tự động bổ sung biến $u_i \in [1, N]$ và ràng buộc $u_j - u_i - N \cdot x_{i,j} \ge 1 - N$.
- **Backend thực thi:** Ưu tiên `scipy.optimize.milp` (**HiGHS**), tự động fallback sang `ortools.linear_solver` (**SCIP/CBC**) hoặc `pulp`.

---

## 3. Nhóm 2 — Các Bộ giải Cầu nối (`Bridge Solvers`)

### 3.1. Sơ đồ Luồng Lựa chọn & Tìm kiếm
```mermaid
flowchart TD
    A["Bài toán Open-TSPTW (N, e, l, s, t)"] --> B["Tiền xử lý BoundPrecomp: minIn, minOut, deadlineOrder, spTravel (N <= 200)"]
    B --> C{"Chọn Bộ giải"}
    C -- "bnb" --> D["DFS + WarmStart + Lookahead + LB=max(LB_in, LB_out)"]
    C -- "dp (N <= 22)" --> E["Layered Bitmask DP + Pareto Dominance"]
    C -- "milp" --> F["Tight Big-M MTZ + SciPy HiGHS"]
    C -- "astar (N <= 60)" --> G["Best-First Min-Heap (f = g + h) + closedPareto[(mask, node)]"]
    C -- "beam (N <= 1000)" --> H["Layered Beam (W=64) + Lookahead 25 + Zobrist Dedup"]
    D & E & F & G & H --> I["Kiểm chứng độc lập evaluateSolution() & Xuất nghiệm .out"]
```

### 3.2. Best-First A\* Search (`solveAStar`)
Tìm kiếm tốt nhất trước trên không gian `(mask, node)` với `uint64_t mask` (giới hạn `cfg.maxAStarN = 60`, trần bộ nhớ `cfg.maxAStarNodes = 2,000,000`):
- **Hàng đợi ưu tiên:** Min-heap sắp xếp theo $f = g + h$ tăng dần (hòa thì ưu tiên `time` nhỏ hơn), trong đó $g$ là chi phí đã đi và $h = \text{computeAdmissibleLB64}(n, \text{node}, \text{mask})$ là cận dưới hợp lệ.
- **Bảng đóng Pareto (`closedPareto`):** Lưu danh sách các cặp `(time, g)` không bị trội tại mỗi khóa `(mask, node)`. Một trạng thái mới `(t, g)` bị loại nếu đã tồn tại `(t', g')` với $t' \le t$ và $g' \le g$; ngược lại, nó loại bỏ các cặp cũ bị nó trội và được đưa vào `closedPareto`.
- **Đảm bảo Tối ưu Toàn cục:** Do $h$ là cận dưới hợp lệ (admissible), trạng thái đích đầu tiên (`cur.mask == fullMask`) được bật ra khỏi min-heap **chắc chắn là nghiệm tối ưu toàn cục**.

### 3.3. Width-Bounded Beam Search (`solveBeamSearch`)
Tìm kiếm phân tầng giới hạn độ rộng chùm $W$ (`cfg.beamWidth`, mặc định `64`), mở rộng được tới $N = 1000$:
- **Biểu diễn gọn:** Dùng mảng bitset `std::vector<uint64_t>` độ dài `words = (n + 63) / 64` và cây lịch sử `history[layer]` (`ParentRef{parentIdx, node}`) để truy vết lộ trình ở cuối mà không cần sao chép cả đường đi trong mỗi trạng thái.
- **Lọc & Cắt nhánh cục bộ mỗi tầng:**
  - Tại mỗi trạng thái trong chùm, lấy tối đa `lookaheadK = min(n, 25)` đỉnh chưa thăm có hạn gấp nhất để kiểm tra an toàn (`minTimeTo`).
  - Xếp hạng các bước đi tiếp theo theo $\text{localKey} = 4 \cdot t_{\text{cur}, v} + \text{waitTime} + \frac{l_v - F_v}{8}$; khi $N > 80$, chỉ giữ tối đa `cfg.beamBranchLimit = 32` ứng viên tốt nhất mỗi trạng thái cha.
- **Khử trùng Zobrist 64-bit & Chọn lọc Chùm:**
  - Mỗi khách hàng $v$ được gán mã băm 64-bit `nodeHash[v]`; khóa trạng thái là `maskHash ^ (nextNode * 0x9e3779b97f4a7c15ULL)`.
  - Các ứng viên trùng khóa chỉ giữ lại bản có điểm toàn cục nhỏ nhất:
    $$\text{score} = (\text{newCost} + \text{newRemMinIn}) \times 8 + \lfloor F_v / 16 \rfloor$$
  - Dùng `std::nth_element` giữ đúng $W$ trạng thái tốt nhất chuyển sang tầng kế tiếp.

---

## 4. Bảng Tham số Mặc định (`ExactSearchConfig`)

| Tham số | Giá trị mặc định | Áp dụng cho | Vai trò |
| :--- | :---: | :--- | :--- |
| `timeLimitSec` | `10.0` *(benchmark: `60.0`)* | Tất cả | Giới hạn thời gian (giây) cho mỗi bài |
| `seed` | `42` | `bnb`, `dp`, `beam` | Seed cho warm-start & Zobrist hash |
| `useWarmStart` | `true` | `bnb`, `dp` | Khởi tạo cận trên bằng `buildInitialSolution` |
| `maxDpN` | `22` *(trần cứng `30`)* | `dp` | Số khách hàng tối đa cho Bitmask DP |
| `maxAStarN` | `60` *(trần bitmask `63`)* | `astar` | Số khách hàng tối đa cho `uint64_t` mask |
| `maxAStarNodes` | `2,000,000` | `astar` | Giới hạn số nút cấp phát trong `pool` |
| `beamWidth` | `64` | `beam` | Độ rộng chùm $W$ giữ lại ở mỗi tầng |
| `beamBranchLimit` | `32` *(khi $N > 80$)* | `beam` | Số nhánh con tối đa mở rộng từ 1 trạng thái cha |

---

## 5. Kết quả Thực nghiệm Toàn diện (`60.0s` / bài — Tổng `540` bài)

Thực nghiệm được chạy đồng nhất bằng [`scripts/run_exact_bridge_60s.py`](scripts/run_exact_bridge_60s.py) (`timeLimitSec = 60.0`, MILP chạy với **SciPy HiGHS** `1.18.1` trong `.venv`) và kiểm chứng độc lập toàn bộ file `.out` (`0` lỗi `VERIFY_FAIL`). Số liệu lưu tại [`results/exact_bridge_60s/summary_60s.md`](results/exact_bridge_60s/summary_60s.md).

### 5.1. Tổng quan trên `75` bài Tự sinh Open-TSPTW (`data/input/`)
| Bộ giải | `N=10` (10) | `N=20` (10) | `N=50` (10) | `N=200` (15) | `N=500` (15) | `N=1000` (15) | Tổng Khả thi (`75`) | Avg Gap vs Ref | Avg Time |
| :--- | :---: | :---: | :---: | :---: | :---: | :---: | :---: | :---: | :---: |
| **`bnb`** | 10/10 (`4,869.1`) | 10/10 (`7,386.7`) | 10/10 (`13,266.4`) | **15/15** (`25,344.9`) | **10/15** (`41,831.0`) | **9/15** (`59,744.6`) | **64/75** | +1.523% | 30.198s |
| **`milp`** (HiGHS) | 10/10 (`4,869.1`) | 10/10 (`7,386.7`) | **10/10** (`13,261.6`) | 9/15 (`26,334.6`) | 5/15 (`42,515.2`) | 1/15 (`59,455.0`) | **45/75** (`44` OPT) | +0.004% | 31.996s |
| **`beam`** (`W=64`) | 10/10 (`4,869.1`) | 9/10 (`7,456.9`) | 10/10 (`13,262.3`) | 7/15 (`26,264.1`) | 3/15 (`42,417.0`) | 2/15 (`59,586.5`) | **41/75** | +0.002% | 0.257s |
| **`astar`** ($N \le 60$) | 10/10 (`4,869.1`) | 10/10 (`7,386.7`) | **10/10** (`13,261.6`) | — *(vượt cap)* | — | — | **30/75** | **+0.000%** | 0.100s |
| **`dp`** ($N \le 22$) | 10/10 (`4,869.1`) | 10/10 (`7,386.7`) | — *(vượt cap)* | — | — | — | **20/75** | **+0.000%** | 0.097s |

Phân rã theo độ rộng cửa sổ trên nhóm cỡ lớn ($N \in \{200, 500, 1000\}$):
- **`tight` (15 bài):** `bnb` đạt `15/15` (`0.000%` ở $N=200, 500$; `+0.047%` ở $N=1000$); `milp` đạt `11/15 OPTIMAL` (`5/5` ở `N=200`, `5/5` ở `N=500`, `1/5` ở `N=1000`); `beam` đạt `10/15` (`0.000%` gap).
- **`med` (15 bài):** `bnb` đạt `14/15` (`+0.937%` ở `N=200`, `+2.944%` ở `N=500`, `+5.818%` ở `N=1000`); `milp` đạt `4/15` ở `N=200` (`3` OPT, `+0.043%`); `beam` đạt `2/15` ở `N=200` (`+0.000%`).
- **`wide` (15 bài):** `bnb` giải được `5/5` ở `N=200` (`+10.824%`) và `0/10` ở `N=500, 1000`; `milp` và `beam` đều `0/15` trên nhóm `wide`.

### 5.2. Tổng quan trên `465` bài Chuẩn Quốc tế (`data/lit_inp/closed/`)
| Bộ dữ liệu (Số bài) | `bnb` | `beam` (`W=64`) | `milp` (HiGHS) | `astar` ($N \le 60$) | `dp` ($N \le 22$) |
| :--- | :---: | :---: | :---: | :---: | :---: |
| `Dumas` (135) | 135/135 (`41` BKS, +3.482%) | 124/135 (`91` BKS, +0.388%) | 65/135 (`54` OPT, `56` BKS, +0.427%) | **50/135 (`50` BKS, +0.000%)** | **25/135 (`25` BKS, +0.000%)** |
| `Gendreau` (130) | 130/130 (`23` BKS, +13.324%) | 117/130 (`22` BKS, +8.426%) | 27/130 (`22` OPT, `23` BKS, +1.161%) | **39/130 (`39` BKS, +0.000%)** | **25/130 (`25` BKS, +0.000%)** |
| `Ohlmann` (25) | 25/25 (`0` BKS, +23.920%) | 15/25 (`0` BKS, +17.664%) | 0/25 (—) | — *(N > 60)* | — *(N > 22)* |
| `AFG` (50) | 50/50 (`15` BKS, +3.048%) | 45/50 (`13` BKS, +0.466%) | 26/50 (`19` OPT, `19` BKS, +0.342%) | **26/50 (`26` BKS, +0.000%)** | **20/50 (`20` BKS, +0.000%)** |
| `SilvaUrrutia` (125) | 125/125 (`2` BKS, +7.025%) | 73/125 (`20` BKS, +0.470%) | 52/125 (`47` OPT, `46` BKS, +0.232%) | — *(N > 60)* | — *(N > 22)* |
| **TỔNG (`465`)** | **465/465 (`81` BKS, +8.238%)** | **374/465 (`146` BKS, +3.621%)** | **170/465 (`142` OPT, `144` BKS, +0.471%)** | **115/465 (`115` BKS, +0.000%)** | **70/465 (`70` BKS, +0.000%)** |

### 5.3. Nhận xét & So sánh Đặc tính 5 Thuật toán
1. **`A* Search` là lựa chọn tối ưu nhất cho $N \le 60$:** Nhờ bảng đóng Pareto Dominance và cận dưới hợp lệ, `astar` giải trọn `30/30` bài `Small` và `115/136` bài quốc tế có $N \le 60$ (đạt `100%` khớp BKS trên tất cả `115` bài tìm được, với thời gian trung bình `0.286s`).
2. **`Dominance DP` đạt tốc độ cực nhanh cho $N \le 22$:** Giải `100%` tối ưu toàn cục (`20/20` tự sinh, `70/70` quốc tế) với thời gian trung bình `< 0.31s`, nhưng bị chặn bởi tăng trưởng hàm mũ $O(2^N)$ khi $N > 22$.
3. **`MILP (SciPy HiGHS)` chứng minh tối ưu tốt trên bài cỡ trung cửa sổ hẹp:** Đạt `44` nghiệm `OPTIMAL` trên bộ tự sinh (lên tới `N=1000 tight`) và `142` nghiệm `OPTIMAL` trên bộ quốc tế (gồm `47` bài `SilvaUrrutia`), nhưng suy giảm mạnh khi cửa sổ mở rộng (`wide`, `OhlmannThomas`) do Big-$M$ nới lỏng làm yếu cận LP.
4. **`Branch & Bound` có độ phủ khả thi cao nhất nhưng dễ bão hòa thời gian:** Nhờ warm-start + DFS, `bnb` đạt `64/75` tự sinh và `465/465` quốc tế, nhưng ở $N \ge 60$ cây tìm kiếm quá lớn khiến hầu hết các bài chạm trần `60s` với gap `+8.238%`.
5. **`Beam Search` (`W=64`) siêu nhanh nhưng thiếu cơ chế sửa lỗi ngược:** Hoàn thành mỗi bài chỉ trong `0.08s–0.26s`, đạt `0.000%` gap trên hầu hết các bài cửa sổ hẹp tìm được nghiệm, song không có backtracking nên tỷ lệ khả thi giảm khi cửa sổ rộng ở $N$ lớn (`374/465` quốc tế, `41/75` tự sinh).

---

## 6. Hướng dẫn Biên dịch, Kiểm thử & Chạy CLI

```bash
# Biên dịch C++20 (-O3) và chạy Unit Tests cho nhóm Exact & Bridge
cmake -B build && cmake --build build
ctest --test-dir build -R ExactSearch --output-on-failure

# Giải 1 bài lẻ với giới hạn 60s
./build/tsptw data/input/n50_01.inp out.out astar -t 60.0
./build/tsptw data/input/n200_tight_01.inp out.out beam -t 60.0 --beam-width 64
.venv/Scripts/python.exe src/milpsolver.py data/input/n20_01.inp 60.0

# Chạy toàn bộ benchmark 60s trên 540 bài
.venv/Scripts/python.exe scripts/run_exact_bridge_60s.py --solvers beam dp astar bnb milp -t 60.0 -j 12
```
