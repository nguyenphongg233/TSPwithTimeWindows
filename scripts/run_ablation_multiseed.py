#!/usr/bin/env python3
"""
Multi-Seed 10-Configuration Ablation Study for ALNS-4VND-EP on N = 1000 (15 instances).

Evaluates:
  - 00_full_alns_ep          : Full ALNS-4VND-EP
  - 01_no_random_removal     : --no-random
  - 02_no_segment_removal    : --no-segment
  - 03_no_related_removal    : --no-related
  - 04_no_elite_edge_removal : --no-elite-edge
  - 05_no_greedy_insertion   : --no-greedy
  - 06_no_two_regret_insertion : --no-regret2
  - 07_no_three_regret_insertion : --no-regret3
  - 08_no_twpx               : --no-twpx
  - 09_no_elite_pool         : --no-elite (disables ElitePool, EliteEdgeRemoval, TW-PX, Elite Restart)

Reports mean +/- sample standard deviation across seeds, writes CSV / Markdown / LaTeX
summary tables, and generates report/figures/fig4_ablation.png (without baked Figure title).
"""

import argparse
import concurrent.futures
import csv
import math
import os
import re
import subprocess
import sys
import time
from collections import defaultdict
from datetime import datetime

os.environ.setdefault("MPLCONFIGDIR", "/tmp/matplotlib_tsptw")

import matplotlib

matplotlib.use("Agg")
import matplotlib.pyplot as plt
import numpy as np

INSTANCES_N1000 = [
    (f"n1000_{grp}_{idx:02d}", grp)
    for grp in ("tight", "med", "wide")
    for idx in range(1, 6)
]

VARIANTS = [
    ("00_full_alns_ep",              "Full ALNS-4VND-EP",         "Baseline",  []),
    ("01_no_random_removal",         "w/o Random Removal",        "Destroy",   ["--no-random"]),
    ("02_no_segment_removal",        "w/o Segment Removal",       "Destroy",   ["--no-segment"]),
    ("03_no_related_removal",        "w/o Related (Shaw)",        "Destroy",   ["--no-related"]),
    ("04_no_elite_edge_removal",     "w/o Elite Edge Removal",    "Destroy",   ["--no-elite-edge"]),
    ("05_no_greedy_insertion",       "w/o Greedy Insertion",      "Repair",    ["--no-greedy"]),
    ("06_no_two_regret_insertion",   "w/o 2-Regret Insertion",    "Repair",    ["--no-regret2"]),
    ("07_no_three_regret_insertion", "w/o 3-Regret Insertion",    "Repair",    ["--no-regret3"]),
    ("08_no_twpx",                   "w/o TW-PX Crossover",       "ElitePool", ["--no-twpx"]),
    ("09_no_elite_pool",             "w/o ElitePool (All EP)",    "ElitePool", ["--no-elite"]),
]


def verify_route_file(inp_path, out_path):
    if not os.path.exists(out_path):
        return False, 0, 0
    try:
        with open(out_path, "r", encoding="utf-8") as f:
            toks = list(map(int, f.read().split()))
    except ValueError:
        return False, 0, 0
    if not toks:
        return False, 0, 0
    m = toks[0]
    route = toks[1 : 1 + m]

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
    complete = False
    if not os.path.exists(log_path):
        return ttb, iters, complete
    with open(log_path, "r", encoding="utf-8", errors="ignore") as f:
        txt = f.read()
    m_it = re.search(r"Total Iterations\s*=\s*(\d+)", txt)
    if m_it:
        iters = int(m_it.group(1))
        complete = True
    m_ttb = re.search(r"Time To Best \(TTB\)\s*=\s*([0-9.]+)s", txt)
    if m_ttb:
        ttb = float(m_ttb.group(1))
    return ttb, iters, complete


def _run_job(job):
    binary, fid, label, category, flags, seed, inst_name, grp, time_limit, out_root, resume = job
    inp_path = os.path.join("data", "input", f"{inst_name}.inp")
    seed_dir = os.path.join(out_root, f"seed_{seed}", fid)
    routes_dir = os.path.join(seed_dir, "routes")
    logs_dir = os.path.join(seed_dir, "logs")
    os.makedirs(routes_dir, exist_ok=True)
    os.makedirs(logs_dir, exist_ok=True)

    out_path = os.path.join(routes_dir, f"{inst_name}.out")
    log_path = os.path.join(logs_dir, f"{inst_name}.log")

    if resume and os.path.exists(log_path):
        ttb, iters, complete = parse_log_metrics(log_path, time_limit)
        if complete:
            feas, cost, comp = verify_route_file(inp_path, out_path)
            return {
                "variant": fid,
                "label": label,
                "category": category,
                "seed": seed,
                "instance": inst_name,
                "group": grp,
                "feasible": int(feas),
                "travel_cost": cost if feas else 0,
                "completion_time": comp if feas else 0,
                "ttb_sec": ttb,
                "total_iters": iters,
                "runtime_sec": time_limit,
            }

    if os.path.exists(out_path):
        os.remove(out_path)

    cmd = [
        binary,
        inp_path,
        out_path,
        "alns",
        "-t",
        str(time_limit),
        "--seed",
        str(seed),
        "--log",
        log_path,
        *flags,
    ]
    t0 = time.perf_counter()
    subprocess.run(cmd, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, check=False)
    elapsed = time.perf_counter() - t0

    feas, cost, comp = verify_route_file(inp_path, out_path)
    if not feas and os.path.exists(out_path):
        os.remove(out_path)
    ttb, iters, _ = parse_log_metrics(log_path, elapsed)
    return {
        "variant": fid,
        "label": label,
        "category": category,
        "seed": seed,
        "instance": inst_name,
        "group": grp,
        "feasible": int(feas),
        "travel_cost": cost if feas else 0,
        "completion_time": comp if feas else 0,
        "ttb_sec": ttb,
        "total_iters": iters,
        "runtime_sec": elapsed,
    }


def mean_std(vals):
    if not vals:
        return 0.0, 0.0
    m = sum(vals) / len(vals)
    if len(vals) <= 1:
        return m, 0.0
    var = sum((v - m) ** 2 for v in vals) / (len(vals) - 1)
    return m, math.sqrt(var)


def aggregate_and_plot(raw_rows, out_dir, plot_out, write_raw=True):
    raw_csv = os.path.join(out_dir, "ablation_raw.csv")
    raw_fields = [
        "variant", "label", "category", "seed", "instance", "group",
        "feasible", "travel_cost", "completion_time", "ttb_sec", "total_iters", "runtime_sec",
    ]
    order_var = {fid: i for i, (fid, _, _, _) in enumerate(VARIANTS)}
    order_inst = {name: i for i, (name, _) in enumerate(INSTANCES_N1000)}
    raw_rows_sorted = sorted(
        raw_rows,
        key=lambda r: (order_var.get(r["variant"], 99), int(r["seed"]), order_inst.get(r["instance"], 99)),
    )
    if write_raw:
        with open(raw_csv, "w", encoding="utf-8", newline="") as f:
            w = csv.DictWriter(f, fieldnames=raw_fields)
            w.writeheader()
            for r in raw_rows_sorted:
                w.writerow({k: (f"{float(r[k]):.4f}" if k in ("ttb_sec", "runtime_sec") else r[k]) for k in raw_fields})

    seeds = sorted({int(r["seed"]) for r in raw_rows_sorted})
    by_vsi = {(r["variant"], int(r["seed"]), r["instance"]): r for r in raw_rows_sorted}

    per_seed_rows = []
    for fid, label, category, _ in VARIANTS:
        for sd in seeds:
            sub = [by_vsi[(fid, sd, inst)] for inst, _ in INSTANCES_N1000 if (fid, sd, inst) in by_vsi]
            feas = [r for r in sub if int(r["feasible"]) == 1]
            by_grp = {g: [int(r["travel_cost"]) for r in feas if r["group"] == g] for g in ("tight", "med", "wide")}
            deltas = []
            worse, tie, better = 0, 0, 0
            for r in feas:
                base = by_vsi.get(("00_full_alns_ep", sd, r["instance"]))
                if base and int(base["feasible"]) == 1 and int(base["travel_cost"]) > 0:
                    c_v = int(r["travel_cost"])
                    c_b = int(base["travel_cost"])
                    deltas.append((c_v - c_b) * 100.0 / c_b)
                    if c_v > c_b:
                        worse += 1
                    elif c_v < c_b:
                        better += 1
                    else:
                        tie += 1
            per_seed_rows.append({
                "variant": fid,
                "label": label,
                "category": category,
                "seed": sd,
                "feas_count": len(feas),
                "total_count": len(sub),
                "avg_cost": sum(int(r["travel_cost"]) for r in feas) / len(feas) if feas else 0.0,
                "tight_avg": sum(by_grp["tight"]) / len(by_grp["tight"]) if by_grp["tight"] else 0.0,
                "med_avg": sum(by_grp["med"]) / len(by_grp["med"]) if by_grp["med"] else 0.0,
                "wide_avg": sum(by_grp["wide"]) / len(by_grp["wide"]) if by_grp["wide"] else 0.0,
                "delta_pct_vs_full": sum(deltas) / len(deltas) if deltas else 0.0,
                "avg_ttb_sec": sum(float(r["ttb_sec"]) for r in feas) / len(feas) if feas else 0.0,
                "worse": worse,
                "tie": tie,
                "better": better,
            })

    per_seed_csv = os.path.join(out_dir, "ablation_per_seed.csv")
    ps_fields = [
        "variant", "label", "category", "seed", "feas_count", "total_count",
        "avg_cost", "tight_avg", "med_avg", "wide_avg", "delta_pct_vs_full",
        "avg_ttb_sec", "worse", "tie", "better",
    ]
    with open(per_seed_csv, "w", encoding="utf-8", newline="") as f:
        w = csv.DictWriter(f, fieldnames=ps_fields)
        w.writeheader()
        for r in per_seed_rows:
            out_r = dict(r)
            for k in ("avg_cost", "tight_avg", "med_avg", "wide_avg", "delta_pct_vs_full", "avg_ttb_sec"):
                out_r[k] = f"{r[k]:.4f}"
            w.writerow(out_r)

    import random
    rng_boot = random.Random(12345)
    summary_rows = []
    for fid, label, category, flags in VARIANTS:
        ps = [r for r in per_seed_rows if r["variant"] == fid]
        feas_sum = sum(r["feas_count"] for r in ps)
        total_sum = sum(r["total_count"] for r in ps)
        cost_m, cost_s = mean_std([r["avg_cost"] for r in ps])
        inst_deltas = []
        for inst, _ in INSTANCES_N1000:
            pair_vals = []
            for sd in seeds:
                rv = by_vsi.get((fid, sd, inst))
                bv = by_vsi.get(("00_full_alns_ep", sd, inst))
                if rv and bv and int(rv["feasible"]) == 1 and int(bv["feasible"]) == 1 and int(bv["travel_cost"]) > 0:
                    pair_vals.append((int(rv["travel_cost"]) - int(bv["travel_cost"])) * 100.0 / int(bv["travel_cost"]))
            if pair_vals:
                inst_deltas.append(sum(pair_vals) / len(pair_vals))
        delta_m = sum(inst_deltas) / len(inst_deltas) if (fid != "00_full_alns_ep" and inst_deltas) else 0.0
        if fid == "00_full_alns_ep" or not inst_deltas:
            ci_lo_err, ci_hi_err = 0.0, 0.0
            delta_s = 0.0
        else:
            boots = sorted(sum(rng_boot.choices(inst_deltas, k=len(inst_deltas))) / len(inst_deltas) for _ in range(10000))
            ci_lo, ci_hi = boots[250], boots[9750]
            ci_lo_err = max(0.0, delta_m - ci_lo)
            ci_hi_err = max(0.0, ci_hi - delta_m)
            _, delta_s = mean_std(inst_deltas)
        wide_m, wide_s = mean_std([r["wide_avg"] for r in ps])
        ttb_m, ttb_s = mean_std([r["avg_ttb_sec"] for r in ps])
        worse_sum = sum(r["worse"] for r in ps)
        tie_sum = sum(r["tie"] for r in ps)
        better_sum = sum(r["better"] for r in ps)
        summary_rows.append({
            "variant": fid,
            "label": label,
            "category": category,
            "flags": " ".join(flags) if flags else "(none)",
            "seeds": len(seeds),
            "feas": f"{feas_sum}/{total_sum}",
            "avg_cost_mean": cost_m,
            "avg_cost_std": cost_s,
            "delta_pct_mean": delta_m,
            "delta_pct_std": delta_s,
            "ci_lo_err": ci_lo_err,
            "ci_hi_err": ci_hi_err,
            "wide_avg_mean": wide_m,
            "wide_avg_std": wide_s,
            "avg_ttb_mean": ttb_m,
            "avg_ttb_std": ttb_s,
            "worse": worse_sum,
            "tie": tie_sum,
            "better": better_sum,
        })

    sum_csv = os.path.join(out_dir, "ablation_summary.csv")
    sum_fields = [
        "variant", "label", "category", "flags", "seeds", "feas",
        "avg_cost_mean", "avg_cost_std", "delta_pct_mean", "delta_pct_std",
        "wide_avg_mean", "wide_avg_std", "avg_ttb_mean", "avg_ttb_std",
        "worse", "tie", "better",
    ]
    with open(sum_csv, "w", encoding="utf-8", newline="") as f:
        w = csv.DictWriter(f, fieldnames=sum_fields, extrasaction="ignore")
        w.writeheader()
        for r in summary_rows:
            out_r = dict(r)
            for k in (
                "avg_cost_mean", "avg_cost_std", "delta_pct_mean", "delta_pct_std",
                "wide_avg_mean", "wide_avg_std", "avg_ttb_mean", "avg_ttb_std",
            ):
                out_r[k] = f"{r[k]:.4f}"
            w.writerow(out_r)

    sum_md = os.path.join(out_dir, "ablation_summary.md")
    md_lines = [
        f"# Multi-Seed 10-Config Ablation Summary on N=1000 ({len(seeds)} seeds: {', '.join(map(str, seeds))})",
        "",
        "| Config | Group | Feas | Avg Cost (Mean +- Std) | Delta vs Full (%) | Wide Avg (Mean +- Std) | Avg TTB (s) | W/T/B vs Full |",
        "| :--- | :--- | :---: | :---: | :---: | :---: | :---: | :---: |",
    ]
    for r in summary_rows:
        md_lines.append(
            f"| `{r['label']}` | {r['category']} | {r['feas']} | "
            f"{r['avg_cost_mean']:,.1f} +- {r['avg_cost_std']:.1f} | "
            f"{r['delta_pct_mean']:+.4f}% +- {r['delta_pct_std']:.4f}% | "
            f"{r['wide_avg_mean']:,.1f} +- {r['wide_avg_std']:.1f} | "
            f"{r['avg_ttb_mean']:.2f} +- {r['avg_ttb_std']:.2f} | "
            f"{r['worse']}/{r['tie']}/{r['better']} |"
        )
    with open(sum_md, "w", encoding="utf-8") as f:
        f.write("\n".join(md_lines) + "\n")

    tex_path = os.path.join(out_dir, "ablation_latex_rows.tex")
    with open(tex_path, "w", encoding="utf-8") as f:
        for idx, r in enumerate(summary_rows):
            if idx == 0:
                f.write("\\rowcolor{accentbg}\n")
            f.write(
                f"\\texttt{{{r['label']}}} & {r['category']} & {r['feas']} & "
                f"{r['avg_cost_mean']:,.1f} $\\pm$ {r['avg_cost_std']:.1f} & "
                f"${r['delta_pct_mean']:+.4f}\\% \\pm {r['delta_pct_std']:.4f}\\%$ & "
                f"{r['avg_ttb_mean']:.2f} $\\pm$ {r['avg_ttb_std']:.2f} & "
                f"{r['worse']} / {r['tie']} / {r['better']} \\\\\n"
            )

    if plot_out:
        plot_multiseed_ablation(summary_rows, plot_out, len(seeds))

    return raw_csv, per_seed_csv, sum_csv, sum_md, tex_path


def plot_multiseed_ablation(summary_rows, plot_out, num_seeds):
    plt.rcParams.update({
        "font.family": "sans-serif",
        "font.sans-serif": ["DejaVu Sans", "Arial", "Helvetica"],
        "font.size": 9.5,
        "axes.titlesize": 10.5,
        "axes.titleweight": "bold",
        "axes.edgecolor": "#cbd5e1",
        "axes.linewidth": 0.9,
        "axes.spines.top": False,
        "axes.spines.right": False,
        "grid.color": "#e2e8f0",
        "grid.linestyle": "--",
        "grid.linewidth": 0.7,
        "figure.dpi": 300,
        "savefig.dpi": 300,
    })

    base = summary_rows[0]
    others = sorted(summary_rows[1:], key=lambda r: r["delta_pct_mean"], reverse=True)
    ordered = [base] + others

    labels = [r["label"] for r in ordered]
    deltas = [r["delta_pct_mean"] for r in ordered]
    ci_lo_errs = [r.get("ci_lo_err", r["delta_pct_std"]) for r in ordered]
    ci_hi_errs = [r.get("ci_hi_err", r["delta_pct_std"]) for r in ordered]
    ttbs = [r["avg_ttb_mean"] for r in ordered]
    ttb_stds = [r["avg_ttb_std"] for r in ordered]

    cat_colors = {
        "Baseline": "#059669",
        "Destroy": "#dc2626",
        "Repair": "#d97706",
        "ElitePool": "#184e8a",
    }
    cols = [cat_colors.get(r["category"], "#475569") for r in ordered]

    fig, (ax1, ax2) = plt.subplots(1, 2, figsize=(15.0, 5.2), sharey=True)
    y = np.arange(len(ordered))

    bars1 = ax1.barh(
        y, deltas, xerr=[ci_lo_errs, ci_hi_errs], capsize=3, height=0.62, color=cols,
        error_kw={"ecolor": "#334155", "elinewidth": 1.1}, alpha=0.92,
    )
    ax1.set_yticks(y)
    ax1.set_yticklabels(labels, fontweight="bold")
    ax1.invert_yaxis()
    ax1.axvline(0.0, color="#334155", lw=1.1)
    ax1.set_xlabel(f"Instance-Level Paired Mean Delta vs Full (%) + 95% Bootstrap CI (n=15, {num_seeds} seeds)")
    ax1.set_title("(a) Mean Cost Degradation on N=1000 (Lower = Better)")
    ax1.grid(True, axis="x", alpha=0.8)
    max_r = max((d + h for d, h in zip(deltas, ci_hi_errs)), default=0.05)
    min_l = min((d - l for d, l in zip(deltas, ci_lo_errs)), default=-0.01)
    span = max(0.04, max_r - min_l)
    ax1.set_xlim(min(-0.02, min_l - 0.12 * span), max(0.04, max_r + 0.42 * span))

    for bar, dm, hi_e in zip(bars1, deltas, ci_hi_errs):
        pos_x = max(dm + hi_e, 0.0) + 0.03 * span
        dm_clean = 0.0 if abs(dm) < 5e-5 else dm
        txt = "Baseline (0.0000%)" if abs(dm) < 1e-9 and abs(hi_e) < 1e-9 else f"{dm_clean:+.4f}%"
        ax1.text(pos_x, bar.get_y() + bar.get_height() / 2, txt, va="center", fontsize=8.3, fontweight="bold")

    bars2 = ax2.barh(
        y, ttbs, xerr=ttb_stds, capsize=3, height=0.62, color=cols,
        error_kw={"ecolor": "#334155", "elinewidth": 1.1}, alpha=0.88,
    )
    ax2.set_xlabel(f"Mean Time-To-Best (s) +/- 1 Std ({num_seeds} seeds)")
    ax2.set_title("(b) Convergence Speed (Avg TTB)")
    ax2.grid(True, axis="x", alpha=0.8)
    max_t = max((t + s for t, s in zip(ttbs, ttb_stds)), default=1.0)
    ax2.set_xlim(0, max(5.0, max_t * 1.32))
    for bar, tm, ts in zip(bars2, ttbs, ttb_stds):
        ax2.text(tm + ts + max_t * 0.02, bar.get_y() + bar.get_height() / 2,
                 f"{tm:.2f}s +/- {ts:.2f}s", va="center", fontsize=8.3, fontweight="bold")

    os.makedirs(os.path.dirname(plot_out) or ".", exist_ok=True)
    fig.tight_layout(pad=1.3)
    fig.savefig(plot_out, bbox_inches="tight")
    plt.close(fig)
    print(f"[Saved 300 DPI] {plot_out}")


def main():
    parser = argparse.ArgumentParser(description="Multi-seed 10-config Ablation Study on N=1000.")
    parser.add_argument("--seeds", nargs="+", type=int, default=[42, 43, 44, 45, 46])
    parser.add_argument("--time", type=float, default=30.0)
    parser.add_argument("--jobs", type=int, default=12)
    parser.add_argument("--binary", default="./build/tsptw")
    parser.add_argument("--out-dir", default="results/ablation_n1000_multiseed")
    parser.add_argument("--plot-out", default="report/figures/fig4_ablation.png")
    parser.add_argument("--resume", action="store_true")
    parser.add_argument("--report-only", action="store_true")
    parser.add_argument("--dry-run", action="store_true")
    args = parser.parse_args()

    total_runs = len(VARIANTS) * len(INSTANCES_N1000) * len(args.seeds)
    est_min = (total_runs * args.time / max(1, args.jobs)) / 60.0

    if args.dry_run:
        print("=== DRY RUN: Multi-Seed 10-Config Ablation ===")
        print(f"Binary    : {args.binary}")
        print(f"Configs   : {len(VARIANTS)} (Full + 7 ops + w/o TW-PX + w/o ElitePool)")
        print(f"Instances : {len(INSTANCES_N1000)} (N=1000 tight/med/wide)")
        print(f"Seeds     : {args.seeds} ({len(args.seeds)} seeds)")
        print(f"Budget    : {args.time:.1f}s/run | Jobs: {args.jobs}")
        print(f"Total runs: {total_runs}")
        print(f"Est. time : ~{est_min:.1f} min")
        print(f"Out dir   : {args.out_dir}")
        return

    os.makedirs(args.out_dir, exist_ok=True)
    raw_csv = os.path.join(args.out_dir, "ablation_raw.csv")

    if args.report_only:
        if not os.path.exists(raw_csv):
            raise FileNotFoundError(f"Missing {raw_csv} for --report-only")
        with open(raw_csv, "r", encoding="utf-8") as f:
            raw_rows = list(csv.DictReader(f))
        outputs = aggregate_and_plot(raw_rows, args.out_dir, args.plot_out, write_raw=False)
        print("Regenerated ablation outputs:", ", ".join(outputs))
        return

    if not os.path.exists(args.binary):
        raise FileNotFoundError(f"Binary not found: {args.binary}. Build ./build/tsptw first.")

    jobs_list = []
    for sd in args.seeds:
        for fid, label, category, flags in VARIANTS:
            for inst_name, grp in INSTANCES_N1000:
                jobs_list.append((
                    args.binary, fid, label, category, flags,
                    sd, inst_name, grp, args.time, args.out_dir, args.resume,
                ))

    print(
        f"[{datetime.now().strftime('%H:%M:%S')}] Starting Multi-Seed Ablation: "
        f"{len(VARIANTS)} configs x {len(INSTANCES_N1000)} insts x {len(args.seeds)} seeds = {total_runs} runs "
        f"({args.time:.1f}s, -j {args.jobs}, est ~{est_min:.1f} min)",
        flush=True,
    )

    t0 = time.perf_counter()
    raw_rows = []
    with concurrent.futures.ThreadPoolExecutor(max_workers=args.jobs) as pool:
        futs = [pool.submit(_run_job, jb) for jb in jobs_list]
        done = 0
        for fut in concurrent.futures.as_completed(futs):
            raw_rows.append(fut.result())
            done += 1
            if done % 30 == 0 or done == len(futs):
                elapsed_min = (time.perf_counter() - t0) / 60.0
                print(
                    f"[{datetime.now().strftime('%H:%M:%S')}] Progress: {done}/{len(futs)} ({elapsed_min:.1f} min elapsed)",
                    flush=True,
                )

    outputs = aggregate_and_plot(raw_rows, args.out_dir, args.plot_out)
    print(f"Finished in {(time.perf_counter() - t0)/60.0:.2f} min. Outputs:")
    for p in outputs:
        print(f"  - {p}")


if __name__ == "__main__":
    main()
