import concurrent.futures
import csv
import os
import re
import subprocess
import sys
import time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
EXE = os.path.join(ROOT, "build", "tsptw.exe" if os.name == "nt" else "tsptw")
LOG_DIR = os.path.join(ROOT, "results", "logs", "tabu_eval")
os.makedirs(LOG_DIR, exist_ok=True)


def run_one(name, group, n, tlim, preset=None):
    inp = os.path.join(ROOT, "data", "input", f"{name}.inp")
    tag = preset if preset else "v5"
    outp = os.path.join(LOG_DIR, f"{tag}_{name}.out")
    logp = os.path.join(LOG_DIR, f"{tag}_{name}.log")
    cmd = [EXE, inp, outp, "tabu", "-t", str(tlim), "--seed", "42", "--log", logp]
    if preset:
        cmd.append(f"--tabu-{preset}")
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
        "group": group,
        "preset": tag,
        "feasible": feas,
        "travel_cost": cost,
        "completion_time": comp,
        "time_limit": tlim,
        "runtime_sec": round(wall, 3),
        "ttb_sec": round(ttb, 4),
        "iters": iters,
        "escapes": esc,
        "ejections": ej,
        "pr": pr,
    }


def main():
    workers = 4
    # 1) Full 75-instance benchmark (small=0.5s, n200=3s, n500=6s, n1000=15s)
    tasks_75 = []
    for n in [10, 20, 50]:
        for i in range(1, 11):
            tasks_75.append((f"n{n}_{i:02d}", "small", n, 0.5, None))
    for n, tl in [(200, 3.0), (500, 6.0), (1000, 15.0)]:
        for tp in ["tight", "med", "wide"]:
            for i in range(1, 6):
                tasks_75.append((f"n{n}_{tp}_{i:02d}", tp, n, tl, None))

    t_start = time.perf_counter()
    with concurrent.futures.ThreadPoolExecutor(max_workers=workers) as ex:
        res_75 = list(ex.map(lambda a: run_one(*a), tasks_75))

    csv75 = os.path.join(ROOT, "results", "tabu_75_benchmark.csv")
    with open(csv75, "w", newline="", encoding="utf-8") as f:
        w = csv.DictWriter(f, fieldnames=list(res_75[0].keys()))
        w.writeheader()
        w.writerows(res_75)
    feas_75 = sum(r["feasible"] for r in res_75)
    print(f"75-bench done in {time.perf_counter() - t_start:.1f}s | Feasible={feas_75}/75")

    # 2) Ablation V1..V5 across 10 representative instances (N=50..1000)
    abl_instances = [
        ("n50_08", "small", 50, 1.0),
        ("n200_tight_01", "tight", 200, 3.0),
        ("n200_med_01", "med", 200, 3.0),
        ("n200_wide_01", "wide", 200, 3.0),
        ("n500_tight_01", "tight", 500, 5.0),
        ("n500_med_01", "med", 500, 5.0),
        ("n500_wide_01", "wide", 500, 5.0),
        ("n1000_tight_01", "tight", 1000, 8.0),
        ("n1000_med_01", "med", 1000, 12.0),
        ("n1000_wide_01", "wide", 1000, 12.0),
    ]
    tasks_abl = []
    for name, grp, n, tl in abl_instances:
        for v in ["v1", "v2", "v3", "v4", "v5"]:
            tasks_abl.append((name, grp, n, tl, v))

    t_abl = time.perf_counter()
    with concurrent.futures.ThreadPoolExecutor(max_workers=workers) as ex:
        res_abl = list(ex.map(lambda a: run_one(*a), tasks_abl))

    csv_abl = os.path.join(ROOT, "results", "tabu_ablation_v1_v5.csv")
    with open(csv_abl, "w", newline="", encoding="utf-8") as f:
        w = csv.DictWriter(f, fieldnames=list(res_abl[0].keys()))
        w.writeheader()
        w.writerows(res_abl)
    print(f"Ablation V1..V5 done in {time.perf_counter() - t_abl:.1f}s | rows={len(res_abl)}")


if __name__ == "__main__":
    main()
