#!/usr/bin/env python3
"""
60s Benchmark Runner for Group 1 (Exact: bnb, dp, milp) & Group 2 (Bridge: astar, beam)
across all 540 instances:
  - 75 Generated Open-TSPTW instances (data/input/)
  - 465 International Closed-TSPTW instances (data/lit_inp/closed/)
"""

import argparse
import concurrent.futures
import csv
import os
import subprocess
import sys
import threading
import time

TSPTW_BIN = os.path.join("build", "tsptw.exe") if os.name == "nt" else os.path.join("build", "tsptw")
VENV_PY = os.path.join(".venv", "Scripts", "python.exe") if os.name == "nt" else os.path.join(".venv", "bin", "python")
OUT_RESULTS_DIR = os.path.join("results", "exact_bridge_60s")


def load_generated_75():
    ref_map = {}
    ref_path = os.path.join("data", "input", "reference_costs.csv")
    if os.path.exists(ref_path):
        with open(ref_path, "r", encoding="utf-8") as f:
            for r in csv.DictReader(f):
                ref_map[r["filename"].replace(".inp", "")] = int(r["planted_travel_cost"])
    alns_map = {}
    alns_path = os.path.join("results", "generated_60s", "alns_7ops.csv")
    if os.path.exists(alns_path):
        with open(alns_path, "r", encoding="utf-8") as f:
            for r in csv.DictReader(f):
                if int(r.get("feasible", 0)) == 1:
                    alns_map[r["instance"]] = int(r["travel_cost"])

    tasks = []
    for n in (10, 20, 50):
        for idx in range(1, 11):
            inst = f"n{n}_{idx:02d}"
            tasks.append({
                "dataset": "generated", "suite": "generated", "instance": inst,
                "n": n, "group": f"n{n}_small",
                "bks": alns_map.get(inst, ref_map.get(inst)),
                "inp": os.path.join("data", "input", f"{inst}.inp"),
            })
    for n in (200, 500, 1000):
        for grp in ("tight", "med", "wide"):
            for idx in range(1, 6):
                inst = f"n{n}_{grp}_{idx:02d}"
                tasks.append({
                    "dataset": "generated", "suite": "generated", "instance": inst,
                    "n": n, "group": f"n{n}_{grp}",
                    "bks": alns_map.get(inst, ref_map.get(inst)),
                    "inp": os.path.join("data", "input", f"{inst}.inp"),
                })
    return tasks


def load_literature_465():
    tasks = []
    with open(os.path.join("data", "lit_inp", "lit_bks_reference.csv"), "r", encoding="utf-8") as f:
        for r in csv.DictReader(f):
            suite = r["suite"]
            inst = r["instance"]
            tasks.append({
                "dataset": "literature", "suite": suite, "instance": inst,
                "n": int(r["n_orig"]) + 1, "n_orig": int(r["n_orig"]), "group": suite,
                "bks": int(r["bks_closed_cost"]),
                "inp": os.path.join("data", "lit_inp", "closed", suite, f"{inst}.inp"),
            })
    return tasks


def verify_route_file(inp_path, out_path):
    if not os.path.exists(out_path):
        return False, 0, 0
    with open(out_path, "r", encoding="utf-8") as f:
        out_toks = f.read().split()
    if not out_toks:
        return False, 0, 0
    m = int(out_toks[0])
    route = [int(x) for x in out_toks[1:1 + m]]

    with open(inp_path, "r", encoding="utf-8") as f:
        in_toks = list(map(int, f.read().split()))
    n = in_toks[0]
    if m != n or len(route) != n:
        return False, 0, 0
    if len(set(route)) != n or min(route) != 1 or max(route) != n:
        return False, 0, 0

    e = [0] * (n + 1)
    l = [0] * (n + 1)
    s = [0] * (n + 1)
    idx = 1
    for i in range(1, n + 1):
        e[i], l[i], s[i] = in_toks[idx], in_toks[idx + 1], in_toks[idx + 2]
        idx += 3

    cur_time = 0
    total_cost = 0
    prev = 0
    stride = n + 1
    for u in route:
        c = in_toks[idx + prev * stride + u]
        total_cost += c
        arr = cur_time + c
        start = arr if arr > e[u] else e[u]
        fin = start + s[u]
        if fin > l[u]:
            return False, 0, 0
        cur_time = fin
        prev = u
    return True, total_cost, cur_time


def run_single(solver, task, time_limit, beam_width, big_milp_sem):
    inp = task["inp"]
    if task["dataset"] == "generated":
        out_dir = os.path.join("data", "output", solver)
    else:
        out_dir = os.path.join("data", "output", "lit_closed", solver, task["suite"])
    os.makedirs(out_dir, exist_ok=True)
    out_path = os.path.join(out_dir, f"{task['instance']}.out")
    tmp_out = out_path + ".tmp"

    t0 = time.perf_counter()
    status = "NOT_FEASIBLE"
    best_bound = ""
    feasible = 0
    cost = 0
    comp_time = 0

    hard_timeout = time_limit + 35.0

    if solver == "milp":
        py_exe = VENV_PY if os.path.exists(VENV_PY) else sys.executable
        cmd = [py_exe, os.path.join("src", "milpsolver.py"), "--single", inp, tmp_out, str(time_limit)]
        acquired = False
        if task["n"] >= 400 and big_milp_sem is not None:
            big_milp_sem.acquire()
            acquired = True
        try:
            proc = subprocess.run(cmd, capture_output=True, text=True, timeout=hard_timeout)
            elapsed = time.perf_counter() - t0
            for ln in proc.stdout.splitlines():
                if ln.startswith("RESULT|"):
                    parts = ln.strip().split("|")
                    status = parts[1]
                    cost = int(parts[2])
                    comp_time = int(parts[3])
                    best_bound = parts[4]
                    elapsed = float(parts[5])
                    break
            if status in ("OPTIMAL", "FEASIBLE") and os.path.exists(tmp_out):
                ok, v_cost, v_comp = verify_route_file(inp, tmp_out)
                if ok:
                    feasible = 1
                    cost, comp_time = v_cost, v_comp
                    os.replace(tmp_out, out_path)
                else:
                    status = "VERIFY_FAIL"
                    feasible = 0
                    cost, comp_time = 0, 0
        except subprocess.TimeoutExpired:
            elapsed = time.perf_counter() - t0
            status = "HARD_TIMEOUT"
        except Exception as exc:
            elapsed = time.perf_counter() - t0
            status = f"ERROR:{type(exc).__name__}"
        finally:
            if os.path.exists(tmp_out):
                try:
                    os.remove(tmp_out)
                except OSError:
                    pass
            if acquired:
                big_milp_sem.release()
    else:
        cmd = [TSPTW_BIN, inp, tmp_out, solver, "-t", str(time_limit), "--seed", "42"]
        if solver == "beam":
            cmd += ["--beam-width", str(beam_width)]
        try:
            proc = subprocess.run(cmd, capture_output=True, text=True, timeout=hard_timeout)
            elapsed = time.perf_counter() - t0
            parsed_feas = 0
            for ln in proc.stderr.splitlines():
                toks = ln.strip().split()
                if len(toks) == 3 and toks[2] in ("0", "1") and toks[0].lstrip("-").isdigit():
                    parsed_feas = int(toks[2])
                    break
            if parsed_feas == 1 and os.path.exists(tmp_out):
                ok, v_cost, v_comp = verify_route_file(inp, tmp_out)
                if ok:
                    feasible = 1
                    cost, comp_time = v_cost, v_comp
                    status = "FEASIBLE"
                    os.replace(tmp_out, out_path)
                else:
                    status = "VERIFY_FAIL"
            else:
                if solver == "dp" and task["n"] > 22:
                    status = "SKIPPED_N_CAP"
                elif solver == "astar" and task["n"] > 60:
                    status = "SKIPPED_N_CAP"
                else:
                    status = "NOT_FEASIBLE"
        except subprocess.TimeoutExpired:
            elapsed = time.perf_counter() - t0
            status = "HARD_TIMEOUT"
        finally:
            if os.path.exists(tmp_out):
                try:
                    os.remove(tmp_out)
                except OSError:
                    pass

    bks = task["bks"]
    gap_pct = ""
    if feasible and bks and bks > 0:
        gap_pct = f"{(cost - bks) / bks * 100.0:.4f}"

    return {
        "suite": task["suite"],
        "instance": task["instance"],
        "n": task.get("n_orig", task["n"]),
        "group": task["group"],
        "bks": bks if bks is not None else "",
        "status": status,
        "feasible": feasible,
        "travel_cost": cost,
        "completion_time": comp_time,
        "best_bound": best_bound,
        "gap_pct": gap_pct,
        "runtime_sec": f"{elapsed:.6f}",
    }


CSV_FIELDS = [
    "suite", "instance", "n", "group", "bks", "status",
    "feasible", "travel_cost", "completion_time", "best_bound", "gap_pct", "runtime_sec",
]


def load_existing(csv_path):
    done = {}
    if os.path.exists(csv_path):
        with open(csv_path, "r", encoding="utf-8") as f:
            for r in csv.DictReader(f):
                done[(r["suite"], r["instance"])] = r
    return done


def write_ordered_csv(csv_path, tasks, rows_map):
    os.makedirs(os.path.dirname(csv_path), exist_ok=True)
    with open(csv_path, "w", encoding="utf-8", newline="") as f:
        w = csv.DictWriter(f, fieldnames=CSV_FIELDS)
        w.writeheader()
        for t in tasks:
            key = (t["suite"], t["instance"])
            if key in rows_map:
                w.writerow(rows_map[key])


def run_dataset_for_solver(solver, dataset_name, tasks, time_limit, jobs, beam_width, resume):
    csv_path = os.path.join(OUT_RESULTS_DIR, f"{dataset_name}_{solver}.csv")
    rows_map = load_existing(csv_path) if resume else {}
    pending = [t for t in tasks if (t["suite"], t["instance"]) not in rows_map]

    total = len(tasks)
    done_cnt = len(rows_map)
    print(f"\n[{solver.upper()} | {dataset_name}] Total: {total} | Cached: {done_cnt} | Pending: {len(pending)} | t={time_limit}s | j={jobs}", flush=True)
    if not pending:
        return rows_map

    # Sort smallest N first so fast cases complete immediately
    pending.sort(key=lambda t: (t["n"], t["suite"], t["instance"]))
    big_milp_sem = threading.Semaphore(2) if solver == "milp" else None
    t_start = time.perf_counter()

    with concurrent.futures.ThreadPoolExecutor(max_workers=jobs) as ex:
        fut_to_task = {
            ex.submit(run_single, solver, t, time_limit, beam_width, big_milp_sem): t
            for t in pending
        }
        completed_new = 0
        for fut in concurrent.futures.as_completed(fut_to_task):
            res = fut.result()
            rows_map[(res["suite"], res["instance"])] = res
            completed_new += 1
            if completed_new % 15 == 0 or completed_new == len(pending):
                write_ordered_csv(csv_path, tasks, rows_map)
                feas = sum(1 for r in rows_map.values() if int(r["feasible"]) == 1)
                wall = time.perf_counter() - t_start
                print(f"  [{solver}/{dataset_name}] {len(rows_map)}/{total} done | feas={feas} | wall={wall:.1f}s (last: {res['instance']} n={res['n']} {res['status']} {res['runtime_sec']}s)", flush=True)

    write_ordered_csv(csv_path, tasks, rows_map)
    return rows_map


def generate_summary_md(solvers, gen_tasks, lit_tasks, time_limit):
    md_path = os.path.join(OUT_RESULTS_DIR, "summary_60s.md")
    lines = [
        f"# Benchmark Summary: Exact & Bridge Solvers (`{time_limit:.1f}s` / instance)",
        "",
        "Solvers from commit `80850cf`: `bnb`, `dp` (`dp_mask`, $N \\le 22$), `milp` (SciPy HiGHS), `astar` ($N \\le 60$), `beam` ($W = 64$).",
        "",
        "## 1. Generated Open-TSPTW Dataset (`data/input/`, 75 instances)",
        "",
        "| Solver | `N=10` (10) | `N=20` (10) | `N=50` (10) | `N=200` (15) | `N=500` (15) | `N=1000` (15) | Total Feas (75) | Avg Gap vs ALNS/Ref | Avg Time (s) |",
        "| :--- | :---: | :---: | :---: | :---: | :---: | :---: | :---: | :---: | :---: |",
    ]

    for s in solvers:
        csv_path = os.path.join(OUT_RESULTS_DIR, f"generated_{s}.csv")
        if not os.path.exists(csv_path):
            continue
        rows = list(csv.DictReader(open(csv_path, encoding="utf-8")))
        by_n = {}
        for r in rows:
            by_n.setdefault(int(r["n"]), []).append(r)

        def cell(n_val, expected):
            grp = by_n.get(n_val, [])
            ok = [r for r in grp if int(r["feasible"]) == 1]
            if not ok:
                return f"0/{expected}"
            avg_c = sum(int(r["travel_cost"]) for r in ok) / len(ok)
            return f"{len(ok)}/{expected} (`{avg_c:,.1f}`)"

        ok_all = [r for r in rows if int(r["feasible"]) == 1]
        gaps = [float(r["gap_pct"]) for r in ok_all if r["gap_pct"] != ""]
        avg_gap = f"{sum(gaps)/len(gaps):+.3f}%" if gaps else "—"
        avg_t = sum(float(r["runtime_sec"]) for r in rows) / max(1, len(rows))
        lines.append(
            f"| `{s}` | {cell(10,10)} | {cell(20,10)} | {cell(50,10)} | {cell(200,15)} | {cell(500,15)} | {cell(1000,15)} "
            f"| **{len(ok_all)}/{len(rows)}** | {avg_gap} | {avg_t:.3f}s |"
        )

    lines += [
        "",
        "## 2. International Closed-TSPTW Dataset (`data/lit_inp/closed/`, 465 instances)",
        "",
        "| Solver | `Dumas` (135) | `Gendreau` (130) | `Ohlmann` (25) | `AFG` (50) | `SilvaUrrutia` (125) | Total Feas (465) | `#Match BKS` | Avg Gap vs BKS | Avg Time (s) |",
        "| :--- | :---: | :---: | :---: | :---: | :---: | :---: | :---: | :---: | :---: |",
    ]

    for s in solvers:
        csv_path = os.path.join(OUT_RESULTS_DIR, f"literature_{s}.csv")
        if not os.path.exists(csv_path):
            continue
        rows = list(csv.DictReader(open(csv_path, encoding="utf-8")))
        by_suite = {}
        for r in rows:
            by_suite.setdefault(r["suite"], []).append(r)

        def scell(suite, expected):
            grp = by_suite.get(suite, [])
            ok = [r for r in grp if int(r["feasible"]) == 1]
            return f"{len(ok)}/{expected}"

        ok_all = [r for r in rows if int(r["feasible"]) == 1]
        match_bks = sum(1 for r in ok_all if r["bks"] != "" and int(r["travel_cost"]) <= int(r["bks"]))
        gaps = [float(r["gap_pct"]) for r in ok_all if r["gap_pct"] != ""]
        avg_gap = f"{sum(gaps)/len(gaps):+.3f}%" if gaps else "—"
        avg_t = sum(float(r["runtime_sec"]) for r in rows) / max(1, len(rows))
        lines.append(
            f"| `{s}` | {scell('Dumas',135)} | {scell('GendreauDumasExtended',130)} | {scell('OhlmannThomas',25)} | {scell('AFG',50)} | {scell('SilvaUrrutia',125)} "
            f"| **{len(ok_all)}/{len(rows)}** | {match_bks}/{len(ok_all)} | {avg_gap} | {avg_t:.3f}s |"
        )

    os.makedirs(OUT_RESULTS_DIR, exist_ok=True)
    with open(md_path, "w", encoding="utf-8") as f:
        f.write("\n".join(lines) + "\n")
    print(f"\n[Summary Updated] -> {md_path}", flush=True)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--solvers", nargs="+", default=["beam", "dp", "astar", "bnb", "milp"])
    ap.add_argument("--datasets", nargs="+", default=["generated", "literature"])
    ap.add_argument("-t", "--time", type=float, default=60.0)
    ap.add_argument("-j", "--jobs", type=int, default=12)
    ap.add_argument("--beam-width", type=int, default=64)
    ap.add_argument("--no-resume", action="store_true")
    args = ap.parse_args()

    gen_tasks = load_generated_75()
    lit_tasks = load_literature_465()

    for solver in args.solvers:
        if "generated" in args.datasets:
            run_dataset_for_solver(solver, "generated", gen_tasks, args.time, args.jobs, args.beam_width, not args.no_resume)
        if "literature" in args.datasets:
            run_dataset_for_solver(solver, "literature", lit_tasks, args.time, args.jobs, args.beam_width, not args.no_resume)
        generate_summary_md(["beam", "dp", "astar", "bnb", "milp"], gen_tasks, lit_tasks, args.time)


if __name__ == "__main__":
    main()
