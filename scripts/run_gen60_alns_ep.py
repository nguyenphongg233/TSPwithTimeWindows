#!/usr/bin/env python3
"""
Run ALNS-4VND-EP at 60s across the 75 generated Open-TSPTW instances (`data/input/`)
and/or the 125 SilvaUrrutia instances (`data/lit_inp/closed/SilvaUrrutia/`), producing
CSV and log files compatible with `scripts/plot_charts.py`.
"""

import argparse
import concurrent.futures
import csv
import os
import re
import subprocess
import time
from datetime import datetime


def verify_open_route(inp_path, out_path):
    if not os.path.exists(out_path):
        return False, 0, 0
    try:
        toks = list(map(int, open(out_path, "r", encoding="utf-8").read().split()))
    except ValueError:
        return False, 0, 0
    if not toks:
        return False, 0, 0
    m = toks[0]
    route = toks[1 : 1 + m]
    itoks = list(map(int, open(inp_path, "r", encoding="utf-8").read().split()))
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
        fin = max(fin + t[prev][u], e[u]) + s[u]
        if fin > l[u]:
            return False, cost, fin
        prev = u
    return True, cost, fin


def parse_log(log_path, fallback_sec):
    ttb, iters, complete = fallback_sec, 0, False
    if os.path.exists(log_path):
        txt = open(log_path, "r", encoding="utf-8", errors="ignore").read()
        m_i = re.search(r"Total Iterations\s*=\s*(\d+)", txt)
        if m_i:
            iters = int(m_i.group(1))
            complete = True
        m_t = re.search(r"Time To Best \(TTB\)\s*=\s*([0-9.]+)s", txt)
        if m_t:
            ttb = float(m_t.group(1))
    return ttb, iters, complete


def load_generated_tasks():
    tasks = []
    with open("data/input/reference_costs.csv", "r", encoding="utf-8") as f:
        for r in csv.DictReader(f):
            fname = r["filename"]
            inst = fname[:-4] if fname.endswith(".inp") else fname
            tasks.append({
                "instance": inst,
                "n": int(r["n"]),
                "group": r.get("type", "small"),
                "inp": os.path.join("data/input", fname),
            })
    return tasks


def load_silva_tasks():
    tasks = []
    with open("data/lit_inp/lit_bks_reference.csv", "r", encoding="utf-8") as f:
        for r in csv.DictReader(f):
            if r["suite"] != "SilvaUrrutia":
                continue
            inst = r["instance"]
            tasks.append({
                "suite": "SilvaUrrutia",
                "instance": inst,
                "n_customers": int(r["n_orig"]),
                "bks_cost": int(r["bks_closed_cost"]),
                "inp": os.path.join("data/lit_inp/closed/SilvaUrrutia", f"{inst}.inp"),
            })
    return tasks


def _run_one(job):
    binary, task, out_dir, log_dir, time_limit, seed, resume = job
    inst = task["instance"]
    out_path = os.path.join(out_dir, f"{inst}.out")
    log_path = os.path.join(log_dir, f"{inst}.log")

    if resume and os.path.exists(log_path):
        ttb, iters, complete = parse_log(log_path, time_limit)
        if complete:
            feas, cost, comp = verify_open_route(task["inp"], out_path)
            return task, feas, cost, comp, time_limit, ttb, iters

    if os.path.exists(out_path):
        os.remove(out_path)
    cmd = [binary, task["inp"], out_path, "alns", "-t", str(time_limit), "--seed", str(seed), "--log", log_path]
    t0 = time.perf_counter()
    subprocess.run(cmd, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, check=False)
    elapsed = time.perf_counter() - t0
    feas, cost, comp = verify_open_route(task["inp"], out_path)
    if not feas and os.path.exists(out_path):
        os.remove(out_path)
    ttb, iters, _ = parse_log(log_path, elapsed)
    return task, feas, cost, comp, elapsed, ttb, iters


def main():
    parser = argparse.ArgumentParser(description="Run ALNS-4VND-EP 60s benchmark for charts (generated + SilvaUrrutia).")
    parser.add_argument("--time", type=float, default=60.0)
    parser.add_argument("--seed", type=int, default=42)
    parser.add_argument("--jobs", type=int, default=12)
    parser.add_argument("--binary", default="./build/tsptw")
    parser.add_argument("--gen-dir", default="results/generated_60s")
    parser.add_argument("--silva-dir", default="results/literature_extra_60s")
    parser.add_argument("--skip-silva", action="store_true")
    parser.add_argument("--resume", action="store_true")
    parser.add_argument("--dry-run", action="store_true")
    args = parser.parse_args()

    gen_tasks = load_generated_tasks()
    silva_tasks = [] if args.skip_silva else load_silva_tasks()
    total_runs = len(gen_tasks) + len(silva_tasks)
    est_min = (total_runs * args.time / max(1, args.jobs)) / 60.0

    if args.dry_run:
        print("=== DRY RUN: 60s Charts Suite (ALNS-4VND-EP) ===")
        print(f"Generated 75 : {len(gen_tasks)} instances -> {args.gen_dir}/alns_ep.csv")
        print(f"SilvaUrrutia : {len(silva_tasks)} instances -> {args.silva_dir}/silva_alns_ep.csv")
        print(f"Budget: {args.time:.1f}s | Seed: {args.seed} | Jobs: {args.jobs} | Est: ~{est_min:.1f} min")
        return

    if not os.path.exists(args.binary):
        raise FileNotFoundError(f"Binary not found: {args.binary}")

    # Phase A: Generated 75
    gen_routes = os.path.join(args.gen_dir, "routes_alns_ep")
    gen_logs = os.path.join(args.gen_dir, "logs_alns_ep")
    os.makedirs(gen_routes, exist_ok=True)
    os.makedirs(gen_logs, exist_ok=True)

    print(f"[{datetime.now().strftime('%H:%M:%S')}] Running 75 generated instances ({args.time}s, -j {args.jobs})...", flush=True)
    res_gen = []
    with concurrent.futures.ThreadPoolExecutor(max_workers=args.jobs) as pool:
        futs = [pool.submit(_run_one, (args.binary, t, gen_routes, gen_logs, args.time, args.seed, args.resume)) for t in gen_tasks]
        for fut in concurrent.futures.as_completed(futs):
            res_gen.append(fut.result())

    order_g = {t["instance"]: i for i, t in enumerate(gen_tasks)}
    res_gen.sort(key=lambda x: order_g[x[0]["instance"]])
    gen_csv = os.path.join(args.gen_dir, "alns_ep.csv")
    with open(gen_csv, "w", encoding="utf-8", newline="") as f:
        w = csv.writer(f)
        w.writerow(["instance", "n", "group", "status", "feasible", "travel_cost", "completion_time", "best_bound", "runtime_sec", "ttb_sec", "iters"])
        for t, feas, cost, comp, el, ttb, it in res_gen:
            w.writerow([t["instance"], t["n"], t["group"], "FEASIBLE" if feas else "INFEASIBLE", int(feas), cost if feas else 0, comp if feas else 0, "", f"{el:.6f}", f"{ttb:.4f}", it])
    print(f"Saved {gen_csv}")

    if silva_tasks:
        sil_routes = os.path.join(args.silva_dir, "routes_alns_ep")
        sil_logs = os.path.join(args.silva_dir, "logs_alns_ep")
        os.makedirs(sil_routes, exist_ok=True)
        os.makedirs(sil_logs, exist_ok=True)
        print(f"[{datetime.now().strftime('%H:%M:%S')}] Running 125 SilvaUrrutia instances ({args.time}s, -j {args.jobs})...", flush=True)
        res_sil = []
        with concurrent.futures.ThreadPoolExecutor(max_workers=args.jobs) as pool:
            futs = [pool.submit(_run_one, (args.binary, t, sil_routes, sil_logs, args.time, args.seed, args.resume)) for t in silva_tasks]
            for fut in concurrent.futures.as_completed(futs):
                res_sil.append(fut.result())

        order_s = {t["instance"]: i for i, t in enumerate(silva_tasks)}
        res_sil.sort(key=lambda x: order_s[x[0]["instance"]])
        sil_csv = os.path.join(args.silva_dir, "silva_alns_ep.csv")
        with open(sil_csv, "w", encoding="utf-8", newline="") as f:
            w = csv.writer(f)
            w.writerow(["suite", "instance", "n_customers", "bks_cost", "status", "feasible", "travel_cost", "gap_pct", "best_bound", "runtime_sec", "ttb_sec", "iters"])
            for t, feas, cost, comp, el, ttb, it in res_sil:
                gap = (cost - t["bks_cost"]) * 100.0 / t["bks_cost"] if (feas and t["bks_cost"] > 0) else 0.0
                w.writerow(["SilvaUrrutia", t["instance"], t["n_customers"], t["bks_cost"], "FEASIBLE" if feas else "INFEASIBLE", int(feas), cost if feas else 0, f"{gap:.4f}", "", f"{el:.6f}", f"{ttb:.4f}", it])
        print(f"Saved {sil_csv}")


if __name__ == "__main__":
    main()
