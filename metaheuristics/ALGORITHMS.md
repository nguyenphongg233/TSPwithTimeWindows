# Mô tả Thuật toán: Simulated Annealing (`SA`) & Tabu Search (`TS`) cho Open-TSPTW

Tài liệu này trình bày chi tiết mô hình toán học, cấu trúc dữ liệu, cơ chế đánh giá tăng tốc và thiết kế thuật toán của hai bộ giải độc lập trong thư mục [`metaheuristics/`](README.md): **Simulated Annealing (`sa_solver`)** và **Tabu Search (`tabu_solver`)**.

---

## 1. Mô hình Hóa & Hàm Phạt Thích nghi (`Adaptive Penalty`)

### 1.1. Biểu diễn Nghiệm (`RouteSolution`)
Xét bài toán **Open-TSPTW (`open_travel_v2`)** gồm depot `0` và $N$ khách hàng $\{1, \dots, N\}$ với cửa sổ thời gian $[e_u, l_u]$, thời gian phục vụ $s_u$ và ma trận di chuyển $t_{u,v} \ge 0$ (có thể bất đối xứng).

Lộ trình được biểu diễn bởi mảng $\pi = (\pi_0, \pi_1, \dots, \pi_N)$ với $\pi_0 = 0$ cố định và $(\pi_1, \dots, \pi_N)$ là một hoán vị của $\{1, \dots, N\}$. Thời điểm đến, bắt đầu, hoàn thành và độ trễ tại từng vị trí $k = 1 \dots N$:

$$
A_k = F_{k-1} + t_{\pi_{k-1}, \pi_k}, \qquad
B_k = \max(A_k, e_{\pi_k}), \qquad
F_k = B_k + s_{\pi_k}, \qquad
\omega_k = \max(0,\; F_k - l_{\pi_k})
$$

với $F_0 = 0$. Hai đại lượng cốt lõi của nghiệm là:
- **Chi phí di chuyển (tuyến mở):** $C(\pi) = \sum_{k=1}^{N} t_{\pi_{k-1}, \pi_k}$
- **Tổng phạt vi phạm cửa sổ thời gian:** $P(\pi) = \sum_{k=1}^{N} \omega_k$

Nghiệm $\pi$ **khả thi** khi và chỉ khi $P(\pi) = 0$.

### 1.2. Hàm Mục tiêu Phạt Thích nghi (Soft Time Windows)
Trên các bài quy mô lớn ($N = 200 \dots 1000$) hoặc có cửa sổ chặt, việc ép mọi bước nhảy phải khả thi tuyệt đối dễ làm thuật toán đơn điểm bị cô lập trong một thành phần liên thông hẹp. Cả `SA` và `TS` đều tìm kiếm trên không gian mở rộng (cho phép tạm thời đi qua nghiệm vi phạm nhẹ) theo hàm mục tiêu:

$$
f_{\lambda}(\pi) = C(\pi) + \lambda \cdot P(\pi)
$$

- **Cơ chế tự điều chỉnh $\lambda$:** Sau mỗi chu kỳ `adaptInterval` vòng lặp, dựa trên tỷ lệ nghiệm khả thi $r_{\text{feas}}$ trong chu kỳ đó:
  - Nếu $r_{\text{feas}} > 0.75$: giảm $\lambda$ ($\lambda \leftarrow \max(\lambda_{\min},\; \alpha_{\downarrow} \cdot \lambda)$) để khuyến khích khám phá mạnh hơn qua biên khả thi.
  - Nếu $r_{\text{feas}} < 0.25$: tăng $\lambda$ ($\lambda \leftarrow \min(\lambda_{\max},\; \alpha_{\uparrow} \cdot \lambda)$) để kéo nhanh quỹ đạo tìm kiếm quay về miền khả thi.
- **Bảo toàn nghiệm tốt nhất:** Thuật toán luôn duy trì riêng `bestFeasible` (chỉ cập nhật khi $P(\pi) = 0$ và $C(\pi) < C(\text{bestFeasible})$) và kiểm chứng lại bằng `evaluateFullRoute(..., checkPermutation=true)` trước khi xuất kết quả.

---

## 2. Tiền xử lý, Khởi tạo & Tăng tốc Đánh giá Láng giềng

### 2.1. Tiền xử lý (`Instance::preprocess` — [model.cpp](src/model.cpp))
1. **Thu hẹp cửa sổ thời gian (*Dumas et al., 1995*):** Cập nhật lặp thời điểm đến sớm nhất `tightE[v]` từ depot và từ tập tiền nhiệm tương thích (tối đa 4 lượt quét), đồng thời xây dựng ma trận tương thích `compatible(u, v)` kiểm tra điều kiện $\max(\text{tightE}[u] + s_u + t_{u,v},\; \text{tightE}[v]) + s_v \le \text{tightL}[v]$.
2. **Danh sách Ứng viên (`Candidate List`, $K = 40$):** Với mỗi đỉnh $u$, chọn $K$ đỉnh $v$ gần nhất theo điểm tổng hợp khoảng cách địa lý và độ gần cửa sổ thời gian:
   $$\text{score}(u, v) = 10 \cdot t_{u,v} + \frac{|(\text{tightE}[u] + \text{tightL}[u]) - (\text{tightE}[v] + \text{tightL}[v])|}{4} + M_{\text{incomp}}$$
   giúp cắt tỉa mạnh các nước đi vô vọng khi $N$ lớn.

### 2.2. Đánh giá Nước đi Tăng dần có Thoát sớm (`Early-Exit Suffix Evaluation`)
Để đánh giá nhanh một nước đi chỉ làm thay đổi đoạn vị trí $[\text{minPos}, \text{maxPos}]$ mà **không cấp phát bộ nhớ động**:
- Duy trì mảng cộng dồn phạt tiền tố $\text{prefixPen}[k] = \sum_{j=1}^{k} \omega_j$ và mảng vị trí ngược `posOfNode[u]`.
- **Chi phí di chuyển $C(\pi')$:** Tính chính xác trong $O(\text{maxPos} - \text{minPos})$ bằng cách chỉ cộng/trừ các cạnh chạm vào đoạn $[\text{minPos}, \text{maxPos}]$.
- **Tổng phạt $P(\pi')$:** Khởi tạo bằng $\text{prefixPen}[\text{minPos} - 1]$ trong $O(1)$, sau đó lan truyền thời gian hoàn thành từ $\text{minPos}$ về cuối tuyến. **Điều kiện thoát sớm:** ngay khi $k > \text{maxPos}$ và $F'_k = F_k$ (thời điểm hoàn thành khớp lại lịch cũ do có khoảng chờ $e_{\pi_k}$ hấp thụ độ trễ), phần đuôi còn lại hoàn toàn không đổi nên cộng ngay $\text{prefixPen}[N] - \text{prefixPen}[k]$ và dừng vòng lặp lập tức.

### 2.3. Heuristic Khởi tạo Đa điểm (`buildInitialSolution` — [init_heuristic.cpp](src/init_heuristic.cpp))
Trong ngân sách khởi tạo `clamp(0.10 * T, 0.02s, 0.25s)`:
1. Thử 3 thứ tự xác định: Earliest Due Date ($l_u$), Earliest Latest-Start ($l_u - s_u$), và điểm giữa cửa sổ $(e_u + l_u)/2$.
2. Chạy **Lookahead Nearest Feasible Neighbor** (1 lượt xác định + nhiều lượt ngẫu nhiên chọn trong top-3 ứng viên với trọng số ngẫu nhiên cho `travel`, `wait`, `slack`), kiểm tra nhìn trước an toàn với 15 đỉnh chưa thăm có hạn gấp nhất (`urgentOrder`).
3. Trả về nghiệm khả thi tốt nhất; nếu chưa có nghiệm khả thi, trả về nghiệm có `penalty` nhỏ nhất để pha metaheuristic tiếp tục sửa.

---

## 3. Thuật toán 1: Simulated Annealing (`sa_solver`)

Cài đặt tại [sa_solver.hpp](include/sa_solver.hpp) và [sa_solver.cpp](src/sa_solver.cpp).

### 3.1. Sơ đồ Luồng Thuật toán
```mermaid
flowchart TD
    A["Khởi tạo: buildInitialSolution(inst)"] --> B["T0 = 0.35 * avgTravelCost, lambda = 25"]
    B --> C["Chọn ngẫu nhiên 1 trong 4 láng giềng\nRelocate (45%) | Swap (20%) | 2-Opt (20%) | Or-Opt-2 (15%)"]
    C --> D["Đánh giá ứng viên bằng PrefixPen + Early-Exit"]
    D --> E{"delta <= 0 hoặc U(0,1) < exp(-delta / T)?"}
    E -- "Chấp nhận" --> F["Commit nước đi & Cập nhật bestFeasible"]
    E -- "Từ chối" --> G["Cập nhật thống kê cửa sổ khả thi"]
    F --> G
    G --> H["Điều chỉnh lambda sau mỗi 100 vòng\nLàm nguội T theo thời gian thực WallTimer"]
    H --> I{"Trì trệ >= 40,000 vòng?"}
    I -- "Có" --> J["Reheat T = 0.6 * T0 + Kick từ bestFeasible"]
    I -- "Không" --> K{"Hết timeLimitSec?"}
    J --> K
    K -- "Chưa" --> C
    K -- "Hết" --> L["Kiểm chứng toàn tuyến & Trả về bestFeasible"]
```

### 3.2. Chi tiết Thiết kế
- **Danh mục 4 láng giềng có dẫn hướng:**
  1. **`Relocate` (45%):** Dịch chuyển 1 khách hàng từ vị trí $a$ sang vị trí $b$. Khi $N > 80$, với xác suất 70% chọn $b$ kề vị trí của một đỉnh thuộc `candidates[tour[a]]`.
  2. **`Swap` (20%):** Hoán đổi 2 khách hàng tại vị trí $a, b$ (65% lấy từ `candidates` khi $N > 80$).
  3. **`2-Opt` (20%):** Đảo ngược đoạn $[a, b]$ với độ dài tối đa `min(N-1, 35)` khi $N > 80$ để hạn chế phá vỡ mạnh cửa sổ thời gian.
  4. **`Or-Opt-2` (15%):** Dịch chuyển nguyên khối 2 khách hàng liên tiếp $[a, a+1]$ sang vị trí $b$ (giữ nguyên chiều nội bộ của khối).
- **Lịch làm nguội đồng bộ thời gian thực:** Cứ mỗi 256 vòng lặp, cập nhật nhiệt độ theo tiến độ thời gian còn lại trong chu kỳ hiện tại:
  $$T(t) = T_0 \cdot \left(\frac{T_{\min}}{T_0}\right)^{p}, \qquad p = \text{clamp}\!\left(\frac{t - t_{\text{reheat}}}{T_{\text{limit}} - t_{\text{reheat}}},\; 0,\; 1\right)$$
  giúp SA thích ứng mượt với mọi giới hạn thời gian (`0.3s`, `5s`, `60s`) mà không bị đóng băng quá sớm hay quá muộn.
- **Reheating & Kick khi trì trệ:** Nếu trải qua `40,000` vòng không cải thiện kỷ lục, đặt lại $T \leftarrow 0.6 \cdot T_0$, quay về `bestFeasible` và áp dụng `clamp(N/20, 2, 10)` bước `Relocate` ngẫu nhiên để thoát cực trị địa phương.

---

## 4. Thuật toán 2: Tabu Search (`tabu_solver`)

Cài đặt tại [tabu_solver.hpp](include/tabu_solver.hpp) và [tabu_solver.cpp](src/tabu_solver.cpp).

### 4.1. Sơ đồ Luồng Thuật toán
```mermaid
flowchart TD
    A["Khởi tạo: buildInitialSolution(inst)"] --> B["Khởi tạo bảng tabuUntil[node][pos] = 0\nTenure động ~ sqrt(N)"]
    B --> C["Quét toàn bộ ứng viên 3 láng giềng:\nRelocate + Swap + Short-Span 2-Opt"]
    C --> D{"Nước đi đang Tabu?"}
    D -- "Có" --> E{"Thỏa Aspiration\n(Kỷ lục khả thi mới hoặc giảm min-penalty)?"}
    D -- "Không" --> F["Cập nhật best-admissible theo f_lambda"]
    E -- "Có" --> F
    E -- "Không" --> C
    F --> G["Ghi hạn Tabu cho vị trí cũ\nCommit nước đi tốt nhất & Cập nhật bestFeasible"]
    G --> H["Điều chỉnh lambda sau mỗi 25 vòng"]
    H --> I{"Trì trệ >= 150 vòng?"}
    I -- "Có" --> J["Diversification: Kick từ bestFeasible & Xóa bảng Tabu"]
    I -- "Không" --> K{"Hết timeLimitSec?"}
    J --> K
    K -- "Chưa" --> C
    K -- "Hết" --> L["Kiểm chứng toàn tuyến & Trả về bestFeasible"]
```

### 4.2. Chi tiết Thiết kế
- **Chiến lược Khảo sát `Best-Admissible` thích nghi theo $N$:**
  - **`Relocate`:** Khi $N \le 100$ duyệt đầy đủ toàn bộ $O(N^2)$ cặp $(a, b)$. Khi $N > 100$, với mỗi vị trí $a$, chỉ xét lân cận $a \pm 2$ và tối đa 24 vị trí ứng viên quanh `candidates[tour[a]]`, giảm độ phức tạp xuống $O(N \cdot K)$.
  - **`Swap`:** Duyệt đầy đủ khi $N \le 60$; khi $N > 60$ giới hạn top-16 `candidates`.
  - **Short-Span `2-Opt`:** Duyệt các đoạn đảo có độ dài tối đa 15 (khi $N \le 100$) hoặc 12 (khi $N > 100$).
- **Bảng Cấm Thuộc tính (`Attribute-Based Tabu List`) & Thời hạn Động:**
  - Lưu mảng phẳng `tabuUntil[node * (N + 1) + pos]` ghi nhận vòng lặp hết hạn cấm việc đưa `node` quay lại vị trí `pos`.
  - Độ dài cấm lấy ngẫu nhiên trong $[\theta_{\min}, \theta_{\max}]$ với $\theta_{\min} = \max(5,\; \lfloor\sqrt{N}\rfloor + 2)$ và $\theta_{\max} = \max(\theta_{\min} + 4,\; 2\theta_{\min})$ nhằm chống lặp chu trình ở mọi quy mô $N$.
- **Tiêu chuẩn Khát vọng (`Aspiration Criterion`):** Cho phép vượt rào Tabu nếu nước đi tạo ra nghiệm khả thi tốt hơn hẳn `bestFeasible.travelCost`, hoặc (khi chưa có nghiệm khả thi) làm giảm `bestOverall.penalty`.
- **Đa dạng hóa (`Diversification`):** Sau `150` vòng không cải thiện kỷ lục, quay về `bestFeasible` (hoặc `bestOverall`), áp dụng `clamp(N/15, 3, 14)` bước `Relocate` ngẫu nhiên và xóa sạch `tabuUntil` để mở vùng tìm kiếm mới.

---

## 5. Bảng Tóm tắt Tham số Mặc định

| Tham số | Simulated Annealing (`SAConfig`) | Tabu Search (`TabuConfig`) | Vai trò |
| :--- | :---: | :---: | :--- |
| `initialLambda` | `25.0` | `25.0` | Hệ số phạt vi phạm thời gian ban đầu |
| `[minLambda, maxLambda]` | `[2.0, 5000.0]` | `[2.0, 5000.0]` | Biên giới hạn của hệ số phạt thích nghi |
| `adaptInterval` | `100` vòng | `25` vòng | Chu kỳ cập nhật $\lambda$ (tỷ lệ khả thi) |
| Hệ số tăng / giảm $\lambda$ | `×1.25` / `×0.90` | `×1.30` / `×0.85` | Tốc độ phản hồi khi lệch miền khả thi |
| `stagnationIters` | `40,000` vòng | `150` vòng | Ngưỡng trì trệ kích hoạt Reheat / Diversification |
| Nhiệt độ / Độ dài cấm | $T_0 = 0.35 \cdot \bar{t}$, $T_{\min} = 10^{-3}$ | $\theta \in [\sqrt{N}+2,\; 2(\sqrt{N}+2)]$ | Kiểm soát cân bằng khám phá – khai thác |
| `candidateK` | `40` | `40` | Số láng giềng ứng viên khi $N$ lớn |
