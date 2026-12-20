#!/usr/bin/env python3
"""
Unified Benchmark Runner & Comparison Report Generator for TSPTW Solvers.

Supports:
  - Suites:
      Literature Closed (465): afg (50), silva (125), silva400 (25),
                               dumas (135), gendreau (130), ohlmann (25),
                               lit290 (290), lit_all (465)
      Generated Open (75)    : gen1000 (15), gen_all (75)
      XL-TSPTW (45)          : xl_rep (15), xl_all (45)
  - Solvers:
      alns_v2, heuristic_v2, gvns, ortools_gls
  - Features:
      * Strictly single-threaded (-j 1 default) for clean timing & Peak RAM (MB)
      * Resume support (--resume) to continue interrupted runs safely
      * Graceful timeout / crash / OOM handling without aborting the suite
      * Independent route verification (including raw literature file check)
      * Automatic side-by-side comparison report (Markdown + merged CSV) against
        historical ALNS v1 (main), GVNS, CP-SAT, and OR-Tools GLS results.
"""

import argparse
import csv
import glob
import os
import platform
import re
import subprocess
import sys
import time
from collections import defaultdict
from concurrent.futures import ThreadPoolExecutor, as_completed
from datetime import datetime

SCRIPT_DIR = os.path.dirname(os.path.abspath(__file__))
REPO_ROOT = os.path.abspath(os.path.join(SCRIPT_DIR, ".."))
sys.path.insert(0, os.path.join(REPO_ROOT, "baseline", "scripts"))
sys.path.insert(0, SCRIPT_DIR)

from convert_and_bench_lit import parse_lit_instance
from ortools_routing_solver import evaluate_open_route, load_instance

CSV_FIELDNAMES = [
    "suite",
    "instance",
    "n",
    "group",
    "ref_cost",
    "status",
    "feasible",
    "raw_init",
    "travel_cost",
    "completion_time",
    "gap_pct",
    "runtime_sec",
    "ttb_sec",
    "iters",
    "peak_ram_mb",
]

SUITE_ALIASES = {
    "lit290": ["dumas", "gendreau", "ohlmann"],
    "lit_all": ["afg", "silva", "dumas", "gendreau", "ohlmann"],
}

PRESETS = {
    "quick": {
        "suites": ["gen1000", "xl_rep"],
        "solvers": ["alns_v2"],
        "time": 15.0,
    },
    "regression": {
        "suites": ["gen1000", "silva", "lit290"],
        "solvers": ["alns_v2"],
        "time": 60.0,
    },
    "xl_compare": {
        "suites": ["xl_rep"],
        "solvers": ["alns_v2", "gvns", "ortools_gls"],
        "time": 60.0,
    },
    "full": {
        "suites": ["afg", "silva", "lit290", "gen_all", "xl_rep"],
        "solvers": ["alns_v2"],
        "time": 60.0,
    },
}


def verify_against_raw_lit(suite, instance_name, route_open_1based):
    raw_dir = os.path.join(REPO_ROOT, "data", "lit_raw", suite)
    candidates = [
        os.path.join(raw_dir, instance_name),
        os.path.join(raw_dir, instance_name + ".txt"),
        os.path.join(raw_dir, instance_name + ".tw"),
        os.path.join(raw_dir, instance_name + ".tsptw"),
    ]
    raw_path = next((c for c in candidates if os.path.exists(c)), None)
    if raw_path is None:
        return True, 0, "NO_RAW_FILE"

    n_orig, dist, e, l, _ = parse_lit_instance(raw_path)
    if len(route_open_1based) != n_orig + 1:
        return False, -1, f"Expected len {n_orig + 1}, got {len(route_open_1based)}"
    if route_open_1based[-1] != n_orig + 1:
        return False, -1, f"Sink node {n_orig + 1} not at end of tour"

    cust_perm = route_open_1based[:-1]
    if sorted(cust_perm) != list(range(1, n_orig + 1)):
        return False, -1, "Invalid permutation of 1..n_orig"

    cur_t = max(0, e[0])
    cost = 0
    prev = 0
    for u in cust_perm:
        d = dist[prev][u]
        cost += d
        cur_t += d
        if cur_t < e[u]:
            cur_t = e[u]
        if cur_t > l[u]:
            return False, cost, f"TW violation at customer {u}: {cur_t} > {l[u]}"
        prev = u

    d_back = dist[prev][0]
    cost += d_back
    cur_t += d_back
    if cur_t > l[0]:
        return False, cost, f"Depot return violation: {cur_t} > {l[0]}"
    return True, cost, "OK_RAW_VERIFIED"


def parse_route_file(path):
    if not os.path.exists(path):
        return []
    with open(path, "r", encoding="utf-8") as f:
        toks = f.read().split()
    if not toks:
        return []
    try:
        m = int(toks[0])
        return [int(x) for x in toks[1 : 1 + m]]
    except ValueError:
        return []


def parse_max_rss_mb(stderr_text):
    # macOS `/usr/bin/time -l`: bytes
    m = re.search(r"(\d+)\s+maximum resident set size", stderr_text)
    if m:
        return int(m.group(1)) / (1024.0 * 1024.0)
    # Linux `/usr/bin/time -v`: kilobytes
    m = re.search(r"Maximum resident set size \(kbytes\):\s*(\d+)", stderr_text)
    if m:
        return int(m.group(1)) / 1024.0
    return 0.0


def parse_solver_log(log_path, fallback_sec):
    ttb, iters, raw_init = fallback_sec, 0, -1
    if os.path.exists(log_path):
        with open(log_path, "r", encoding="utf-8", errors="ignore") as f:
            txt = f.read()
        m_t = re.search(r"Time To Best \(TTB\) = ([0-9.]+)s", txt)
        if m_t:
            ttb = float(m_t.group(1))
        m_i = re.search(r"Total Iterations = (\d+)", txt)
        if m_i:
            iters = int(m_i.group(1))
        m_r = re.search(r"Raw Initial Objective = (\d+)", txt)
        if m_r:
            raw_init = int(m_r.group(1))
    return ttb, iters, raw_init


def expand_suites(suite_names):
    expanded = []
    seen = set()
    for name in suite_names:
        targets = SUITE_ALIASES.get(name, [name])
        for t in targets:
            if t not in seen:
                expanded.append(t)
                seen.add(t)
    return expanded


def load_tasks(suite):
    tasks = []
    if suite in ("afg", "silva", "silva400", "dumas", "gendreau", "ohlmann"):
        mapping = {
            "afg": "AFG",
            "silva": "SilvaUrrutia",
            "silva400": "SilvaUrrutia",
            "dumas": "Dumas",
            "gendreau": "GendreauDumasExtended",
            "ohlmann": "OhlmannThomas",
        }
        target_suite = mapping[suite]
        ref_csv = os.path.join(REPO_ROOT, "data", "lit_inp", "lit_bks_reference.csv")
        with open(ref_csv, "r", encoding="utf-8") as f:
            for r in csv.DictReader(f):
                if r["suite"] != target_suite:
                    continue
                if suite == "silva400" and int(r["n_orig"]) != 400:
                    continue
                inst = r["instance"]
                tasks.append(
                    {
                        "suite": target_suite,
                        "instance": inst,
                        "n": int(r["n_orig"]),
                        "group": target_suite,
                        "ref_cost": int(r["bks_closed_cost"]),
                        "inp": os.path.join(
                            REPO_ROOT, "data", "lit_inp", "closed", target_suite, f"{inst}.inp"
                        ),
                        "is_lit_closed": True,
                    }
                )
    elif suite in ("gen1000", "gen_all"):
        ref_csv = os.path.join(REPO_ROOT, "data", "input", "reference_costs.csv")
        with open(ref_csv, "r", encoding="utf-8") as f:
            rows = list(csv.DictReader(f))
        for r in rows:
            n_val = int(r["n"])
            if suite == "gen1000" and n_val != 1000:
                continue
            fname = r["filename"]
            inst = fname[:-4] if fname.endswith(".inp") else fname
            tasks.append(
                {
                    "suite": "generated_n1000" if suite == "gen1000" else "generated_all",
                    "instance": inst,
                    "n": n_val,
                    "group": r.get("type", f"n{n_val}"),
                    "ref_cost": int(r["planted_travel_cost"]),
                    "inp": os.path.join(REPO_ROOT, "data", "input", fname),
                    "is_lit_closed": False,
                }
            )
    elif suite in ("xl_rep", "xl_all"):
        ref_csv = os.path.join(REPO_ROOT, "data", "xl_inp", "xl_reference_costs.csv")
        with open(ref_csv, "r", encoding="utf-8") as f:
            for r in csv.DictReader(f):
                fname = r["filename"]
                if suite == "xl_rep" and not fname.endswith("_01.inp"):
                    continue
                inst = fname[:-4] if fname.endswith(".inp") else fname
                tasks.append(
                    {
                        "suite": "XL-TSPTW",
                        "instance": inst,
                        "n": int(r["n"]),
                        "group": r["type"],
                        "ref_cost": int(r["planted_travel_cost"]),
                        "inp": os.path.join(REPO_ROOT, "data", "xl_inp", fname),
                        "is_lit_closed": False,
                    }
                )
    else:
        raise ValueError(f"Unknown suite: {suite}")
    return tasks


def build_time_wrapper():
    if platform.system() == "Darwin" and os.path.exists("/usr/bin/time"):
        return ["/usr/bin/time", "-l"]
    if os.path.exists("/usr/bin/time"):
        return ["/usr/bin/time", "-v"]
    return []


def check_solver_binary(solver):
    if solver in ("alns_v2", "heuristic_v2"):
        p = os.path.join(REPO_ROOT, "build", "tsptw")
        if not os.path.exists(p):
            raise FileNotFoundError(
                f"Binary not found: {p}. Run `cmake -B build && cmake --build build` first."
            )
    elif solver == "gvns":
        p = os.path.join(REPO_ROOT, "baseline", "build", "gvns_baseline")
        if not os.path.exists(p):
            raise FileNotFoundError(
                f"Binary not found: {p}. Build baseline first (`cmake -B baseline/build baseline && cmake --build baseline/build`)."
            )
    elif solver == "ortools_gls":
        p = os.path.join(REPO_ROOT, "scripts", "ortools_routing_solver.py")
        if not os.path.exists(p):
            raise FileNotFoundError(f"Script not found: {p}")


def run_single_task(solver, task, time_limit, seed, out_root):
    inst_name = task["instance"]
    out_dir = os.path.join(out_root, f"routes_{solver}")
    log_dir = os.path.join(out_root, f"logs_{solver}")
    os.makedirs(out_dir, exist_ok=True)
    os.makedirs(log_dir, exist_ok=True)

    out_path = os.path.join(out_dir, f"{inst_name}.out")
    log_path = os.path.join(log_dir, f"{inst_name}.log")
    if os.path.exists(out_path):
        os.remove(out_path)

    wrapper = build_time_wrapper()
    if solver == "alns_v2":
        cmd = wrapper + [
            os.path.join(REPO_ROOT, "build", "tsptw"),
            task["inp"],
            out_path,
            "alns",
            "-t",
            str(time_limit),
            "--seed",
            str(seed),
            "--log",
            log_path,
        ]
    elif solver == "heuristic_v2":
        cmd = wrapper + [
            os.path.join(REPO_ROOT, "build", "tsptw"),
            task["inp"],
            out_path,
            "heuristic",
            "-t",
            str(time_limit),
            "--seed",
            str(seed),
        ]
    elif solver == "gvns":
        cmd = wrapper + [
            os.path.join(REPO_ROOT, "baseline", "build", "gvns_baseline"),
            task["inp"],
            out_path,
            "-t",
            str(time_limit),
            "--seed",
            str(seed),
            "--log",
            log_path,
        ]
    elif solver == "ortools_gls":
        venv_py = os.path.join(REPO_ROOT, ".venv", "bin", "python")
        py_bin = venv_py if os.path.exists(venv_py) else sys.executable
        cmd = wrapper + [
            py_bin,
            os.path.join(REPO_ROOT, "scripts", "ortools_routing_solver.py"),
            task["inp"],
            out_path,
            "-t",
            str(time_limit),
        ]
    else:
        raise ValueError(f"Unknown solver: {solver}")

    hard_timeout = max(60.0, time_limit * 2.5 + 60.0)
    t0 = time.perf_counter()
    status = "OK"
    stderr_text = ""
    try:
        proc = subprocess.run(
            cmd,
            capture_output=True,
            text=True,
            timeout=hard_timeout,
            cwd=REPO_ROOT,
        )
        elapsed = time.perf_counter() - t0
        stderr_text = proc.stderr or ""
        if proc.returncode != 0:
            status = f"ERR_{proc.returncode}"
    except subprocess.TimeoutExpired as exc:
        elapsed = time.perf_counter() - t0
        status = "TIMEOUT"
        if exc.stderr:
            stderr_text = (
                exc.stderr.decode("utf-8", errors="ignore")
                if isinstance(exc.stderr, bytes)
                else str(exc.stderr)
            )

    rss_mb = parse_max_rss_mb(stderr_text)

    feas, cost, comp, raw_ok = False, 0, 0, False
    route = parse_route_file(out_path)
    if route:
        inst_data = load_instance(task["inp"])
        feas, cost, comp = evaluate_open_route(inst_data, route)
        raw_ok = feas
        if feas and task["is_lit_closed"]:
            raw_ok, raw_cost, msg = verify_against_raw_lit(task["suite"], inst_name, route)
            if not raw_ok or raw_cost != cost:
                status = f"VERIFY_FAIL:{msg}"
                feas = False
                raw_ok = False

    if status == "OK" and not (feas and raw_ok):
        status = "INFEASIBLE"
    elif feas and raw_ok:
        status = "OK"

    ttb, iters, raw_init = elapsed, 0, -1
    if solver in ("alns_v2", "gvns"):
        ttb, iters, raw_init = parse_solver_log(log_path, elapsed)

    ref = task["ref_cost"]
    gap_pct = ((cost - ref) / ref * 100.0) if (feas and raw_ok and ref > 0) else 0.0

    return {
        "suite": task["suite"],
        "instance": inst_name,
        "n": task["n"],
        "group": task["group"],
        "ref_cost": ref,
        "status": status,
        "feasible": 1 if (feas and raw_ok) else 0,
        "raw_init": raw_init,
        "travel_cost": cost if (feas and raw_ok) else 0,
        "completion_time": comp if (feas and raw_ok) else 0,
        "gap_pct": gap_pct,
        "runtime_sec": elapsed,
        "ttb_sec": ttb if (feas and raw_ok) else 0.0,
        "iters": iters,
        "peak_ram_mb": rss_mb,
    }


def load_existing_csv_rows(csv_path):
    if not os.path.exists(csv_path):
        return []
    rows = []
    with open(csv_path, "r", encoding="utf-8") as f:
        for r in csv.DictReader(f):
            normalized = {k: r.get(k, "") for k in CSV_FIELDNAMES}
            if not normalized["status"]:
                normalized["status"] = "OK" if str(r.get("feasible", "0")) == "1" else "INFEASIBLE"
            rows.append(normalized)
    return rows


def run_suite_solver(
    suite,
    solver,
    time_limit,
    seed,
    out_dir,
    jobs=1,
    resume=False,
    limit_n_max=100000,
    gvns_max_n=100000,
    max_instances=0,
):
    check_solver_binary(solver)
    tasks = [t for t in load_tasks(suite) if t["n"] <= limit_n_max]
    if solver == "gvns":
        tasks = [t for t in tasks if t["n"] <= gvns_max_n]
    if max_instances > 0:
        tasks = tasks[:max_instances]

    os.makedirs(out_dir, exist_ok=True)
    csv_path = os.path.join(out_dir, f"{suite}_{solver}_{int(round(time_limit))}s.csv")

    existing_rows = []
    done_keys = set()
    if resume and os.path.exists(csv_path):
        existing_rows = load_existing_csv_rows(csv_path)
        done_keys = {(r["suite"], r["instance"]) for r in existing_rows}

    pending = [t for t in tasks if (t["suite"], t["instance"]) not in done_keys]
    print(
        f"[{datetime.now().strftime('%H:%M:%S')}] Suite='{suite}' Solver='{solver}' "
        f"Total={len(tasks)} Pending={len(pending)} Resumed={len(done_keys)} "
        f"Budget={time_limit}s Jobs={jobs}",
        flush=True,
    )

    if not pending:
        print(f"  -> All instances already completed in {csv_path}", flush=True)
        return csv_path

    write_mode = "a" if (resume and existing_rows) else "w"
    if write_mode == "a":
        # Ensure file uses the updated header schema if we're appending to an older CSV
        with open(csv_path, "w", newline="", encoding="utf-8") as f_rewrite:
            w = csv.DictWriter(f_rewrite, fieldnames=CSV_FIELDNAMES)
            w.writeheader()
            w.writerows(existing_rows)

    all_rows = list(existing_rows) if resume else []
    completed_count = len(done_keys)

    with open(csv_path, "a" if existing_rows and resume else "w", newline="", encoding="utf-8") as f:
        writer = csv.DictWriter(f, fieldnames=CSV_FIELDNAMES)
        if not (existing_rows and resume):
            writer.writeheader()

        if jobs <= 1:
            for task in pending:
                row = run_single_task(solver, task, time_limit, seed, out_dir)
                all_rows.append(row)
                writer.writerow(row)
                f.flush()
                completed_count += 1
                print(
                    f"  [{completed_count:3d}/{len(tasks):3d}] {row['instance']:<22} N={row['n']:<6} "
                    f"Status={row['status']:<10} Cost={row['travel_cost']:<9} Ref={row['ref_cost']:<9} "
                    f"Gap={row['gap_pct']:+7.3f}% TTB={row['ttb_sec']:6.2f}s RAM={row['peak_ram_mb']:6.1f}MB",
                    flush=True,
                )
        else:
            with ThreadPoolExecutor(max_workers=jobs) as ex:
                fut_map = {
                    ex.submit(run_single_task, solver, t, time_limit, seed, out_dir): t
                    for t in pending
                }
                for fut in as_completed(fut_map):
                    row = fut.result()
                    all_rows.append(row)
                    writer.writerow(row)
                    f.flush()
                    completed_count += 1
                    print(
                        f"  [{completed_count:3d}/{len(tasks):3d}] {row['instance']:<22} N={row['n']:<6} "
                        f"Status={row['status']:<10} Cost={row['travel_cost']:<9} Ref={row['ref_cost']:<9} "
                        f"Gap={row['gap_pct']:+7.3f}% TTB={row['ttb_sec']:6.2f}s RAM={row['peak_ram_mb']:6.1f}MB",
                        flush=True,
                    )

    feas_rows = [r for r in all_rows if int(r["feasible"]) == 1]
    hits = sum(1 for r in feas_rows if int(r["travel_cost"]) <= int(r["ref_cost"]) and int(r["ref_cost"]) > 0)
    avg_gap = sum(float(r["gap_pct"]) for r in feas_rows) / max(1, len(feas_rows))
    avg_ram = sum(float(r["peak_ram_mb"]) for r in all_rows) / max(1, len(all_rows))
    print(
        f"[{datetime.now().strftime('%H:%M:%S')}] DONE {suite}/{solver}: "
        f"Feas={len(feas_rows)}/{len(all_rows)} | <=Ref={hits}/{len(all_rows)} | "
        f"AvgGap={avg_gap:+.4f}% | AvgRAM={avg_ram:.1f}MB -> {csv_path}",
        flush=True,
    )
    return csv_path


# ---------------------------------------------------------------------------
# Comparison Report Generator
# ---------------------------------------------------------------------------

def _safe_int(val, default=0):
    try:
        return int(float(val))
    except (TypeError, ValueError):
        return default


def _safe_float(val, default=0.0):
    try:
        return float(val)
    except (TypeError, ValueError):
        return default


def _canonical_suite(suite_name, instance_name=""):
    s = (suite_name or "").strip()
    if s in ("AFG", "SilvaUrrutia", "Dumas", "GendreauDumasExtended", "OhlmannThomas"):
        return s
    if s in ("generated_n1000", "generated_all", "Generated"):
        return "Generated_N1000" if instance_name.startswith("n1000_") else "Generated_Other"
    if s in ("XL-TSPTW", "XL-TSPTW-Rep"):
        return "XL-TSPTW"
    return s or "Unknown"


def load_reference_map():
    refs = {}
    lit_ref = os.path.join(REPO_ROOT, "data", "lit_inp", "lit_bks_reference.csv")
    if os.path.exists(lit_ref):
        with open(lit_ref, "r", encoding="utf-8") as f:
            for r in csv.DictReader(f):
                refs[(r["suite"], r["instance"])] = (
                    int(r["n_orig"]),
                    int(r["bks_closed_cost"]),
                )
    gen_ref = os.path.join(REPO_ROOT, "data", "input", "reference_costs.csv")
    if os.path.exists(gen_ref):
        with open(gen_ref, "r", encoding="utf-8") as f:
            for r in csv.DictReader(f):
                inst = r["filename"][:-4] if r["filename"].endswith(".inp") else r["filename"]
                suite = "Generated_N1000" if int(r["n"]) == 1000 else "Generated_Other"
                refs[(suite, inst)] = (int(r["n"]), int(r["planted_travel_cost"]))
    xl_ref = os.path.join(REPO_ROOT, "data", "xl_inp", "xl_reference_costs.csv")
    if os.path.exists(xl_ref):
        with open(xl_ref, "r", encoding="utf-8") as f:
            for r in csv.DictReader(f):
                inst = r["filename"][:-4] if r["filename"].endswith(".inp") else r["filename"]
                refs[("XL-TSPTW", inst)] = (int(r["n"]), int(r["planted_travel_cost"]))
    return refs


def ingest_baseline_csv(path, solver_label, data, refs, default_suite=None):
    if not os.path.exists(path):
        return
    with open(path, "r", encoding="utf-8") as f:
        for r in csv.DictReader(f):
            inst = r.get("instance", "").strip()
            if not inst:
                continue
            raw_suite = r.get("suite", default_suite or "")
            suite = _canonical_suite(raw_suite, inst)
            n_val = _safe_int(r.get("n") or r.get("n_customers"), 0)
            ref_cost = _safe_int(r.get("ref_cost") or r.get("bks_cost"), 0)
            if (suite, inst) in refs:
                if n_val == 0:
                    n_val = refs[(suite, inst)][0]
                if ref_cost == 0:
                    ref_cost = refs[(suite, inst)][1]

            feas = _safe_int(r.get("feasible"), 0)
            cost = _safe_int(r.get("travel_cost"), 0)
            ttb = _safe_float(r.get("ttb_sec"), 0.0)
            ram = _safe_float(r.get("peak_ram_mb"), 0.0)
            gap = ((cost - ref_cost) / ref_cost * 100.0) if (feas and ref_cost > 0) else 0.0

            entry = data[(suite, inst)]
            entry["suite"] = suite
            entry["instance"] = inst
            entry["n"] = n_val or entry.get("n", 0)
            entry["ref_cost"] = ref_cost or entry.get("ref_cost", 0)
            entry.setdefault("solvers", {})[solver_label] = {
                "feasible": feas,
                "cost": cost,
                "gap_pct": gap,
                "ttb_sec": ttb,
                "ram_mb": ram,
            }


def generate_comparison_report(out_dir):
    refs = load_reference_map()
    data = defaultdict(dict)

    # 1. Load historical v1 / baseline 60s results from results/
    baseline_sources = [
        (os.path.join(REPO_ROOT, "results", "literature_extra_60s", "alns_7ops.csv"), "alns_v1_60s", None),
        (os.path.join(REPO_ROOT, "results", "literature_extra_60s", "gvns_baseline.csv"), "gvns_60s", None),
        (os.path.join(REPO_ROOT, "results", "literature_closed_60s", "alns_7ops.csv"), "alns_v1_60s", None),
        (os.path.join(REPO_ROOT, "results", "literature_closed_60s", "gvns_baseline.csv"), "gvns_60s", None),
        (os.path.join(REPO_ROOT, "results", "generated_60s", "alns_7ops.csv"), "alns_v1_60s", "Generated"),
        (os.path.join(REPO_ROOT, "results", "generated_60s", "gvns_baseline.csv"), "gvns_60s", "Generated"),
        (os.path.join(REPO_ROOT, "results", "generated_60s", "cpsat.csv"), "cpsat_60s", "Generated"),
    ]
    for path, label, def_suite in baseline_sources:
        ingest_baseline_csv(path, label, data, refs, default_suite=def_suite)

    # 2. Load all new CSVs from out_dir (e.g. results/xl_v2/*.csv)
    pattern = os.path.join(out_dir, "*.csv")
    csv_files = sorted(glob.glob(pattern))
    fname_re = re.compile(r"^[a-z0-9_]+?_(alns_v2|heuristic_v2|gvns|ortools_gls)_(\d+s)\.csv$")
    for path in csv_files:
        base = os.path.basename(path)
        if base == "comparison_merged.csv":
            continue
        m = fname_re.match(base)
        if not m:
            continue
        solver_name, budget_tag = m.group(1), m.group(2)
        label = f"{solver_name}_{budget_tag}"
        ingest_baseline_csv(path, label, data, refs)

    if not data:
        print("No result CSVs found to generate report.", flush=True)
        return None, None

    # Organize by suite
    by_suite = defaultdict(list)
    all_solver_labels = set()
    for (_, _), entry in sorted(data.items(), key=lambda kv: (kv[0][0], kv[1].get("n", 0), kv[0][1])):
        by_suite[entry["suite"]].append(entry)
        all_solver_labels.update(entry.get("solvers", {}).keys())

    # Sort solver labels in readable priority order
    def _solver_sort_key(lbl):
        order = ["alns_v2", "alns_v1", "gvns", "ortools_gls", "cpsat", "heuristic_v2"]
        for i, prefix in enumerate(order):
            if lbl.startswith(prefix):
                return (i, lbl)
        return (len(order), lbl)

    sorted_solvers = sorted(all_solver_labels, key=_solver_sort_key)

    # Write merged CSV
    merged_csv = os.path.join(out_dir, "comparison_merged.csv")
    merged_fields = ["suite", "instance", "n", "ref_cost"]
    for sl in sorted_solvers:
        merged_fields.extend([f"{sl}_feas", f"{sl}_cost", f"{sl}_gap_pct", f"{sl}_ttb", f"{sl}_ram_mb"])

    with open(merged_csv, "w", newline="", encoding="utf-8") as f:
        w = csv.DictWriter(f, fieldnames=merged_fields)
        w.writeheader()
        for suite in sorted(by_suite.keys()):
            for entry in by_suite[suite]:
                row = {
                    "suite": entry["suite"],
                    "instance": entry["instance"],
                    "n": entry["n"],
                    "ref_cost": entry["ref_cost"],
                }
                for sl in sorted_solvers:
                    sdata = entry["solvers"].get(sl)
                    if sdata:
                        row[f"{sl}_feas"] = sdata["feasible"]
                        row[f"{sl}_cost"] = sdata["cost"]
                        row[f"{sl}_gap_pct"] = f"{sdata['gap_pct']:.4f}"
                        row[f"{sl}_ttb"] = f"{sdata['ttb_sec']:.4f}"
                        row[f"{sl}_ram_mb"] = f"{sdata['ram_mb']:.2f}" if sdata["ram_mb"] > 0 else ""
                w.writerow(row)

    # Write Markdown summary
    summary_md = os.path.join(out_dir, "comparison_summary.md")
    lines = [
        "# TSPTW Benchmark Comparison Summary",
        "",
        f"Generated at: `{datetime.now().strftime('%Y-%m-%d %H:%M:%S')}` | Output dir: `{os.path.relpath(out_dir, REPO_ROOT)}`",
        "",
    ]

    suite_order = [
        "AFG",
        "SilvaUrrutia",
        "Dumas",
        "GendreauDumasExtended",
        "OhlmannThomas",
        "Generated_N1000",
        "Generated_Other",
        "XL-TSPTW",
    ]
    ordered_suites = [s for s in suite_order if s in by_suite] + [
        s for s in sorted(by_suite.keys()) if s not in suite_order
    ]

    for suite in ordered_suites:
        entries = by_suite[suite]
        present_solvers = [
            sl for sl in sorted_solvers if any(sl in e["solvers"] for e in entries)
        ]
        lines.append(f"## {suite} ({len(entries)} instances)")
        lines.append("")
        lines.append("| Solver | Evaluated | Feasible | <= Ref/BKS | Avg Gap (%) | Avg TTB (s) | Avg Peak RAM (MB) |")
        lines.append("| --- | ---: | ---: | ---: | ---: | ---: | ---: |")
        for sl in present_solvers:
            sub = [e for e in entries if sl in e["solvers"]]
            feas_list = [e for e in sub if e["solvers"][sl]["feasible"] == 1]
            hits = sum(
                1
                for e in feas_list
                if e["ref_cost"] > 0 and e["solvers"][sl]["cost"] <= e["ref_cost"]
            )
            avg_gap = (
                sum(e["solvers"][sl]["gap_pct"] for e in feas_list) / len(feas_list)
                if feas_list
                else 0.0
            )
            avg_ttb = (
                sum(e["solvers"][sl]["ttb_sec"] for e in feas_list) / len(feas_list)
                if feas_list
                else 0.0
            )
            rams = [e["solvers"][sl]["ram_mb"] for e in sub if e["solvers"][sl]["ram_mb"] > 0]
            ram_str = f"{sum(rams)/len(rams):.2f}" if rams else "–"
            lines.append(
                f"| `{sl}` | {len(sub)} | {len(feas_list)}/{len(sub)} | {hits}/{len(sub)} | "
                f"{avg_gap:+.4f}% | {avg_ttb:.2f}s | {ram_str} |"
            )
        lines.append("")

        # Head-to-head: any alns_v2_* vs alns_v1_60s on this suite
        v2_labels = [sl for sl in present_solvers if sl.startswith("alns_v2_")]
        if v2_labels and "alns_v1_60s" in present_solvers:
            v2_lbl = v2_labels[0]
            wins, ties, losses = 0, 0, 0
            diffs = []
            for e in entries:
                if v2_lbl not in e["solvers"] or "alns_v1_60s" not in e["solvers"]:
                    continue
                s2 = e["solvers"][v2_lbl]
                s1 = e["solvers"]["alns_v1_60s"]
                if s2["feasible"] and s1["feasible"]:
                    if s2["cost"] < s1["cost"]:
                        wins += 1
                        diffs.append((e["instance"], s1["cost"], s2["cost"], e["ref_cost"], "WIN"))
                    elif s2["cost"] > s1["cost"]:
                        losses += 1
                        diffs.append((e["instance"], s1["cost"], s2["cost"], e["ref_cost"], "LOSS"))
                    else:
                        ties += 1
                elif s2["feasible"] and not s1["feasible"]:
                    wins += 1
                    diffs.append((e["instance"], "INFEAS", s2["cost"], e["ref_cost"], "WIN"))
                elif not s2["feasible"] and s1["feasible"]:
                    losses += 1
                    diffs.append((e["instance"], s1["cost"], "INFEAS", e["ref_cost"], "LOSS"))
                else:
                    ties += 1

            lines.append(
                f"**Head-to-Head (`{v2_lbl}` vs `alns_v1_60s`)**: "
                f"Win={wins}, Tie={ties}, Loss={losses}"
            )
            lines.append("")
            if diffs:
                lines.append("| Instance | `alns_v1_60s` | `" + v2_lbl + "` | Ref/BKS | Outcome |")
                lines.append("| --- | ---: | ---: | ---: | --- |")
                for inst, c1, c2, ref_c, outcome in diffs[:30]:
                    lines.append(f"| `{inst}` | {c1} | {c2} | {ref_c} | **{outcome}** |")
                if len(diffs) > 30:
                    lines.append(f"| ... ({len(diffs) - 30} more) | | | | |")
                lines.append("")

        # Per-instance table for XL-TSPTW
        if suite == "XL-TSPTW":
            lines.append("### XL-TSPTW Per-Instance Breakdown")
            lines.append("")
            hdr = ["Instance", "N", "Ref"] + [f"`{sl}`" for sl in present_solvers]
            lines.append("| " + " | ".join(hdr) + " |")
            lines.append("| " + " | ".join(["---", "---:", "---:"] + ["---:"] * len(present_solvers)) + " |")
            for e in entries:
                cols = [f"`{e['instance']}`", str(e["n"]), f"{e['ref_cost']:,}"]
                for sl in present_solvers:
                    sd = e["solvers"].get(sl)
                    if not sd:
                        cols.append("–")
                    elif sd["feasible"]:
                        cols.append(f"{sd['cost']:,} ({sd['gap_pct']:+.2f}%)")
                    else:
                        cols.append("INFEAS")
                lines.append("| " + " | ".join(cols) + " |")
            lines.append("")

    with open(summary_md, "w", encoding="utf-8") as f:
        f.write("\n".join(lines) + "\n")

    print(f"Comparison report written to:\n  - {summary_md}\n  - {merged_csv}", flush=True)
    return summary_md, merged_csv


def main():
    parser = argparse.ArgumentParser(
        description="Unified TSPTW Benchmark Runner & Comparison Report Generator"
    )
    parser.add_argument(
        "--preset",
        choices=sorted(PRESETS.keys()),
        help="Run a predefined benchmark bundle: quick, regression, xl_compare, full",
    )
    parser.add_argument(
        "--suites",
        nargs="+",
        choices=[
            "afg",
            "silva",
            "silva400",
            "dumas",
            "gendreau",
            "ohlmann",
            "lit290",
            "lit_all",
            "gen1000",
            "gen_all",
            "xl_rep",
            "xl_all",
        ],
        help="One or more dataset suites to benchmark",
    )
    parser.add_argument(
        "--solvers",
        nargs="+",
        choices=["alns_v2", "heuristic_v2", "gvns", "ortools_gls"],
        help="One or more solvers to run",
    )
    parser.add_argument(
        "-t",
        "--time",
        type=float,
        default=None,
        help="Time limit in seconds per instance (default: preset time or 60.0)",
    )
    parser.add_argument("--seed", type=int, default=42, help="Random seed (default: 42)")
    parser.add_argument(
        "--out-dir",
        default=os.path.join("results", "xl_v2"),
        help="Output directory for CSVs, routes, logs, and comparison reports",
    )
    parser.add_argument(
        "-j",
        "--jobs",
        type=int,
        default=12,
        help="Parallel workers (default: 12)",
    )
    parser.add_argument(
        "--resume",
        action="store_true",
        help="Skip instances already present in the target CSV",
    )
    parser.add_argument(
        "--limit-n-max",
        type=int,
        default=100000,
        help="Only run instances with N <= limit-n-max",
    )
    parser.add_argument(
        "--gvns-max-n",
        type=int,
        default=100000,
        help="Optional N cap specifically for GVNS (which allocates O(N^2) matrix)",
    )
    parser.add_argument(
        "--max-instances",
        type=int,
        default=0,
        help="Cap number of instances per suite (0 = no limit; useful for smoke tests)",
    )
    parser.add_argument(
        "--dry-run",
        action="store_true",
        help="Print execution plan and estimated max wall time without running solvers",
    )
    parser.add_argument(
        "--report-only",
        action="store_true",
        help="Skip running solvers and only regenerate comparison_summary.md & comparison_merged.csv",
    )
    args = parser.parse_args()

    out_dir = (
        args.out_dir
        if os.path.isabs(args.out_dir)
        else os.path.join(REPO_ROOT, args.out_dir)
    )
    os.makedirs(out_dir, exist_ok=True)

    if args.report_only:
        generate_comparison_report(out_dir)
        return

    if args.preset:
        preset_cfg = PRESETS[args.preset]
        raw_suites = args.suites or preset_cfg["suites"]
        solvers = args.solvers or preset_cfg["solvers"]
        time_limit = args.time if args.time is not None else preset_cfg["time"]
    else:
        if not args.suites:
            parser.error("Specify --preset, --suites, or --report-only.")
        raw_suites = args.suites
        solvers = args.solvers or ["alns_v2"]
        time_limit = args.time if args.time is not None else 60.0

    suites = expand_suites(raw_suites)

    if args.dry_run:
        total_runs = 0
        print("=== DRY RUN PLAN ===")
        print(f"Solvers   : {', '.join(solvers)}")
        print(f"Budget    : {time_limit}s/instance | Jobs: {args.jobs} | Resume: {args.resume}")
        print(f"Out dir   : {out_dir}")
        for s in suites:
            tasks = [t for t in load_tasks(s) if t["n"] <= args.limit_n_max]
            if args.max_instances > 0:
                tasks = tasks[: args.max_instances]
            for sl in solvers:
                eff = [t for t in tasks if (sl != "gvns" or t["n"] <= args.gvns_max_n)]
                total_runs += len(eff)
                print(f"  - suite={s:<10} solver={sl:<12} instances={len(eff):3d}")
        est_sec = (total_runs * time_limit) / max(1, args.jobs)
        print(f"Total solver runs : {total_runs}")
        print(f"Estimated max time: {est_sec/60.0:.1f} min ({est_sec/3600.0:.2f} hr)")
        return

    for suite in suites:
        for solver in solvers:
            run_suite_solver(
                suite=suite,
                solver=solver,
                time_limit=time_limit,
                seed=args.seed,
                out_dir=out_dir,
                jobs=args.jobs,
                resume=args.resume,
                limit_n_max=args.limit_n_max,
                gvns_max_n=args.gvns_max_n,
                max_instances=args.max_instances,
            )

    generate_comparison_report(out_dir)


if __name__ == "__main__":
    main()
