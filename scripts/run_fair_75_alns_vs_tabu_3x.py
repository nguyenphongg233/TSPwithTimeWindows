import concurrent.futures
import csv
import os
import re
import subprocess
import time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
EXE = os.path.join(ROOT, "build", "tsptw.exe" if os.name == "nt" else "tsptw")
LOG_DIR = os.path.join(ROOT, "results", "logs", "fair_75_3x")
os.makedirs(LOG_DIR, exist_ok=True)


def run_one(name, group, n, tlim, solver_tag, solver_args):
    inp = os.path.join(ROOT, "data", "input", f"{name}.inp")
    outp = os.path.join(LOG_DIR, f"{solver_tag}_{name}.out")
    logp = os.path.join(LOG_DIR, f"{solver_tag}_{name}.log")
    cmd = [EXE, inp, outp] + solver_args + ["-t", str(tlim), "--seed", "42", "--log", logp]
    t0 = time.perf_counter()
    p = subprocess.run(cmd, capture_output=True, text=True, cwd=ROOT)
    wall = time.perf_counter() - t0
    if p.returncode != 0:
        raise RuntimeError(f"{solver_tag} failed on {name} (exit {p.returncode}): {p.stderr.strip()}")
    cost, comp, feas = 0, 0, 0
    parsed = False
    for line in (p.stderr + "\n" + p.stdout).splitlines():
        m = re.match(r"^(\d+) (\d+) ([01])$", line.strip())
        if m:
            cost, comp, feas = int(m.group(1)), int(m.group(2)), int(m.group(3))
            parsed = True
            break
    if not parsed:
        raise RuntimeError(f"Failed to parse output for {solver_tag} on {name}:\n{p.stdout}\n{p.stderr}")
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


def load_csv_by_solver(path):
    by_s = {"alns": {}, "tabu_v6_rr": {}}
    with open(path, "r", encoding="utf-8") as f:
        for r in csv.DictReader(f):
            by_s[r["solver"]][r["instance"]] = {
                "instance": r["instance"],
                "n": int(r["n"]),
                "group": r["group"],
                "time_limit": float(r["time_limit"]),
                "solver": r["solver"],
                "feasible": int(r["feasible"]),
                "travel_cost": int(r["travel_cost"]),
                "completion_time": int(r["completion_time"]),
                "wall_sec": float(r["wall_sec"]),
            }
    return by_s


def main():
    workers = 4
    tasks_spec = []
    for n in [10, 20, 50]:
        for i in range(1, 11):
            tasks_spec.append((f"n{n}_{i:02d}", "small", n, 0.5))
    for n, tl in [(200, 10.0), (500, 15.0), (1000, 30.0)]:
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
        print(f"[{stag}] finished 75 instances in {time.perf_counter() - t0:.1f}s | Feasible={feas_cnt}/75", flush=True)
        all_rows.extend(rows)

    out_csv = os.path.join(ROOT, "results", "fair_same_machine_alns_vs_tabu_3x.csv")
    with open(out_csv, "w", newline="", encoding="utf-8") as f:
        w = csv.DictWriter(f, fieldnames=list(all_rows[0].keys()))
        w.writeheader()
        w.writerows(all_rows)

    by_3x = {"alns": {}, "tabu_v6_rr": {}}
    for r in all_rows:
        by_3x[r["solver"]][r["instance"]] = r

    groups = [
        ("Small (N=10..50, 0.5s)", lambda sp: sp[2] <= 50),
        ("N=200 tight (10s)",      lambda sp: sp[2] == 200 and sp[1] == "tight"),
        ("N=200 med (10s)",        lambda sp: sp[2] == 200 and sp[1] == "med"),
        ("N=200 wide (10s)",       lambda sp: sp[2] == 200 and sp[1] == "wide"),
        ("N=500 tight (15s)",      lambda sp: sp[2] == 500 and sp[1] == "tight"),
        ("N=500 med (15s)",        lambda sp: sp[2] == 500 and sp[1] == "med"),
        ("N=500 wide (15s)",       lambda sp: sp[2] == 500 and sp[1] == "wide"),
        ("N=1000 tight (30s)",     lambda sp: sp[2] == 1000 and sp[1] == "tight"),
        ("N=1000 med (30s)",       lambda sp: sp[2] == 1000 and sp[1] == "med"),
        ("N=1000 wide (30s)",      lambda sp: sp[2] == 1000 and sp[1] == "wide"),
    ]

    print("\n=== FAIR SAME-MACHINE 3x COMPARISON (ALNS 7-Ops vs GRTS-PR V6_RoundRob) ===")
    print(f"{'Group':24s} | {'ALNS Feas(CommonAvg)':>22s} | {'Tabu Feas(CommonAvg)':>22s} | {'Gap(Tabu-ALNS)':>14s}")
    print("-" * 92)
    for gname, pred in groups:
        sub = [sp[0] for sp in tasks_spec if pred(sp)]
        a_cnt = sum(1 for k in sub if by_3x["alns"][k]["feasible"])
        t_cnt = sum(1 for k in sub if by_3x["tabu_v6_rr"][k]["feasible"])
        common = [k for k in sub if by_3x["alns"][k]["feasible"] and by_3x["tabu_v6_rr"][k]["feasible"]]
        a_avg = sum(by_3x["alns"][k]["travel_cost"] for k in common) / len(common) if common else 0.0
        t_avg = sum(by_3x["tabu_v6_rr"][k]["travel_cost"] for k in common) / len(common) if common else 0.0
        gap = (
            sum((by_3x["tabu_v6_rr"][k]["travel_cost"] - by_3x["alns"][k]["travel_cost"]) / by_3x["alns"][k]["travel_cost"] * 100.0 for k in common)
            / len(common)
            if common
            else 0.0
        )
        print(f"{gname:24s} | {a_cnt:2d}/{len(sub):<2d} ({a_avg:10.1f})   | {t_cnt:2d}/{len(sub):<2d} ({t_avg:10.1f})   | {gap:+13.3f}%")

    common_all = [sp[0] for sp in tasks_spec if by_3x["alns"][sp[0]]["feasible"] and by_3x["tabu_v6_rr"][sp[0]]["feasible"]]
    wins = sum(1 for k in common_all if by_3x["tabu_v6_rr"][k]["travel_cost"] < by_3x["alns"][k]["travel_cost"])
    ties = sum(1 for k in common_all if by_3x["tabu_v6_rr"][k]["travel_cost"] == by_3x["alns"][k]["travel_cost"])
    losses = sum(1 for k in common_all if by_3x["tabu_v6_rr"][k]["travel_cost"] > by_3x["alns"][k]["travel_cost"])
    mean_gap = sum((by_3x["tabu_v6_rr"][k]["travel_cost"] - by_3x["alns"][k]["travel_cost"]) / by_3x["alns"][k]["travel_cost"] * 100.0 for k in common_all) / len(common_all)
    infeas_t = [sp[0] for sp in tasks_spec if not by_3x["tabu_v6_rr"][sp[0]]["feasible"]]
    infeas_a = [sp[0] for sp in tasks_spec if not by_3x["alns"][sp[0]]["feasible"]]
    print(f"\n3x Common Feasible: {len(common_all)}/75 | Tabu Wins={wins}, Ties={ties}, Losses={losses} | Mean Gap={mean_gap:+.3f}%")
    print(f"ALNS Infeasible: {infeas_a}")
    print(f"Tabu Infeasible: {infeas_t}")
    win_list = [k for k in common_all if by_3x["tabu_v6_rr"][k]["travel_cost"] < by_3x["alns"][k]["travel_cost"]]
    if win_list:
        print("Tabu Wins detail:")
        for k in win_list:
            ca = by_3x["alns"][k]["travel_cost"]
            ct = by_3x["tabu_v6_rr"][k]["travel_cost"]
            print(f"  - {k}: Tabu={ct} vs ALNS={ca} (diff={ct - ca})")

    csv_1x = os.path.join(ROOT, "results", "fair_same_machine_alns_vs_tabu.csv")
    if os.path.exists(csv_1x):
        by_1x = load_csv_by_solver(csv_1x)
        print("\n=== 1x vs 3x SCALING SUMMARY ===")
        print(
            f"{'Group':24s} | {'ALNS 1x->3x (Gain%)':>22s} | {'Tabu Feas':>9s} | {'Tabu 1x->3x (Gain%)':>22s} | {'Gap 1x->3x':>16s} | {'W/T/L 1x->3x':>15s}"
        )
        print("-" * 124)
        for gname, pred in groups:
            sub = [sp[0] for sp in tasks_spec if pred(sp)]
            # ALNS scaling on instances feasible in both 1x and 3x
            a_both = [k for k in sub if by_1x["alns"][k]["feasible"] and by_3x["alns"][k]["feasible"]]
            a_1x = sum(by_1x["alns"][k]["travel_cost"] for k in a_both) / len(a_both)
            a_3x = sum(by_3x["alns"][k]["travel_cost"] for k in a_both) / len(a_both)
            a_pct = (a_3x - a_1x) / a_1x * 100.0

            # Tabu scaling on instances feasible in both 1x and 3x
            t_f1 = sum(1 for k in sub if by_1x["tabu_v6_rr"][k]["feasible"])
            t_f3 = sum(1 for k in sub if by_3x["tabu_v6_rr"][k]["feasible"])
            t_both = [k for k in sub if by_1x["tabu_v6_rr"][k]["feasible"] and by_3x["tabu_v6_rr"][k]["feasible"]]
            t_1x = sum(by_1x["tabu_v6_rr"][k]["travel_cost"] for k in t_both) / len(t_both)
            t_3x = sum(by_3x["tabu_v6_rr"][k]["travel_cost"] for k in t_both) / len(t_both)
            t_pct = (t_3x - t_1x) / t_1x * 100.0

            # Gap 1x vs 3x (each on common feasible within that run)
            c1 = [k for k in sub if by_1x["alns"][k]["feasible"] and by_1x["tabu_v6_rr"][k]["feasible"]]
            c3 = [k for k in sub if by_3x["alns"][k]["feasible"] and by_3x["tabu_v6_rr"][k]["feasible"]]
            g1 = sum((by_1x["tabu_v6_rr"][k]["travel_cost"] - by_1x["alns"][k]["travel_cost"]) / by_1x["alns"][k]["travel_cost"] * 100.0 for k in c1) / len(c1)
            g3 = sum((by_3x["tabu_v6_rr"][k]["travel_cost"] - by_3x["alns"][k]["travel_cost"]) / by_3x["alns"][k]["travel_cost"] * 100.0 for k in c3) / len(c3)

            w1 = sum(1 for k in c1 if by_1x["tabu_v6_rr"][k]["travel_cost"] < by_1x["alns"][k]["travel_cost"])
            ti1 = sum(1 for k in c1 if by_1x["tabu_v6_rr"][k]["travel_cost"] == by_1x["alns"][k]["travel_cost"])
            l1 = sum(1 for k in c1 if by_1x["tabu_v6_rr"][k]["travel_cost"] > by_1x["alns"][k]["travel_cost"])

            w3 = sum(1 for k in c3 if by_3x["tabu_v6_rr"][k]["travel_cost"] < by_3x["alns"][k]["travel_cost"])
            ti3 = sum(1 for k in c3 if by_3x["tabu_v6_rr"][k]["travel_cost"] == by_3x["alns"][k]["travel_cost"])
            l3 = sum(1 for k in c3 if by_3x["tabu_v6_rr"][k]["travel_cost"] > by_3x["alns"][k]["travel_cost"])

            print(
                f"{gname:24s} | {a_1x:7.0f}->{a_3x:7.0f} ({a_pct:+6.2f}%) | {t_f1}/{len(sub)}->{t_f3}/{len(sub)} | "
                f"{t_1x:7.0f}->{t_3x:7.0f} ({t_pct:+6.2f}%) | {g1:+6.3f}%->{g3:+6.3f}% | {w1}/{ti1}/{l1} -> {w3}/{ti3}/{l3}"
            )

        # Overall 1x vs 3x across common feasible in each run + common across both runs
        all_keys = [sp[0] for sp in tasks_spec]
        a_both_all = [k for k in all_keys if by_1x["alns"][k]["feasible"] and by_3x["alns"][k]["feasible"]]
        t_both_all = [k for k in all_keys if by_1x["tabu_v6_rr"][k]["feasible"] and by_3x["tabu_v6_rr"][k]["feasible"]]
        a_gain_all = sum((by_3x["alns"][k]["travel_cost"] - by_1x["alns"][k]["travel_cost"]) / by_1x["alns"][k]["travel_cost"] * 100.0 for k in a_both_all) / len(a_both_all)
        t_gain_all = sum((by_3x["tabu_v6_rr"][k]["travel_cost"] - by_1x["tabu_v6_rr"][k]["travel_cost"]) / by_1x["tabu_v6_rr"][k]["travel_cost"] * 100.0 for k in t_both_all) / len(t_both_all)

        c1_all = [k for k in all_keys if by_1x["alns"][k]["feasible"] and by_1x["tabu_v6_rr"][k]["feasible"]]
        c3_all = [k for k in all_keys if by_3x["alns"][k]["feasible"] and by_3x["tabu_v6_rr"][k]["feasible"]]
        g1_all = sum((by_1x["tabu_v6_rr"][k]["travel_cost"] - by_1x["alns"][k]["travel_cost"]) / by_1x["alns"][k]["travel_cost"] * 100.0 for k in c1_all) / len(c1_all)
        g3_all = sum((by_3x["tabu_v6_rr"][k]["travel_cost"] - by_3x["alns"][k]["travel_cost"]) / by_3x["alns"][k]["travel_cost"] * 100.0 for k in c3_all) / len(c3_all)

        # Also compare 1x vs 3x strictly on the 73 instances feasible in BOTH 1x and 3x
        c73 = [k for k in c1_all if by_3x["alns"][k]["feasible"] and by_3x["tabu_v6_rr"][k]["feasible"]]
        g3_on_73 = sum((by_3x["tabu_v6_rr"][k]["travel_cost"] - by_3x["alns"][k]["travel_cost"]) / by_3x["alns"][k]["travel_cost"] * 100.0 for k in c73) / len(c73)

        print(f"\nOverall ALNS avg per-instance cost change (75/75): {a_gain_all:+.3f}%")
        print(f"Overall Tabu avg per-instance cost change (73/73 common in 1x&3x): {t_gain_all:+.3f}%")
        print(f"Overall Gap 1x ({len(c1_all)}/75): {g1_all:+.3f}% -> Gap 3x ({len(c3_all)}/75): {g3_all:+.3f}% (on same 73: {g3_on_73:+.3f}%)")


if __name__ == "__main__":
    main()
