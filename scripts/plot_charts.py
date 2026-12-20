#!/usr/bin/env python3
"""
Publication-Grade Visualization Suite (300 DPI) for the Open-TSPTW Project:
  - fig1_convergence.png      : Anytime TravelCost trajectories (0..60s) on wide N=200, 500, 1000
  - fig2_operator_weights.png : 7-Operator BestFound / CostSaved contribution & Adaptive Weights
  - fig3_scalability.png      : Scalability across N = 10..1000 & SilvaUrrutia (N = 200..400)
  - fig4_ablation.png         : Leave-One-Out Ablation Study on N = 1000
"""

import argparse
import csv
import glob
import os
import re
from collections import defaultdict

os.environ.setdefault("MPLCONFIGDIR", "/tmp/matplotlib_tsptw")

import matplotlib

matplotlib.use("Agg")
import matplotlib.pyplot as plt
import numpy as np


PALETTE = {
    "alns": "#1d4ed8",
    "gvns": "#dc2626",
    "cpsat": "#059669",
    "heu": "#d97706",
    "slate": "#475569",
    "gold": "#0f766e",
    "grid": "#e2e8f0",
}


def setup_style():
    plt.rcParams.update({
        "font.family": "sans-serif",
        "font.sans-serif": ["DejaVu Sans", "Arial", "Helvetica"],
        "font.size": 10,
        "axes.titlesize": 11.5,
        "axes.titleweight": "bold",
        "axes.labelsize": 10,
        "axes.edgecolor": "#cbd5e1",
        "axes.linewidth": 0.9,
        "grid.color": PALETTE["grid"],
        "grid.linestyle": "--",
        "grid.linewidth": 0.7,
        "legend.frameon": True,
        "legend.facecolor": "white",
        "legend.edgecolor": "#cbd5e1",
        "figure.dpi": 300,
        "savefig.dpi": 300,
    })


def parse_alns_trajectory(log_path, budget=60.0):
    pts = []
    if not os.path.exists(log_path):
        return pts
    pattern = re.compile(r"#iter\s*=\s*(\d+)\s*\|\s*obj\s*=\s*(\d+).*?\|\s*time\s*=\s*([\d.]+)s")
    with open(log_path, "r", encoding="utf-8", errors="ignore") as f:
        for ln in f:
            m = pattern.search(ln)
            if m:
                pts.append((float(m.group(3)), int(m.group(2))))
    if pts and pts[-1][0] < budget:
        pts.append((budget, pts[-1][1]))
    return pts


def parse_gvns_trajectory(log_path, budget=60.0):
    pts = []
    if not os.path.exists(log_path):
        return pts
    best = None
    with open(log_path, "r", encoding="utf-8", errors="ignore") as f:
        for ln in f:
            if ln.startswith("#") or not ln.strip():
                continue
            p = ln.strip().split(",")
            if len(p) >= 5 and int(p[1]) == 1:
                c, tm = int(p[2]), float(p[4])
                if best is None or c < best:
                    best = c
                    pts.append((tm, best))
    if pts and pts[-1][0] < budget:
        pts.append((budget, pts[-1][1]))
    return pts


def plot_fig1_convergence(out_dir, alns_logs_dir="results/generated_60s/logs_alns_7ops"):
    cases = [
        ("n200_wide_01", "N = 200 (wide)"),
        ("n500_wide_01", "N = 500 (wide)"),
        ("n1000_wide_01", "N = 1000 (wide)"),
    ]
    fig, axes = plt.subplots(1, 3, figsize=(15.5, 4.6))
    for ax, (inst, title) in zip(axes, cases):
        a_pts = parse_alns_trajectory(os.path.join(alns_logs_dir, f"{inst}.log"))
        g_pts = parse_gvns_trajectory(f"results/generated_60s/logs_gvns/{inst}.log")

        if g_pts:
            gt, gc = zip(*g_pts)
            ax.step(gt, gc, where="post", color=PALETTE["gvns"], lw=2.0, linestyle="--",
                    label=f"GVNS Baseline (Final: {gc[-1]:,})")
            ax.scatter([gt[0]], [gc[0]], color=PALETTE["gvns"], s=32, zorder=4)

        if a_pts:
            at, ac = zip(*a_pts)
            ax.step(at, ac, where="post", color=PALETTE["alns"], lw=2.3,
                    label=f"ALNS-4VND-EP (Final: {ac[-1]:,})")
            ax.scatter([at[0]], [ac[0]], color=PALETTE["alns"], s=32, zorder=5)

        ax.set_title(f"{title} — {inst}")
        ax.set_xlabel("Wall-Clock Time (seconds)")
        ax.set_xlim(-1.0, 61.5)
        ax.grid(True, alpha=0.8)
        ax.legend(loc="upper right", fontsize=8.8)

    axes[0].set_ylabel("Best Feasible Travel Cost")
    fig.tight_layout()
    path = os.path.join(out_dir, "fig1_convergence.png")
    fig.savefig(path, bbox_inches="tight")
    plt.close(fig)
    return path


def plot_fig2_operators(out_dir, alns_logs_dir="results/generated_60s/logs_alns_7ops"):
    op_order = [
        "Elite Edge Removal",
        "Segment Removal",
        "Related Removal",
        "Random Removal",
        "Three Regret Insertion",
        "Two Regret Insertion",
        "Greedy Insertion",
    ]
    short_labels = [
        "Elite Edge (D)",
        "Segment (D)",
        "Related/Shaw (D)",
        "Random (D)",
        "3-Regret (R)",
        "2-Regret (R)",
        "Greedy (R)",
    ]

    best_cnt = defaultdict(int)
    cost_saved = defaultdict(int)
    weights = defaultdict(lambda: defaultdict(list))

    for p in sorted(glob.glob(os.path.join(alns_logs_dir, "*.log"))):
        fname = os.path.basename(p).replace(".log", "")
        grp = "small"
        for g in ("tight", "med", "wide"):
            if f"_{g}_" in fname:
                grp = g
        with open(p, "r", encoding="utf-8", errors="ignore") as f:
            lines = f.readlines()

        prev_obj = None
        for ln in lines:
            m = re.search(r"#iter\s*=\s*(\d+)\s*\|\s*obj\s*=\s*(\d+).*?\|\s*op\s*=\s*(.+)", ln)
            if m:
                it, obj, op = int(m.group(1)), int(m.group(2)), m.group(3).strip()
                if it > 0 and "+" in op:
                    parts = [x.strip() for x in op.replace("+ VND", "").split("+")]
                    if len(parts) == 2:
                        d_op, r_op = parts[0], parts[1]
                        delta = (prev_obj - obj) if (prev_obj is not None and prev_obj > obj) else 0
                        best_cnt[d_op] += 1
                        best_cnt[r_op] += 1
                        cost_saved[d_op] += delta
                        cost_saved[r_op] += delta
                prev_obj = obj

        sec = None
        for ln in lines:
            s = ln.strip()
            if s in ("[Destroy Operators]", "[Repair Operators]"):
                sec = s
                continue
            if s.startswith("====") and sec:
                sec = None
                continue
            if sec and grp != "small" and not s.startswith("Name") and not s.startswith("---"):
                m2 = re.match(r"^([A-Za-z ]+?)\s+(\d+)\s+(\d+)\s+([\d.]+)\s+([\d.]+)$", s)
                if m2:
                    weights[m2.group(1).strip()][grp].append(float(m2.group(5)))

    fig, (ax1, ax2) = plt.subplots(1, 2, figsize=(15.0, 5.2))

    y = np.arange(len(op_order))
    saved_vals = [cost_saved[op] for op in op_order]
    cnt_vals = [best_cnt[op] for op in op_order]
    colors_left = [PALETTE["alns"] if i < 4 else PALETTE["gold"] for i in range(len(op_order))]

    bars = ax1.barh(y, saved_vals, color=colors_left, height=0.62, alpha=0.92)
    ax1.set_yticks(y)
    ax1.set_yticklabels(short_labels, fontweight="bold")
    ax1.invert_yaxis()
    ax1.set_xlabel("Total Travel Cost Saved Across New Global Records (75 Instances)")
    ax1.set_title("(a) Cumulative Cost Reduction & New Best Records")
    ax1.grid(True, axis="x", alpha=0.8)
    max_sv = max(saved_vals) if saved_vals and max(saved_vals) > 0 else 1
    ax1.set_xlim(0, max_sv * 1.24)
    for bar, sv, bc in zip(bars, saved_vals, cnt_vals):
        ax1.text(sv + max_sv * 0.015, bar.get_y() + bar.get_height() / 2,
                 f"{sv:,} ({bc} recs)", va="center", fontsize=8.8, fontweight="bold", color="#1e293b")

    x = np.arange(len(op_order))
    width = 0.25
    grp_specs = [("tight", "#64748b", "Tight (w=60)"), ("med", "#2563eb", "Medium (w=350)"), ("wide", "#0d9488", "Wide (w=2000)")]
    for idx, (g_key, g_col, g_lbl) in enumerate(grp_specs):
        vals = [np.mean(weights[op][g_key]) if weights[op][g_key] else 1.0 for op in op_order]
        ax2.bar(x + (idx - 1) * width, vals, width=width, color=g_col, label=g_lbl, alpha=0.92)

    ax2.axhline(1.0, color="#94a3b8", linestyle=":", lw=1.1, label="Initial Weight (1.0)")
    ax2.set_xticks(x)
    ax2.set_xticklabels(short_labels, rotation=24, ha="right", fontweight="bold")
    ax2.set_ylabel("Mean Final Roulette-Wheel Weight")
    ax2.set_title("(b) Adaptive Operator Weights Across Time-Window Widths (Big 45)")
    ax2.grid(True, axis="y", alpha=0.8)
    ax2.legend(loc="upper right", fontsize=8.8)

    fig.tight_layout()
    path = os.path.join(out_dir, "fig2_operator_weights.png")
    fig.savefig(path, bbox_inches="tight")
    plt.close(fig)
    return path


def plot_fig3_scalability(
    out_dir,
    alns_csv="results/generated_60s/alns_7ops.csv",
    silva_alns_csv="results/literature_extra_60s/silva_alns_7ops.csv",
):
    n_sizes = [10, 20, 50, 200, 500, 1000]
    solver_files = [
        ("ALNS-4VND-EP (60s)", alns_csv, PALETTE["alns"], "o", "-"),
        ("GVNS Baseline (60s)", "results/generated_60s/gvns_baseline.csv", PALETTE["gvns"], "s", "--"),
        ("Heuristic (60s)", "results/generated_60s/heuristic.csv", PALETTE["heu"], "^", "-."),
        ("OR-Tools CP-SAT (60s)", "results/generated_60s/cpsat.csv", PALETTE["cpsat"], "D", ":"),
    ]

    fig, (ax1, ax2) = plt.subplots(1, 2, figsize=(15.0, 5.0))

    for label, csv_p, col, mk, ls in solver_files:
        with open(csv_p, "r", encoding="utf-8") as f:
            rows = list(csv.DictReader(f))
        rates = []
        for n_val in n_sizes:
            sub = [r for r in rows if int(r["n"]) == n_val]
            feas_pct = sum(int(r["feasible"]) for r in sub) * 100.0 / len(sub)
            rates.append(feas_pct)
        ax1.plot(range(len(n_sizes)), rates, color=col, marker=mk, linestyle=ls, lw=2.3, markersize=6.5, label=label)

    ax1.set_xticks(range(len(n_sizes)))
    ax1.set_xticklabels([f"N={n}" for n in n_sizes], fontweight="bold")
    ax1.set_ylim(-5, 108)
    ax1.set_ylabel("Feasibility Rate (%)")
    ax1.set_xlabel("Problem Scale (75 Generated Open-TSPTW Instances)")
    ax1.set_title("(a) Feasibility Scalability from N = 10 to N = 1,000")
    ax1.grid(True, alpha=0.8)
    ax1.legend(loc="lower left", fontsize=9.0)

    silva_n = [200, 250, 300, 350, 400]
    with open(silva_alns_csv, "r", encoding="utf-8") as f:
        s_alns = list(csv.DictReader(f))
    with open("results/literature_extra_60s/silva_gvns_baseline.csv", "r", encoding="utf-8") as f:
        s_gvns = list(csv.DictReader(f))

    a_bks_pct, g_bks_pct, a_ttb, g_ttb = [], [], [], []
    for nv in silva_n:
        sa = [r for r in s_alns if int(r["n_customers"]) == nv]
        sg = [r for r in s_gvns if int(r["n_customers"]) == nv]
        a_bks_pct.append(sum(1 for r in sa if int(r["travel_cost"]) <= int(r["bks_cost"])) * 100.0 / len(sa))
        g_bks_pct.append(sum(1 for r in sg if int(r["travel_cost"]) <= int(r["bks_cost"])) * 100.0 / len(sg))
        a_ttb.append(sum(float(r["ttb_sec"]) for r in sa) / len(sa))
        g_ttb.append(sum(float(r["ttb_sec"]) for r in sg) / len(sg))

    x2 = np.arange(len(silva_n))
    ax2.plot(x2, a_bks_pct, color=PALETTE["alns"], marker="o", lw=2.4, markersize=7, label="ALNS-4VND-EP — BKS Hit Rate (%)")
    ax2.plot(x2, g_bks_pct, color=PALETTE["gvns"], marker="s", linestyle="--", lw=2.2, markersize=6.5, label="GVNS Baseline — BKS Hit Rate (%)")
    ax2.set_xticks(x2)
    ax2.set_xticklabels([f"N={n}" for n in silva_n], fontweight="bold")
    ax2.set_ylim(72, 104)
    ax2.set_ylabel("BKS / Optimum Hit Rate (%)")
    ax2.set_xlabel("SilvaUrrutia Large-Scale Benchmark (125 Instances)")
    ax2.set_title("(b) BKS Hit Rate & Convergence Speed (TTB) on SilvaUrrutia")
    ax2.grid(True, alpha=0.8)

    ax2_r = ax2.twinx()
    ax2_r.bar(x2 - 0.14, a_ttb, width=0.26, color=PALETTE["alns"], alpha=0.22, label="ALNS-4VND-EP Avg TTB (s)")
    ax2_r.bar(x2 + 0.14, g_ttb, width=0.26, color=PALETTE["gvns"], alpha=0.22, label="GVNS Avg TTB (s)")
    ax2_r.set_ylabel("Mean Time-To-Best (seconds)")
    ax2_r.set_ylim(0, max(g_ttb) * 1.45)

    lines1, labels1 = ax2.get_legend_handles_labels()
    lines2, labels2 = ax2_r.get_legend_handles_labels()
    ax2.legend(lines1 + lines2, labels1 + labels2, loc="lower left", fontsize=8.4)

    fig.tight_layout()
    path = os.path.join(out_dir, "fig3_scalability.png")
    fig.savefig(path, bbox_inches="tight")
    plt.close(fig)
    return path


def plot_fig4_ablation(out_dir, ablation_summary="results/ablation_n1000/ablation_summary.csv"):
    with open(ablation_summary, "r", encoding="utf-8") as f:
        rows = list(csv.DictReader(f))

    base_row = rows[0]
    others = sorted(rows[1:], key=lambda r: float(r["avg_cost_all"]), reverse=True)
    ordered = [base_row] + others

    labels = [r["variant"] for r in ordered]
    costs = [float(r["avg_cost_all"]) for r in ordered]
    wide_costs = [float(r["avg_cost_wide"]) for r in ordered]
    ttbs = [float(r["avg_ttb_sec"]) for r in ordered]
    d10s = [float(r["diff_at_10s"]) for r in ordered]

    fig, (ax1, ax2) = plt.subplots(1, 2, figsize=(15.2, 5.0), sharey=True)
    y = np.arange(len(ordered))
    cols = [PALETTE["cpsat"] if i == 0 else (PALETTE["gvns"] if ordered[i]["category"] == "Destroy" else PALETTE["heu"]) for i in range(len(ordered))]

    base_wide = wide_costs[0]
    deltas_wide = [wc - base_wide for wc in wide_costs]

    bars1 = ax1.barh(y, deltas_wide, color=cols, height=0.6)
    ax1.set_yticks(y)
    ax1.set_yticklabels(labels, fontweight="bold")
    ax1.invert_yaxis()
    ax1.axvline(0.0, color="#334155", lw=1.1)
    ax1.set_xlabel("Cost Degradation on N=1000 Wide vs Full Baseline (Lower = Better)")
    ax1.set_title(f"(a) Final 60s Cost Penalty (Full Avg = {costs[0]:,.1f} | Wide = {base_wide:,.1f})")
    ax1.grid(True, axis="x", alpha=0.8)
    ax1.set_xlim(-2.0, max(deltas_wide) * 1.30)
    for bar, dw, c_all in zip(bars1, deltas_wide, costs):
        txt = "Baseline #1 (0 Lose)" if dw == 0 else f"+{dw:.1f} (All: {c_all:,.1f})"
        ax1.text(max(dw, 0) + 0.6, bar.get_y() + bar.get_height() / 2, txt, va="center", fontsize=8.7, fontweight="bold")

    bars2 = ax2.barh(y, ttbs, color=cols, height=0.6, alpha=0.88)
    ax2.set_xlabel("Mean Time-To-Best TTB (seconds) [with 10s Anytime Penalty Annotated]")
    ax2.set_title("(b) Convergence Speed (Avg TTB) & Early 10s Gap")
    ax2.grid(True, axis="x", alpha=0.8)
    ax2.set_xlim(0, max(ttbs) * 1.34)
    for bar, t_val, d10 in zip(bars2, ttbs, d10s):
        tag = f"{t_val:.2f}s" if d10 == 0 else f"{t_val:.2f}s (10s: {d10:+.1f})"
        ax2.text(t_val + 0.4, bar.get_y() + bar.get_height() / 2, tag, va="center", fontsize=8.7, fontweight="bold")

    fig.tight_layout()
    path = os.path.join(out_dir, "fig4_ablation.png")
    fig.savefig(path, bbox_inches="tight")
    plt.close(fig)
    return path


def main():
    parser = argparse.ArgumentParser(description="Generate benchmark charts (without baked Figure N titles).")
    parser.add_argument("--out-dir", default="results/figures")
    parser.add_argument("--alns-logs-dir", default="results/generated_60s/logs_alns_7ops")
    parser.add_argument("--alns-csv", default="results/generated_60s/alns_7ops.csv")
    parser.add_argument("--silva-alns-csv", default="results/literature_extra_60s/silva_alns_7ops.csv")
    parser.add_argument("--ablation-summary", default="results/ablation_n1000/ablation_summary.csv")
    parser.add_argument("--skip-fig4", action="store_true")
    args = parser.parse_args()

    setup_style()
    os.makedirs(args.out_dir, exist_ok=True)
    paths = [
        plot_fig1_convergence(args.out_dir, args.alns_logs_dir),
        plot_fig2_operators(args.out_dir, args.alns_logs_dir),
        plot_fig3_scalability(args.out_dir, args.alns_csv, args.silva_alns_csv),
    ]
    if not args.skip_fig4 and os.path.exists(args.ablation_summary):
        paths.append(plot_fig4_ablation(args.out_dir, args.ablation_summary))

    for p in paths:
        print(f"[Saved 300 DPI] {p}")


if __name__ == "__main__":
    main()
