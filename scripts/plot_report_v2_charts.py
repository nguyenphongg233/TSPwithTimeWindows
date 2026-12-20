#!/usr/bin/env python3
"""
Generate compact, publication-grade 300-DPI benchmark charts for ALNS-4VND-EP (120s, 540 instances)
directly from `comparison_merged.csv` into `report/figures/`, and emit `report_tables_summary.md`
with exact metrics for Table 2a, Table 2b, and Table 3 (splitting wins by opponent infeasibility vs lower cost):
  - fig5_bench120s_overview.png : <= Ref/BKS Hit Rate (%) and Avg Peak RAM (MB, C++ binary vs Python process)
  - fig6_alns_performance.png   : Avg TTB across 7 suites & Head-to-Head breakdown on 540 instances
"""

import argparse
import csv
import os

os.environ.setdefault("MPLCONFIGDIR", "/tmp/matplotlib_tsptw")

import matplotlib

matplotlib.use("Agg")
import matplotlib.pyplot as plt
import numpy as np

PALETTE = {
    "alns": "#184e8a",
    "alns_cost": "#3b82f6",
    "gvns": "#b91c1c",
    "ortools": "#047857",
    "tie": "#e2e8f0",
    "loss": "#991b1b",
    "grid": "#e2e8f0",
    "text": "#0f172a",
    "muted": "#475569",
}

SUITE_SPECS = [
    ("AFG", "AFG\n(50)"),
    ("SilvaUrrutia", "Silva\n(125)"),
    ("Dumas", "Dumas\n(135)"),
    ("GendreauDumasExtended", "Gendreau\n(130)"),
    ("OhlmannThomas", "Ohlmann\n(25)"),
    ("Generated_Other", "Gen\n10..500"),
    ("Generated_N1000", "Gen\nN=1000"),
]


def setup_style():
    plt.rcParams.update(
        {
            "font.family": "sans-serif",
            "font.sans-serif": ["DejaVu Sans", "Arial", "Helvetica"],
            "font.size": 9.0,
            "axes.titlesize": 10.5,
            "axes.titleweight": "bold",
            "axes.labelsize": 9.0,
            "axes.edgecolor": "#cbd5e1",
            "axes.linewidth": 0.85,
            "axes.spines.top": False,
            "axes.spines.right": False,
            "grid.color": PALETTE["grid"],
            "grid.linestyle": "--",
            "grid.linewidth": 0.65,
            "legend.frameon": True,
            "legend.facecolor": "white",
            "legend.edgecolor": "#cbd5e1",
            "figure.dpi": 300,
            "savefig.dpi": 300,
        }
    )


def compute_suite_stats(rows, suite_key, prefix):
    sub = [r for r in rows if r["suite"] == suite_key and r.get(f"{prefix}_feas", "") != ""]
    total = len(sub)
    if total == 0:
        return None
    feas = [r for r in sub if int(r[f"{prefix}_feas"]) == 1]
    hits = sum(
        1
        for r in feas
        if int(r["ref_cost"]) > 0 and int(float(r[f"{prefix}_cost"])) <= int(r["ref_cost"])
    )
    gaps = [float(r[f"{prefix}_gap_pct"]) for r in feas if r.get(f"{prefix}_gap_pct", "") != ""]
    ttbs = [float(r[f"{prefix}_ttb"]) for r in feas if r.get(f"{prefix}_ttb", "") != ""]
    rams = [float(r[f"{prefix}_ram_mb"]) for r in sub if r.get(f"{prefix}_ram_mb", "") != ""]
    return {
        "total": total,
        "feas": len(feas),
        "hits": hits,
        "hit_pct": hits * 100.0 / total,
        "avg_gap": sum(gaps) / len(gaps) if gaps else None,
        "avg_ttb": sum(ttbs) / len(ttbs) if ttbs else 0.0,
        "avg_ram": sum(rams) / len(rams) if rams else 0.0,
    }


def compute_h2h(rows_540, alns_prefix, opp_prefix):
    win_infeas = 0
    win_cost = 0
    tie = 0
    loss_infeas = 0
    loss_cost = 0
    for r in rows_540:
        if r.get(f"{alns_prefix}_feas", "") == "" or r.get(f"{opp_prefix}_feas", "") == "":
            continue
        fa = int(r[f"{alns_prefix}_feas"]) == 1
        fo = int(r[f"{opp_prefix}_feas"]) == 1
        if fa and not fo:
            win_infeas += 1
        elif not fa and fo:
            loss_infeas += 1
        elif not fa and not fo:
            tie += 1
        else:
            ca = int(float(r[f"{alns_prefix}_cost"]))
            co = int(float(r[f"{opp_prefix}_cost"]))
            if ca < co:
                win_cost += 1
            elif ca > co:
                loss_cost += 1
            else:
                tie += 1
    return {
        "win_infeas": win_infeas,
        "win_cost": win_cost,
        "win_total": win_infeas + win_cost,
        "tie": tie,
        "loss_infeas": loss_infeas,
        "loss_cost": loss_cost,
        "loss_total": loss_infeas + loss_cost,
    }


def plot_fig5_overview(out_dir: str, stats_by_suite: dict):
    suites = [lbl for _, lbl in SUITE_SPECS]
    x = np.arange(len(suites))
    w = 0.25

    hit_alns = [stats_by_suite[k]["alns"]["hit_pct"] for k, _ in SUITE_SPECS]
    hit_gvns = [stats_by_suite[k]["gvns"]["hit_pct"] for k, _ in SUITE_SPECS]
    hit_ort = [stats_by_suite[k]["ortools"]["hit_pct"] for k, _ in SUITE_SPECS]

    ram_alns = [stats_by_suite[k]["alns"]["avg_ram"] for k, _ in SUITE_SPECS]
    ram_gvns = [stats_by_suite[k]["gvns"]["avg_ram"] for k, _ in SUITE_SPECS]
    ram_ort = [stats_by_suite[k]["ortools"]["avg_ram"] for k, _ in SUITE_SPECS]

    intl_keys = [k for k, _ in SUITE_SPECS[:5]]
    gen_keys = [k for k, _ in SUITE_SPECS[5:]]
    alns_bks = sum(stats_by_suite[k]["alns"]["hits"] for k in intl_keys)
    alns_ref = sum(stats_by_suite[k]["alns"]["hits"] for k in gen_keys)
    gvns_bks = sum(stats_by_suite[k]["gvns"]["hits"] for k in intl_keys)
    gvns_ref = sum(stats_by_suite[k]["gvns"]["hits"] for k in gen_keys)
    ort_bks = sum(stats_by_suite[k]["ortools"]["hits"] for k in intl_keys)
    ort_ref = sum(stats_by_suite[k]["ortools"]["hits"] for k in gen_keys)

    fig, (ax1, ax2) = plt.subplots(1, 2, figsize=(14.4, 4.5))

    b1 = ax1.bar(x - w, hit_alns, width=w, color=PALETTE["alns"], label=f"ALNS-4VND-EP ({alns_bks}/465 BKS · {alns_ref}/75 Ref)")
    b2 = ax1.bar(x, hit_gvns, width=w, color=PALETTE["gvns"], label=f"GVNS ({gvns_bks}/465 BKS · {gvns_ref}/75 Ref)")
    b3 = ax1.bar(x + w, hit_ort, width=w, color=PALETTE["ortools"], label=f"OR-Tools GLS ({ort_bks}/465 BKS · {ort_ref}/75 Ref)")

    ax1.axvline(4.5, color="#64748b", linestyle="--", linewidth=1.0, zorder=2)
    ax1.text(2.0, 117.5, "465 bài Quốc tế (vs BKS)", ha="center", va="center", fontsize=8.0, fontweight="bold", color=PALETTE["muted"])
    ax1.text(5.5, 117.5, "75 bài Tự sinh (vs Ref)", ha="center", va="center", fontsize=8.0, fontweight="bold", color="#0f766e")

    for bars, fmt in [(b1, "{:.0f}%"), (b2, "{:.1f}%"), (b3, "{:.0f}%")]:
        for bar in bars:
            h = bar.get_height()
            label = "100%" if abs(h - 100.0) < 1e-6 else fmt.format(h)
            ax1.text(
                bar.get_x() + bar.get_width() / 2,
                h + 1.5,
                label,
                ha="center",
                va="bottom",
                fontsize=7.0,
                color=PALETTE["text"],
                rotation=90,
            )

    ax1.set_title("A. Tỷ lệ đạt/vượt mốc BKS (465) & Ref (75) ở 120s")
    ax1.set_ylabel("Tỷ lệ <= BKS / Ref (%)")
    ax1.set_xticks(x)
    ax1.set_xticklabels(suites, fontsize=8.0)
    ax1.set_ylim(0, 150)
    ax1.yaxis.grid(True, zorder=0)
    ax1.set_axisbelow(True)
    ax1.legend(loc="upper center", ncol=1, fontsize=7.2)

    r1 = ax2.bar(x - w, ram_alns, width=w, color=PALETTE["alns"], label="ALNS-4VND-EP (C++20 binary)")
    r2 = ax2.bar(x, ram_gvns, width=w, color=PALETTE["gvns"], label="GVNS (C++20 binary)")
    r3 = ax2.bar(x + w, ram_ort, width=w, color=PALETTE["ortools"], label="OR-Tools GLS (Python process)")

    for bars in [r1, r2, r3]:
        for bar in bars:
            h = bar.get_height()
            ax2.text(
                bar.get_x() + bar.get_width() / 2,
                h + 2.0,
                f"{h:.1f}",
                ha="center",
                va="bottom",
                fontsize=6.9,
                color=PALETTE["text"],
            )

    ram_n1000_alns = ram_alns[-1]
    ram_n1000_ort = ram_ort[-1]
    max_ram = max(ram_ort) if ram_ort else 130.0
    ax2.annotate(
        f"Binary C++20 vs tiến trình Python\n({ram_n1000_alns:.1f} MB vs {ram_n1000_ort:.1f} MB tại N=1000)",
        xy=(6 - w, ram_n1000_alns + 10.5),
        xytext=(2.6, max_ram * 0.74),
        fontsize=7.9,
        color=PALETTE["text"],
        bbox=dict(boxstyle="round,pad=0.35", facecolor="#f8fafc", edgecolor="#cbd5e1", linewidth=0.8),
        arrowprops=dict(arrowstyle="->", color=PALETTE["alns"], lw=1.1),
    )

    ax2.set_title("B. Bộ nhớ đỉnh tiến trình trung bình (Avg Peak RAM, MB)")
    ax2.set_ylabel("Peak RAM (MB)")
    ax2.set_xticks(x)
    ax2.set_xticklabels(suites, fontsize=8.0)
    ax2.set_ylim(0, max_ram * 1.15)
    ax2.yaxis.grid(True, zorder=0)
    ax2.set_axisbelow(True)
    ax2.legend(loc="upper left", fontsize=7.5)

    plt.tight_layout(pad=1.4)
    out_path = os.path.join(out_dir, "fig5_bench120s_overview.png")
    plt.savefig(out_path, bbox_inches="tight")
    plt.close(fig)
    print(f"Saved {out_path}")


def plot_fig6_performance(out_dir: str, stats_by_suite: dict, h2h_gvns: dict, h2h_ort: dict, rows_540: list):
    ttb_specs = [
        ("Dumas", "Dumas\n(135)"),
        ("AFG", "AFG\n(50)"),
        ("SilvaUrrutia", "Silva\n(125)"),
        ("GendreauDumasExtended", "Gendreau\n(130)"),
        ("OhlmannThomas", "Ohlmann\n(25)"),
        ("Generated_Other", "Gen\n10..500"),
        ("Generated_N1000", "Gen\nN=1000"),
    ]
    suites = [lbl for _, lbl in ttb_specs]
    ttb = [stats_by_suite[k]["alns"]["avg_ttb"] for k, _ in ttb_specs]
    colors = [PALETTE["alns"]] * 5 + ["#0f766e", "#0f766e"]

    x = np.arange(len(suites))
    w = 0.54

    fig, (ax1, ax2) = plt.subplots(1, 2, figsize=(14.4, 4.55))

    bars = ax1.bar(x, ttb, width=w, color=colors)
    for bar, val in zip(bars, ttb):
        ax1.text(
            bar.get_x() + bar.get_width() / 2,
            val + max(ttb) * 0.02,
            f"{val:.2f}s",
            ha="center",
            va="bottom",
            fontsize=8.0,
            fontweight="bold",
            color=PALETTE["text"],
        )

    max_lit_ttb = max(ttb[:5])
    ax1.annotate(
        f"5 bộ chuẩn quốc tế (465 bài): TTB <= {max_lit_ttb:.2f}s",
        xy=(2.0, max_lit_ttb + 0.55),
        xytext=(0.2, max(ttb) * 0.62),
        fontsize=8.1,
        color=PALETTE["ortools"],
        fontweight="bold",
        bbox=dict(boxstyle="round,pad=0.35", facecolor="#f8fafc", edgecolor="#cbd5e1", linewidth=0.8),
        arrowprops=dict(arrowstyle="->", color=PALETTE["ortools"], lw=1.1),
    )

    ax1.set_title("A. Thời gian tìm nghiệm tốt nhất (Avg TTB) của ALNS-4VND-EP")
    ax1.set_ylabel("Avg Time-To-Best (giây)")
    ax1.set_xticks(x)
    ax1.set_xticklabels(suites, fontsize=8.0)
    ax1.set_ylim(0, max(ttb) * 1.16)
    ax1.yaxis.grid(True, zorder=0)
    ax1.set_axisbelow(True)

    opponents = ["vs OR-Tools GLS (120s)", "vs GVNS (120s)"]
    win_inf = np.array([h2h_ort["win_infeas"], h2h_gvns["win_infeas"]])
    win_cst = np.array([h2h_ort["win_cost"], h2h_gvns["win_cost"]])
    ties = np.array([h2h_ort["tie"], h2h_gvns["tie"]])
    losses = np.array([h2h_ort["loss_total"], h2h_gvns["loss_total"]])
    y = np.arange(len(opponents))
    bh = 0.42

    ax2.barh(y, win_inf, height=bh, color=PALETTE["alns"], label="Thắng (đối thủ bất khả thi)")
    ax2.barh(y, win_cst, left=win_inf, height=bh, color=PALETTE["alns_cost"], label="Thắng (chi phí thấp hơn)")
    ax2.barh(y, ties, left=win_inf + win_cst, height=bh, color=PALETTE["tie"], edgecolor="#cbd5e1", label="Hoà")
    ax2.barh(y, losses, left=win_inf + win_cst + ties, height=bh, color=PALETTE["loss"], label="Thua")

    for idx in range(len(opponents)):
        tot_w = win_inf[idx] + win_cst[idx]
        if win_inf[idx] >= 45:
            ax2.text(win_inf[idx] / 2, y[idx], f"{win_inf[idx]}\n(Infeas)", ha="center", va="center", fontsize=7.6, fontweight="bold", color="white")
        if win_cst[idx] >= 45:
            ax2.text(win_inf[idx] + win_cst[idx] / 2, y[idx], f"{win_cst[idx]}\n(Cost)", ha="center", va="center", fontsize=7.6, fontweight="bold", color="white")
        if tot_w < 90:
            ax2.text(
                tot_w + ties[idx] / 2,
                y[idx],
                f"{win_inf[idx]} Infeas + {win_cst[idx]} Cost = {tot_w} Win · {ties[idx]} Tie · {losses[idx]} Loss",
                ha="center",
                va="center",
                fontsize=7.9,
                fontweight="bold",
                color=PALETTE["text"],
            )
        else:
            ax2.text(
                tot_w + ties[idx] / 2,
                y[idx],
                f"{ties[idx]} Tie · {losses[idx]} Loss",
                ha="center",
                va="center",
                fontsize=8.2,
                fontweight="bold",
                color=PALETTE["text"],
            )

    rbg_row = next((r for r in rows_540 if r["instance"] == "rbg233.2"), None)
    silva_row = next((r for r in rows_540 if r["instance"] == "n400w300.001"), None)
    rbg_cost = f"{int(float(rbg_row['alns_v2_120s_cost'])):,}" if rbg_row else "—"
    sil_cost = f"{int(float(silva_row['alns_v2_120s_cost'])):,}" if silva_row else "—"

    ax2.text(
        270,
        -0.78,
        f"AFG/rbg233.2: {rbg_cost} (BKS 14,492; Baldacci LB 14,491)  |  SilvaUrrutia/n400w300.001: {sil_cost} (BKS 16,672)",
        ha="center",
        va="center",
        fontsize=7.6,
        color=PALETTE["text"],
        bbox=dict(boxstyle="round,pad=0.35", facecolor="#f8fafc", edgecolor="#cbd5e1", linewidth=0.8),
    )

    ax2.set_title("B. Đối đầu trực tiếp trên 540 bài (120s)")
    ax2.set_xlabel("Số bài toán (Tổng = 540)")
    ax2.set_yticks(y)
    ax2.set_yticklabels(opponents, fontsize=8.4)
    ax2.set_xlim(0, 560)
    ax2.set_ylim(-1.22, 1.82)
    ax2.xaxis.grid(True, zorder=0)
    ax2.set_axisbelow(True)
    ax2.legend(loc="upper center", ncol=2, fontsize=7.5)

    plt.tight_layout(pad=1.4)
    out_path = os.path.join(out_dir, "fig6_alns_performance.png")
    plt.savefig(out_path, bbox_inches="tight")
    plt.close(fig)
    print(f"Saved {out_path}")


def write_summary_md(summary_path: str, stats_by_suite: dict, h2h_gvns: dict, h2h_ort: dict):
    lines = [
        "# Report Tables Summary (Generated from comparison_merged.csv)",
        "",
        "## Table 2a: Quality Metrics (Feas, <= BKS/Ref, Avg Gap%)",
        "",
        "| Suite | N | Cases | ALNS-4VND-EP Feas / Hits / Gap% | GVNS Feas / Hits / Gap% | OR-Tools GLS Feas / Hits / Gap% |",
        "| :--- | :---: | :---: | :---: | :---: | :---: |",
    ]
    for k, lbl in SUITE_SPECS:
        a = stats_by_suite[k]["alns"]
        g = stats_by_suite[k]["gvns"]
        o = stats_by_suite[k]["ortools"]
        a_gap = f"{a['avg_gap']:+.4f}%" if a["avg_gap"] is not None else "---"
        g_gap = f"{g['avg_gap']:+.4f}%" if g["avg_gap"] is not None else "---"
        o_gap = f"{o['avg_gap']:+.4f}%" if o["avg_gap"] is not None else "---"
        lines.append(
            f"| {k} | | {a['total']} | {a['feas']}/{a['total']} / {a['hits']}/{a['total']} / {a_gap} | "
            f"{g['feas']}/{g['total']} / {g['hits']}/{g['total']} / {g_gap} | "
            f"{o['feas']}/{o['total']} / {o['hits']}/{o['total']} / {o_gap} |"
        )

    lines.extend([
        "",
        "## Table 2b: Avg TTB & Peak Process RAM (C++20 Binary vs Python Process)",
        "",
        "| Suite | ALNS-4VND-EP Avg TTB (s) | ALNS-4VND-EP RAM (MB) | GVNS Avg TTB (s) | GVNS RAM (MB) | OR-Tools GLS RAM (MB) |",
        "| :--- | :---: | :---: | :---: | :---: | :---: |",
    ])
    for k, _ in SUITE_SPECS:
        a = stats_by_suite[k]["alns"]
        g = stats_by_suite[k]["gvns"]
        o = stats_by_suite[k]["ortools"]
        lines.append(
            f"| {k} | {a['avg_ttb']:.2f} | {a['avg_ram']:.1f} | {g['avg_ttb']:.2f} | {g['avg_ram']:.1f} | {o['avg_ram']:.1f} |"
        )

    lines.extend([
        "",
        "## Table 3: Head-to-Head Split on 540 Instances",
        "",
        "| Pair | Total | Win (Opponent Infeasible) | Win (Lower Cost) | Total Win | Tie | Loss |",
        "| :--- | :---: | :---: | :---: | :---: | :---: | :---: |",
        f"| ALNS-4VND-EP vs GVNS | 540 | {h2h_gvns['win_infeas']} | {h2h_gvns['win_cost']} | {h2h_gvns['win_total']} | {h2h_gvns['tie']} | {h2h_gvns['loss_total']} |",
        f"| ALNS-4VND-EP vs OR-Tools GLS | 540 | {h2h_ort['win_infeas']} | {h2h_ort['win_cost']} | {h2h_ort['win_total']} | {h2h_ort['tie']} | {h2h_ort['loss_total']} |",
    ])

    with open(summary_path, "w", encoding="utf-8") as f:
        f.write("\n".join(lines) + "\n")
    print(f"Saved {summary_path}")


def main():
    parser = argparse.ArgumentParser(description="Plot 120s benchmark overview and performance charts from comparison_merged.csv.")
    parser.add_argument("--csv", default="results/bench_120s/comparison_merged.csv")
    parser.add_argument("--out-dir", default="report/figures")
    parser.add_argument("--summary-out", default="")
    args = parser.parse_args()

    with open(args.csv, "r", encoding="utf-8") as f:
        all_rows = list(csv.DictReader(f))

    non_xl = [r for r in all_rows if r["suite"] != "XL-TSPTW"]
    stats_by_suite = {}
    for k, _ in SUITE_SPECS:
        stats_by_suite[k] = {
            "alns": compute_suite_stats(non_xl, k, "alns_v2_120s"),
            "gvns": compute_suite_stats(non_xl, k, "gvns_120s"),
            "ortools": compute_suite_stats(non_xl, k, "ortools_gls_120s"),
        }

    h2h_gvns = compute_h2h(non_xl, "alns_v2_120s", "gvns_120s")
    h2h_ort = compute_h2h(non_xl, "alns_v2_120s", "ortools_gls_120s")

    os.makedirs(args.out_dir, exist_ok=True)
    setup_style()
    plot_fig5_overview(args.out_dir, stats_by_suite)
    plot_fig6_performance(args.out_dir, stats_by_suite, h2h_gvns, h2h_ort, non_xl)

    summary_out = args.summary_out or os.path.join(os.path.dirname(args.csv), "report_tables_summary.md")
    write_summary_md(summary_out, stats_by_suite, h2h_gvns, h2h_ort)


if __name__ == "__main__":
    main()
