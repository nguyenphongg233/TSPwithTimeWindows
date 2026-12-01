#!/usr/bin/env python3
"""
Leave-One-Out 7-Operator Ablation Study on the 15 largest Open-TSPTW instances (N = 1000).
Evaluates Full ALNS 7-Ops (4 Destroy + 3 Repair) against 7 single-operator drop variants
with a unified 60s budget per instance, running up to 12 jobs in parallel (-j 12).
"""

import argparse
import concurrent.futures
import csv
import os
import re
import subprocess
import time
from datetime import datetime

INSTANCES_N1000 = [
    (f"n1000_{grp}_{idx:02d}", grp)
    for grp in ("tight", "med", "wide")
    for idx in range(1, 6)
]

VARIANTS_7OPS = [
    ("00_full_7ops",                "Full ALNS (All 7 Ops)",        "Baseline", []),
    ("01_no_random_removal",        "w/o Random Removal",           "Destroy",  ["--no-random"]),
    ("02_no_segment_removal",       "w/o Segment Removal",          "Destroy",  ["--no-segment"]),
    ("03_no_related_removal",       "w/o Related (Shaw) Removal",   "Destroy",  ["--no-related"]),
    ("04_no_elite_edge_removal",    "w/o Elite Edge Removal",       "Destroy",  ["--no-elite-edge"]),
    ("05_no_greedy_insertion",      "w/o Greedy Insertion",         "Repair",   ["--no-greedy"]),
    ("06_no_two_regret_insertion",  "w/o Two-Regret Insertion",     "Repair",   ["--no-regret2"]),
    ("07_no_three_regret_insertion","w/o Three-Regret Insertion",   "Repair",   ["--no-regret3"]),
]


def verify_route_file(inp_path, out_path):
    if not os.path.exists(out_path):
        return False, 0, 0
    with open(out_path, "r", encoding="utf-8") as f:
        toks = list(map(int, f.read().split()))
    if not toks:
        return False, 0, 0
    route = toks[1:]

    with open(inp_path, "r", encoding="utf-8") as f:
        itoks = list(map(int, f.read().split()))
    n = itoks[0]
    if len(route) != n or sorted(route) != list(range(1, n + 1)):
        return False, 0, 0

    idx = 1
    e, l, s = [0] * (n + 1), [0] * (n + 1), [0] * (n + 1)
    for i in range(1, n + 1):
        e[i], l[i], s[i] = itoks[idx], itoks[idx + 1], itoks[idx + 2]
        idx += 3
    t = [itoks[idx + u * (n + 1) : idx + (u + 1) * (n + 1)] for u in range(n + 1)]

    fin, cost, prev = 0, 0, 0
    for u in route:
        cost += t[prev][u]
        arr = fin + t[prev][u]
        fin = max(arr, e[u]) + s[u]
        if fin > l[u]:
            return False, cost, fin
        prev = u
    return True, cost, fin


def parse_log_metrics(log_path, fallback_time):
    ttb = fallback_time
    iters = 0
    if not os.path.exists(log_path):
        return ttb, iters
    with open(log_path, "r", encoding="utf-8") as f:
        txt = f.read()
    m_it = re.search(r"Total Iterations = (\d+)", txt)
    if m_it:
        iters = int(m_it.group(1))
    m_ttb = re.search(r"Time To Best \(TTB\) = ([0-9.]+)s", txt)
    if m_ttb:
        ttb = float(m_ttb.group(1))
    return ttb, iters


def cost_at_horizon(log_path, horizon):
    best = None
    if not os.path.exists(log_path):
        return None
    with open(log_path, "r", encoding="utf-8") as f:
        for ln in f:
            if ln.startswith("#iter ="):
                m = re.search(r"obj = (\d+).*?time = ([0-9.]+)s", ln)
                if m and float(m.group(2)) <= horizon:
                    best = int(m.group(1))
    return best


def _run_ablation_job(job):
    binary, inst_name, grp, inp_path, out_path, log_path, time_limit, seed, extra_flags = job
    if os.path.exists(out_path):
        os.remove(out_path)
    cmd = [
        binary, inp_path, out_path, "alns",
        "-t", str(time_limit),
        "--seed", str(seed),
        "--log", log_path,
        *extra_flags,
    ]
    t0 = time.perf_counter()
    subprocess.run(cmd, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, check=False)
    elapsed = time.perf_counter() - t0

    feas, cost, comp = verify_route_file(inp_path, out_path)
    if not feas and os.path.exists(out_path):
        os.remove(out_path)
    ttb, iters = parse_log_metrics(log_path, elapsed)
    return {
        "instance": inst_name,
        "n": 1000,
        "group": grp,
        "feasible": int(feas),
        "travel_cost": cost if feas else 0,
        "completion_time": comp if feas else 0,
        "runtime_sec": elapsed,
        "ttb_sec": ttb,
        "total_iters": iters,
        "log_path": log_path,
    }


def run_ablation_7ops(time_limit=60.0, jobs=12, seed=42, out_root="results/ablation_n1000", binary="./build/tsptw", log_fn=print):
    os.makedirs(out_root, exist_ok=True)
    all_variant_results = {}
    t_global = time.perf_counter()

    log_fn(f"[{datetime.now().strftime('%H:%M:%S')}] [Phase 1 - Ablation 7-Ops] Variants={len(VARIANTS_7OPS)} | Cases=15 (N=1000) | Jobs={jobs} | Budget={time_limit}s")
    log_fn("-" * 108)

    for v_idx, (folder_id, label, kind, flags) in enumerate(VARIANTS_7OPS, 1):
        v_dir = os.path.join(out_root, folder_id)
        routes_dir = os.path.join(v_dir, "routes")
        logs_dir = os.path.join(v_dir, "logs")
        os.makedirs(routes_dir, exist_ok=True)
        os.makedirs(logs_dir, exist_ok=True)

        task_list = []
        for inst_name, grp in INSTANCES_N1000:
            inp_path = os.path.join("data/input", f"{inst_name}.inp")
            out_path = os.path.join(routes_dir, f"{inst_name}.out")
            log_path = os.path.join(logs_dir, f"{inst_name}.log")
            task_list.append((binary, inst_name, grp, inp_path, out_path, log_path, time_limit, seed, flags))

        log_fn(f"[{datetime.now().strftime('%H:%M:%S')}]   -> Running Variant {v_idx}/{len(VARIANTS_7OPS)}: {folder_id} ({label}) ...")
        t_v0 = time.perf_counter()
        rows = []
        with concurrent.futures.ThreadPoolExecutor(max_workers=jobs) as pool:
            futs = [pool.submit(_run_ablation_job, jb) for jb in task_list]
            done_cnt = 0
            for fut in concurrent.futures.as_completed(futs):
                rows.append(fut.result())
                done_cnt += 1
                if done_cnt in (jobs, len(task_list)):
                    log_fn(f"[{datetime.now().strftime('%H:%M:%S')}]      Wave progress: {done_cnt}/{len(task_list)} finished ({time.perf_counter() - t_v0:.1f}s)")

        order_idx = {name: i for i, (name, _) in enumerate(INSTANCES_N1000)}
        rows.sort(key=lambda r: order_idx[r["instance"]])
        v_wall = time.perf_counter() - t_v0

        metrics_csv = os.path.join(v_dir, "metrics.csv")
        with open(metrics_csv, "w", encoding="utf-8", newline="") as f:
            writer = csv.writer(f)
            writer.writerow([
                "instance", "n", "group", "feasible", "travel_cost",
                "completion_time", "runtime_sec", "ttb_sec", "total_iters",
            ])
            for r in rows:
                writer.writerow([
                    r["instance"], r["n"], r["group"], r["feasible"], r["travel_cost"],
                    r["completion_time"], f"{r['runtime_sec']:.4f}", f"{r['ttb_sec']:.4f}", r["total_iters"],
                ])

        feas_rows = [r for r in rows if r["feasible"] == 1]
        avg_all = sum(r["travel_cost"] for r in feas_rows) / len(feas_rows) if feas_rows else 0.0
        avg_ttb = sum(r["ttb_sec"] for r in feas_rows) / len(feas_rows) if feas_rows else 0.0
        log_fn(
            f"[{datetime.now().strftime('%H:%M:%S')}]   [Done {v_idx}/{len(VARIANTS_7OPS)}] {folder_id:<28} "
            f"| Feas={len(feas_rows):2d}/15 | AvgCost={avg_all:9.2f} | AvgTTB={avg_ttb:6.2f}s | Wall={v_wall:5.1f}s"
        )
        all_variant_results[folder_id] = rows

    per_inst_csv = os.path.join(out_root, "ablation_per_instance.csv")
    with open(per_inst_csv, "w", encoding="utf-8", newline="") as f:
        writer = csv.writer(f)
        writer.writerow(["instance", "group"] + [fid for fid, _, _, _ in VARIANTS_7OPS])
        for idx, (inst_name, grp) in enumerate(INSTANCES_N1000):
            row_vals = [inst_name, grp]
            for fid, _, _, _ in VARIANTS_7OPS:
                r = all_variant_results[fid][idx]
                row_vals.append(r["travel_cost"] if r["feasible"] == 1 else "INFEASIBLE")
            writer.writerow(row_vals)

    base_rows = {r["instance"]: r for r in all_variant_results["00_full_7ops"]}
    summary_csv = os.path.join(out_root, "ablation_summary.csv")
    summary_md = os.path.join(out_root, "ablation_summary.md")

    summary_records = []
    for fid, label, kind, flags in VARIANTS_7OPS:
        rows = all_variant_results[fid]
        feas = [r for r in rows if r["feasible"] == 1]
        by_grp = {g: [r["travel_cost"] for r in feas if r["group"] == g] for g in ("tight", "med", "wide")}
        avg_all = sum(r["travel_cost"] for r in feas) / len(feas) if feas else 0.0
        avg_tight = sum(by_grp["tight"]) / len(by_grp["tight"]) if by_grp["tight"] else 0.0
        avg_med = sum(by_grp["med"]) / len(by_grp["med"]) if by_grp["med"] else 0.0
        avg_wide = sum(by_grp["wide"]) / len(by_grp["wide"]) if by_grp["wide"] else 0.0
        avg_ttb = sum(r["ttb_sec"] for r in feas) / len(feas) if feas else 0.0
        avg_iters = sum(r["total_iters"] for r in feas) / len(feas) if feas else 0.0

        common_deltas = []
        worse_cnt, better_cnt = 0, 0
        for r in feas:
            b = base_rows[r["instance"]]
            if b["feasible"] == 1 and b["travel_cost"] > 0:
                common_deltas.append((r["travel_cost"] - b["travel_cost"]) * 100.0 / b["travel_cost"])
                if r["travel_cost"] > b["travel_cost"]:
                    worse_cnt += 1
                elif r["travel_cost"] < b["travel_cost"]:
                    better_cnt += 1
        avg_delta_pct = sum(common_deltas) / len(common_deltas) if common_deltas else 0.0

        horizons = {}
        for h in (3.0, 10.0, 30.0, 60.0):
            diffs_h = []
            feas_h = 0
            for r in rows:
                c_v = cost_at_horizon(r["log_path"], h)
                c_b = cost_at_horizon(base_rows[r["instance"]]["log_path"], h)
                if c_v is not None:
                    feas_h += 1
                if c_v is not None and c_b is not None:
                    diffs_h.append(c_v - c_b)
            horizons[h] = (feas_h, (sum(diffs_h) / len(diffs_h)) if diffs_h else 0.0)

        summary_records.append({
            "folder": fid,
            "variant": label,
            "category": kind,
            "flags": " ".join(flags) if flags else "(none)",
            "feasible": f"{len(feas)}/15",
            "avg_cost_all": avg_all,
            "delta_pct_vs_full": avg_delta_pct,
            "avg_tight": avg_tight,
            "avg_med": avg_med,
            "avg_wide": avg_wide,
            "worse_than_full": worse_cnt,
            "better_than_full": better_cnt,
            "avg_ttb_sec": avg_ttb,
            "avg_iters": avg_iters,
            "horizons": horizons,
        })

    with open(summary_csv, "w", encoding="utf-8", newline="") as f:
        writer = csv.writer(f)
        writer.writerow([
            "folder", "variant", "category", "cli_flags", "feasible",
            "avg_cost_all", "delta_pct_vs_full",
            "avg_cost_tight", "avg_cost_med", "avg_cost_wide",
            "diff_at_3s", "diff_at_10s", "diff_at_30s", "diff_at_60s",
            "worse_count", "better_count", "avg_ttb_sec", "avg_iters",
        ])
        for s in summary_records:
            writer.writerow([
                s["folder"], s["variant"], s["category"], s["flags"], s["feasible"],
                f"{s['avg_cost_all']:.2f}", f"{s['delta_pct_vs_full']:+.4f}%",
                f"{s['avg_tight']:.2f}", f"{s['avg_med']:.2f}", f"{s['avg_wide']:.2f}",
                f"{s['horizons'][3.0][1]:+.2f}", f"{s['horizons'][10.0][1]:+.2f}",
                f"{s['horizons'][30.0][1]:+.2f}", f"{s['horizons'][60.0][1]:+.2f}",
                s["worse_than_full"], s["better_than_full"],
                f"{s['avg_ttb_sec']:.3f}", f"{s['avg_iters']:.1f}",
            ])

    with open(summary_md, "w", encoding="utf-8") as f:
        f.write("# Kết quả Ablation Study (Leave-One-Out 7 Toán tử) trên 15 bài lớn N = 1000 (Budget 60s)\n\n")
        f.write(f"- **Cấu hình chạy:** `N = 1000` (15 bài: `5 tight + 5 med + 5 wide`), song song `{jobs}` job/lượt, `TimeLimit = {time_limit}s`/bài, `seed = {seed}`.\n\n")
        f.write("| Thư mục | Cấu hình Ablation | Nhóm | Feasible | Avg Cost (`60s`) | $\\Delta$ vs Full (%) | `wide` Avg | $\\Delta$ tại `3s` | $\\Delta$ tại `10s` | $\\Delta$ tại `30s` | Thua / Thắng Full | Avg TTB (s) |\n")
        f.write("| :--- | :--- | :---: | :---: | :---: | :---: | :---: | :---: | :---: | :---: | :---: | :---: |\n")
        for s in summary_records:
            f.write(
                f"| `{s['folder']}` | **{s['variant']}** | {s['category']} | {s['feasible']} "
                f"| `{s['avg_cost_all']:,.1f}` | `{s['delta_pct_vs_full']:+.3f}%` | `{s['avg_wide']:,.1f}` "
                f"| `{s['horizons'][3.0][1]:+.2f}` | `{s['horizons'][10.0][1]:+.2f}` | `{s['horizons'][30.0][1]:+.2f}` "
                f"| `{s['worse_than_full']} / {s['better_than_full']}` | `{s['avg_ttb_sec']:.2f}s` |\n"
            )

    log_fn("-" * 108)
    log_fn(f"[{datetime.now().strftime('%H:%M:%S')}] [Phase 1 Done] Elapsed={time.perf_counter() - t_global:.1f}s -> '{summary_md}'")
    return summary_records


def main():
    parser = argparse.ArgumentParser(description="Run 7-operator Leave-One-Out Ablation on N=1000.")
    parser.add_argument("-t", "--time", type=float, default=60.0, help="Time limit per instance (sec)")
    parser.add_argument("-j", "--jobs", type=int, default=12, help="Parallel jobs at once (default 12)")
    parser.add_argument("--seed", type=int, default=42, help="Random seed")
    parser.add_argument("--out-root", default="results/ablation_n1000", help="Output root directory")
    parser.add_argument("--binary", default="./build/tsptw", help="Path to compiled tsptw binary")
    args = parser.parse_args()
    run_ablation_7ops(args.time, args.jobs, args.seed, args.out_root, args.binary)


if __name__ == "__main__":
    main()
