#!/usr/bin/env python3
"""
Dedicated 60s Benchmark Runner for Extended International TSPTW Suites (-j 12):
  1. AFG / Ascheuer (2001)          :  50 real-world asymmetric stacker-crane instances (N = 10..231)
  2. da Silva & Urrutia (2010)      : 125 large-scale instances (N = 200, 250, 300, 350, 400; w = 100..500)

Solvers evaluated:
  - Phase 1A : ALNS 7-Ops    on AFG          (50 cases)
  - Phase 1B : ALNS 7-Ops    on SilvaUrrutia (125 cases)
  - Phase 2A : GVNS Baseline on AFG          (50 cases)
  - Phase 2B : GVNS Baseline on SilvaUrrutia (125 cases)
  - Phase 3  : Detailed Head-to-Head & Multi-Suite Summary Generation (175 new + 465 combined)
"""

import argparse
import csv
import math
import os
import sys
import time
from datetime import datetime

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from run_all_60s_benchmarks import make_logger, run_dataset_batch


def load_suite_tasks(suite_name):
    tasks = []
    ref_path = "data/lit_inp/lit_bks_reference.csv"
    with open(ref_path, "r", encoding="utf-8") as f:
        for r in csv.DictReader(f):
            if r["suite"] != suite_name:
                continue
            inst = r["instance"]
            tasks.append({
                "suite": suite_name,
                "instance": inst,
                "n": int(r["n_orig"]),
                "group": suite_name,
                "bks": int(r["bks_closed_cost"]),
                "inp": f"data/lit_inp/closed/{suite_name}/{inst}.inp",
            })
    return tasks


def write_combined_csv(paths, dst_csv):
    header = None
    rows = []
    for p in paths:
        if not os.path.exists(p):
            continue
        with open(p, "r", encoding="utf-8") as f:
            reader = csv.reader(f)
            h = next(reader, None)
            if h and header is None:
                header = h
            for row in reader:
                rows.append(row)
    if header is not None:
        os.makedirs(os.path.dirname(dst_csv), exist_ok=True)
        with open(dst_csv, "w", encoding="utf-8", newline="") as f:
            writer = csv.writer(f)
            writer.writerow(header)
            writer.writerows(rows)


def _summarize_pair(alns_rows, gvns_rows):
    m = len(alns_rows)
    a_map = {r["instance"]: r for r in alns_rows}
    g_map = {r["instance"]: r for r in gvns_rows}

    a_feas = [r for r in alns_rows if int(r["feasible"]) == 1]
    g_feas = [r for r in gvns_rows if int(r["feasible"]) == 1]

    a_bks = sum(1 for r in a_feas if int(r["travel_cost"]) <= int(r["bks_cost"]))
    g_bks = sum(1 for r in g_feas if int(r["travel_cost"]) <= int(r["bks_cost"]))

    a_better_bks = sum(1 for r in a_feas if int(r["travel_cost"]) < int(r["bks_cost"]))
    g_better_bks = sum(1 for r in g_feas if int(r["travel_cost"]) < int(r["bks_cost"]))

    a_gap = sum(float(r["gap_pct"]) for r in a_feas if r["gap_pct"] != "") / len(a_feas) if a_feas else float("nan")
    g_gap = sum(float(r["gap_pct"]) for r in g_feas if r["gap_pct"] != "") / len(g_feas) if g_feas else float("nan")

    a_ttb = sum(float(r["ttb_sec"]) for r in a_feas) / len(a_feas) if a_feas else 0.0
    g_ttb = sum(float(r["ttb_sec"]) for r in g_feas) / len(g_feas) if g_feas else 0.0

    win, tie, lose, saved = 0, 0, 0, 0
    for inst, ar in a_map.items():
        gr = g_map.get(inst)
        if not gr:
            continue
        af, gf = int(ar["feasible"]) == 1, int(gr["feasible"]) == 1
        if af and gf:
            ac, gc = int(ar["travel_cost"]), int(gr["travel_cost"])
            if ac < gc:
                win += 1
                saved += gc - ac
            elif ac == gc:
                tie += 1
            else:
                lose += 1
                saved -= ac - gc
        elif af and not gf:
            win += 1
        elif gf and not af:
            lose += 1

    return {
        "m": m,
        "a_feas": len(a_feas), "a_bks": a_bks, "a_better_bks": a_better_bks, "a_gap": a_gap, "a_ttb": a_ttb,
        "g_feas": len(g_feas), "g_bks": g_bks, "g_better_bks": g_better_bks, "g_gap": g_gap, "g_ttb": g_ttb,
        "win": win, "tie": tie, "lose": lose, "saved": saved,
    }


def build_afg_silva_summaries(extra_dir, classic_dir, time_limit, log):
    alns_csv = os.path.join(extra_dir, "alns_7ops.csv")
    gvns_csv = os.path.join(extra_dir, "gvns_baseline.csv")
    if not (os.path.exists(alns_csv) and os.path.exists(gvns_csv)):
        return

    with open(alns_csv, "r", encoding="utf-8") as f:
        alns_all = list(csv.DictReader(f))
    with open(gvns_csv, "r", encoding="utf-8") as f:
        gvns_all = list(csv.DictReader(f))

    md_extra = os.path.join(extra_dir, "comparison_afg_silva_60s.md")
    with open(md_extra, "w", encoding="utf-8") as f:
        f.write(f"# Đối sánh ALNS 7-Ops vs GVNS Baseline trên AFG & SilvaUrrutia (Budget {time_limit:.0f}s, -j 12)\n\n")
        f.write("## 1. Tổng hợp theo Bộ dữ liệu (175 bài mới)\n\n")
        f.write("| Bộ dữ liệu | Số bài | `GVNS` Feas | `GVNS` Opt/BKS (`Gap%`, `TTB`) | **`ALNS 7-Ops` Feas** | **`ALNS 7-Ops` Opt/BKS (`Gap%`, `TTB`)** | Đối đầu `ALNS` vs `GVNS` (Thắng / Hoà / Thua) |\n")
        f.write("| :--- | :---: | :---: | :---: | :---: | :---: | :---: |\n")

        for sname in ("AFG", "SilvaUrrutia"):
            a_sub = [r for r in alns_all if r["suite"] == sname]
            g_sub = [r for r in gvns_all if r["suite"] == sname]
            if not a_sub or not g_sub:
                continue
            st = _summarize_pair(a_sub, g_sub)
            f.write(
                f"| **{sname}** | {st['m']} | {st['g_feas']}/{st['m']} | "
                f"{st['g_bks']}/{st['m']} (`{st['g_gap']:.4f}%`, `{st['g_ttb']:.2f}s`) | "
                f"**{st['a_feas']}/{st['m']}** | "
                f"**{st['a_bks']}/{st['m']} (`{st['a_gap']:.4f}%`, `{st['a_ttb']:.2f}s`)** | "
                f"`{st['win']} / {st['tie']} / {st['lose']}` ($\\Delta = {-st['saved']:+d}$) |\n"
            )

        st_tot = _summarize_pair(alns_all, gvns_all)
        f.write(
            f"| **TỔNG (175 bài)** | **{st_tot['m']}** | {st_tot['g_feas']}/{st_tot['m']} | "
            f"{st_tot['g_bks']}/{st_tot['m']} (`{st_tot['g_gap']:.4f}%`, `{st_tot['g_ttb']:.2f}s`) | "
            f"**{st_tot['a_feas']}/{st_tot['m']}** | "
            f"**{st_tot['a_bks']}/{st_tot['m']} (`{st_tot['a_gap']:.4f}%`, `{st_tot['a_ttb']:.2f}s`)** | "
            f"**`{st_tot['win']} / {st_tot['tie']} / {st_tot['lose']}`** ($\\Delta = {-st_tot['saved']:+d}$) |\n\n"
        )

        # Breakdown SilvaUrrutia by N
        a_silva = [r for r in alns_all if r["suite"] == "SilvaUrrutia"]
        g_silva = [r for r in gvns_all if r["suite"] == "SilvaUrrutia"]
        if a_silva and g_silva:
            f.write("## 2. Chi tiết trên Bộ Cỡ lớn `SilvaUrrutia` theo Kích thước $N \\in \\{200, 250, 300, 350, 400\\}$\n\n")
            f.write("| Nhóm quy mô | Số bài | `GVNS` Feas | `GVNS` Opt/BKS (`Gap%`, `TTB`) | **`ALNS 7-Ops` Feas** | **`ALNS 7-Ops` Opt/BKS (`Gap%`, `TTB`)** | `ALNS` Thắng / Hoà / Thua |\n")
            f.write("| :--- | :---: | :---: | :---: | :---: | :---: | :---: |\n")
            for n_val in (200, 250, 300, 350, 400):
                a_n = [r for r in a_silva if int(r["n_customers"]) == n_val]
                g_n = [r for r in g_silva if int(r["n_customers"]) == n_val]
                st = _summarize_pair(a_n, g_n)
                f.write(
                    f"| **N = {n_val}** | {st['m']} | {st['g_feas']}/{st['m']} | "
                    f"{st['g_bks']}/{st['m']} (`{st['g_gap']:.4f}%`, `{st['g_ttb']:.2f}s`) | "
                    f"**{st['a_feas']}/{st['m']}** | "
                    f"**{st['a_bks']}/{st['m']} (`{st['a_gap']:.4f}%`, `{st['a_ttb']:.2f}s`)** | "
                    f"`{st['win']} / {st['tie']} / {st['lose']}` |\n"
                )
            f.write("\n")

        # Breakdown AFG by N ranges
        a_afg = [r for r in alns_all if r["suite"] == "AFG"]
        g_afg = [r for r in gvns_all if r["suite"] == "AFG"]
        if a_afg and g_afg:
            f.write("## 3. Chi tiết trên Bộ Công nghiệp Bất đối xứng `AFG (rbg)` theo Dải kích thước\n\n")
            f.write("| Dải kích thước | Số bài | `GVNS` Feas | `GVNS` Opt/BKS (`Gap%`, `TTB`) | **`ALNS 7-Ops` Feas** | **`ALNS 7-Ops` Opt/BKS (`Gap%`, `TTB`)** | `ALNS` Thắng / Hoà / Thua |\n")
            f.write("| :--- | :---: | :---: | :---: | :---: | :---: | :---: |\n")
            buckets = [
                ("Nhỏ (N <= 50)", lambda n: n <= 50),
                ("Vừa (51 <= N <= 150)", lambda n: 51 <= n <= 150),
                ("Lớn (151 <= N <= 231)", lambda n: n >= 151),
            ]
            for b_label, pred in buckets:
                a_b = [r for r in a_afg if pred(int(r["n_customers"]))]
                g_b = [r for r in g_afg if pred(int(r["n_customers"]))]
                st = _summarize_pair(a_b, g_b)
                f.write(
                    f"| **{b_label}** | {st['m']} | {st['g_feas']}/{st['m']} | "
                    f"{st['g_bks']}/{st['m']} (`{st['g_gap']:.4f}%`, `{st['g_ttb']:.2f}s`) | "
                    f"**{st['a_feas']}/{st['m']}** | "
                    f"**{st['a_bks']}/{st['m']} (`{st['a_gap']:.4f}%`, `{st['a_ttb']:.2f}s`)** | "
                    f"`{st['win']} / {st['tie']} / {st['lose']}` |\n"
                )

    # Combined 465-instance International Summary if classic 290 CSVs exist
    classic_alns = os.path.join(classic_dir, "alns_7ops.csv")
    classic_gvns = os.path.join(classic_dir, "gvns_baseline.csv")
    md_465 = os.path.join(extra_dir, "comparison_all_465_literature_60s.md")
    if os.path.exists(classic_alns) and os.path.exists(classic_gvns):
        with open(classic_alns, "r", encoding="utf-8") as f:
            c_a = list(csv.DictReader(f))
        with open(classic_gvns, "r", encoding="utf-8") as f:
            c_g = list(csv.DictReader(f))
        all_465_a = c_a + alns_all
        all_465_g = c_g + gvns_all

        with open(md_465, "w", encoding="utf-8") as f:
            f.write(f"# Đại Bảng Tổng hợp 465 Bài Benchmark Chuẩn Quốc tế (Budget {time_limit:.0f}s, -j 12)\n\n")
            f.write("| Bộ dữ liệu | Quy mô $N$ | Số bài | `GVNS` Feas | `GVNS` Opt/BKS (`Gap%`) | **`ALNS 7-Ops` Feas** | **`ALNS 7-Ops` Opt/BKS (`Gap%`, `TTB`)** | `ALNS` Thắng / Hoà / Thua |\n")
            f.write("| :--- | :---: | :---: | :---: | :---: | :---: | :---: | :---: |\n")
            suite_meta = [
                ("Dumas", "20..200"),
                ("GendreauDumasExtended", "20..100"),
                ("OhlmannThomas", "150..200"),
                ("AFG", "10..231"),
                ("SilvaUrrutia", "200..400"),
            ]
            for sname, n_range in suite_meta:
                sa = [r for r in all_465_a if r["suite"] == sname]
                sg = [r for r in all_465_g if r["suite"] == sname]
                if not sa or not sg:
                    continue
                st = _summarize_pair(sa, sg)
                f.write(
                    f"| **{sname}** | `{n_range}` | {st['m']} | {st['g_feas']}/{st['m']} | "
                    f"{st['g_bks']}/{st['m']} (`{st['g_gap']:.4f}%`) | "
                    f"**{st['a_feas']}/{st['m']}** | "
                    f"**{st['a_bks']}/{st['m']} (`{st['a_gap']:.4f}%`, `{st['a_ttb']:.2f}s`)** | "
                    f"`{st['win']} / {st['tie']} / {st['lose']}` |\n"
                )
            st_all = _summarize_pair(all_465_a, all_465_g)
            f.write(
                f"| **TỔNG TOÀN BỘ (5 Bộ)** | `10..400` | **{st_all['m']}** | {st_all['g_feas']}/{st_all['m']} | "
                f"{st_all['g_bks']}/{st_all['m']} (`{st_all['g_gap']:.4f}%`) | "
                f"**{st_all['a_feas']}/{st_all['m']}** | "
                f"**{st_all['a_bks']}/{st_all['m']} (`{st_all['a_gap']:.4f}%`, `{st_all['a_ttb']:.2f}s`)** | "
                f"**`{st_all['win']} / {st_all['tie']} / {st_all['lose']}`** |\n"
            )

    log(f"[{datetime.now().strftime('%H:%M:%S')}] [Phase 3 - Summary] Generated '{md_extra}' and '{md_465}'")


def main():
    parser = argparse.ArgumentParser(description="60s Benchmark Runner for AFG (50) & SilvaUrrutia (125): ALNS 7-Ops vs GVNS.")
    parser.add_argument("-t", "--time", type=float, default=60.0, help="Wall-clock budget per instance in seconds (default: 60.0)")
    parser.add_argument("-j", "--jobs", type=int, default=12, help="Parallel worker jobs (default: 12)")
    parser.add_argument("--seed", type=int, default=42, help="Deterministic random seed (default: 42)")
    parser.add_argument("--suites", choices=["all", "AFG", "SilvaUrrutia"], default="all", help="Which suite(s) to run")
    parser.add_argument("--start-phase", type=int, default=1, help="Resume from phase: 1 (ALNS), 2 (GVNS), 3 (Summary only)")
    parser.add_argument("--dry-run", action="store_true", help="Verify binaries, inputs, output folders, and print runtime estimate without running")
    args = parser.parse_args()

    afg_tasks = load_suite_tasks("AFG") if args.suites in ("all", "AFG") else []
    silva_tasks = load_suite_tasks("SilvaUrrutia") if args.suites in ("all", "SilvaUrrutia") else []
    total_cases = len(afg_tasks) + len(silva_tasks)

    for bin_path in ("./build/tsptw", "./baseline/build/gvns_baseline"):
        if not os.path.exists(bin_path):
            raise FileNotFoundError(f"Missing binary: {bin_path}")
    for t in afg_tasks + silva_tasks:
        if not os.path.exists(t["inp"]):
            raise FileNotFoundError(f"Missing input file: {t['inp']}")

    extra_dir = "results/literature_extra_60s"
    classic_dir = "results/literature_closed_60s"
    os.makedirs(extra_dir, exist_ok=True)

    waves_afg = math.ceil(len(afg_tasks) / args.jobs) if afg_tasks else 0
    waves_silva = math.ceil(len(silva_tasks) / args.jobs) if silva_tasks else 0
    est_per_solver_min = ((waves_afg + waves_silva) * args.time) / 60.0
    est_total_min = est_per_solver_min * 2.0

    if args.dry_run:
        print("=" * 100)
        print(f"[DRY-RUN CHECK PASSED] Script ready — NO benchmark started.")
        print(f"  - Binaries verified : ./build/tsptw, ./baseline/build/gvns_baseline")
        print(f"  - AFG tasks         : {len(afg_tasks):3d} instances ({waves_afg} waves @ -j {args.jobs})")
        print(f"  - SilvaUrrutia tasks: {len(silva_tasks):3d} instances ({waves_silva} waves @ -j {args.jobs})")
        print(f"  - Total instances   : {total_cases:3d} instances x 2 solvers (ALNS 7-Ops & GVNS Baseline)")
        print(f"  - Budget & Seed     : {args.time:.1f}s / instance, -j {args.jobs}, seed = {args.seed}")
        print(f"  - Output CSV folder : {extra_dir}/")
        print(f"  - Master live log   : results/benchmark_afg_silva_60s.log")
        print(f"  - Estimated Wall ETA: ~{est_per_solver_min:.1f} min/solver => ~{est_total_min:.1f} minutes total")
        print("=" * 100)
        return

    log, log_f = make_logger("results/benchmark_afg_silva_60s.log")
    t_start = time.perf_counter()

    log("=" * 108)
    log(
        f"[{datetime.now().strftime('%Y-%m-%d %H:%M:%S')}] AFG + SILVAURRUTIA BENCHMARK STARTED "
        f"(Cases={total_cases}, Solvers=ALNS+GVNS, Budget={args.time}s, Jobs={args.jobs}, Seed={args.seed})"
    )
    log("=" * 108)

    # PHASE 1: ALNS 7-Ops
    if args.start_phase <= 1:
        if afg_tasks:
            run_dataset_batch(
                "Phase 1A - ALNS 7-Ops (AFG 50)", "alns", "literature", afg_tasks,
                out_root="data/output/lit_closed/alns",
                log_root=os.path.join(extra_dir, "logs_alns_7ops"),
                csv_path=os.path.join(extra_dir, "afg_alns_7ops.csv"),
                time_limit=args.time, jobs=args.jobs, seed=args.seed, cpsat_py=sys.executable, log=log,
            )
        if silva_tasks:
            run_dataset_batch(
                "Phase 1B - ALNS 7-Ops (SilvaUrrutia 125)", "alns", "literature", silva_tasks,
                out_root="data/output/lit_closed/alns",
                log_root=os.path.join(extra_dir, "logs_alns_7ops"),
                csv_path=os.path.join(extra_dir, "silva_alns_7ops.csv"),
                time_limit=args.time, jobs=args.jobs, seed=args.seed, cpsat_py=sys.executable, log=log,
            )
        write_combined_csv(
            [os.path.join(extra_dir, "afg_alns_7ops.csv"), os.path.join(extra_dir, "silva_alns_7ops.csv")],
            os.path.join(extra_dir, "alns_7ops.csv"),
        )

    # PHASE 2: GVNS Baseline
    if args.start_phase <= 2:
        if afg_tasks:
            run_dataset_batch(
                "Phase 2A - GVNS Baseline (AFG 50)", "gvns", "literature", afg_tasks,
                out_root="data/output/lit_closed/gvns",
                log_root=os.path.join(extra_dir, "logs_gvns"),
                csv_path=os.path.join(extra_dir, "afg_gvns_baseline.csv"),
                time_limit=args.time, jobs=args.jobs, seed=args.seed, cpsat_py=sys.executable, log=log,
            )
        if silva_tasks:
            run_dataset_batch(
                "Phase 2B - GVNS Baseline (SilvaUrrutia 125)", "gvns", "literature", silva_tasks,
                out_root="data/output/lit_closed/gvns",
                log_root=os.path.join(extra_dir, "logs_gvns"),
                csv_path=os.path.join(extra_dir, "silva_gvns_baseline.csv"),
                time_limit=args.time, jobs=args.jobs, seed=args.seed, cpsat_py=sys.executable, log=log,
            )
        write_combined_csv(
            [os.path.join(extra_dir, "afg_gvns_baseline.csv"), os.path.join(extra_dir, "silva_gvns_baseline.csv")],
            os.path.join(extra_dir, "gvns_baseline.csv"),
        )

    # PHASE 3: Unified Summary Reports
    build_afg_silva_summaries(extra_dir, classic_dir, args.time, log)

    elapsed_min = (time.perf_counter() - t_start) / 60.0
    log("=" * 108)
    log(f"[{datetime.now().strftime('%Y-%m-%d %H:%M:%S')}] AFG + SILVAURRUTIA BENCHMARK COMPLETED IN {elapsed_min:.2f} MINUTES!")
    log("=" * 108)
    log_f.close()


if __name__ == "__main__":
    main()
