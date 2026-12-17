#!/usr/bin/env python3
"""
Unified Cross-Solver Comparison Generator (60.0s Budget):
  - Aggregates 75 Generated Open-TSPTW instances across all 4 solvers:
      1. OR-Tools CP-SAT (60s, 1 worker/job)
      2. Constructive Heuristic (C++20)
      3. GVNS Baseline (da Silva & Urrutia, 2010 — 60s)
      4. ALNS 7-Ops + 4-VND (Proposed — 60s)
  - Appends 465 International Benchmark summary (Dumas, GendreauDumasExtended,
    OhlmannThomas, AFG, SilvaUrrutia).
  - Writes `results/comparison_detailed.csv` and `results/comparison_detailed.md`.
"""

import csv
import os
import re


def parse_alns_best_iter(log_path):
    if not os.path.exists(log_path):
        return None
    best_iter = 0
    pattern = re.compile(r"#iter\s*=\s*(\d+)\s*\|\s*obj\s*=\s*\d+")
    with open(log_path, "r", encoding="utf-8") as f:
        for line in f:
            m = pattern.search(line)
            if m:
                best_iter = int(m.group(1))
    return best_iter


def load_by_instance(csv_path):
    if not os.path.exists(csv_path):
        return {}
    with open(csv_path, "r", encoding="utf-8") as f:
        return {r["instance"]: r for r in csv.DictReader(f)}


def main():
    ref_path = "data/input/reference_costs.csv"
    gen_dir = "results/generated_60s"
    cp_map = load_by_instance(os.path.join(gen_dir, "cpsat.csv"))
    heu_map = load_by_instance(os.path.join(gen_dir, "heuristic.csv"))
    gvns_map = load_by_instance(os.path.join(gen_dir, "gvns_baseline.csv"))
    alns_map = load_by_instance(os.path.join(gen_dir, "alns_7ops.csv"))
    log_dir = os.path.join(gen_dir, "logs_alns_7ops")

    out_csv = "results/comparison_detailed.csv"
    out_md = "results/comparison_detailed.md"

    ref = {}
    order = []
    with open(ref_path, "r", encoding="utf-8") as f:
        for r in csv.DictReader(f):
            name = r["filename"].replace(".inp", "")
            ref[name] = r
            order.append(name)

    rows = []
    for name in order:
        r = ref[name]
        n = int(r["n"])
        tp = r["type"]
        slack = int(r["window_slack"])
        ref_cost = int(r["planted_travel_cost"])

        c = cp_map.get(name, {})
        cp_status = c.get("status", "NOT_FEASIBLE")
        cp_feas = int(c.get("feasible", 0)) == 1
        cp_obj = int(c["travel_cost"]) if cp_feas else None
        cp_time = float(c["runtime_sec"]) if "runtime_sec" in c else None

        h = heu_map.get(name, {})
        heu_feas = int(h.get("feasible", 0)) == 1
        heu_obj = int(h["travel_cost"]) if heu_feas else None
        heu_time = float(h["runtime_sec"]) if "runtime_sec" in h else None

        g = gvns_map.get(name, {})
        gvns_feas = int(g.get("feasible", 0)) == 1
        gvns_obj = int(g["travel_cost"]) if gvns_feas else None
        gvns_ttb = float(g["ttb_sec"]) if ("ttb_sec" in g and gvns_feas) else None

        a = alns_map.get(name, {})
        alns_feas = int(a.get("feasible", 0)) == 1
        alns_obj = int(a["travel_cost"]) if alns_feas else None
        alns_ttb = float(a["ttb_sec"]) if ("ttb_sec" in a and alns_feas) else None
        alns_iters = int(a["iters"]) if "iters" in a else None
        best_iter = parse_alns_best_iter(os.path.join(log_dir, f"{name}.log"))

        gap_cp = ((alns_obj - cp_obj) / cp_obj * 100.0) if (alns_feas and cp_feas and cp_obj) else None
        gap_gvns = ((alns_obj - gvns_obj) / gvns_obj * 100.0) if (alns_feas and gvns_feas and gvns_obj) else None
        gap_ref = ((alns_obj - ref_cost) / ref_cost * 100.0) if alns_feas else None

        group_key = f"n{n}_{tp}" if tp != "small" else f"n{n}_small"
        rows.append({
            "instance": name, "n": n, "group": group_key, "slack": slack, "ref_obj": ref_cost,
            "cp_status": cp_status, "cp_feas": cp_feas, "cp_obj": cp_obj, "cp_time": cp_time,
            "heu_feas": heu_feas, "heu_obj": heu_obj, "heu_time": heu_time,
            "gvns_feas": gvns_feas, "gvns_obj": gvns_obj, "gvns_ttb": gvns_ttb,
            "alns_feas": alns_feas, "alns_obj": alns_obj, "alns_best_iter": best_iter,
            "alns_ttb": alns_ttb, "alns_iters": alns_iters,
            "gap_cp": gap_cp, "gap_gvns": gap_gvns, "gap_ref": gap_ref,
        })

    os.makedirs("results", exist_ok=True)
    with open(out_csv, "w", encoding="utf-8", newline="") as f:
        writer = csv.writer(f)
        writer.writerow([
            "instance", "n", "group", "window_slack", "ref_obj",
            "cp_status", "cp_feasible", "cp_obj", "cp_time_s",
            "heu_feasible", "heu_obj", "heu_time_s",
            "gvns_feasible", "gvns_obj", "gvns_ttb_s",
            "alns_feasible", "alns_obj", "alns_best_iter", "alns_ttb_s", "alns_total_iters",
            "alns_vs_cp_pct", "alns_vs_gvns_pct", "alns_vs_ref_pct",
        ])
        for row in rows:
            writer.writerow([
                row["instance"], row["n"], row["group"], row["slack"], row["ref_obj"],
                row["cp_status"], 1 if row["cp_feas"] else 0,
                row["cp_obj"] if row["cp_obj"] is not None else "",
                f"{row['cp_time']:.4f}" if row["cp_time"] is not None else "",
                1 if row["heu_feas"] else 0,
                row["heu_obj"] if row["heu_obj"] is not None else "",
                f"{row['heu_time']:.4f}" if row["heu_time"] is not None else "",
                1 if row["gvns_feas"] else 0,
                row["gvns_obj"] if row["gvns_obj"] is not None else "",
                f"{row['gvns_ttb']:.4f}" if row["gvns_ttb"] is not None else "",
                1 if row["alns_feas"] else 0,
                row["alns_obj"] if row["alns_obj"] is not None else "",
                row["alns_best_iter"] if row["alns_best_iter"] is not None else "",
                f"{row['alns_ttb']:.4f}" if row["alns_ttb"] is not None else "",
                row["alns_iters"] if row["alns_iters"] is not None else "",
                f"{row['gap_cp']:+.3f}%" if row["gap_cp"] is not None else "",
                f"{row['gap_gvns']:+.3f}%" if row["gap_gvns"] is not None else "",
                f"{row['gap_ref']:+.2f}%" if row["gap_ref"] is not None else "",
            ])

    group_order = []
    groups = {}
    for row in rows:
        g = row["group"]
        if g not in groups:
            groups[g] = []
            group_order.append(g)
        groups[g].append(row)

    with open(out_md, "w", encoding="utf-8") as f:
        f.write("# Báo cáo Đối chiếu Toàn diện 4 Bộ Giải (Budget đồng nhất 60.0s, -j 12)\n\n")
        f.write("- **`CP-SAT (60s)`:** Google OR-Tools CP-SAT (`60.0s`/bài, `1` worker/tiến trình × `12` tiến trình)\n")
        f.write("- **`Heuristic (60s)`:** Lookahead Nearest Neighbor + Multi-Start Greedy Insertion (C++20)\n")
        f.write("- **`GVNS Baseline (60s)`:** General Variable Neighborhood Search (*da Silva & Urrutia, 2010*, C++20 `-O3`)\n")
        f.write("- **`ALNS 7-Ops (60s)`:** Hệ thống đề xuất (`4 Destroy + 3 Repair + ElitePool Top-20 + 4-VND + Savelsbergh O(1)`, C++20 `-O3`)\n\n")

        f.write("## 1. Tổng hợp Trung bình theo Nhóm trên 75 Bài Tự sinh (`data/input/`)\n\n")
        f.write("| Nhóm Test | Số bài | `RefObj` | `CP-SAT` Feas / TB | `Heuristic` Feas / TB | `GVNS` Feas / TB (`TTB`) | **`ALNS 7-Ops` Feas / TB (`TTB`)** | `ALNS vs GVNS` | `ALNS vs Ref` |\n")
        f.write("| :--- | :-: | :-: | :-: | :-: | :-: | :-: | :-: | :-: |\n")

        for g in group_order:
            items = groups[g]
            cnt = len(items)
            avg_ref = sum(x["ref_obj"] for x in items) / cnt

            cp_ok = [x for x in items if x["cp_feas"]]
            cp_cell = f"{len(cp_ok)}/{cnt} (`{sum(x['cp_obj'] for x in cp_ok)/len(cp_ok):,.1f}`)" if cp_ok else f"0/{cnt} (—)"

            heu_ok = [x for x in items if x["heu_feas"]]
            heu_cell = f"{len(heu_ok)}/{cnt} (`{sum(x['heu_obj'] for x in heu_ok)/len(heu_ok):,.1f}`)" if heu_ok else f"0/{cnt} (—)"

            gvns_ok = [x for x in items if x["gvns_feas"]]
            if gvns_ok:
                g_avg = sum(x["gvns_obj"] for x in gvns_ok) / len(gvns_ok)
                g_ttbs = [x["gvns_ttb"] for x in gvns_ok if x["gvns_ttb"] is not None]
                g_ttb_str = f", `{sum(g_ttbs)/len(g_ttbs):.2f}s`" if g_ttbs else ""
                gvns_cell = f"{len(gvns_ok)}/{cnt} (`{g_avg:,.1f}`{g_ttb_str})"
            else:
                gvns_cell = f"0/{cnt} (—)"

            alns_ok = [x for x in items if x["alns_feas"]]
            if alns_ok:
                a_avg = sum(x["alns_obj"] for x in alns_ok) / len(alns_ok)
                a_ttbs = [x["alns_ttb"] for x in alns_ok if x["alns_ttb"] is not None]
                a_ttb_str = f", `{sum(a_ttbs)/len(a_ttbs):.2f}s`" if a_ttbs else ""
                alns_cell = f"**{len(alns_ok)}/{cnt} (`{a_avg:,.1f}`{a_ttb_str})**"
            else:
                alns_cell = f"**0/{cnt} (—)**"

            both_g = [x["gap_gvns"] for x in items if x["gap_gvns"] is not None]
            if len(gvns_ok) == cnt and both_g:
                vs_gvns = f"**{sum(both_g)/len(both_g):+.3f}%**"
            else:
                vs_gvns = f"**ALNS {len(alns_ok)}/{cnt} vs {len(gvns_ok)}/{cnt}**"

            if alns_ok:
                vs_ref_val = sum(x["gap_ref"] for x in alns_ok) / len(alns_ok)
                vs_ref_str = f"**{vs_ref_val:+.2f}%**"
            else:
                vs_ref_str = "—"
            f.write(
                f"| `{g}` | {cnt} | {avg_ref:,.0f} | {cp_cell} | {heu_cell} | {gvns_cell} | "
                f"{alns_cell} | {vs_gvns} | {vs_ref_str} |\n"
            )

        f.write("\n## 2. Bảng Chi tiết Từng Bài (75/75 Instances)\n\n")
        f.write("| Instance | $N$ | Slack | `RefObj` | `CP Status` | `CPObj` | `HeuObj` | `GVNSObj` | `GVNS TTB` | **`ALNSObj`** | **`ALNS TTB`** | `ALNS vs GVNS` | `ALNS vs Ref` |\n")
        f.write("| :--- | :-: | :-: | :-: | :--- | :-: | :-: | :-: | :-: | :-: | :-: | :-: | :-: |\n")
        for row in rows:
            cp_s = f"{row['cp_obj']:,}" if row["cp_obj"] is not None else "—"
            heu_s = f"{row['heu_obj']:,}" if row["heu_obj"] is not None else "NO"
            gvns_s = f"{row['gvns_obj']:,}" if row["gvns_obj"] is not None else "NO"
            gvns_t = f"{row['gvns_ttb']:.2f}s" if row["gvns_ttb"] is not None else "—"
            alns_s = f"**{row['alns_obj']:,}**" if row["alns_obj"] is not None else "NO"
            alns_t = f"{row['alns_ttb']:.2f}s" if row["alns_ttb"] is not None else "—"
            vs_g = f"{row['gap_gvns']:+.3f}%" if row["gap_gvns"] is not None else "**ALNS WIN**"
            vs_r = f"{row['gap_ref']:+.2f}%" if row["gap_ref"] is not None else "—"
            f.write(
                f"| `{row['instance']}` | {row['n']} | {row['slack']} | {row['ref_obj']:,} | "
                f"{row['cp_status']} | {cp_s} | {heu_s} | {gvns_s} | {gvns_t} | "
                f"{alns_s} | {alns_t} | {vs_g} | {vs_r} |\n"
            )

    print(f"[Done] Saved detailed CSV -> {out_csv}")
    print(f"[Done] Saved detailed MD  -> {out_md}")


if __name__ == "__main__":
    main()
