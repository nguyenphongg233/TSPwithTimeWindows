#!/usr/bin/env python3
"""
Verify TSPTW routes using the official Manuel Lopez-Ibanez `check_solution.cpp`.

Features:
  - Automatically downloads & compiles `check_solution.cpp` into `build/check_solution`
    (or uses an existing binary if already present).
  - Supports both standard `.tw`/`.txt` instances (AFG, Dumas, GendreauDumasExtended,
    OhlmannThomas) and TSPLIB-TW `.tsptw` instances (SilvaUrrutia, converted 1:1
    to standard `.tw` before invoking the official binary).
  - Verifies either a single route (`--suite` + `--instance` + `--route`) or an entire
    directory of solver `.out` routes (`--routes-dir`) across all literature suites.
"""

import argparse
import csv
import os
import re
import subprocess
import sys
import tempfile
import urllib.request

SCRIPT_DIR = os.path.dirname(os.path.abspath(__file__))
REPO_ROOT = os.path.abspath(os.path.join(SCRIPT_DIR, ".."))
CHECKER_URL = "https://lopez-ibanez.eu/files/TSPTW/check_solution.cpp"
DEFAULT_CHECKER_BIN = os.path.join(REPO_ROOT, "build", "check_solution")
DEFAULT_CHECKER_SRC = os.path.join(SCRIPT_DIR, "check_solution.cpp")

OUTPUT_RE = re.compile(
    r"makespan\s*=\s*([0-9.eE+-]+)\s+tourcost\s*=\s*([0-9.eE+-]+)\s+constraint violations\s*=\s*(\d+)"
)


def ensure_checker_binary(bin_path=DEFAULT_CHECKER_BIN, src_path=DEFAULT_CHECKER_SRC):
    if os.path.exists(bin_path) and os.access(bin_path, os.X_OK):
        return bin_path

    os.makedirs(os.path.dirname(bin_path), exist_ok=True)
    if not os.path.exists(src_path):
        print(f"Downloading official checker from {CHECKER_URL} ...", flush=True)
        urllib.request.urlretrieve(CHECKER_URL, src_path)

    print(f"Compiling {src_path} -> {bin_path} ...", flush=True)
    subprocess.run(["g++", "-O2", "-o", bin_path, src_path], check=True)
    return bin_path


def find_raw_instance(suite, instance):
    raw_dir = os.path.join(REPO_ROOT, "data", "lit_raw", suite)
    for ext in ("", ".tw", ".txt", ".tsptw"):
        p = os.path.join(raw_dir, instance + ext)
        if os.path.exists(p):
            return p
    return None


def convert_tsplib_to_standard_tw(tsplib_path, dst_path):
    lines = open(tsplib_path, "r", encoding="utf-8").read().splitlines()
    dim = None
    sec = None
    mat_toks = []
    tws = {}
    for ln in lines:
        s = ln.strip()
        if not s or s == "EOF":
            continue
        if s.startswith("DIMENSION"):
            dim = int(s.split(":")[1].strip())
        elif s == "EDGE_WEIGHT_SECTION":
            sec = "MAT"
        elif s == "TIME_WINDOW_SECTION":
            sec = "TW"
        elif s == "DEPOT_SECTION":
            sec = "DEPOT"
        elif sec == "MAT":
            mat_toks.extend(int(x) for x in s.split())
        elif sec == "TW":
            parts = s.split()
            tws[int(parts[0])] = (int(parts[1]), int(parts[2]))

    if dim is None or len(mat_toks) != dim * dim or len(tws) != dim:
        raise ValueError(f"Failed to parse TSPLIB-TW file: {tsplib_path}")

    with open(dst_path, "w", encoding="utf-8") as out:
        out.write(f"{dim}\n")
        for i in range(dim):
            out.write(" ".join(str(mat_toks[i * dim + j]) for j in range(dim)) + "\n")
        for i in range(1, dim + 1):
            out.write(f"{tws[i][0]} {tws[i][1]}\n")
    return dim


def extract_customer_perm(route_out_path, n_orig):
    toks = open(route_out_path, "r", encoding="utf-8").read().split()
    if not toks:
        raise ValueError(f"Empty route file: {route_out_path}")
    m = int(toks[0])
    route = [int(x) for x in toks[1 : 1 + m]]
    # Closed-as-open format has trailing sink node n_orig + 1
    if len(route) == n_orig + 1 and route[-1] == n_orig + 1:
        perm = route[:-1]
    elif len(route) == n_orig:
        perm = route
    else:
        raise ValueError(
            f"Unexpected route length {len(route)} for n_orig={n_orig} in {route_out_path}"
        )
    if sorted(perm) != list(range(1, n_orig + 1)):
        raise ValueError(f"Route is not a valid permutation of 1..{n_orig}")
    return perm


def verify_one(checker_bin, raw_path, route_out_path, n_orig):
    perm = extract_customer_perm(route_out_path, n_orig)
    with tempfile.TemporaryDirectory() as tmpdir:
        sol_file = os.path.join(tmpdir, "sol.txt")
        with open(sol_file, "w", encoding="utf-8") as f:
            f.write(" ".join(map(str, perm)) + "\n")

        inst_for_checker = raw_path
        if raw_path.endswith(".tsptw"):
            inst_for_checker = os.path.join(tmpdir, "inst.tw")
            convert_tsplib_to_standard_tw(raw_path, inst_for_checker)

        proc = subprocess.run(
            [checker_bin, inst_for_checker, sol_file],
            capture_output=True,
            text=True,
        )
        if proc.returncode != 0:
            raise RuntimeError(
                f"check_solution failed (rc={proc.returncode}): {proc.stdout} {proc.stderr}"
            )
        m = OUTPUT_RE.search(proc.stdout)
        if not m:
            raise RuntimeError(f"Could not parse check_solution output:\n{proc.stdout}")
        makespan = float(m.group(1))
        tourcost = float(m.group(2))
        violations = int(m.group(3))
        return makespan, tourcost, violations


def load_bks_rows(suites_filter=None):
    ref_csv = os.path.join(REPO_ROOT, "data", "lit_inp", "lit_bks_reference.csv")
    rows = []
    with open(ref_csv, "r", encoding="utf-8") as f:
        for r in csv.DictReader(f):
            if suites_filter and r["suite"] not in suites_filter:
                continue
            rows.append(
                {
                    "suite": r["suite"],
                    "instance": r["instance"],
                    "n_orig": int(r["n_orig"]),
                    "bks": int(r["bks_closed_cost"]),
                }
            )
    return rows


def main():
    parser = argparse.ArgumentParser(
        description="Verify TSPTW routes with official Lopez-Ibanez check_solution.cpp"
    )
    parser.add_argument(
        "--routes-dir",
        default=os.path.join("results", "bench_120s", "routes_alns_v2"),
        help="Directory containing <instance>.out route files",
    )
    parser.add_argument(
        "--suites",
        nargs="+",
        default=["AFG", "SilvaUrrutia", "Dumas", "GendreauDumasExtended", "OhlmannThomas"],
        choices=["AFG", "SilvaUrrutia", "Dumas", "GendreauDumasExtended", "OhlmannThomas"],
        help="Literature suites to verify",
    )
    parser.add_argument("--suite", help="Single-instance mode: suite name (e.g. AFG)")
    parser.add_argument("--instance", help="Single-instance mode: instance name (e.g. rbg233.2)")
    parser.add_argument("--route", help="Single-instance mode: path to .out route file")
    args = parser.parse_args()

    checker_bin = ensure_checker_binary()

    # Single-instance mode
    if args.instance:
        if not args.suite:
            parser.error("--suite is required when using --instance")
        rows = [r for r in load_bks_rows({args.suite}) if r["instance"] == args.instance]
        if not rows:
            parser.error(f"Instance {args.suite}/{args.instance} not found in lit_bks_reference.csv")
        info = rows[0]
        raw_path = find_raw_instance(info["suite"], info["instance"])
        route_path = args.route or os.path.join(args.routes_dir, f"{info['instance']}.out")
        ms, tc, viol = verify_one(checker_bin, raw_path, route_path, info["n_orig"])
        status = "OK" if viol == 0 else "VIOLATION"
        delta = tc - info["bks"]
        print(
            f"[{status}] {info['suite']}/{info['instance']} (N={info['n_orig']}): "
            f"tourcost={tc:.2f} (BKS={info['bks']}, diff={delta:+.2f}), "
            f"makespan={ms:.2f}, violations={viol}"
        )
        return 0 if viol == 0 else 1

    # Batch mode
    routes_dir = (
        args.routes_dir
        if os.path.isabs(args.routes_dir)
        else os.path.join(REPO_ROOT, args.routes_dir)
    )
    rows = load_bks_rows(set(args.suites))
    checked = 0
    ok_cnt = 0
    missing = 0
    le_bks = 0
    beat_bks = []
    failures = []

    for info in rows:
        route_path = os.path.join(routes_dir, f"{info['instance']}.out")
        if not os.path.exists(route_path):
            missing += 1
            continue
        raw_path = find_raw_instance(info["suite"], info["instance"])
        if raw_path is None:
            failures.append((info["suite"], info["instance"], "RAW_FILE_MISSING"))
            continue
        checked += 1
        try:
            ms, tc, viol = verify_one(checker_bin, raw_path, route_path, info["n_orig"])
            if viol == 0:
                ok_cnt += 1
                if tc <= info["bks"] + 1e-9:
                    le_bks += 1
                if tc < info["bks"] - 1e-9:
                    beat_bks.append((info["suite"], info["instance"], info["n_orig"], info["bks"], tc, ms))
            else:
                failures.append((info["suite"], info["instance"], f"VIOLATIONS={viol}"))
        except Exception as exc:
            failures.append((info["suite"], info["instance"], str(exc)))

    print(
        f"Official check_solution summary ({os.path.relpath(routes_dir, REPO_ROOT)}):\n"
        f"  Checked   : {checked}/{len(rows)} (missing={missing})\n"
        f"  Valid     : {ok_cnt}/{checked} (0 constraint violations)\n"
        f"  <= BKS    : {le_bks}/{checked}\n"
        f"  Beat BKS  : {len(beat_bks)}\n"
        f"  Failures  : {len(failures)}"
    )
    if beat_bks:
        print("\nInstances strictly beating published BKS:")
        for suite, inst, n_orig, bks, tc, ms in beat_bks:
            print(
                f"  - {suite}/{inst} (N={n_orig}): tourcost={tc:.0f} < BKS={bks} "
                f"(diff={tc - bks:+.0f}, makespan={ms:.0f}, violations=0)"
            )
    if failures:
        print("\nFailures:")
        for suite, inst, msg in failures[:20]:
            print(f"  - {suite}/{inst}: {msg}")
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
