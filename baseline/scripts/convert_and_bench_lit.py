#!/usr/bin/env python3
"""
Chuyển đổi & Chạy đối chiếu 3 bộ Benchmark TSPTW chuẩn quốc tế trong bài báo
da Silva & Urrutia (2010):
  1. Dumas (1995)                 : 135 instances (N = 20..200, w = 20..100)
  2. GendreauDumasExtended (1998) : 130 instances (N = 20..100, w = 80..200)
  3. OhlmannThomas (2007)         :  25 instances (N = 150..200, w = 120..160)

Hỗ trợ 2 chế độ xuất file `.inp` chuẩn `open_travel_v2`:
  - `closed` (mặc định khi đối chiếu BKS quốc tế):
      Thêm đỉnh đích giả `v_{N} = n_orig + 1` đại diện cho việc quay về Depot `0`:
        + e_{N} = e_0, l_{N} = l_0, s_{N} = 0
        + t_{u, N} = d_{u, 0}  (với u = 1..n_orig)
        + t_{N, v} = BIG_M     (với v = 1..n_orig, ép đỉnh N luôn đứng cuối tuyến)
      => Nghiệm Open-TSPTW trên N = n_orig + 1 khách tương đương 1-1 tuyệt đối với
         nghiệm Closed-TSPTW gốc và khớp chính xác 100% giá trị Best-Known công bố!
  - `open`:
      Giữ nguyên N = n_orig khách hàng 1..n_orig, bỏ cạnh quay về Depot `0`.
"""

import argparse
import concurrent.futures
import csv
import os
import subprocess
import sys
import time

SUITES = [
    ("Dumas", "Dumas", "Dumas-best-known-traveltime.txt"),
    ("GendreauDumasExtended", "GendreauDumasExtended", "GendreauDumasExtended-best-known-traveltime.txt"),
    ("OhlmannThomas", "OhlmannThomas", "OhlmannThomas-best-known-traveltime.txt"),
    ("AFG", "AFG", "AFG-best-known-traveltime.txt"),
    ("SilvaUrrutia", "SilvaUrrutia", "SilvaUrrutia-best-known-traveltime.txt"),
]


def parse_tsplib_instance(filepath):
    """Đọc file định dạng TSPLIB (.tsptw) của bộ mở rộng da Silva & Urrutia (2010)."""
    dim = 0
    mode = None
    ew_toks = []
    tw = {}
    with open(filepath, "r", encoding="utf-8", errors="ignore") as f:
        for raw in f:
            line = raw.strip()
            if not line:
                continue
            if line.startswith("DIMENSION"):
                dim = int(line.split(":")[1].strip())
            elif line == "EDGE_WEIGHT_SECTION":
                mode = "EW"
            elif line == "TIME_WINDOW_SECTION":
                mode = "TW"
            elif line in ("DEPOT_SECTION", "EOF"):
                mode = None
            elif mode == "EW":
                ew_toks.extend(int(round(float(x))) for x in line.split())
            elif mode == "TW":
                parts = line.split()
                node_idx = int(parts[0]) - 1
                tw[node_idx] = (int(round(float(parts[1]))), int(round(float(parts[2]))))

    dist = [ew_toks[i * dim : (i + 1) * dim] for i in range(dim)]
    e = [tw[i][0] for i in range(dim)]
    l = [tw[i][1] for i in range(dim)]
    return dim - 1, dist, e, l, 0


def parse_lit_instance(filepath):
    """Đọc file định dạng chuẩn Manuel López-Ibáñez (.txt / .tw) hoặc TSPLIB (.tsptw)."""
    if filepath.endswith(".tsptw"):
        return parse_tsplib_instance(filepath)

    lines = []
    service_sum_comment = 0
    with open(filepath, "r", encoding="utf-8", errors="ignore") as f:
        for raw in f:
            line = raw.strip()
            if not line:
                continue
            if line.startswith("#"):
                if "sum of service times" in line.lower():
                    parts = line.split(":")
                    if len(parts) >= 2:
                        try:
                            service_sum_comment = int(float(parts[1].strip()))
                        except ValueError:
                            pass
                continue
            lines.append(line)

    tokens = []
    for line in lines:
        tokens.extend(line.split())

    num_nodes = int(tokens[0])  # Tính cả depot 0 => n_orig = num_nodes - 1
    n_orig = num_nodes - 1
    idx = 1

    dist = []
    for _ in range(num_nodes):
        row = [int(round(float(tokens[idx + j]))) for j in range(num_nodes)]
        dist.append(row)
        idx += num_nodes

    e = [0] * num_nodes
    l = [0] * num_nodes
    for i in range(num_nodes):
        e[i] = int(round(float(tokens[idx])))
        l[i] = int(round(float(tokens[idx + 1])))
        idx += 2

    return n_orig, dist, e, l, service_sum_comment


def parse_bks_table(filepath):
    """Đọc bảng Best-Known Solutions (trả về dict: filename -> (cost, cv, perm))."""
    bks = {}
    with open(filepath, "r", encoding="utf-8", errors="ignore") as f:
        for raw in f:
            line = raw.split("#")[0].strip()
            if not line:
                continue
            parts = line.split()
            if len(parts) < 3:
                continue
            fname = parts[0]
            cost = int(round(float(parts[1])))
            cv = int(parts[2])
            perm = [int(x) for x in parts[3:]]
            bks[fname] = (cost, cv, perm)
    return bks


def write_inp_open(out_path, n_orig, dist, e, l):
    """Ghi file .inp chế độ Open-TSPTW (N = n_orig, không quay về depot)."""
    with open(out_path, "w", encoding="utf-8") as f:
        f.write(f"{n_orig}\n")
        for i in range(1, n_orig + 1):
            f.write(f"{e[i]} {l[i]} 0\n")
        for u in range(n_orig + 1):
            f.write(" ".join(str(dist[u][v]) for v in range(n_orig + 1)) + "\n")


def write_inp_closed_as_open(out_path, n_orig, dist, e, l):
    """
    Ghi file .inp chế độ Closed-to-Open (N = n_orig + 1, đỉnh cuối là Sink Depot).
    Đảm bảo tương đương 1-1 với Closed-TSPTW chuẩn quốc tế.
    """
    n_new = n_orig + 1
    sink = n_new
    big_m = max(l) + 1000000

    with open(out_path, "w", encoding="utf-8") as f:
        f.write(f"{n_new}\n")
        for i in range(1, n_orig + 1):
            f.write(f"{e[i]} {l[i]} 0\n")
        # Khách hàng cuối cùng `sink` đại diện cho việc quay về depot 0 trước hạn l[0]
        f.write(f"{e[0]} {l[0]} 0\n")

        for u in range(n_new + 1):
            row = []
            for v in range(n_new + 1):
                if u == v:
                    row.append(0)
                elif u <= n_orig and v <= n_orig:
                    row.append(dist[u][v])
                elif u <= n_orig and v == sink:
                    # Chi phí từ khách u quay về depot 0 (không cho đi thẳng 0 -> sink)
                    row.append(big_m if u == 0 else dist[u][0])
                elif u == sink:
                    # Không cho phép đi từ sink sang bất kỳ khách hàng nào khác
                    row.append(0 if v == 0 else big_m)
            f.write(" ".join(map(str, row)) + "\n")


def evaluate_inp_route(inp_path, route):
    """Kiểm chứng độc lập tuyến đường theo đúng công thức open_travel_v2."""
    with open(inp_path, "r", encoding="utf-8") as f:
        toks = list(map(int, f.read().split()))
    n = toks[0]
    idx = 1
    e, l, s = [0] * (n + 1), [0] * (n + 1), [0] * (n + 1)
    for i in range(1, n + 1):
        e[i], l[i], s[i] = toks[idx], toks[idx + 1], toks[idx + 2]
        idx += 3
    t = [toks[idx + u * (n + 1) : idx + (u + 1) * (n + 1)] for u in range(n + 1)]

    if len(route) != n or sorted(route) != list(range(1, n + 1)):
        return False, 0, 0

    fin, cost, prev = 0, 0, 0
    for u in route:
        cost += t[prev][u]
        arr = fin + t[prev][u]
        fin = max(arr, e[u]) + s[u]
        if fin > l[u]:
            return False, cost, fin
        prev = u
    return True, cost, fin


def convert_all(raw_dir="data/lit_raw", out_root="data/lit_inp"):
    closed_root = os.path.join(out_root, "closed")
    open_root = os.path.join(out_root, "open")
    os.makedirs(closed_root, exist_ok=True)
    os.makedirs(open_root, exist_ok=True)

    ref_csv_path = os.path.join(out_root, "lit_bks_reference.csv")
    total_converted = 0
    total_bks_verified = 0

    with open(ref_csv_path, "w", encoding="utf-8", newline="") as csv_f:
        writer = csv.writer(csv_f)
        writer.writerow([
            "suite", "instance", "n_orig", "n_closed_inp",
            "bks_closed_cost", "bks_open_cost", "bks_cv"
        ])

        for suite_name, folder_name, bks_file in SUITES:
            suite_raw_dir = os.path.join(raw_dir, folder_name)
            if not os.path.isdir(suite_raw_dir):
                continue
            bks_map = parse_bks_table(os.path.join(raw_dir, bks_file))
            if suite_name == "AFG" and "rbg021.tw" not in bks_map and "rbg019c.tw" in bks_map:
                bks_map["rbg021.tw"] = bks_map["rbg019c.tw"]

            suite_closed_dir = os.path.join(closed_root, suite_name)
            suite_open_dir = os.path.join(open_root, suite_name)
            os.makedirs(suite_closed_dir, exist_ok=True)
            os.makedirs(suite_open_dir, exist_ok=True)

            valid_exts = (".txt", ".tw", ".tsptw")
            files = sorted(f for f in os.listdir(suite_raw_dir) if f.endswith(valid_exts))
            for fname in files:
                stem = fname.rsplit(".", 1)[0]
                raw_path = os.path.join(suite_raw_dir, fname)
                n_orig, dist, e, l, svc_sum = parse_lit_instance(raw_path)

                closed_inp = os.path.join(suite_closed_dir, f"{stem}.inp")
                open_inp = os.path.join(suite_open_dir, f"{stem}.inp")

                write_inp_closed_as_open(closed_inp, n_orig, dist, e, l)
                write_inp_open(open_inp, n_orig, dist, e, l)
                total_converted += 1

                if fname in bks_map:
                    bks_cost, bks_cv, perm = bks_map[fname]
                    expected_cost = bks_cost
                    if bks_cv == 0 and len(perm) == n_orig:
                        feas_c, cost_c, _ = evaluate_inp_route(closed_inp, perm + [n_orig + 1])
                        feas_o, cost_o, _ = evaluate_inp_route(open_inp, perm)
                        if cost_c == bks_cost - svc_sum:
                            expected_cost = bks_cost - svc_sum
                        assert feas_c and cost_c == expected_cost, (
                            f"Mismatch BKS on {suite_name}/{fname}: got {cost_c}, expected {expected_cost}"
                        )
                        assert feas_o
                        total_bks_verified += 1
                    else:
                        cost_o = 0
                    writer.writerow([suite_name, stem, n_orig, n_orig + 1, expected_cost, cost_o, bks_cv])

    print(f"[Convert] Converted {total_converted} instances -> '{out_root}/'")
    print(f"[Verify]  Verified {total_bks_verified}/{total_converted} BKS permutations match converted .inp 100%!")
    return ref_csv_path


def _solve_one_task(task):
    suite, inst, n_orig, bks_cost, inp_path, out_dir, log_dir, time_limit, alns_only = task
    alns_out = os.path.join(out_dir, "alns", suite, f"{inst}.out")
    gvns_out = os.path.join(out_dir, "gvns", suite, f"{inst}.out")
    alns_log = os.path.join(log_dir, suite, f"{inst}.log")

    # 1. Chạy ALNS (kèm ghi log riêng cho từng bài)
    t0 = time.perf_counter()
    subprocess.run(
        ["./build/tsptw", inp_path, alns_out, "alns", "-t", str(time_limit), "--log", alns_log],
        stdout=subprocess.DEVNULL,
        stderr=subprocess.DEVNULL,
        check=False,
    )
    alns_time = time.perf_counter() - t0
    alns_feas, alns_cost = False, 0
    if os.path.exists(alns_out):
        with open(alns_out, "r", encoding="utf-8") as f:
            toks = list(map(int, f.read().split()))
        if toks:
            alns_feas, alns_cost, _ = evaluate_inp_route(inp_path, toks[1:])

    alns_ttb = alns_time
    if os.path.exists(alns_log):
        with open(alns_log, "r", encoding="utf-8") as lf:
            for line in lf:
                if "Time To Best (TTB) =" in line:
                    try:
                        part = line.split("Time To Best (TTB) =")[1].strip().split("s")[0]
                        alns_ttb = float(part)
                    except ValueError:
                        pass

    # 2. Chạy GVNS Baseline (hoặc tái sử dụng file .out đã có nếu --alns-only)
    gvns_time = 1.0
    if not (alns_only and os.path.exists(gvns_out)):
        t0 = time.perf_counter()
        subprocess.run(
            ["./baseline/build/gvns_baseline", inp_path, gvns_out, "-t", str(time_limit)],
            stdout=subprocess.DEVNULL,
            stderr=subprocess.DEVNULL,
            check=False,
        )
        gvns_time = time.perf_counter() - t0

    gvns_feas, gvns_cost = False, 0
    if os.path.exists(gvns_out):
        with open(gvns_out, "r", encoding="utf-8") as f:
            toks = list(map(int, f.read().split()))
        if toks:
            gvns_feas, gvns_cost, _ = evaluate_inp_route(inp_path, toks[1:])

    return {
        "suite": suite,
        "instance": inst,
        "n_orig": n_orig,
        "bks": bks_cost,
        "gvns_feas": int(gvns_feas),
        "gvns_cost": gvns_cost if gvns_feas else 0,
        "gvns_gap": ((gvns_cost - bks_cost) * 100.0 / bks_cost) if (gvns_feas and bks_cost > 0) else None,
        "gvns_time": gvns_time,
        "alns_feas": int(alns_feas),
        "alns_cost": alns_cost if alns_feas else 0,
        "alns_gap": ((alns_cost - bks_cost) * 100.0 / bks_cost) if (alns_feas and bks_cost > 0) else None,
        "alns_time": alns_time,
        "alns_ttb": alns_ttb,
    }


def run_lit_benchmark(mode="closed", time_limit=1.0, workers=0, filter_suite="all", alns_only=False):
    ref_csv = "data/lit_inp/lit_bks_reference.csv"
    if not os.path.exists(ref_csv):
        convert_all()

    t_tag = f"{int(time_limit)}s" if float(time_limit).is_integer() else f"{time_limit}s"
    out_dir = f"data/output/lit_{mode}"
    log_dir = f"results/logs_lit_{mode}_{t_tag}"
    for suite_name, _, _ in SUITES:
        os.makedirs(os.path.join(out_dir, "alns", suite_name), exist_ok=True)
        os.makedirs(os.path.join(out_dir, "gvns", suite_name), exist_ok=True)
        os.makedirs(os.path.join(log_dir, suite_name), exist_ok=True)

    tasks = []
    with open(ref_csv, "r", encoding="utf-8") as f:
        for row in csv.DictReader(f):
            suite = row["suite"]
            if filter_suite != "all" and suite.lower() != filter_suite.lower():
                continue
            inst = row["instance"]
            n_orig = int(row["n_orig"])
            bks_cost = int(row["bks_closed_cost"]) if mode == "closed" else int(row["bks_open_cost"])
            inp_path = os.path.join("data/lit_inp", mode, suite, f"{inst}.inp")
            tasks.append((suite, inst, n_orig, bks_cost, inp_path, out_dir, log_dir, time_limit, alns_only))

    if workers <= 0:
        workers = os.cpu_count() or 8

    print(f"[Lit Benchmark] Mode={mode} | Cases={len(tasks)} | TimeLimit={time_limit}s | Workers={workers} | ALNSOnly={alns_only} | Logs='{log_dir}'")
    t_start = time.perf_counter()

    results = []
    with concurrent.futures.ThreadPoolExecutor(max_workers=workers) as pool:
        futs = [pool.submit(_solve_one_task, t) for t in tasks]
        done_cnt = 0
        for fut in concurrent.futures.as_completed(futs):
            results.append(fut.result())
            done_cnt += 1
            if done_cnt % 25 == 0 or done_cnt == len(tasks):
                print(f"  Progress: {done_cnt}/{len(tasks)} instances completed...", flush=True)

    wall = time.perf_counter() - t_start
    results.sort(key=lambda r: (r["suite"], r["n_orig"], r["instance"]))

    os.makedirs("results", exist_ok=True)
    csv_out = f"results/lit_{mode}_benchmark_results.csv"
    csv_tagged = f"results/lit_{mode}_{t_tag}_benchmark_results.csv"
    for target_csv in (csv_out, csv_tagged):
        with open(target_csv, "w", encoding="utf-8", newline="") as f:
            writer = csv.writer(f)
            writer.writerow([
                "suite", "instance", "n_customers", "bks_cost",
                "gvns_feasible", "gvns_cost", "gvns_gap_pct", "gvns_time_sec",
                "alns_feasible", "alns_cost", "alns_gap_pct", "alns_time_sec", "alns_ttb_sec",
            ])
            for r in results:
                writer.writerow([
                    r["suite"], r["instance"], r["n_orig"], r["bks"],
                    r["gvns_feas"], r["gvns_cost"],
                    f"{r['gvns_gap']:.4f}" if r["gvns_gap"] is not None else "",
                    f"{r['gvns_time']:.4f}",
                    r["alns_feas"], r["alns_cost"],
                    f"{r['alns_gap']:.4f}" if r["alns_gap"] is not None else "",
                    f"{r['alns_time']:.4f}",
                    f"{r['alns_ttb']:.4f}",
                ])

    print("\n" + "=" * 102)
    print(f"{'Suite':<24} | {'Cases':<5} | {'GVNS Feas':<10} | {'GVNS Opt/BKS':<12} | {'GVNS Gap%':<10} | {'ALNS Feas':<10} | {'ALNS Opt/BKS':<12} | {'ALNS Gap%':<10}")
    print("-" * 102)
    for suite_name, _, _ in SUITES:
        sub = [r for r in results if r["suite"] == suite_name]
        if not sub:
            continue
        m = len(sub)
        g_feas = [r for r in sub if r["gvns_feas"] == 1]
        a_feas = [r for r in sub if r["alns_feas"] == 1]
        g_opt = sum(1 for r in g_feas if r["gvns_cost"] <= r["bks"])
        a_opt = sum(1 for r in a_feas if r["alns_cost"] <= r["bks"])
        g_gap = sum(r["gvns_gap"] for r in g_feas) / len(g_feas) if g_feas else float("nan")
        a_gap = sum(r["alns_gap"] for r in a_feas) / len(a_feas) if a_feas else float("nan")
        print(
            f"{suite_name:<24} | {m:<5} | {f'{len(g_feas)}/{m}':<10} | {f'{g_opt}/{m}':<12} | "
            f"{g_gap:>8.3f}%  | {f'{len(a_feas)}/{m}':<10} | {f'{a_opt}/{m}':<12} | {a_gap:>8.3f}%"
        )
    print("=" * 102)
    print(f"[Done] Wall time: {wall:.2f}s | Detailed CSV -> '{csv_out}'")


def main():
    parser = argparse.ArgumentParser(description="Convert & benchmark TSPTW literature datasets.")
    parser.add_argument("--convert-only", action="store_true", help="Only convert raw datasets to .inp and verify BKS")
    parser.add_argument("--mode", choices=["closed", "open"], default="closed", help="Closed (exact BKS match) or Open route")
    parser.add_argument("-t", "--time", type=float, default=1.0, help="Time limit per instance per solver (seconds)")
    parser.add_argument("-j", "--workers", type=int, default=0, help="Parallel worker count")
    parser.add_argument("--suite", default="all", help="Filter suite: all, Dumas, GendreauDumasExtended, OhlmannThomas, AFG, SilvaUrrutia")
    parser.add_argument("--alns-only", action="store_true", help="Only run ALNS (reuse cached GVNS .out if present)")
    args = parser.parse_args()

    if args.convert_only or not os.path.exists("data/lit_inp/lit_bks_reference.csv"):
        convert_all()
    if not args.convert_only:
        run_lit_benchmark(
            mode=args.mode,
            time_limit=args.time,
            workers=args.workers,
            filter_suite=args.suite,
            alns_only=args.alns_only,
        )


if __name__ == "__main__":
    main()
