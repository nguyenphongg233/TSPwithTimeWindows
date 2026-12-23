# Mô tả Thuật toán: Granular Reactive Tabu Search with Path Relinking (`GRTS-PR`) cho Open-TSPTW

Tài liệu này trình bày chi tiết mô hình toán học, cấu trúc dữ liệu đánh giá nhanh, cơ chế tìm kiếm cấm phản ứng, chiến lược thoát cực tiểu đa tầng cho cửa sổ rộng và kết quả thực nghiệm của bộ giải **GRTS-PR Tabu Search** cài đặt tại [`include/tabu_search.hpp`](include/tabu_search.hpp) và [`src/tabu_search.cpp`](src/tabu_search.cpp).

---

## 1. Mô hình Bài toán & Hàm Mục tiêu

### 1.1. Biểu diễn Nghiệm (`open_travel_v2`)
Xét bài toán **Open-TSPTW** gồm depot `0` (cố định tại vị trí đầu, không quay về depot) và $N$ khách hàng $\{1, \dots, N\}$ với cửa sổ thời gian $[e_u, l_u]$, thời gian phục vụ $s_u$ và ma trận di chuyển bất đối xứng $t_{u,v} \ge 0$.

Một lộ trình được biểu diễn bởi mảng $\pi = (\pi_0, \pi_1, \dots, \pi_N)$ với $\pi_0 = 0$ và $(\pi_1, \dots, \pi_N)$ là hoán vị của $\{1, \dots, N\}$. Chi phí di chuyển tuyến mở là:

$$
C(\pi) = \sum_{k=1}^{N} t_{\pi_{k-1}, \pi_k}
$$

Nghiệm $\pi$ **khả thi** khi và chỉ khi mọi khách hàng $k = 1 \dots N$ đều hoàn thành phục vụ không muộn hơn hạn $l_{\pi_k}$ (tức tổng biến dạng thời gian $TW(\pi) = 0$).

### 1.2. Hàm Mục tiêu Phạt Thích nghi & Bộ nhớ Dài hạn
GRTS-PR tìm kiếm trên không gian mở rộng (cho phép tạm thời đi qua miền vi phạm để bắc cầu giữa các vùng khả thi rời rạc) bằng hàm mục tiêu phạt:

$$
f_{\alpha}(\pi) = C(\pi) + \alpha \cdot TW(\pi)
$$

trong đó $\alpha$ là trọng số phạt biến dạng thời gian được điều chỉnh liên tục theo **Dao động Chiến lược (`Strategic Oscillation`)**. Khi đánh giá một nước đi ứng viên $m$ không tạo ra cải thiện cục bộ (so với $f_{\alpha}(\pi)$ hiện tại), thuật toán cộng thêm thành phần phạt tần suất dài hạn nhằm đẩy tìm kiếm ra khỏi các cạnh lặp lại quá nhiều (`divLambda = 0.015`):

$$
\text{score}(m) = f_{\alpha}(\pi') + \lambda_{\text{div}} \cdot \bar{t} \cdot \sqrt{N} \cdot \frac{\sum_{(u,v) \in A^+(m)} \text{freq}(u,v)}{\max(1, \text{iter})}
$$

với $\bar{t}$ là chi phí cạnh trung bình của bài toán và $A^+(m)$ là tập các cạnh mới được thêm vào bởi nước đi $m$.

---

## 2. Đánh giá Nhanh bằng Đại số Monoid Time-Warp & Segment Tree

### 2.1. Đại số Monoid Time-Warp (`SegmentSummary`)
Áp dụng kỹ thuật **Time-Warp** (*Nagata et al., 2010; Vidal et al., 2013*) thích ứng cho **Open-TSPTW**, mỗi đoạn con liên tiếp $\sigma$ được tóm tắt bởi bộ giá trị bất biến:

$$
\Sigma(\sigma) = \bigl(\text{first},\; \text{last},\; C,\; D,\; TW,\; E,\; L\bigr)
$$

- Với một đỉnh đơn: depot $0$ có $(D, TW, E, L) = (0, 0, 0, 0)$; khách hàng $u$ có $(D, TW, E, L) = (s_u,\; 0,\; e_u,\; l_u - s_u)$ (thời điểm bắt đầu muộn nhất là $l_u - s_u$).
- **Phép nối kết hợp $O(1)$ (`concatSegments`):** Khi ghép đoạn $A$ theo sau bởi đoạn $B$ qua cạnh $t = t_{A.\text{last}, B.\text{first}}$:

$$
\Delta = D_A - TW_A + t, \qquad
\Delta_{WT} = \max(0,\; E_B - L_A - \Delta), \qquad
\Delta_{TW} = \max(0,\; E_A + \Delta - L_B)
$$

$$
\begin{aligned}
C_{A \oplus B}  &= C_A + C_B + t, \\
D_{A \oplus B}  &= D_A + D_B + t + \Delta_{WT}, \\
TW_{A \oplus B} &= TW_A + TW_B + \Delta_{TW}, \\
E_{A \oplus B}  &= \max(E_A,\; E_B - \Delta) - \Delta_{WT}, \\
L_{A \oplus B}  &= \min(L_A,\; L_B - \Delta) + \Delta_{TW}.
\end{aligned}
$$

Do tính kết hợp $(A \oplus B) \oplus C = A \oplus (B \oplus C)$, toàn bộ lộ trình khả thi **khi và chỉ khi** $TW(\pi) = 0$.

### 2.2. Chỉ mục Tuyến `RouteTimeWarpIndex` & Lọc Cận dưới $O(1)$
Sau mỗi nước đi được chấp nhận, `RouteTimeWarpIndex::build` dựng lại trong $O(N)$:
- Mảng tiền tố `pref[k]`, hậu tố `suff[k]` và các khối ngắn độ dài $2, 3$ cả chiều xuôi lẫn chiều ngược (`block2/3`, `revBlock2/3`) cho phép truy xuất $O(1)$.
- **Segment Tree lặp** lưu đồng thời tóm tắt xuôi (`fwd`) và ngược (`rev`) với bộ nhớ gọn chỉ ~160 KB tại $N = 1000$, hỗ trợ truy vấn đoạn con bất kỳ `queryFwd(l, r)` và `queryRev(l, r)` trong $O(\log N)$ (xử lý chính xác ma trận bất đối xứng cho cả `2-Opt` và `RevOr-Opt`).
- **Lọc cận dưới chi phí $O(1)$ không mất nghiệm (`eval*CostO1`):** Nhờ hai mảng cộng dồn chi phí xuôi/ngược `fwdCostPref` và `revCostPref`, chi phí di chuyển mới $C(\pi')$ của mọi nước đi được tính đúng trong $O(1)$. Nếu $C(\pi')$ (cộng cận dưới $O(1)$ của Time-Warp) đã tệ hơn nước đi hợp lệ tốt nhất hiện tại trong vòng lặp, ứng viên bị cắt tỉa ngay **trước khi chạm vào Segment Tree**.

---

## 3. Tiền xử lý Không-Thời gian & Tìm kiếm Hạt Thích nghi (`GranularPreprocessor`)

### 3.1. Thu hẹp Cửa sổ Thời gian Bảo toàn Tuyến mở
Khác với TSPTW tuyến đóng, trong **Open-TSPTW** khách hàng cuối cùng không phải quay về depot. Do đó, trong tối đa 8 lượt lan truyền (an toàn ngay cả khi không thỏa bất đẳng thức tam giác):
1. Xây dựng ma trận tương thích cung `compatible(u, v)` theo điều kiện $\max(\text{tightE}[u] + s_u + t_{u,v},\; \text{tightE}[v]) + s_v \le \text{tightL}[v]$.
2. Nâng cận dưới `tightE[v]` từ giá trị nhỏ nhất của tất cả các tiền nhiệm tương thích.
3. Chỉ hạ cận trên `tightL[u]` khi tồn tại khách hàng $w \neq u$ có $\text{tightE}[w] + s_w > \text{tightL}[u] - s_u$ (chắc chắn $u$ không thể là đỉnh cuối cùng), đảm bảo bảo toàn **100% hoán vị khả thi**.

### 3.2. Danh sách Ứng viên Hạt Hai chiều & Thích nghi Theo Độ rộng Cửa sổ
Định nghĩa tỷ số độ rộng cửa sổ chuẩn hóa:

$$
\text{widthRatio} = \frac{\frac{1}{N} \sum_{u=1}^{N} \max(1,\; l_u - e_u)}{\max(1,\; \bar{t})}, \qquad
w_{\text{slack}} = \frac{0.12}{1 + 1.5 \cdot \text{widthRatio}}
$$

- Mỗi đỉnh $u$ duy trì danh sách ứng viên tiến `fwdCandidates[u]` và lùi `bwdCandidates[u]` sắp theo điểm không-thời gian:
  $$\text{score}(u, v) = t_{u,v} + 0.45 \cdot \text{minWait}(u,v) + w_{\text{slack}} \cdot \text{slackGap}(u,v) + \mathbb{I}[\text{viol} > 0]\cdot(10^9 + 10\cdot\text{viol})$$
  Khi cửa sổ hẹp, $w_{\text{slack}}$ lớn giúp ưu tiên khớp thứ tự thời gian; khi cửa sổ rộng, $w_{\text{slack}} \to 0$ giúp tự động chuyển sang hình học khoảng cách TSP thuần túy.
- **Thích nghi độ hạt $K$ ở Phase 2 (`useAdaptiveWindowK`):**
  - Ở **Phase 1** (chưa tìm thấy nghiệm khả thi), giữ nguyên độ hạt gọn `candidateK = 28` (`maxCandidateK = 64`) để tối đa hóa tốc độ vòng lặp tìm nghiệm khả thi (đạt `75/75` khả thi trên tập tự sinh $N \le 1000$).
  - Ở **Phase 2** (đã có nghiệm khả thi), khi $\text{widthRatio} > 3.5$, đặt $w_f = \text{clamp}((\text{widthRatio} - 3.5)/10,\; 0,\; 1)$ và tự mở rộng độ hạt:
    - Với $N \le 450$: `effBaseK` mở rộng tới `80`, `effMaxK` tới `140`.
    - Với $N > 450$: `effBaseK` mở rộng tới `52`, `effMaxK` tới `112`.

---

## 4. Kiến trúc Vòng lặp Chính & Các Cơ chế Cốt lõi (`TabuSolver::solve`)

### 4.1. Sơ đồ Luồng Thuật toán
```mermaid
flowchart TD
    A["1. Tiền xử lý Open-TSPTW: Thu hẹp tightE/tightL + Granular Lists"] --> B["2. Khởi tạo Đa phương thức: buildInitialTour"]
    B --> C["3. Dựng RouteTimeWarpIndex, TabuMemory Zobrist 64-bit & EliteSet"]
    C --> D["4. Chọn láng giềng theo Token-Ring (Phase 1: Relocate/2-Opt | Phase 2: 5 họ)"]
    D --> E["5. Đánh giá ứng viên hạt: Lọc O(1) -> Monoid O(log N) -> Tabu/Aspiration + Div"]
    E --> F["6. Áp dụng nước đi tốt nhất & Cập nhật kỷ lục / EliteSet"]
    F --> G["7. Reactive TS (Zobrist cycle -> chỉnh Tenure) & Strategic Oscillation (alpha)"]
    G --> H{"Phase 1: Chưa khả thi?"}
    H -- "Đúng" --> H1["Mỗi 35 vòng: Exact Violated-Node Repair | >= 180 vòng: Unjam / Restart"]
    H -- "Sai (Phase 2)" --> I{"Trì trệ nhẹ (ejectPeriod)?"}
    H1 --> M
    I -- "Có" --> I1["Mở rộng activeK 12 vòng + 2-Step Ejection Chain"]
    I -- "Không" --> J{"Trì trệ sâu (prThreshold)?"}
    I1 --> J
    J -- "Có" --> K["Luân phiên (deepStagCount % 3): 1. Destroy-Repair | 2. Path Relinking | 0. Wide Double-Bridge"]
    J -- "Không" --> M{"Hết timeLimitSec?"}
    K --> M
    M -- "Chưa" --> D
    M -- "Hết" --> N["Kiểm chứng độc lập evaluateSolution() & Xuất nghiệm"]
```

### 4.2. Năm Họ Láng giềng & Lập lịch `Token-Ring`
Thay vì quét toàn bộ 5 họ láng giềng ở mọi vòng lặp (`Union`), GRTS-PR sử dụng chiến lược **`Token-Ring`**: tập trung khai thác sâu một họ láng giềng cho tới khi trải qua `patience` vòng liên tiếp không cải thiện $f_{\alpha}$ mới chuyển sang họ kế tiếp trong vòng tròn:

| Thứ tự vòng | Họ láng giềng | Mô tả thao tác | Ngưỡng `patience` (Phase 2) |
| :-: | :--- | :--- | :---: |
| 0 | `Relocate` | Di chuyển 1 khách hàng tới sau một đỉnh ứng viên | `14` |
| 1 | `TwoOpt` | Đảo ngược đoạn $[l, r]$ (đánh giá chính xác bất đối xứng qua `queryRev`) | `12` |
| 2 | `OrOpt(2,3)` | Di chuyển nguyên khối liên tiếp 2 hoặc 3 khách hàng (giữ chiều) | `7` |
| 3 | `RevOrOpt(2,3)` | Di chuyển khối 2 hoặc 3 khách hàng kèm đảo chiều nội bộ | `7` |
| 4 | `Swap` | Hoán đổi vị trí 2 khách hàng | `7` |

*(Ở Phase 1, vòng rút gọn chỉ quay giữa `Relocate ↔ TwoOpt` với `patience = 6` để tăng tốc tối đa việc hạ Time-Warp về 0.)*

### 4.3. Bộ nhớ Cấm 3 Tầng & Reactive Tabu Search (`TabuMemory`)
- **Cấm theo cạnh (`Edge-Based Tabu`):** Mỗi khi áp dụng nước đi $m$, mọi cạnh bị phá trong `m.removed` bị cấm tái chèn trong `currentTenure` vòng lặp (`tabuUntil[u][v] = iter + currentTenure`).
- **Tiêu chuẩn Khát vọng (`Aspiration Criterion`):** Cho phép vượt rào Tabu nếu nước đi tạo ra nghiệm khả thi phá kỷ lục toàn cục (`newTW == 0 && newCost < bestFeasCost_`), hoặc (khi chưa có nghiệm khả thi) làm giảm `bestMinTW_`.
- **Phát hiện Chu trình bằng Băm Zobrist 64-bit (`Reactive TS`, *Battiti & Tecchiolli, 1994*):**
  - Mỗi cạnh có hướng $(u, v)$ được gán một mã 64-bit ngẫu nhiên `edgeHash[u][v]`; hàm băm toàn tuyến $H(\pi) = \bigoplus_{k=1}^{N} \text{edgeHash}[\pi_{k-1}, \pi_k]$ được cập nhật trong $O(1)$ qua phép `XOR`.
  - Khi phát hiện lặp lại $H(\pi)$ trong khoảng chu kỳ $\le \max(80, 4 \cdot \theta_{\max})$: tăng `currentTenure` thêm `×1.25` (chặn trên tại $\max(45,\; \lfloor 3.5\sqrt{N} \rceil)$) và đếm `recentCycleCount`. Khi chạm `cycleEscapeLimit = 5`, kích hoạt ngay **Escape Perturbation**.
  - Ngược lại, sau $\max(40, 2 \cdot \theta)$ vòng không lặp, hạ dần `currentTenure` theo hệ số `×0.90` về tối thiểu `minTenure = 7`.

### 4.4. Dao động Chiến lược (`Strategic Oscillation`) & Sửa Pha 1
- Sau mỗi vòng lặp: nếu $TW(\pi) = 0$ thì giảm $\alpha \leftarrow \max(\alpha_{\min},\; \alpha / (1 + \delta))$; nếu $TW(\pi) > 0$ thì tăng $\alpha \leftarrow \min(\alpha_{\max},\; \alpha \cdot (1 + \delta))$ với $\delta = 0.15$.
- Ở Phase 1 khi $TW$ còn lớn ($> 1500$) và basin vẫn đang hạ đều (`itersSinceBasinTW < 60`), giới hạn trần $\alpha$ ở $35 \cdot \bar{t}$ để tránh đánh đổi quãng đường quá lớn chỉ để giảm rất ít vi phạm.
- Cứ mỗi `35` vòng ở Phase 1, chạy `repairViolatedNodesExact` (không bị lọc hạt) tập trung giải cứu các đỉnh đang vi phạm hạn; nếu trì trệ basin $\ge 180$ vòng, thực hiện lắc mục tiêu (`targeted unjam`) quanh các vị trí vi phạm hoặc tái khởi tạo chèn theo cửa sổ (`buildWindowedInsertionTour`).

### 4.5. Cơ chế Thoát Cực tiểu & Tăng cường cho Cửa sổ Rộng (Nâng cấp `v2`)
Khi trì trệ nhẹ (mỗi `ejectPeriod` = `140 / 70 / 45` vòng ứng với $N \le 100 / \le 300 / > 300$), thuật toán tạm mở rộng `activeK → effMaxK` trong `12` vòng và thử **2-Step Ejection Chain** (`tryEjectionChain`).

Khi trì trệ sâu (`itersSinceBest >= prThreshold`, với `prThreshold` = `300 / 150 / 90` theo $N$, và chặn tối đa `100` khi `widthRatio > 5.0 && n <= 450`), thay vì lặp đơn điệu một kiểu nhảy, GRTS-PR luân phiên **3 cơ chế bổ trợ nhau** theo `deepStagCount % 3`:
1. **Chế độ 1 — Savelsbergh $O(1)$ Destroy-Repair Kick (`runDestroyRepairKick`):**
   - Xuất phát từ `bestFeasTour_` (70%) hoặc một nghiệm tinh hoa ngẫu nhiên trong `EliteSet` (30%).
   - Phá hủy $q \in [q_{\min}, q_{\max}] \subseteq [6, 40]$ khách hàng (tỉ lệ thuận theo $N$ và `wideFactor`) bằng **Segment Removal (50%)** hoặc **Related / Shaw Removal (50%)**.
   - Sửa lại tuyến khả thi bằng bộ tiền/hậu tính lịch **Savelsbergh `maxLatestStart`** (kiểm tra tính khả thi chèn một khách hàng tại mọi vị trí trong $O(1)$), kết hợp **2-Regret (60%)** và **Noisy-Greedy (40%, nhiễu $\pm 3\% \bar{t}$)**, cuối cùng xác thực bằng `evaluateTourTimeWarpLinear`.
2. **Chế độ 2 — Path Relinking trên Tập Tinh hoa (`runPathRelinking` & `EliteSet`):**
   - `EliteSet` lưu tối đa `12` nghiệm khả thi tốt nhất với khoảng cách cạnh khác biệt (**Broken-Pairs Distance**) tối thiểu `3%` nhằm giữ đa dạng hố cực tiểu.
   - Dẫn hướng từng bước biến đổi nghiệm xuất phát tiến về nghiệm đích trong `EliteSet`, chọn nghiệm trung gian tốt nhất và đánh bóng bằng một chuỗi Tabu ngắn (`polishTourShortTabu`).
3. **Chế độ 0 — Wide Low-Warp Double-Bridge (`runEscapePerturbation`):**
   - Cắt một đoạn cục bộ thành 4 mảnh $S_1 | S_2 | S_3 | S_4$ rồi tái ghép thành $S_1 | S_4 | S_3 | S_2$ (4-opt không đảo chiều), đánh giá trực tiếp bằng phép nối Monoid.
   - Độ rộng đoạn cắt `maxSpan` tự mở rộng từ `44` lên tối đa **`144` nút** (`80` phép thử khi `wideFactor > 0.2`) giúp thực hiện bước nhảy hình học đủ lớn để thoát các hố cực tiểu rộng trên `w400–w500` mà vẫn kiểm soát biến dạng thời gian thấp. Nếu không có phép cắt phù hợp, tự động chuyển về fallback 1-shift dẫn hướng theo tần suất cạnh `edgeFreq`.

---

## 5. Cấu hình Ablation (`V1 → V6`) & Bảng Tham số Mặc định

### 5.1. Sáu Mức Preset Kiểm chứng Đóng góp Thành phần (`TabuConfig::presetV1..V6`)
| Preset | Các thành phần kích hoạt | Mục đích đánh giá |
| :---: | :--- | :--- |
| `V1` | Base CBLS-TS ($O(N)$ đánh giá, quét đầy đủ, $\alpha$ & tenure cố định, `Union`) | Đường cơ sở Tabu chuẩn |
| `V2` | `V1` + `useTimeWarpO1` + `useOrOptAndSwap` | Đóng góp của Monoid Time-Warp + Segment Tree |
| `V3` | `V2` + `useGranularSearch` + `useOscillation` | Đóng góp của Tìm kiếm Hạt + Dao động Chiến lược |
| `V4` | `V3` + `useReactiveTabu` + `useDiversification` | Đóng góp của Zobrist Reactive TS + Bộ nhớ dài hạn |
| `V5` | `V4` + `usePathRelinking` + `useEjectionChain` | Đóng góp của Path Relinking + Ejection Chain |
| `V6` *(mặc định)* | `V5` + `useRevOrOpt` + `useDoubleBridgeEsc` + `useAdaptiveWindowK` + `useDestroyRepairEsc` + `TokenRing` | Phiên bản đầy đủ `GRTS-PR v2` (tối ưu cả cửa sổ hẹp & rộng) |

### 5.2. Bảng Tham số Mặc định (`TabuConfig`)
| Tham số | Giá trị mặc định | Vai trò |
| :--- | :---: | :--- |
| `candidateK` / `maxCandidateK` | `28` / `64` *(mở rộng tới `80/140` ở Phase 2)* | Số ứng viên hạt cơ bản & khi mở rộng |
| `initAlpha`, `[minAlpha, maxAlpha]` | `8.0`, `[0.25, 5000.0]` *(nhân với $\bar{t}$)* | Biên hệ số phạt Time-Warp thích nghi |
| `oscDelta` | `0.15` | Bước dao động $\alpha$ sau mỗi vòng lặp |
| `[minTenure, maxTenure]` | `[7, max(45, round(3.5√N))]` | Biên độ dài cấm cạnh động |
| `reactiveInc` / `reactiveDec` | `×1.25` / `×0.90` | Tốc độ phản ứng tenure theo chu trình Zobrist |
| `cycleEscapeLimit` | `5` | Số chu trình ngắn liên tiếp kích hoạt Escape |
| `divLambda` | `0.015` | Trọng số phạt tần suất dài hạn |
| `eliteCapacity` / `minEliteDiffRate` | `12` / `0.03` | Dung lượng & độ khác biệt Broken-Pairs tối thiểu của `EliteSet` |
| `prStagnationIters` | `300` *(giảm còn `150 / 90 / 100` khi $N$ lớn)* | Ngưỡng trì trệ sâu kích hoạt bộ 3 thoát cực tiểu |
| `moveStrategy` | `MoveStrategy::TokenRing` | Lập lịch luân phiên 5 họ láng giềng |

---

## 6. Kết quả Thực nghiệm Đồng nhất (`Colab Pro`, `60s` / bài — Tổng `540` bài)

Số liệu trích xuất trực tiếp từ bộ benchmark thống nhất cùng cấu hình máy ảo **Google Colab Pro** (`AMD EPYC 7B12`, 8 vCPU, `g++ 13.3.0 -O3`, `seed = 42`) tại [`results/unified_colab_pro_60s/summary_overview.csv`](results/unified_colab_pro_60s/summary_overview.csv).

### 6.1. So sánh Tổng quan 540 bài (75 bài Tự sinh + 465 bài Chuẩn Quốc tế)
| Bộ giải | Tự sinh 75 bài (`N ≤ 1000`) | AvgCost (75 bài) | Quốc tế 465 bài (Khớp/Vượt BKS) | Avg Gap (465 bài) | Avg TTB (465 bài) |
| :--- | :---: | :---: | :---: | :---: | :---: |
| **`ALNS` (Đề xuất)** | **75/75 (100%)** | **26.877,57** | **463/465 (99,57%)** | **0,0000%** | **1,35s** |
| **`GRTS-PR v2` (Đề xuất — hiện tại)** | **75/75 (100%)** | **26.918,23** | **453/465 (97,42%)** *(1 vượt BKS)* | **0,0031%** | **3,83s** |
| `GVNS` (Baseline) | 68/75 (90,67%) | 24.806,84 *(chỉ 68 bài)* | 456/465 (98,06%) | 0,0016% | 17,86s |
| `GRTS-PR v1` *(trước nâng cấp)* | 75/75 (100%) | 27.007,48 | 391/465 (84,09%) | 0,1007% | 2,25s |
| `TS` (`metaheuristics/`) | 72/75 (96,00%) | 26.150,04 *(chỉ 72 bài)* | 304/465 (65,38%) | 0,2294% | 60,01s |
| `SA` (`metaheuristics/`) | 62/75 (82,67%) | 22.733,84 *(chỉ 62 bài)* | 74/465 (15,91%) | 7,4630% | 60,01s |

### 6.2. Tác động của Nâng cấp Cửa sổ Rộng (`GRTS-PR v1 → v2`) trên 465 bài Quốc tế
| Bộ dữ liệu (Số bài) | `GRTS-PR v1` | **`GRTS-PR v2`** | Cải thiện (`v1 → v2`) | Đối chiếu `GVNS` |
| :--- | :---: | :---: | :---: | :---: |
| `Dumas` (135) | 135/135 (0,0000%) | **135/135 (0,0000%, 0,08s)** | Giữ 100% BKS | 135/135 (1,38s) |
| `GendreauDumasExtended` (130) | 128/130 (0,0112%) | **130/130 (0,0000%, 0,47s)** | **+2 BKS** (đạt 100%) | 130/130 (12,93s) |
| `OhlmannThomas` (25) | 25/25 (0,0000%) | **25/25 (0,0000%, 2,66s)** | Giữ 100% BKS | 25/25 (6,20s) |
| `AFG` (50) | 44/50 (0,0186%) | **47/50 (0,0022%, 2,34s)** | **+3 BKS**, gap giảm **8,5×** | 47/50 (52,18s) |
| `SilvaUrrutia` (125) | 59/125 (0,3556%) | **116/125 (0,0106%, 12,22s)** | **+57 BKS**, gap giảm **33,5×** | 119/125 (29,39s) |
| **TỔNG (465)** | **391/465 (84,09%)** | **453/465 (97,42%)** | **+62 BKS**, gap giảm **32,5×** | **456/465 (98,06%)** |

Phân rã riêng trên **`SilvaUrrutia` (125 bài)** theo độ rộng cửa sổ:
- `w100` (25): `25/25 → 25/25` (`0,0000%`)
- `w200` (25): `16/25 → 25/25` (`0,0000%`)
- `w300` (25): `13/25 → 24/25` (`-0,0009%`, vượt BKS trên `n400w300.001`: `16667 < 16672`)
- `w400` (25): `3/25 → 22/25` (`0,0110%`, **vượt `GVNS` `21/25`**)
- `w500` (25): `2/25 → 20/25` (`0,0430%`)

### 6.3. Điểm mạnh Nổi bật của `GRTS-PR v2`
1. **Độ tin cậy khả thi tuyệt đối (`540/540 = 100%`):** Cùng với `ALNS` là hai bộ giải duy nhất đạt `75/75` khả thi trên Open-TSPTW cỡ lớn tới $N = 1000$ (vượt `GVNS` `68/75` và `TS` `72/75`), với `AvgCost` trên 75 bài chỉ cách `ALNS` `+0,151%`.
2. **Hội tụ nhanh gấp `4,7×` so với `GVNS`:** Đạt `AvgTTB = 3,83s` trên 465 bài Quốc tế (so với `17,86s` của `GVNS`; riêng trên `AFG` nhanh hơn `22×`: `2,34s` vs `52,18s`).

---

## 7. Hướng dẫn Biên dịch, Kiểm thử & Chạy CLI

```bash
# Biên dịch bản tối ưu Release (-O3)
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j

# Chạy kiểm thử đơn vị cho GRTS-PR (Monoid, 4 láng giềng, Zobrist, Tightening, Presets)
ctest --test-dir build -R tabu --output-on-failure

# Giải 1 bài lẻ với giới hạn 60s
./build/tsptw data/input/n1000_wide_01.inp out.out tabu -t 60 --seed 42

# Chạy benchmark 75 bài tự sinh
./build/tsptw --bench all tabu -t 60 -j 8 --seed 42
```
