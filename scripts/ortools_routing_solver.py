#!/usr/bin/env python3
"""
Single-threaded Google OR-Tools Routing Engine (Constraint Solver + Guided Local Search)
baseline for Open-TSPTW (.inp) and XL-TSPTW (XL_COORD_TW_V1) instances.
"""

import argparse
import math
import sys
import time


def load_instance(path):
    with open(path, "r", encoding="utf-8") as f:
        tokens = f.read().split()
    if not tokens:
        raise ValueError("Empty input file")

    if tokens[0] == "XL_COORD_TW_V1":
        n = int(tokens[1])
        metric_mode = int(tokens[2])
        wind_x = int(tokens[3])
        wind_y = int(tokens[4])
        cx, cy, e, l, s = [], [], [], [], []
        idx = 5
        max_l = 0
        for _ in range(n + 1):
            cx.append(int(tokens[idx]))
            cy.append(int(tokens[idx + 1]))
            ei = int(tokens[idx + 2])
            li = int(tokens[idx + 3])
            si = int(tokens[idx + 4])
            e.append(ei)
            l.append(li)
            s.append(si)
            if li > max_l:
                max_l = li
            idx += 5
        big_m = max(10_000_000, max_l + 1_000_000)
        return {
            "n": n,
            "coord_mode": True,
            "metric_mode": metric_mode,
            "wind_x": wind_x,
            "wind_y": wind_y,
            "sink_big_m": big_m,
            "cx": cx,
            "cy": cy,
            "e": e,
            "l": l,
            "s": s,
            "travel": None,
        }

    n = int(tokens[0])
    e = [0] * (n + 1)
    l = [0] * (n + 1)
    s = [0] * (n + 1)
    idx = 1
    for i in range(1, n + 1):
        e[i] = int(tokens[idx])
        l[i] = int(tokens[idx + 1])
        s[i] = int(tokens[idx + 2])
        idx += 3

    travel = []
    for _ in range(n + 1):
        row = [int(tokens[idx + j]) for j in range(n + 1)]
        travel.append(row)
        idx += n + 1

    return {
        "n": n,
        "coord_mode": False,
        "metric_mode": 0,
        "wind_x": 0,
        "wind_y": 0,
        "sink_big_m": 100_000_000,
        "cx": None,
        "cy": None,
        "e": e,
        "l": l,
        "s": s,
        "travel": travel,
    }


def get_travel(inst, u, v):
    if u == v:
        return 0
    if not inst["coord_mode"]:
        return inst["travel"][u][v]
    n = inst["n"]
    mm = inst["metric_mode"]
    if mm == 1:
        if u == n:
            return inst["sink_big_m"]
        if v == n:
            v = 0
        if u == v:
            return 0
    dx = inst["cx"][v] - inst["cx"][u]
    dy = inst["cy"][v] - inst["cy"][u]
    base = int(math.isqrt(dx * dx + dy * dy)) + 1
    if mm == 2:
        drift = (dx * inst["wind_x"] + dy * inst["wind_y"]) // 100
        return max(1, base + drift)
    return base


def evaluate_open_route(inst, route):
    n = inst["n"]
    if len(route) != n or sorted(route) != list(range(1, n + 1)):
        return False, 0, 0
    cur_t = 0
    cost = 0
    prev = 0
    e, l, s = inst["e"], inst["l"], inst["s"]
    for u in route:
        d = get_travel(inst, prev, u)
        cost += d
        arr = cur_t + d
        st = arr if arr >= e[u] else e[u]
        fin = st + s[u]
        if fin > l[u]:
            return False, cost, fin
        cur_t = fin
        prev = u
    return True, cost, cur_t


def solve_ortools_gls(inst, time_limit_sec):
    from ortools.constraint_solver import pywrapcp, routing_enums_pb2

    t0 = time.perf_counter()
    n = inst["n"]
    sink_dummy = n + 1
    num_nodes = n + 2

    manager = pywrapcp.RoutingIndexManager(num_nodes, 1, [0], [sink_dummy])
    routing = pywrapcp.RoutingModel(manager)

    e, l, s = inst["e"], inst["l"], inst["s"]
    horizon = max(l[1:]) + 10_000_000 if n > 0 else 1_000_000

    def cost_cb(from_index, to_index):
        u = manager.IndexToNode(from_index)
        v = manager.IndexToNode(to_index)
        if u == sink_dummy or v == sink_dummy:
            return 0
        return get_travel(inst, u, v)

    cost_cb_idx = routing.RegisterTransitCallback(cost_cb)
    routing.SetArcCostEvaluatorOfAllVehicles(cost_cb_idx)

    def time_cb(from_index, to_index):
        u = manager.IndexToNode(from_index)
        v = manager.IndexToNode(to_index)
        svc_u = 0 if (u == 0 or u == sink_dummy) else s[u]
        if v == sink_dummy or u == sink_dummy:
            return svc_u
        return svc_u + get_travel(inst, u, v)

    time_cb_idx = routing.RegisterTransitCallback(time_cb)
    routing.AddDimension(
        time_cb_idx,
        horizon,
        horizon,
        False,
        "Time",
    )
    time_dim = routing.GetDimensionOrDie("Time")

    time_dim.CumulVar(routing.Start(0)).SetRange(0, 0)
    time_dim.CumulVar(routing.End(0)).SetRange(0, horizon)

    for u in range(1, n + 1):
        latest_start = l[u] - s[u]
        if latest_start < e[u]:
            return False, [], 0, 0, time.perf_counter() - t0
        idx = manager.NodeToIndex(u)
        time_dim.CumulVar(idx).SetRange(e[u], horizon)
        time_dim.SetCumulVarSoftUpperBound(idx, latest_start, 10_000_000)

    params = pywrapcp.DefaultRoutingSearchParameters()
    params.first_solution_strategy = routing_enums_pb2.FirstSolutionStrategy.LOCAL_CHEAPEST_INSERTION
    params.local_search_metaheuristic = routing_enums_pb2.LocalSearchMetaheuristic.GUIDED_LOCAL_SEARCH
    rem_sec = max(1, int(round(time_limit_sec - (time.perf_counter() - t0))))
    params.time_limit.FromSeconds(rem_sec)

    assignment = routing.SolveWithParameters(params)
    elapsed = time.perf_counter() - t0
    if assignment is None:
        return False, [], 0, 0, elapsed

    route = []
    index = routing.Start(0)
    while not routing.IsEnd(index):
        node = manager.IndexToNode(index)
        if 1 <= node <= n:
            route.append(node)
        index = assignment.Value(routing.NextVar(index))

    feas, cost, comp = evaluate_open_route(inst, route)
    return feas, route, cost, comp, elapsed


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("input")
    parser.add_argument("output", nargs="?", default="")
    parser.add_argument("-t", "--time", type=float, default=60.0)
    args = parser.parse_args()

    inst = load_instance(args.input)
    feas, route, cost, comp, elapsed = solve_ortools_gls(inst, args.time)
    if feas and args.output:
        with open(args.output, "w", encoding="utf-8") as f:
            f.write(f"{len(route)}\n")
            f.write(" ".join(map(str, route)) + "\n")
    print(f"FEASIBLE={1 if feas else 0} COST={cost} COMP={comp} TIME={elapsed:.4f}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
