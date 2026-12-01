# Baseline GVNS — da Silva & Urrutia (2010)

Thư mục này chứa bản cài đặt chuẩn hóa bằng C++20 của thuật toán **General Variable Neighborhood Search (GVNS)** cho bài toán **Open-TSPTW** (`open_travel_v2`), dựa trên bài báo và mã nguồn công bố của tác giả:

- **Bài báo gốc:** R. F. da Silva & S. Urrutia (2010), *"A General VNS heuristic for the traveling salesman problem with time windows"*, *Discrete Optimization*, 7(4), 203–211.
- **Mã nguồn đối chiếu:** [`https://github.com/sashakh/TSPTW`](https://github.com/sashakh/TSPTW) (đóng gói từ code gốc của R. F. da Silva, giấy phép Public Domain / Unlicense).

---

## 1. Bảng Quy ước Ký hiệu Toán học & Biến trong Code (Notation)

Để tránh nhầm lẫn giữa ký hiệu bài báo (Closed TSPTW, hạn bắt đầu phục vụ), tên biến viết tắt trong repo `sashakh/TSPTW`, và quy chuẩn `open_travel_v2` của dự án hiện tại (Open-TSPTW, hạn hoàn thành phục vụ), toàn bộ thư mục `baseline/` thống nhất hệ thống ký hiệu sau:

### 1.1. Dữ liệu bài toán (`baseline::Instance`)

| Ý nghĩa toán học | Bài báo (2010) | Repo `sashakh/TSPTW` | Dự án chính (`include/`) | Chuẩn hóa trong `baseline/` |
| :--- | :---: | :--- | :--- | :--- |
| Số lượng khách hàng | $n$ | `numNodes - 1` | `problem.n` ($N$) | `inst.n` ($N$) |
| Tổng số đỉnh (gồm Depot `0`) | $n + 1$ | `numNodes` | `n + 1` | `inst.n + 1` |
| Thời điểm sớm nhất **bắt đầu** phục vụ đỉnh $u$ | $a_u$ | `readytime[u]` | `customers[u].e` ($e_u$) | `inst.earliest[u]` ($e_u$) |
| Thời điểm muộn nhất **hoàn thành** phục vụ đỉnh $u$ | $b_u + s_u$ | *(không lưu trực tiếp)* | `customers[u].l` ($l_u$) | `inst.latest[u]` ($l_u$) |
| Thời gian phục vụ tại đỉnh $u$ | $s_u$ | `TSPTWPoint::service` | `customers[u].s` ($s_u$) | `inst.service[u]` ($s_u$) |
| Thời điểm muộn nhất **bắt đầu** phục vụ đỉnh $u$ | $b_u$ | `duedate[u]` | $l_u - s_u$ | `inst.latestStart[u]` ($b_u = l_u - s_u$) |
| Thời gian / chi phí di chuyển trực tiếp $u \to v$ | $d_{u,v}$ | *(gộp chung vào `matrix`)* | `getTravel(u, v)` ($t_{u,v}$) | `inst.travel(u, v)` ($t_{u,v}$) |
| Điều kiện $u$ có thể đứng trước $v$ trên tuyến khả thi | $\text{comp}(u, v)$ | `compatible[u][v]` | *(kiểm tra trực tiếp)* | `inst.isCompatible(u, v)` |

> **Công thức ma trận tương thích `compatible`:**
> Với $u \in \{0..N\}, v \in \{1..N\}, u \ne v$:
> $$\text{isCompatible}(u, v) \iff \max\big(e_u + s_u + t_{u,v},\; e_v\big) + s_v \le l_v$$
> Nếu điều kiện này sai, ngay cả khi rời $u$ ở thời điểm sớm nhất có thể, xe vẫn không kịp hoàn thành $v$ trước hạn $l_v$ $\Rightarrow$ $u$ không bao giờ đứng trước $v$ trong bất kỳ tuyến khả thi nào.

---

### 1.2. Biểu diễn nghiệm & Lan truyền thời gian (`baseline::RouteSolution`)

Lộ trình được lưu trong mảng `tour[0..N]` kích thước $N + 1$ với **`tour[0] = 0` cố định là depot**, và `(tour[1], ..., tour[N])` là một hoán vị của $\{1, \dots, N\}$:

| Đại lượng | Công thức toán học ($k = 1 \dots N,\; u = \text{tour}[k-1],\; v = \text{tour}[k]$) | Repo `sashakh/TSPTW` | Chuẩn hóa trong `baseline/` |
| :--- | :--- | :--- | :--- |
| Thời điểm hoàn thành tại Depot | $F_0 = 0$ | `sum = 0` | `finishTime[0] = 0` |
| Thời điểm đến đỉnh thứ $k$ | $A_k = F_{k-1} + t_{u, v}$ | `inc[k-1]` | `arrival` |
| Thời điểm bắt đầu phục vụ | $B_k = \max(A_k, e_v)$ | `max(readytime[v], sum)` | `start` |
| Thời điểm hoàn thành phục vụ | $F_k = B_k + s_v$ | *(ẩn trong bước kế tiếp)* | `sol.finishTime[k]` ($F_k$) |
| Độ trễ tại vị trí $k$ | $\omega_k = \max(0,\; F_k - l_v)$ | `max(0, sum - duedate[v])` | `max(0, finish - latest[v])` |
| **Tổng phạt Pha 1** | $P(\text{tour}) = \sum_{k=1}^{N} \omega_k$ | `TSPTWCons::penalty` | `sol.penalty` |
| **Tính khả thi** | $P(\text{tour}) = 0 \iff F_k \le l_{\text{tour}[k]}\ (\forall k)$ | `penalty() == 0` | `sol.feasible` |
| **Hàm mục tiêu Pha 2 (Open-TSPTW)** | $C(\text{tour}) = \sum_{k=1}^{N} t_{\text{tour}[k-1],\, \text{tour}[k]}$ | `getPathDistance()` *(Closed)* | `sol.travelCost` *(Open)* |
| Thời điểm kết thúc hành trình | $F_N$ | *(không xuất)* | `sol.completionTime` |

---

## 2. Kết quả Kiểm định Mã nguồn gốc `sashakh/TSPTW` (Code Audit)

Qua rà soát toàn bộ mã nguồn gốc tại `https://github.com/sashakh/TSPTW`, có **6 lỗi kỹ thuật và điểm bất tương thích** cần phải xử lý khi đưa vào làm baseline chuẩn xác:

1. **Lỗi gõ nhầm gây ghi đè bộ nhớ ngầm tại `tsptwcons.cpp:296`:**
   - Code gốc viết: `this->unfeasible[this-this>unfeasibleSize] = aux;` thay vì `this->unfeasible[this->unfeasibleSize] = aux;`.
   - Trong C++, `this - this` bằng `0` (`ptrdiff_t`), sau đó `0 > unfeasibleSize` trả về `false` (`0`), khiến chương trình âm thầm ghi đè lên phần tử `unfeasible[0]` mà trình biên dịch không báo lỗi cú pháp.
   - **Khắc phục:** Đã sửa chuẩn trong `Phase1Feasibility::runPenaltyLocalSearch` (`phase1_feasibility.cpp`).

2. **Lỗi dùng chỉ số vị trí thay vì mã đỉnh trong `VNS::disturb` (`vns.cpp:97, 108`):**
   - Code gốc sinh vị trí ngẫu nhiên `n1pos` nhưng lại tra bảng `compatible[n1pos][naux]` thay vì dùng mã đỉnh `s->solution[n1pos]`.
   - **Khắc phục:** Dùng đúng `movedNode = sol.tour[fromPos]` trong `shakeFeasibleSolution` (`gvns_solver.cpp`).

3. **Lỗi gán đối xứng cưỡng bức `setDistance` (`tsptw.cpp:40-44`) và độ lệch $s_i$ trong `Local2Opt` (`local2opt.cpp:78-84`):**
   - Trong `tsptwreader.cpp:48-49`, tác giả gộp `dist + service[i]` vào cạnh, nhưng `TSPTW::setDistance(n1, n2, d)` lại gán đè cả hai chiều `matrix[n1][n2] = matrix[n2][n1] = d`, làm mất giá trị `service` đúng khi $s_i \ne s_j$.
   - Hơn nữa, trong `Local2Opt`, việc tính `s1 - s2` trên ma trận đã cộng gộp `service` bị dư một lượng $(s_{n_3} - s_{n_2})$ khi thời gian phục vụ giữa các khách hàng khác nhau.
   - **Khắc phục:** Tách bạch hoàn toàn `inst.service[u]` và `inst.travel(u, v)` + mảng cộng dồn `fwdCostPrefix_` / `revCostPrefix_`, đồng thời bỏ cạnh quay về depot `0` để tối ưu đúng 100% hàm mục tiêu `Open-TSPTW`.

4. **Biến đổi ma trận bằng `triangleInequality()` (`tsptw.cpp:92-107`):**
   - Code gốc đặt sai thứ tự vòng lặp Floyd–Warshall (`i-j-k` thay vì `k-i-j`) và sửa trực tiếp ma trận chi phí đầu vào. Trong quy chuẩn `open_travel_v2`, chi phí đi trực tiếp $t_{u,v}$ không được phép sửa đổi.
   - **Khắc phục:** Giữ nguyên tuyệt đối ma trận `travelMatrix` đọc từ file `.inp`.

5. **Treo vô hạn ở Pha 1 & Không hỗ trợ giới hạn thời gian / đa luồng:**
   - `TSPTWCons::process()` lặp `while (penalty > 0)` không có điều kiện dừng theo thời gian và thiếu `return` ở cuối hàm; `mtrandom.cpp` dùng mảng `static` toàn cục gây xung đột dữ liệu (data race) nếu chạy benchmark đa luồng; `Makefile` gốc ghi đè cờ `-O3` bằng `-g`.
   - **Khắc phục:** Tích hợp `WallTimer` kiểm tra `timeLimitSec` xuyên suốt cả Pha 1 và Pha 2, dùng `std::mt19937` độc lập cho từng luồng, biên dịch với `-O3 -Wall -Wextra` không còn bất kỳ cảnh báo nào.

6. **Lưu ý tên gọi láng giềng (`LocalGenius` thực chất là `1-shift`):**
   - Trong `sashakh/TSPTW`, lớp `LocalGenius` (`localgenius.cpp`) thực chất cài đặt phép dịch chuyển 1 đỉnh (**1-shift / relocate** đúng như mô tả trong bài báo năm 2010), không phải phép chèn mở rộng GENIUS của Gendreau (1998). Trong `baseline/`, lớp này được đặt tên đúng bản chất là `Local1Shift`.

---

## 3. Cấu trúc Thuật toán GVNS (Giữ nguyên 100% tinh thần bài báo)

```text
Multi-Start GVNS (lặp đến hết timeLimitSec hoặc đủ 30 starts với --paper-starts)
  │
  ├── Pha 1: Phase1Feasibility (tương ứng TSPTWCons)
  │     ├── Khởi tạo hoán vị ngẫu nhiên tour[1..N]
  │     ├── Local Search giảm hàm phạt P(tour) trên 2 tập vị trí U (vi phạm) và F (thỏa mãn)
  │     └── VNS Shaking (1..N/2 bước 1-shift ngẫu nhiên) cho đến khi P(tour) == 0
  │
  └── Pha 2: Phase2VNS + LocalVND (khi đã có P(tour) == 0)
        ├── LocalVND: lặp Local1Shift -> Local2Opt (duy trì khả thi, giảm travelCost)
        └── VNS Loop (level = 1..7, iterPerLevel = 30):
              ├── Shaking: thực hiện 2 * level bước 1-shift ngẫu nhiên khả thi
              ├── LocalVND: tìm cực tiểu địa phương mới
              └── Nếu giảm travelCost -> cập nhật nghiệm & đưa level về 1; ngược lại tăng iter/level
```

---

## 4. Hướng dẫn Build & Chạy Baseline

Từ thư mục gốc của dự án (`TSPTW/`):

### 4.1. Biên dịch
```bash
cmake -S baseline -B baseline/build
cmake --build baseline/build
```

### 4.2. Giải một file `.inp` đơn lẻ
```bash
# Chạy với ngân sách 3.0 giây (cùng điều kiện với ALNS)
./baseline/build/gvns_baseline data/input/n200_med_01.inp data/output/gvns_baseline/n200_med_01.out -t 3.0

# Hoặc chạy đúng tối đa 30 vòng khởi tạo như thông số gốc trong bài báo
./baseline/build/gvns_baseline data/input/n50_01.inp data/output/gvns_baseline/n50_01.out -t 30.0 --paper-starts
```

### 4.3. Chạy Benchmark toàn bộ 75 Testcases (xuất CSV cùng chuẩn với dự án)
```bash
./baseline/build/gvns_baseline --bench all -t 3.0
```
- Tuyến đường khả thi xuất ra tại: `data/output/gvns_baseline/*.out`
- Kết quả thống kê CSV xuất ra tại: `results/gvns_baseline_benchmark_results.csv`

### 4.4. Chuyển đổi & Đối chiếu trên 290 Bộ Benchmark Quốc tế (Dumas, Gendreau, Ohlmann-Thomas)
Script `baseline/scripts/convert_and_bench_lit.py` tự động chuyển đổi 290 bộ test chuẩn quốc tế từ `data/lit_raw/` sang định dạng `.inp` (`data/lit_inp/closed/` bằng phép quy đổi tương đương 1-1 qua đỉnh đích giả `Sink Depot`, và `data/lit_inp/open/` cho Open-TSPTW thuần túy), kiểm chứng khớp 100% với nghiệm Best-Known thế giới và chạy song song cả `ALNS` lẫn `GVNS Baseline`:

```bash
python3 baseline/scripts/convert_and_bench_lit.py --mode closed -t 1.0
```

Kết quả đối chiếu thực tế với Best-Known Solutions (BKS) quốc tế tại giới hạn `1.0s`/bài (`results/lit_closed_benchmark_results.csv`):

| Bộ Benchmark Quốc tế | Số bài | `GVNS Baseline` Khả thi | `GVNS` đạt BKS/Opt | `GVNS` Avg Gap | `ALNS` Khả thi | `ALNS` đạt BKS/Opt | `ALNS` Avg Gap |
| :--- | :---: | :---: | :---: | :---: | :---: | :---: | :---: |
| **Dumas (1995)** ($N = 20..200$) | 135 | `135/135` | **`135/135`** | **`0.000%`** | `135/135` | `132/135` | `0.003%` |
| **GendreauDumasExtended (1998)** ($N = 20..100$) | 130 | `130/130` | **`127/130`** | **`0.015%`** | `130/130` | `120/130` | `0.073%` |
| **OhlmannThomas (2007)** ($N = 150..200$) | 25 | `25/25` | **`23/25`** | **`0.021%`** | `25/25` | `5/25` | `0.584%` |

