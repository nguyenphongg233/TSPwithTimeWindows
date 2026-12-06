# Standalone Metaheuristics (`Simulated Annealing` & `Tabu Search`)

Thư mục này cài đặt độc lập bằng **C++20** hai thuật toán metaheuristic kinh điển cho bài toán **Open-TSPTW (`open_travel_v2`)** để đối sánh trực tiếp với bộ giải chính (`ALNS 7-Ops + 4-VND`) và bộ đối chứng (`baseline/ GVNS`):

1. **Simulated Annealing (`sa`)** — Tôi luyện mô phỏng với hàm phạt thích nghi & làm nóng lại (Reheating).
2. **Tabu Search (`ts`)** — Tìm kiếm cấm với bảng tabu động theo $\sqrt{N}$, tiêu chuẩn khát vọng (Aspiration) và đa dạng hóa khi trì trệ.

---

## 1. Quy ước Bài toán & Mô hình (`metaheuristics::Instance`)

Thống nhất 100% với quy chuẩn `open_travel_v2` của dự án chính và `baseline/`:
- Đỉnh `0` là Depot xuất phát tại thời điểm $F_0 = 0$; khách hàng $u \in \{1, \dots, N\}$ có cửa sổ $[e_u, l_u]$ và thời gian phục vụ $s_u$.
- Với lộ trình `tour[0..N]` (`tour[0] = 0`), thời điểm hoàn thành và độ trễ tại bước $k$:
  $$A_k = F_{k-1} + t_{u,v}, \quad B_k = \max(A_k, e_v), \quad F_k = B_k + s_v, \quad \omega_k = \max(0, F_k - l_v)$$
- **Hàm phạt & mục tiêu thích nghi:**
  $$P(\pi) = \sum_{k=1}^{N} \omega_k, \qquad C(\pi) = \sum_{k=1}^{N} t_{\pi_{k-1}, \pi_k}, \qquad f_{\lambda}(\pi) = C(\pi) + \lambda \cdot P(\pi)$$
  Nghiệm khả thi là nghiệm có $P(\pi) = 0$. Hệ số phạt $\lambda$ được tự động tăng khi tỷ lệ nghiệm khả thi thấp và giảm khi tìm kiếm ổn định trong miền khả thi, giúp cả `SA` và `TS` vượt qua bẫy cực trị địa phương ở quy mô lớn ($N = 200 \dots 1000$).

---

## 2. Kiến trúc Thuật toán

### 2.1. Tiền xử lý & Khởi tạo (`model.hpp`, `init_heuristic.hpp`)
- Thu hẹp cửa sổ thời gian kiểu *Dumas et al. (1995)* cho Open-TSPTW, tính ma trận tương thích `compatible(u, v)` và danh sách láng giềng `Candidate List` ($K = 40$).
- Đánh giá nước đi tăng dần có thoát sớm (early-exit suffix evaluation) kết hợp mảng cộng dồn `prefixPen` giúp tăng tốc đánh giá láng giềng.
- Khởi tạo đa điểm (`buildInitialSolution`) kết hợp sắp xếp cửa sổ thời gian (EDD / `latestStart` / midpoint) và Lookahead Nearest Feasible Neighbor.

### 2.2. Simulated Annealing (`sa_solver.hpp/.cpp`)
- 4 láng giềng chọn ngẫu nhiên có trọng số (dẫn hướng theo `Candidate List` khi $N > 80$): `Relocate` (45%), `Swap` (20%), `2-Opt` (20%), `Or-Opt-2` (15%).
- Lịch làm nguội hàm mũ đồng bộ theo thời gian thực (`WallTimer`) + cơ chế **Reheating & Kick** từ nghiệm tốt nhất khi trì trệ.

### 2.3. Tabu Search (`tabu_solver.hpp/.cpp`)
- Khảo sát láng giềng tốt nhất (`best-admissible`) trên `Relocate`, `Swap`, và `2-Opt` ngắn (tự động thu gọn theo `Candidate List` khi $N$ lớn).
- Bảng cấm thuộc tính `tabuUntil[node][pos]` với độ dài cấm ngẫu nhiên quanh $\sqrt{N}$, **Aspiration Criterion** cho nghiệm kỷ lục mới, và đa dạng hóa (perturbation + reset tabu) khi trì trệ.

---

## 3. Hướng dẫn Build, Test & Sử dụng

### 3.1. Biên dịch & Chạy Unit Tests
```bash
cmake -S metaheuristics -B metaheuristics/build -G "MinGW Makefiles"
cmake --build metaheuristics/build -j 8
ctest --test-dir metaheuristics/build --output-on-failure
```

### 3.2. Giải bài lẻ & Chạy Benchmark đa luồng
```bash
# Giải 1 bài lẻ bằng Simulated Annealing hoặc Tabu Search
./metaheuristics/build/metaheuristics data/input/n50_01.inp data/output/sa/n50_01.out sa -t 2.0 --seed 42
./metaheuristics/build/metaheuristics data/input/n50_01.inp data/output/ts/n50_01.out ts -t 2.0 --seed 42

# Chạy benchmark đa luồng trên bộ dữ liệu dự án (all | small | big)
./metaheuristics/build/metaheuristics --bench small sa -t 1.0 -j 8
./metaheuristics/build/metaheuristics --bench small ts -t 1.0 -j 8
```
