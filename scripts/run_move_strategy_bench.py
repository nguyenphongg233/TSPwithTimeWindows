import concurrent.futures
import csv
import os
import re
import subprocess
import time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
EXE = os.path.join(ROOT, "build", "tsptw.exe" if os.name == "nt" else "tsptw")
LOG_DIR = os.path.join(ROOT, "results", "logs", "move_strat")
os.makedirs(LOG_DIR, exist_ok=True)


def run_one(name, n, tlim, label, extra_flags):
    inp = os.path.join(ROOT, "data", "input", f"{name}.inp")
    outp = os.path.join(LOG_DIR, f"{label}_{name}.out")
    logp = os.path.join(LOG_DIR, f"{label}_{name}.log")
    cmd = [EXE, inp, outp, "tabu", "-t", str(tlim), "--seed", "42", "--log", logp] + extra_flags
    t0 = time.perf_counter()
    p = subprocess.run(cmd, capture_output=True, text=True, cwd=ROOT)
    wall = time.perf_counter() - t0
    cost, comp, feas = 0, 0, 0
    for line in (p.stderr + "\n" + p.stdout).splitlines():
        m = re.match(r"^(\d+) (\d+) ([01])$", line.strip())
        if m:
            cost, comp, feas = int(m.group(1)), int(m.group(2)), int(m.group(3))
            break
    iters, ttb, esc, ej, pr = 0, tlim, 0, 0, 0
    if os.path.exists(logp):
        with open(logp, "r", encoding="utf-8") as f:
            lines = f.read().splitlines()
        if lines and lines[-1].startswith("# summary:"):
            s = lines[-1]

            def grab(k, cast=int):
                mm = re.search(rf"{k}=([0-9.]+)", s)
                return cast(mm.group(1)) if mm else 0

            iters = grab("total_iters", int)
            ttb = grab("best_time", float)
            esc = grab("escapes", int)
            ej = grab("ejections", int)
            pr = grab("path_relinkings", int)
    return {
        "instance": name,
        "n": n,
        "time_limit": tlim,
        "strategy": label,
        "feasible": feas,
        "travel_cost": cost,
        "ttb_sec": round(ttb, 4),
        "iters": iters,
        "escapes": esc,
        "ejections": ej,
        "pr": pr,
        "wall_sec": round(wall, 3),
    }


def main():
    instances = [
        ("n200_wide_01", 200, 3.0),
        ("n200_wide_02", 200, 3.0),
        ("n200_wide_03", 200, 3.0),
        ("n500_med_01",  500, 6.0),
        ("n500_wide_01", 500, 6.0),
        ("n500_wide_02", 500, 6.0),
        ("n500_wide_03", 500, 6.0),
        ("n1000_med_01", 1000, 12.0),
        ("n1000_wide_01", 1000, 12.0),
        ("n1000_wide_02", 1000, 12.0),
    ]
    configs = [
        ("V5_Base",     ["--tabu-v5"]),
        ("V6_Union",    ["--tabu-v6", "--move-strat", "all"]),
        ("V6_RoundRob", ["--tabu-v6", "--move-strat", "rr"]),
        ("V6_TokenRing",["--tabu-v6", "--move-strat", "ring"]),
    ]

    tasks = []
    for name, n, tl in instances:
        for lbl, flags in configs:
            tasks.append((name, n, tl, lbl, flags))

    t0 = time.perf_counter()
    with concurrent.futures.ThreadPoolExecutor(max_workers=4) as ex:
        rows = list(ex.map(lambda a: run_one(*a), tasks))

    out_csv = os.path.join(ROOT, "results", "tabu_move_strategy_comparison.csv")
    with open(out_csv, "w", newline="", encoding="utf-8") as f:
        w = csv.DictWriter(f, fieldnames=list(rows[0].keys()))
        w.writeheader()
        w.writerows(rows)

    # Load ALNS 60s reference for gap calculation
    alns = {}
    with open(os.path.join(ROOT, "results", "generated_60s", "alns_7ops.csv"), encoding="utf-8") as f:
        for r in csv.DictReader(f):
            alns[r["instance"]] = int(r["travel_cost"])

    print(f"Done in {time.perf_counter() - t0:.1f}s\n")
    by_inst = {}
    for r in rows:
        by_inst.setdefault(r["instance"], {})[r["strategy"]] = r

    hdr = f"{'Instance':15s} | {'V5_Base':>14s} | {'V6_Union':>14s} | {'V6_RoundRob':>14s} | {'V6_TokenRing':>14s} | {'ALNS(60s)':>9s}"
    print(hdr)
    print("-" * len(hdr))
    sums = {c[0]: [0, 0, 0.0, 0] for c in configs}  # feas, cost_sum, gap_sum, iter_sum
    for name, _, _ in instances:
        parts = [f"{name:15s}"]
        for lbl, _ in configs:
            r = by_inst[name][lbl]
            if r["feasible"]:
                gap = (r["travel_cost"] - alns[name]) / alns[name] * 100.0
                sums[lbl][0] += 1
                sums[lbl][1] += r["travel_cost"]
                sums[lbl][2] += gap
                sums[lbl][3] += r["iters"]
                parts.append(f"{r['travel_cost']:6d}({r['iters']:4d})")
            else:
                sums[lbl][3] += r["iters"]
                parts.append(f"{'FAIL':>6s}({r['iters']:4d})")
        parts.append(f"{alns[name]:9d}")
        print(" | ".join(parts))

    print("\n=== SUMMARY ===")
    for lbl, _ in configs:
        f_cnt, c_sum, g_sum, it_sum = sums[lbl]
        avg_c = c_sum / f_cnt if f_cnt else 0
        avg_g = g_sum / f_cnt if f_cnt else 0
        print(f"{lbl:13s} | Feas={f_cnt:2d}/10 | AvgCost={avg_c:8.1f} | AvgGapVsALNS(60s)={avg_g:+.3f}% | TotalIters={it_sum}")


if __name__ == "__main__":
    main()
