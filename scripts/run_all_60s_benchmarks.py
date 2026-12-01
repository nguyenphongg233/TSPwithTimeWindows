#!/usr/bin/env python3
"""
Master Unattended Benchmark Orchestrator (Budget = 60.0s, Parallel Jobs = 12):
  - Phase 0 : Backup old results/ & temporary data/output/*_30s into results/backup_before_60s/
  - Phase 1 : 7-Operator Leave-One-Out Ablation Study on 15 N=1000 instances (8 variants x 15 cases)
  - Phase 2 : ALNS 7-Ops (60s, -j 12) on 75 Generated + 290 International Closed-TSPTW instances
  - Phase 3 : GVNS Baseline (60s, -j 12) on 75 Generated + 290 International Closed-TSPTW instances
  - Phase 4 : Constructive Heuristic (60s, -j 12) on 75 Generated + 290 International Closed-TSPTW instances
  - Phase 5 : OR-Tools CP-SAT (60s, 1 worker/job x 12 jobs) on 75 Generated + 290 International Closed-TSPTW instances
  - Phase 6 : Unified Cross-Solver Verification & Summary Report Generation
"""

import argparse
import concurrent.futures
import csv
import os
import re
import shutil
import subprocess
import sys
import time
from datetime import datetime

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from run_ablation_n1000 import run_ablation_7ops, verify_route_file


def make_logger(master_log_path):
    os.makedirs(os.path.dirname(master_log_path), exist_ok=True)
    log_f = open(master_log_path, "a", encoding="utf-8")

    def log(msg=""):
        print(msg, flush=True)
        log_f.write(msg + "\n")
        log_f.flush()

    return log, log_f


def backup_and_clean(log):
    stamp = datetime.now().strftime("%Y%m%d_%H%M%S")
    backup_root = os.path.join("results", "backup_before_60s", stamp)
    os.makedirs(backup_root, exist_ok=True)

    moved_results = 0
    for entry in sorted(os.listdir("results")):
        if entry in ("backup_before_60s", "benchmark_60s_master.log"):
            continue
        src = os.path.join("results", entry)
        dst = os.path.join(backup_root, entry)
        shutil.move(src, dst)
        moved_results += 1

    data_backup = os.path.join(backup_root, "data_output_snapshots")
    os.makedirs(data_backup, exist_ok=True)
    moved_out = 0
    if os.path.exists("data/output"):
        for entry in sorted(os.listdir("data/output")):
            if entry.endswith("_30s"):
                shutil.move(os.path.join("data/output", entry), os.path.join(data_backup, entry))
                moved_out += 1

    log(f"[{datetime.now().strftime('%H:%M:%S')}] [Phase 0 - Backup & Clean] Moved {moved_results} result items + {moved_out} snapshot dirs -> '{backup_root}'")


def load_generated_75_tasks():
    tasks = []
    for n in (10, 20, 50):
        for idx in range(1, 11):
            inst = f"n{n}_{idx:02d}"
            tasks.append({"suite": "generated", "instance": inst, "n": n, "group": "small", "bks": None,
                          "inp": f"data/input/{inst}.inp"})
    for n in (200, 500, 1000):
        for grp in ("tight", "med", "wide"):
            for idx in range(1, 6):
                inst = f"n{n}_{grp}_{idx:02d}"
                tasks.append({"suite": "generated", "instance": inst, "n": n, "group": grp, "bks": None,
                              "inp": f"data/input/{inst}.inp"})
    return tasks


def load_literature_290_tasks():
    classic_suites = {"Dumas", "GendreauDumasExtended", "OhlmannThomas"}
    tasks = []
    with open("data/lit_inp/lit_bks_reference.csv", "r", encoding="utf-8") as f:
        for r in csv.DictReader(f):
            suite = r["suite"]
            if suite not in classic_suites:
                continue
            inst = r["instance"]
            tasks.append({
                "suite": suite,
                "instance": inst,
                "n": int(r["n_orig"]),
                "group": suite,
                "bks": int(r["bks_closed_cost"]),
                "inp": f"data/lit_inp/closed/{suite}/{inst}.inp",
            })
    return tasks


def parse_alns_log(log_path, fallback_elapsed):
    ttb, iters = fallback_elapsed, 0
    if os.path.exists(log_path):
        with open(log_path, "r", encoding="utf-8") as f:
            txt = f.read()
        m_t = re.search(r"Time To Best \(TTB\) = ([0-9.]+)s", txt)
        if m_t:
            ttb = float(m_t.group(1))
        m_i = re.search(r"Total Iterations = (\d+)", txt)
        if m_i:
            iters = int(m_i.group(1))
    return ttb, iters


def parse_gvns_log(log_path, fallback_elapsed):
    ttb, starts = fallback_elapsed, 0
    if os.path.exists(log_path):
        with open(log_path, "r", encoding="utf-8") as f:
            for ln in f:
                if ln.startswith("#") or not ln.strip():
                    continue
                parts = ln.strip().split(",")
                if len(parts) >= 5:
                    try:
                        starts = max(starts, int(parts[0]))
                        if int(parts[1]) == 1:
                            ttb = float(parts[4])
                    except ValueError:
                        pass
    return ttb, starts


def _exec_solver_task(job):
    solver_kind, meta, out_path, log_path, time_limit, seed, cpsat_py = job
    inp_path = meta["inp"]
    if os.path.exists(out_path):
        os.remove(out_path)
    out_parent = os.path.dirname(out_path)
    if out_parent:
        os.makedirs(out_parent, exist_ok=True)
    if log_path:
        log_parent = os.path.dirname(log_path)
        if log_parent:
            os.makedirs(log_parent, exist_ok=True)

    status_tag = "NO"
    best_bound = ""
    ttb = 0.0
    iters_or_starts = 0

    t0 = time.perf_counter()
    if solver_kind == "alns":
        cmd = ["./build/tsptw", inp_path, out_path, "alns", "-t", str(time_limit), "--seed", str(seed), "--log", log_path]
        subprocess.run(cmd, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, check=False)
        elapsed = time.perf_counter() - t0
        feas, cost, comp = verify_route_file(inp_path, out_path)
        if not feas and os.path.exists(out_path):
            os.remove(out_path)
        status_tag = "FEASIBLE" if feas else "NOT_FEASIBLE"
        ttb, iters_or_starts = parse_alns_log(log_path, elapsed)

    elif solver_kind == "gvns":
        cmd = ["./baseline/build/gvns_baseline", inp_path, out_path, "-t", str(time_limit), "--seed", str(seed), "--log", log_path]
        subprocess.run(cmd, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, check=False)
        elapsed = time.perf_counter() - t0
        feas, cost, comp = verify_route_file(inp_path, out_path)
        if not feas and os.path.exists(out_path):
            os.remove(out_path)
        status_tag = "FEASIBLE" if feas else "NOT_FEASIBLE"
        ttb, iters_or_starts = parse_gvns_log(log_path, elapsed)

    elif solver_kind == "heuristic":
        cmd = ["./build/tsptw", inp_path, out_path, "heuristic", "-t", str(time_limit), "--seed", str(seed)]
        subprocess.run(cmd, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, check=False)
        elapsed = time.perf_counter() - t0
        feas, cost, comp = verify_route_file(inp_path, out_path)
        if not feas and os.path.exists(out_path):
            os.remove(out_path)
        status_tag = "FEASIBLE" if feas else "NOT_FEASIBLE"
        ttb = elapsed

    elif solver_kind == "cpsat":
        cmd = [cpsat_py, "src/cpsolver.py", "--single", inp_path, out_path, str(time_limit), "1"]
        proc = subprocess.run(cmd, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, text=True, check=False)
        elapsed = time.perf_counter() - t0
        raw_status = "NOT_FEASIBLE"
        for ln in proc.stdout.splitlines():
            if ln.startswith("RESULT|"):
                parts = ln.strip().split("|")
                if len(parts) >= 6:
                    raw_status = parts[1]
                    best_bound = parts[4]
        feas, cost, comp = verify_route_file(inp_path, out_path)
        if not feas:
            if os.path.exists(out_path):
                os.remove(out_path)
            status_tag = "NOT_FEASIBLE"
        else:
            status_tag = "OPTIMAL" if raw_status == "OPTIMAL" else "FEASIBLE"
        ttb = elapsed
    else:
        raise ValueError(f"Unknown solver: {solver_kind}")

    bks = meta["bks"]
    gap_pct = ((cost - bks) * 100.0 / bks) if (feas and bks and bks > 0) else None
    if feas and bks is not None and cost == bks and status_tag == "FEASIBLE":
        pass

    return {
        "suite": meta["suite"],
        "instance": meta["instance"],
        "n": meta["n"],
        "group": meta["group"],
        "bks": bks,
        "status": status_tag,
        "feasible": int(feas),
        "travel_cost": cost if feas else 0,
        "completion_time": comp if feas else 0,
        "best_bound": best_bound,
        "gap_pct": gap_pct,
        "runtime_sec": elapsed,
        "ttb_sec": ttb if feas else elapsed,
        "iters": iters_or_starts,
    }


def run_dataset_batch(phase_title, solver_kind, dataset_kind, tasks, out_root, log_root, csv_path, time_limit, jobs, seed, cpsat_py, log):
    os.makedirs(os.path.dirname(csv_path), exist_ok=True)
    total = len(tasks)
    log(f"[{datetime.now().strftime('%H:%M:%S')}] [{phase_title}] Solver={solver_kind.upper()} | Dataset={dataset_kind} ({total} cases) | Jobs={jobs} | Budget={time_limit}s")

    job_specs = []
    for m in tasks:
        if dataset_kind == "generated":
            out_p = os.path.join(out_root, f"{m['instance']}.out")
            log_p = os.path.join(log_root, f"{m['instance']}.log") if log_root else ""
        else:
            out_p = os.path.join(out_root, m["suite"], f"{m['instance']}.out")
            log_p = os.path.join(log_root, m["suite"], f"{m['instance']}.log") if log_root else ""
        job_specs.append((solver_kind, m, out_p, log_p, time_limit, seed, cpsat_py))

    t0 = time.perf_counter()
    results = []
    step_report = 15 if total <= 80 else 24

    with concurrent.futures.ThreadPoolExecutor(max_workers=jobs) as pool:
        futs = [pool.submit(_exec_solver_task, jb) for jb in job_specs]
        done = 0
        for fut in concurrent.futures.as_completed(futs):
            results.append(fut.result())
            done += 1
            if done % step_report == 0 or done == total:
                el = time.perf_counter() - t0
                feas_so_far = sum(1 for r in results if r["feasible"] == 1)
                eta = (el / done) * (total - done) if done > 0 else 0.0
                log(
                    f"[{datetime.now().strftime('%H:%M:%S')}]   Progress: {done:3d}/{total} "
                    f"(Feas={feas_so_far}/{done}) | Elapsed={el:6.1f}s | ETA={eta:6.1f}s"
                )

    order_map = {(m["suite"], m["instance"]): idx for idx, m in enumerate(tasks)}
    results.sort(key=lambda r: order_map[(r["suite"], r["instance"])])
    wall = time.perf_counter() - t0

    with open(csv_path, "w", encoding="utf-8", newline="") as f:
        writer = csv.writer(f)
        if dataset_kind == "generated":
            writer.writerow([
                "instance", "n", "group", "status", "feasible",
                "travel_cost", "completion_time", "best_bound",
                "runtime_sec", "ttb_sec", "iters",
            ])
            for r in results:
                writer.writerow([
                    r["instance"], r["n"], r["group"], r["status"], r["feasible"],
                    r["travel_cost"], r["completion_time"], r["best_bound"],
                    f"{r['runtime_sec']:.6f}", f"{r['ttb_sec']:.4f}", r["iters"],
                ])
        else:
            writer.writerow([
                "suite", "instance", "n_customers", "bks_cost",
                "status", "feasible", "travel_cost", "gap_pct", "best_bound",
                "runtime_sec", "ttb_sec", "iters",
            ])
            for r in results:
                writer.writerow([
                    r["suite"], r["instance"], r["n"], r["bks"],
                    r["status"], r["feasible"], r["travel_cost"],
                    f"{r['gap_pct']:.4f}" if r["gap_pct"] is not None else "",
                    r["best_bound"],
                    f"{r['runtime_sec']:.6f}", f"{r['ttb_sec']:.4f}", r["iters"],
                ])

    feas_rows = [r for r in results if r["feasible"] == 1]
    if dataset_kind == "generated":
        avg_cost = sum(r["travel_cost"] for r in feas_rows) / len(feas_rows) if feas_rows else 0.0
        log(
            f"[{datetime.now().strftime('%H:%M:%S')}] [{phase_title} DONE] Feasible={len(feas_rows)}/{total} "
            f"| AvgCost={avg_cost:,.2f} | Wall={wall:.1f}s -> '{csv_path}'"
        )
    else:
        opt_bks = sum(1 for r in feas_rows if r["bks"] is not None and r["travel_cost"] <= r["bks"])
        avg_gap = sum(r["gap_pct"] for r in feas_rows if r["gap_pct"] is not None) / len(feas_rows) if feas_rows else 0.0
        log(
            f"[{datetime.now().strftime('%H:%M:%S')}] [{phase_title} DONE] Feasible={len(feas_rows)}/{total} "
            f"| HitBKS={opt_bks}/{total} | AvgGap={avg_gap:.4f}% | Wall={wall:.1f}s -> '{csv_path}'"
        )
    log("-" * 108)
    return results


def build_final_summaries(gen_dir, lit_dir, log):
    solvers = ["cpsat", "heuristic", "gvns_baseline", "alns_7ops"]

    # 1. Generated 75 unified summary
    gen_data = {}
    for s in solvers:
        p = os.path.join(gen_dir, f"{s}.csv")
        if os.path.exists(p):
            with open(p, "r", encoding="utf-8") as f:
                gen_data[s] = {r["instance"]: r for r in csv.DictReader(f)}

    gen_summary_md = os.path.join(gen_dir, "comparison_all_4_solvers_60s.md")
    groups = [
        ("Small N=10",   lambda r: int(r["n"]) == 10),
        ("Small N=20",   lambda r: int(r["n"]) == 20),
        ("Small N=50",   lambda r: int(r["n"]) == 50),
        ("N=200 tight",  lambda r: int(r["n"]) == 200 and r["group"] == "tight"),
        ("N=200 med",    lambda r: int(r["n"]) == 200 and r["group"] == "med"),
        ("N=200 wide",   lambda r: int(r["n"]) == 200 and r["group"] == "wide"),
        ("N=500 tight",  lambda r: int(r["n"]) == 500 and r["group"] == "tight"),
        ("N=500 med",    lambda r: int(r["n"]) == 500 and r["group"] == "med"),
        ("N=500 wide",   lambda r: int(r["n"]) == 500 and r["group"] == "wide"),
        ("N=1000 tight", lambda r: int(r["n"]) == 1000 and r["group"] == "tight"),
        ("N=1000 med",   lambda r: int(r["n"]) == 1000 and r["group"] == "med"),
        ("N=1000 wide",  lambda r: int(r["n"]) == 1000 and r["group"] == "wide"),
    ]
    if "alns_7ops" in gen_data:
        all_insts = list(gen_data["alns_7ops"].keys())
        with open(gen_summary_md, "w", encoding="utf-8") as f:
            f.write("# Bảng Đối chiếu 4 Bộ Giải trên 75 Bài Tự sinh (Budget đồng nhất 60s, -j 12)\n\n")
            f.write("| Nhóm | Số bài | `CP-SAT (60s)` Feas / Avg | `Heuristic (60s)` Feas / Avg | `GVNS (60s)` Feas / Avg | **`ALNS 7-Ops (60s)` Feas / Avg (TTB)** |\n")
            f.write("| :--- | :---: | :---: | :---: | :---: | :---: |\n")
            for gname, pred in groups:
                ks = [k for k in all_insts if pred(gen_data["alns_7ops"][k])]
                cells = {}
                for s in solvers:
                    if s not in gen_data:
                        cells[s] = "N/A"
                        continue
                    feas_r = [gen_data[s][k] for k in ks if int(gen_data[s][k]["feasible"]) == 1]
                    if not feas_r:
                        cells[s] = f"0/{len(ks)} (—)"
                    else:
                        avg_c = sum(int(x["travel_cost"]) for x in feas_r) / len(feas_r)
                        if s == "alns_7ops":
                            avg_t = sum(float(x["ttb_sec"]) for x in feas_r) / len(feas_r)
                            cells[s] = f"**{len(feas_r)}/{len(ks)} (`{avg_c:,.1f}`, `{avg_t:.2f}s`)**"
                        else:
                            cells[s] = f"{len(feas_r)}/{len(ks)} (`{avg_c:,.1f}`)"
                f.write(f"| **{gname}** | {len(ks)} | {cells['cpsat']} | {cells['heuristic']} | {cells['gvns_baseline']} | {cells['alns_7ops']} |\n")

    # 2. Literature 290 unified summary
    lit_data = {}
    for s in solvers:
        p = os.path.join(lit_dir, f"{s}.csv")
        if os.path.exists(p):
            with open(p, "r", encoding="utf-8") as f:
                lit_data[s] = list(csv.DictReader(f))

    lit_summary_md = os.path.join(lit_dir, "comparison_all_4_solvers_60s.md")
    with open(lit_summary_md, "w", encoding="utf-8") as f:
        f.write("# Bảng Đối chiếu 4 Bộ Giải trên 290 Bài Chuẩn Quốc tế (Budget đồng nhất 60s, -j 12)\n\n")
        f.write("| Bộ dữ liệu | Số bài | Bộ giải | Khả thi | Đạt Opt/BKS | Avg Gap (%) | Avg Time / TTB (s) |\n")
        f.write("| :--- | :---: | :--- | :---: | :---: | :---: | :---: |\n")
        for suite in ("Dumas", "GendreauDumasExtended", "OhlmannThomas"):
            for s_label, s_key in [("CP-SAT (60s)", "cpsat"), ("Heuristic (60s)", "heuristic"), ("GVNS Baseline (60s)", "gvns_baseline"), ("**ALNS 7-Ops (60s)**", "alns_7ops")]:
                if s_key not in lit_data:
                    continue
                sub = [r for r in lit_data[s_key] if r["suite"] == suite]
                m = len(sub)
                feas_r = [r for r in sub if int(r["feasible"]) == 1]
                bks_cnt = sum(1 for r in feas_r if int(r["travel_cost"]) <= int(r["bks_cost"]))
                avg_gap = sum(float(r["gap_pct"]) for r in feas_r if r["gap_pct"] != "") / len(feas_r) if feas_r else 0.0
                avg_ttb = sum(float(r["ttb_sec"]) for r in feas_r) / len(feas_r) if feas_r else 0.0
                f.write(f"| {suite} | {m} | {s_label} | {len(feas_r)}/{m} | {bks_cnt}/{m} | `{avg_gap:.4f}%` | `{avg_ttb:.3f}s` |\n")

    log(f"[{datetime.now().strftime('%H:%M:%S')}] [Phase 6 - Summary] Generated '{gen_summary_md}' and '{lit_summary_md}'")


def main():
    parser = argparse.ArgumentParser(description="Master 60s Benchmark Orchestrator (-j 12).")
    parser.add_argument("-t", "--time", type=float, default=60.0, help="Budget per instance (seconds)")
    parser.add_argument("-j", "--jobs", type=int, default=12, help="Parallel jobs (default 12)")
    parser.add_argument("--seed", type=int, default=42, help="Random seed")
    parser.add_argument("--skip-backup", action="store_true", help="Do not move existing results/ to backup")
    parser.add_argument("--start-phase", type=int, default=1, help="Start from phase 1..6 (for resume)")
    args = parser.parse_args()

    os.makedirs("results", exist_ok=True)
    log, log_f = make_logger("results/benchmark_60s_master.log")
    t_master = time.perf_counter()

    cpsat_py = "./.venv/bin/python" if os.path.exists("./.venv/bin/python") else sys.executable

    log("=" * 108)
    log(f"[{datetime.now().strftime('%Y-%m-%d %H:%M:%S')}] MASTER 60s BENCHMARK PIPELINE STARTED (Budget={args.time}s, Jobs={args.jobs}, Seed={args.seed})")
    log("=" * 108)

    if not args.skip_backup and args.start_phase == 1:
        backup_and_clean(log)

    gen_tasks = load_generated_75_tasks()
    lit_tasks = load_literature_290_tasks()

    gen_dir = "results/generated_60s"
    lit_dir = "results/literature_closed_60s"
    os.makedirs(gen_dir, exist_ok=True)
    os.makedirs(lit_dir, exist_ok=True)

    # PHASE 1: 7-Operator Ablation on N=1000 (8 variants x 15 cases)
    if args.start_phase <= 1:
        run_ablation_7ops(
            time_limit=args.time,
            jobs=args.jobs,
            seed=args.seed,
            out_root="results/ablation_n1000",
            binary="./build/tsptw",
            log_fn=log,
        )

    # PHASE 2: ALNS 7-Ops (75 Generated + 290 Literature)
    if args.start_phase <= 2:
        run_dataset_batch(
            "Phase 2A - ALNS 7-Ops (Generated 75)", "alns", "generated", gen_tasks,
            out_root="data/output/alns",
            log_root=os.path.join(gen_dir, "logs_alns_7ops"),
            csv_path=os.path.join(gen_dir, "alns_7ops.csv"),
            time_limit=args.time, jobs=args.jobs, seed=args.seed, cpsat_py=cpsat_py, log=log,
        )
        shutil.copyfile(os.path.join(gen_dir, "alns_7ops.csv"), "results/alns_benchmark_results.csv")

        run_dataset_batch(
            "Phase 2B - ALNS 7-Ops (Literature 290)", "alns", "literature", lit_tasks,
            out_root="data/output/lit_closed/alns",
            log_root=os.path.join(lit_dir, "logs_alns_7ops"),
            csv_path=os.path.join(lit_dir, "alns_7ops.csv"),
            time_limit=args.time, jobs=args.jobs, seed=args.seed, cpsat_py=cpsat_py, log=log,
        )

    # PHASE 3: GVNS Baseline (75 Generated + 290 Literature)
    if args.start_phase <= 3:
        run_dataset_batch(
            "Phase 3A - GVNS Baseline (Generated 75)", "gvns", "generated", gen_tasks,
            out_root="data/output/gvns_baseline",
            log_root=os.path.join(gen_dir, "logs_gvns"),
            csv_path=os.path.join(gen_dir, "gvns_baseline.csv"),
            time_limit=args.time, jobs=args.jobs, seed=args.seed, cpsat_py=cpsat_py, log=log,
        )
        shutil.copyfile(os.path.join(gen_dir, "gvns_baseline.csv"), "results/gvns_baseline_benchmark_results.csv")

        run_dataset_batch(
            "Phase 3B - GVNS Baseline (Literature 290)", "gvns", "literature", lit_tasks,
            out_root="data/output/lit_closed/gvns",
            log_root=os.path.join(lit_dir, "logs_gvns"),
            csv_path=os.path.join(lit_dir, "gvns_baseline.csv"),
            time_limit=args.time, jobs=args.jobs, seed=args.seed, cpsat_py=cpsat_py, log=log,
        )

    # PHASE 4: Constructive Heuristic (75 Generated + 290 Literature)
    if args.start_phase <= 4:
        run_dataset_batch(
            "Phase 4A - Heuristic (Generated 75)", "heuristic", "generated", gen_tasks,
            out_root="data/output/heuristic",
            log_root="",
            csv_path=os.path.join(gen_dir, "heuristic.csv"),
            time_limit=args.time, jobs=args.jobs, seed=args.seed, cpsat_py=cpsat_py, log=log,
        )
        shutil.copyfile(os.path.join(gen_dir, "heuristic.csv"), "results/heuristic_benchmark_results.csv")

        run_dataset_batch(
            "Phase 4B - Heuristic (Literature 290)", "heuristic", "literature", lit_tasks,
            out_root="data/output/lit_closed/heuristic",
            log_root="",
            csv_path=os.path.join(lit_dir, "heuristic.csv"),
            time_limit=args.time, jobs=args.jobs, seed=args.seed, cpsat_py=cpsat_py, log=log,
        )

    # PHASE 5: OR-Tools CP-SAT (75 Generated + 290 Literature, 1 worker/job)
    if args.start_phase <= 5:
        run_dataset_batch(
            "Phase 5A - CP-SAT (Generated 75)", "cpsat", "generated", gen_tasks,
            out_root="data/output/cpSolver",
            log_root="",
            csv_path=os.path.join(gen_dir, "cpsat.csv"),
            time_limit=args.time, jobs=args.jobs, seed=args.seed, cpsat_py=cpsat_py, log=log,
        )
        shutil.copyfile(os.path.join(gen_dir, "cpsat.csv"), "results/cp_benchmark_results.csv")

        run_dataset_batch(
            "Phase 5B - CP-SAT (Literature 290)", "cpsat", "literature", lit_tasks,
            out_root="data/output/lit_closed/cpSolver",
            log_root="",
            csv_path=os.path.join(lit_dir, "cpsat.csv"),
            time_limit=args.time, jobs=args.jobs, seed=args.seed, cpsat_py=cpsat_py, log=log,
        )

    # PHASE 6: Final Cross-Solver Summary
    build_final_summaries(gen_dir, lit_dir, log)

    total_min = (time.perf_counter() - t_master) / 60.0
    log("=" * 108)
    log(f"[{datetime.now().strftime('%Y-%m-%d %H:%M:%S')}] ALL 60s BENCHMARK PHASES COMPLETED SUCCESSFULLY IN {total_min:.2f} MINUTES!")
    log("=" * 108)
    log_f.close()


if __name__ == "__main__":
    main()
