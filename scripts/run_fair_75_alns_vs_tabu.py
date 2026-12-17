import concurrent.futures
import csv
import os
import platform
import re
import subprocess
import time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
EXE = os.path.join(ROOT, "build", "tsptw.exe" if os.name == "nt" else "tsptw")
LOG_DIR = os.path.join(ROOT, "results", "logs", "fair_75")
os.makedirs(LOG_DIR, exist_ok=True)


def run_one(name, group, n, tlim, solver_tag, solver_args):
    inp = os.path.join(ROOT, "data", "input", f"{name}.inp")
    outp = os.path.join(LOG_DIR, f"{solver_tag}_{name}.out")
    logp = os.path.join(LOG_DIR, f"{solver_tag}_{name}.log")
    cmd = [EXE, inp, outp] + solver_args + ["-t", str(tlim), "--seed", "42", "--log", logp]
    t0 = time.perf_counter()
    p = subprocess.run(cmd, capture_output=True, text=True, cwd=ROOT)
    wall = time.perf_counter() - t0
    cost, comp, feas = 0, 0, 0
    for line in (p.stderr + "\n" + p.stdout).splitlines():
        m = re.match(r"^(\d+) (\d+) ([01])$", line.strip())
        if m:
            cost, comp, feas = int(m.group(1)), int(m.group(2)), int(m.group(3))
            break
    return {
        "instance": name,
        "n": n,
        "group": group,
        "time_limit": tlim,
        "solver": solver_tag,
        "feasible": feas,
        "travel_cost": cost,
        "completion_time": comp,
        "wall_sec": round(wall, 3),
    }


def main():
    workers = 4
    tasks_spec = []
    for n in [10, 20, 50]:
        for i in range(1, 11):
            tasks_spec.append((f"n{n}_{i:02d}", "small", n, 0.5))
    for n, tl in [(200, 3.0), (500, 5.0), (1000, 10.0)]:
        for tp in ["tight", "med", "wide"]:
            for i in range(1, 6):
                tasks_spec.append((f"n{n}_{tp}_{i:02d}", tp, n, tl))

    solvers = [
        ("alns", ["alns"]),
        ("tabu_v6_rr", ["tabu", "--tabu-v6", "--move-strat", "rr"]),
    ]

    all_rows = []
    for stag, sargs in solvers:
        t0 = time.perf_counter()
        with concurrent.futures.ThreadPoolExecutor(max_workers=workers) as ex:
            rows = list(ex.map(lambda sp: run_one(sp[0], sp[1], sp[2], sp[3], stag, sargs), tasks_spec))
        feas_cnt = sum(r["feasible"] for r in rows)
        print(f"[{stag}] finished 75 instances in {time.perf_counter() - t0:.1f}s | Feasible={feas_cnt}/75")
        all_rows.extend(rows)

    out_csv = os.path.join(ROOT, "results", "fair_same_machine_alns_vs_tabu.csv")
    with open(out_csv, "w", newline="", encoding="utf-8") as f:
        w = csv.DictWriter(f, fieldnames=list(all_rows[0].keys()))
        w.writeheader()
        w.writerows(all_rows)

    # Summarize head-to-head
    by_s = {"alns": {}, "tabu_v6_rr": {}}
    for r in all_rows:
        by_s[r["solver"]][r["instance"]] = r

    groups = [
        ("Small (N=10..50, 0.5s)", lambda sp: sp[2] <= 50),
        ("N=200 tight (3s)",       lambda sp: sp[2] == 200 and sp[1] == "tight"),
        ("N=200 med (3s)",         lambda sp: sp[2] == 200 and sp[1] == "med"),
        ("N=200 wide (3s)",        lambda sp: sp[2] == 200 and sp[1] == "wide"),
        ("N=500 tight (5s)",       lambda sp: sp[2] == 500 and sp[1] == "tight"),
        ("N=500 med (5s)",         lambda sp: sp[2] == 500 and sp[1] == "med"),
        ("N=500 wide (5s)",        lambda sp: sp[2] == 500 and sp[1] == "wide"),
        ("N=1000 tight (10s)",     lambda sp: sp[2] == 1000 and sp[1] == "tight"),
        ("N=1000 med (10s)",       lambda sp: sp[2] == 1000 and sp[1] == "med"),
        ("N=1000 wide (10s)",      lambda sp: sp[2] == 1000 and sp[1] == "wide"),
    ]

    print("\n=== FAIR SAME-MACHINE COMPARISON (ALNS 7-Ops vs GRTS-PR V6_RoundRob) ===")
    print(f"{'Group':24s} | {'ALNS Feas(Avg)':>18s} | {'Tabu Feas(Avg)':>18s} | {'Gap(Tabu-ALNS)':>14s}")
    print("-" * 82)
    for gname, pred in groups:
        sub = [sp[0] for sp in tasks_spec if pred(sp)]
        a_ok = [by_s["alns"][k]["travel_cost"] for k in sub if by_s["alns"][k]["feasible"]]
        t_ok = [by_s["tabu_v6_rr"][k]["travel_cost"] for k in sub if by_s["tabu_v6_rr"][k]["feasible"]]
        a_avg = sum(a_ok) / len(a_ok) if a_ok else 0.0
        t_avg = sum(t_ok) / len(t_ok) if t_ok else 0.0
        common = [k for k in sub if by_s["alns"][k]["feasible"] and by_s["tabu_v6_rr"][k]["feasible"]]
        gap = (
            sum((by_s["tabu_v6_rr"][k]["travel_cost"] - by_s["alns"][k]["travel_cost"]) / by_s["alns"][k]["travel_cost"] * 100.0 for k in common) / len(common)
            if common else 0.0
        )
        print(f"{gname:24s} | {len(a_ok):2d}/{len(sub):<2d} ({a_avg:8.1f}) | {len(t_ok):2d}/{len(sub):<2d} ({t_avg:8.1f}) | {gap:+13.3f}%")

    common_all = [sp[0] for sp in tasks_spec if by_s["alns"][sp[0]]["feasible"] and by_s["tabu_v6_rr"][sp[0]]["feasible"]]
    wins = sum(1 for k in common_all if by_s["tabu_v6_rr"][k]["travel_cost"] < by_s["alns"][k]["travel_cost"])
    ties = sum(1 for k in common_all if by_s["tabu_v6_rr"][k]["travel_cost"] == by_s["alns"][k]["travel_cost"])
    losses = sum(1 for k in common_all if by_s["tabu_v6_rr"][k]["travel_cost"] > by_s["alns"][k]["travel_cost"])
    mean_gap = sum((by_s["tabu_v6_rr"][k]["travel_cost"] - by_s["alns"][k]["travel_cost"]) / by_s["alns"][k]["travel_cost"] * 100.0 for k in common_all) / len(common_all)
    infeas_t = [sp[0] for sp in tasks_spec if not by_s["tabu_v6_rr"][sp[0]]["feasible"]]
    infeas_a = [sp[0] for sp in tasks_spec if not by_s["alns"][sp[0]]["feasible"]]
    print(f"\nCommon Feasible: {len(common_all)}/75 | Tabu Wins={wins}, Ties={ties}, Losses={losses} | Mean Gap={mean_gap:+.3f}%")
    print(f"ALNS Infeasible: {infeas_a}")
    print(f"Tabu Infeasible: {infeas_t}")


if __name__ == "__main__":
    main()
