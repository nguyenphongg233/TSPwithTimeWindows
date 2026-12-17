"""
Group 1.3: Exact Mixed-Integer Linear Programming (MILP) solver for Open-TSPTW (`open_travel_v2`).

Formulation (Tight Big-M MTZ for Open-TSPTW):
  - Binary arc variables x[i, j] created only for compatible arcs:
      e[i] + s[i] + t[i, j] + s[j] <= l[j]
  - Continuous finish-time variables f[i] in [e[i] + s[i], l[i]] for i = 1..N (f[0] = 0).
  - Degree constraints:
      sum_i x[i, j] == 1   (j = 1..N)
      sum_j x[i, j] <= 1   (i = 1..N, open path)
      sum_j x[0, j] == 1   (leave depot once)
  - Tight Big-M time-window & subtour-elimination constraints:
      f[j] - f[i] - M[i, j] * x[i, j] >= t[i, j] + s[j] - M[i, j]
      where M[i, j] = max(0, l[i] + t[i, j] - e[j]).
  - Objective:
      min sum_{(i, j)} t[i, j] * x[i, j]

Backends (auto-detected):
  1. scipy.optimize.milp (HiGHS)  -- preferred open-source MILP engine
  2. ortools.linear_solver (SCIP/CBC)
  3. pulp (CBC)
"""

import concurrent.futures
import math
import os
import sys
import time


def _parse_instance(input_data):
    n = input_data[0]
    idx = 1
    e = [0] * (n + 1)
    l = [0] * (n + 1)
    s = [0] * (n + 1)
    for i in range(1, n + 1):
        e[i] = input_data[idx]
        l[i] = input_data[idx + 1]
        s[i] = input_data[idx + 2]
        idx += 3

    travel = [[0] * (n + 1) for _ in range(n + 1)]
    for i in range(n + 1):
        row_offset = idx + i * (n + 1)
        for j in range(n + 1):
            travel[i][j] = input_data[row_offset + j]

    arcs = []
    for i in range(n + 1):
        ei_si = e[i] + s[i]
        for j in range(1, n + 1):
            if i == j:
                continue
            c = travel[i][j]
            if ei_si + c + s[j] <= l[j]:
                arcs.append((i, j, c))

    return n, e, l, s, travel, arcs


def _reconstruct_and_verify(n, e, l, s, travel, selected_arcs):
    nxt_map = {}
    for i, j in selected_arcs:
        nxt_map[i] = j

    route = []
    curr = 0
    seen = set()
    for _ in range(n):
        if curr not in nxt_map:
            return False, [], 0, 0
        nxt = nxt_map[curr]
        if nxt < 1 or nxt > n or nxt in seen:
            return False, [], 0, 0
        seen.add(nxt)
        route.append(nxt)
        curr = nxt

    cur_time = 0
    total_cost = 0
    prev = 0
    for node in route:
        c = travel[prev][node]
        total_cost += c
        arr = cur_time + c
        start = arr if arr > e[node] else e[node]
        fin = start + s[node]
        if fin > l[node]:
            return False, [], 0, 0
        cur_time = fin
        prev = node

    return True, route, total_cost, cur_time


def _solve_scipy_highs(n, e, l, s, travel, arcs, time_limit):
    import numpy as np
    from scipy.optimize import Bounds, LinearConstraint, milp
    from scipy.sparse import csc_matrix

    num_arcs = len(arcs)
    need_mtz_order = any(i > 0 and cost + s[j] <= 0 for (i, j, cost) in arcs)
    num_vars = num_arcs + n + (n if need_mtz_order else 0)  # [x_0..x_{A-1}, f_1..f_n, (u_1..u_n)]

    c_obj = np.zeros(num_vars, dtype=float)
    integrality = np.zeros(num_vars, dtype=int)
    lb = np.zeros(num_vars, dtype=float)
    ub = np.zeros(num_vars, dtype=float)

    for k, (i, j, cost) in enumerate(arcs):
        c_obj[k] = float(cost)
        integrality[k] = 1
        lb[k] = 0.0
        ub[k] = 1.0

    for i in range(1, n + 1):
        vi = num_arcs + (i - 1)
        if e[i] + s[i] > l[i]:
            return "NOT_FEASIBLE", 0, 0, 0, []
        lb[vi] = float(e[i] + s[i])
        ub[vi] = float(l[i])
        if need_mtz_order:
            ui = num_arcs + n + (i - 1)
            lb[ui] = 1.0
            ub[ui] = float(n)

    rows = []
    cols = []
    vals = []
    con_lb = []
    con_ub = []
    row_id = 0

    in_arcs = [[] for _ in range(n + 1)]
    out_arcs = [[] for _ in range(n + 1)]
    for k, (i, j, _cost) in enumerate(arcs):
        out_arcs[i].append(k)
        in_arcs[j].append(k)

    # 1. Depot out-degree == 1
    if not out_arcs[0]:
        return "NOT_FEASIBLE", 0, 0, 0, []
    for k in out_arcs[0]:
        rows.append(row_id)
        cols.append(k)
        vals.append(1.0)
    con_lb.append(1.0)
    con_ub.append(1.0)
    row_id += 1

    # 2. Customer in-degree == 1 and out-degree <= 1
    for j in range(1, n + 1):
        if not in_arcs[j]:
            return "NOT_FEASIBLE", 0, 0, 0, []
        for k in in_arcs[j]:
            rows.append(row_id)
            cols.append(k)
            vals.append(1.0)
        con_lb.append(1.0)
        con_ub.append(1.0)
        row_id += 1

        if out_arcs[j]:
            for k in out_arcs[j]:
                rows.append(row_id)
                cols.append(k)
                vals.append(1.0)
            con_lb.append(0.0)
            con_ub.append(1.0)
            row_id += 1

    # 3. Tight Big-M time-window & subtour-elimination constraints
    for k, (i, j, cost) in enumerate(arcs):
        fj_idx = num_arcs + (j - 1)
        if i == 0:
            big_m = max(0, cost - e[j])
            if big_m > 0:
                rows.extend([row_id, row_id])
                cols.extend([fj_idx, k])
                vals.extend([1.0, -float(big_m)])
                con_lb.append(float(cost + s[j] - big_m))
                con_ub.append(np.inf)
                row_id += 1
        else:
            fi_idx = num_arcs + (i - 1)
            big_m = max(0, l[i] + cost - e[j])
            rows.extend([row_id, row_id, row_id])
            cols.extend([fj_idx, fi_idx, k])
            vals.extend([1.0, -1.0, -float(big_m)])
            con_lb.append(float(cost + s[j] - big_m))
            con_ub.append(np.inf)
            row_id += 1
            if need_mtz_order:
                ui_idx = num_arcs + n + (i - 1)
                uj_idx = num_arcs + n + (j - 1)
                rows.extend([row_id, row_id, row_id])
                cols.extend([uj_idx, ui_idx, k])
                vals.extend([1.0, -1.0, -float(n)])
                con_lb.append(float(1 - n))
                con_ub.append(np.inf)
                row_id += 1

    A = csc_matrix((vals, (rows, cols)), shape=(row_id, num_vars))
    constraints = LinearConstraint(A, np.array(con_lb), np.array(con_ub))
    bounds = Bounds(lb, ub)

    res = milp(
        c=c_obj,
        integrality=integrality,
        bounds=bounds,
        constraints=constraints,
        options={"time_limit": max(0.1, float(time_limit)), "disp": False},
    )

    if res.x is None:
        return "NOT_FEASIBLE", 0, 0, 0, []

    selected = [(arcs[k][0], arcs[k][1]) for k in range(num_arcs) if res.x[k] > 0.5]
    ok, route, cost, comp_time = _reconstruct_and_verify(n, e, l, s, travel, selected)
    if not ok:
        return "NOT_FEASIBLE", 0, 0, 0, []

    tag = "OPTIMAL" if res.status == 0 else "FEASIBLE"
    raw_bound = getattr(res, "mip_dual_bound", None)
    best_bound = int(round(raw_bound)) if (raw_bound is not None and math.isfinite(raw_bound)) else cost
    return tag, cost, comp_time, best_bound, route


def _solve_ortools_milp(n, e, l, s, travel, arcs, time_limit):
    from ortools.linear_solver import pywraplp

    solver = pywraplp.Solver.CreateSolver("SCIP")
    if solver is None:
        solver = pywraplp.Solver.CreateSolver("CBC")
    if solver is None:
        raise RuntimeError("No OR-Tools MILP backend (SCIP/CBC) available")

    solver.SetTimeLimit(int(max(100, float(time_limit) * 1000.0)))

    need_mtz_order = any(i > 0 and cost + s[j] <= 0 for (i, j, cost) in arcs)
    x = [solver.BoolVar(f"x_{i}_{j}") for (i, j, _c) in arcs]
    f = [None] * (n + 1)
    u = [None] * (n + 1) if need_mtz_order else None
    for i in range(1, n + 1):
        if e[i] + s[i] > l[i]:
            return "NOT_FEASIBLE", 0, 0, 0, []
        f[i] = solver.NumVar(float(e[i] + s[i]), float(l[i]), f"f_{i}")
        if need_mtz_order:
            u[i] = solver.NumVar(1.0, float(n), f"u_{i}")

    in_arcs = [[] for _ in range(n + 1)]
    out_arcs = [[] for _ in range(n + 1)]
    for k, (i, j, _c) in enumerate(arcs):
        out_arcs[i].append(k)
        in_arcs[j].append(k)

    if not out_arcs[0]:
        return "NOT_FEASIBLE", 0, 0, 0, []
    solver.Add(sum(x[k] for k in out_arcs[0]) == 1)

    for j in range(1, n + 1):
        if not in_arcs[j]:
            return "NOT_FEASIBLE", 0, 0, 0, []
        solver.Add(sum(x[k] for k in in_arcs[j]) == 1)
        if out_arcs[j]:
            solver.Add(sum(x[k] for k in out_arcs[j]) <= 1)

    for k, (i, j, cost) in enumerate(arcs):
        if i == 0:
            big_m = max(0, cost - e[j])
            if big_m > 0:
                solver.Add(f[j] - big_m * x[k] >= cost + s[j] - big_m)
        else:
            big_m = max(0, l[i] + cost - e[j])
            solver.Add(f[j] - f[i] - big_m * x[k] >= cost + s[j] - big_m)
            if need_mtz_order:
                solver.Add(u[j] - u[i] - float(n) * x[k] >= float(1 - n))

    solver.Minimize(sum(arcs[k][2] * x[k] for k in range(len(arcs))))
    status = solver.Solve()

    if status not in (pywraplp.Solver.OPTIMAL, pywraplp.Solver.FEASIBLE):
        return "NOT_FEASIBLE", 0, 0, 0, []

    selected = [(arcs[k][0], arcs[k][1]) for k in range(len(arcs)) if x[k].solution_value() > 0.5]
    ok, route, cost, comp_time = _reconstruct_and_verify(n, e, l, s, travel, selected)
    if not ok:
        return "NOT_FEASIBLE", 0, 0, 0, []

    tag = "OPTIMAL" if status == pywraplp.Solver.OPTIMAL else "FEASIBLE"
    raw_bound = solver.Objective().BestBound()
    best_bound = int(round(raw_bound)) if math.isfinite(raw_bound) else cost
    return tag, cost, comp_time, best_bound, route


def solve_tsptw_milp(input_data, time_limit=30.0):
    t0 = time.perf_counter()
    n, e, l, s, travel, arcs = _parse_instance(input_data)
    if n == 0:
        return "OPTIMAL", 0, 0, 0, time.perf_counter() - t0, []

    backend = None
    try:
        import scipy.optimize  # noqa: F401
        backend = "scipy"
    except ImportError:
        try:
            from ortools.linear_solver import pywraplp  # noqa: F401
            backend = "ortools"
        except ImportError:
            backend = None

    if backend is None:
        raise RuntimeError(
            "No MILP backend installed. Install SciPy (HiGHS) via `pip install scipy` "
            "or OR-Tools via `pip install ortools`."
        )

    if backend == "scipy":
        tag, cost, comp_time, best_bound, route = _solve_scipy_highs(n, e, l, s, travel, arcs, time_limit)
    else:
        tag, cost, comp_time, best_bound, route = _solve_ortools_milp(n, e, l, s, travel, arcs, time_limit)

    return tag, cost, comp_time, best_bound, time.perf_counter() - t0, route


def _run_one_case(args):
    name, group, in_path, out_dir, time_limit = args
    if not os.path.exists(in_path):
        return name, 0, group, "MISSING", 0, 0, 0.0

    with open(in_path, "r", encoding="utf-8") as f_in:
        tokens = list(map(int, f_in.read().split()))

    n = tokens[0]
    status_str, cost, comp_time, _bound, elapsed, route = solve_tsptw_milp(tokens, time_limit)
    if status_str in ("OPTIMAL", "FEASIBLE"):
        out_path = os.path.join(out_dir, f"{name}.out")
        with open(out_path, "w", encoding="utf-8") as f_out:
            f_out.write(f"{len(route)}\n")
            f_out.write(" ".join(map(str, route)) + "\n")
    return name, n, group, status_str, cost, comp_time, elapsed


def benchmark(mode="small", time_limit=30.0, procs=4):
    in_dir = "data/input/"
    out_dir = "data/output/milp/"
    res_dir = "results/"
    os.makedirs(out_dir, exist_ok=True)
    os.makedirs(res_dir, exist_ok=True)

    cases = []
    if mode in ("all", "small"):
        for n in (10, 20, 50):
            for tid in ("01", "02", "03", "04", "05", "06", "07", "08", "09", "10"):
                cases.append((f"n{n}_{tid}", "small"))
    if mode in ("all", "big"):
        for n in (200, 500, 1000):
            for tp in ("tight", "med", "wide"):
                for tid in ("01", "02", "03", "04", "05"):
                    cases.append((f"n{n}_{tp}_{tid}", tp))

    csv_path = os.path.join(res_dir, "milp_benchmark_results.csv")
    print(f"[MILP Benchmark] Mode: {mode} | TimeLimit: {time_limit}s | Procs: {procs}")
    tasks = [(name, group, os.path.join(in_dir, f"{name}.inp"), out_dir, time_limit) for name, group in cases]

    results_map = {}
    with concurrent.futures.ProcessPoolExecutor(max_workers=procs) as executor:
        future_to_name = {executor.submit(_run_one_case, t): t[0] for t in tasks}
        for future in concurrent.futures.as_completed(future_to_name):
            name, n, group, status_str, cost, comp_time, elapsed = future.result()
            results_map[name] = (n, group, status_str, cost, comp_time, elapsed)
            print(f"{name:<22}{n:<8}{group:<10}{status_str:<14}{cost:<14}{comp_time:<16}{elapsed:<12.4f}", flush=True)

    with open(csv_path, "w", encoding="utf-8") as csv_file:
        csv_file.write("instance,n,group,status,travel_cost,completion_time,runtime_sec\n")
        for name, _ in cases:
            if name not in results_map:
                continue
            n, group, status_str, cost, comp_time, elapsed = results_map[name]
            if status_str == "MISSING":
                continue
            csv_file.write(f"{name},{n},{group},{status_str},{cost},{comp_time},{elapsed:.6f}\n")


def main():
    if len(sys.argv) >= 2 and sys.argv[1] == "--bench":
        mode = sys.argv[2] if len(sys.argv) >= 3 else "small"
        time_limit = float(sys.argv[3]) if len(sys.argv) >= 4 else 30.0
        procs = int(sys.argv[4]) if len(sys.argv) >= 5 else 4
        benchmark(mode, time_limit, procs)
        return

    if len(sys.argv) >= 2 and sys.argv[1] == "--single":
        in_file = sys.argv[2]
        out_file = sys.argv[3]
        time_limit = float(sys.argv[4]) if len(sys.argv) >= 5 else 60.0
        with open(in_file, "r", encoding="utf-8") as f_in:
            input_data = list(map(int, f_in.read().split()))
        status_str, cost, comp_time, best_bound, elapsed, route = solve_tsptw_milp(input_data, time_limit)
        if status_str in ("OPTIMAL", "FEASIBLE") and route:
            parent = os.path.dirname(out_file)
            if parent:
                os.makedirs(parent, exist_ok=True)
            with open(out_file, "w", encoding="utf-8") as f_out:
                f_out.write(f"{len(route)}\n")
                f_out.write(" ".join(map(str, route)) + "\n")
        print(f"RESULT|{status_str}|{cost}|{comp_time}|{best_bound}|{elapsed:.6f}", flush=True)
        return

    if len(sys.argv) >= 2 and os.path.exists(sys.argv[1]):
        time_limit = float(sys.argv[2]) if len(sys.argv) >= 3 else 30.0
        with open(sys.argv[1], "r", encoding="utf-8") as f_in:
            input_data = list(map(int, f_in.read().split()))
    else:
        input_data = list(map(int, sys.stdin.read().split()))
        time_limit = 30.0

    if not input_data:
        return

    status_str, cost, comp_time, _bound, elapsed, route = solve_tsptw_milp(input_data, time_limit)
    if status_str in ("OPTIMAL", "FEASIBLE"):
        print(f"{status_str} cost = {cost} | completion = {comp_time} | time = {elapsed:.3f}s")
        print(len(route))
        print(" ".join(map(str, route)))
    else:
        print("NOT_FEASIBLE")


if __name__ == "__main__":
    main()
