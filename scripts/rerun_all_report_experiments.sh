#!/usr/bin/env bash
set -euo pipefail

REPO_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$REPO_ROOT"

OUT_ROOT="results/rerun_report"
ALL_SOLVERS=0
DRY_RUN=0
ONLY_STAGE=""
BENCH_JOBS=12
CHART_JOBS=12
ABLATION_SEEDS="42 43 44 45 46"
ABLATION_TIME=30
ABLATION_JOBS=12

usage() {
  cat <<'EOF'
Usage: ./scripts/rerun_all_report_experiments.sh [options]

Re-runs all Project 1 report experiments on the current C++20 `./build/tsptw` binary
into a non-destructive directory (`results/rerun_report/`) and updates `report/figures/`.

Options:
  --all-solvers               Also re-run GVNS and OR-Tools GLS in the 120s suite (slower)
  --out-root <dir>            Output root directory (default: results/rerun_report)
  --bench-jobs <N>            Worker threads for 120s benchmark (default: 12)
  --chart-jobs <N>            Worker threads for 60s chart runs (default: 12)
  --ablation-seeds "S1 S2.."  Space-separated seeds for 10-config ablation (default: "42 43 44 45 46")
  --ablation-time <sec>       Seconds per ablation run (default: 30)
  --ablation-jobs <N>         Worker threads for ablation (default: 12)
  --only <stage>              Run only one stage: build | bench120 | verify | gen60 | ablation | charts
  --dry-run                   Print planned stages and estimated wall time without executing solvers
  -h, --help                  Show this help message
EOF
}

while [[ $# -gt 0 ]]; do
  case "$1" in
    --all-solvers) ALL_SOLVERS=1; shift ;;
    --out-root) OUT_ROOT="$2"; shift 2 ;;
    --bench-jobs) BENCH_JOBS="$2"; shift 2 ;;
    --chart-jobs) CHART_JOBS="$2"; shift 2 ;;
    --ablation-seeds) ABLATION_SEEDS="$2"; shift 2 ;;
    --ablation-time) ABLATION_TIME="$2"; shift 2 ;;
    --ablation-jobs) ABLATION_JOBS="$2"; shift 2 ;;
    --only) ONLY_STAGE="$2"; shift 2 ;;
    --dry-run) DRY_RUN=1; shift ;;
    -h|--help) usage; exit 0 ;;
    *) echo "Unknown option: $1"; usage; exit 1 ;;
  esac
done

should_run() {
  [[ -z "$ONLY_STAGE" || "$ONLY_STAGE" == "$1" ]]
}

BENCH_DIR="$OUT_ROOT/bench_120s"
GEN60_DIR="$OUT_ROOT/generated_60s"
SILVA60_DIR="$OUT_ROOT/literature_extra_60s"
ABLATION_DIR="$OUT_ROOT/ablation_n1000_multiseed"

read -r -a SEED_ARR <<< "$ABLATION_SEEDS"
NUM_SEEDS="${#SEED_ARR[@]}"

if [[ "$DRY_RUN" -eq 1 ]]; then
  echo "=== DRY RUN: Complete Report Re-Run Pipeline ==="
  echo "Repo root       : $REPO_ROOT"
  echo "Output root     : $OUT_ROOT"
  echo "Re-run baselines: $( [[ $ALL_SOLVERS -eq 1 ]] && echo 'YES (alns_v2, gvns, ortools_gls)' || echo 'NO (reuse existing gvns & ortools_gls CSVs)' )"
  echo "Bench120 jobs   : $BENCH_JOBS"
  echo "Gen60+Silva jobs: $CHART_JOBS"
  echo "Ablation        : 10 configs x 15 cases x $NUM_SEEDS seeds (${ABLATION_TIME}s, -j $ABLATION_JOBS)"
  echo ""
  echo "Estimated solver wall-clock time:"
  python3 - <<PY
b_runs = 540 * (3 if $ALL_SOLVERS else 1)
b_min = b_runs * 120.0 / max(1, $BENCH_JOBS) / 60.0
g_runs = 200
g_min = g_runs * 60.0 / max(1, $CHART_JOBS) / 60.0
a_runs = 10 * 15 * $NUM_SEEDS
a_min = a_runs * float($ABLATION_TIME) / max(1, $ABLATION_JOBS) / 60.0
print(f"  [1] bench120 ({b_runs} runs @ 120s, -j $BENCH_JOBS) : ~{b_min:.1f} min ({b_min/60:.2f} hr) [worst-case upper bound]")
print(f"  [2] gen60+silva ({g_runs} runs @ 60s, -j $CHART_JOBS): ~{g_min:.1f} min")
print(f"  [3] ablation ({a_runs} runs @ ${ABLATION_TIME}s, -j $ABLATION_JOBS): ~{a_min:.1f} min")
tot = b_min + g_min + a_min
print(f"  TOTAL upper bound: ~{tot:.1f} min ({tot/60:.2f} hr)")
PY
  exit 0
fi

mkdir -p "$BENCH_DIR" "$GEN60_DIR" "$SILVA60_DIR" "$ABLATION_DIR"

if should_run build; then
  echo ">>> [1/6] Building Release C++20 binary & running CTest..."
  cmake -B build -DCMAKE_BUILD_TYPE=Release
  cmake --build build -j
  ctest --test-dir build --output-on-failure
  if [[ "$ALL_SOLVERS" -eq 1 && -d baseline ]]; then
    cmake -B baseline/build baseline -DCMAKE_BUILD_TYPE=Release
    cmake --build baseline/build -j
  fi
fi

if should_run bench120; then
  echo ">>> [2/6] Running 540-instance 120s benchmark..."
  SOLVERS=("alns_v2")
  if [[ "$ALL_SOLVERS" -eq 1 ]]; then
    SOLVERS=("alns_v2" "gvns" "ortools_gls")
  else
    for f in results/bench_120s/*_gvns_120s.csv results/bench_120s/*_ortools_gls_120s.csv; do
      [[ -e "$f" ]] && cp "$f" "$BENCH_DIR/"
    done
  fi
  python3 scripts/run_benchmark_suite.py \
    --suites afg silva dumas gendreau ohlmann gen_all \
    --solvers "${SOLVERS[@]}" \
    --time 120 \
    --jobs "$BENCH_JOBS" \
    --out-dir "$BENCH_DIR" \
    --resume
fi

if should_run verify; then
  echo ">>> [3/6] Verifying 465 literature routes with official check_solution.cpp..."
  python3 scripts/verify_with_official_checker.py --routes-dir "$BENCH_DIR/routes_alns_v2"
fi

if should_run gen60; then
  echo ">>> [4/6] Running 60s chart suite (75 generated + 125 SilvaUrrutia)..."
  python3 scripts/run_gen60_alns_ep.py \
    --time 60 \
    --seed 42 \
    --jobs "$CHART_JOBS" \
    --gen-dir "$GEN60_DIR" \
    --silva-dir "$SILVA60_DIR" \
    --resume
fi

if should_run ablation; then
  echo ">>> [5/6] Running Multi-Seed 10-Config Ablation ($NUM_SEEDS seeds, ${ABLATION_TIME}s, -j $ABLATION_JOBS)..."
  python3 scripts/run_ablation_multiseed.py \
    --seeds "${SEED_ARR[@]}" \
    --time "$ABLATION_TIME" \
    --jobs "$ABLATION_JOBS" \
    --out-dir "$ABLATION_DIR" \
    --plot-out "report/figures/fig4_ablation.png" \
    --resume
fi

if should_run charts; then
  echo ">>> [6/6] Regenerating report charts & summary tables..."
  if [[ -f "$BENCH_DIR/comparison_merged.csv" ]]; then
    python3 scripts/plot_report_v2_charts.py \
      --csv "$BENCH_DIR/comparison_merged.csv" \
      --out-dir "report/figures" \
      --summary-out "$BENCH_DIR/report_tables_summary.md"
  fi
  if [[ -f "$GEN60_DIR/alns_ep.csv" && -f "$SILVA60_DIR/silva_alns_ep.csv" ]]; then
    python3 scripts/plot_charts.py \
      --out-dir "report/figures" \
      --alns-logs-dir "$GEN60_DIR/logs_alns_ep" \
      --alns-csv "$GEN60_DIR/alns_ep.csv" \
      --silva-alns-csv "$SILVA60_DIR/silva_alns_ep.csv" \
      --skip-fig4
  fi
  if [[ -f "$ABLATION_DIR/ablation_raw.csv" ]]; then
    python3 scripts/run_ablation_multiseed.py \
      --out-dir "$ABLATION_DIR" \
      --plot-out "report/figures/fig4_ablation.png" \
      --report-only
  fi
  echo ""
  echo "Done! Inspect summary outputs before copying final numbers into report/sections/03_experiments_benchmarks.tex:"
  echo "  - $BENCH_DIR/report_tables_summary.md"
  echo "  - $ABLATION_DIR/ablation_summary.md"
  echo "  - $ABLATION_DIR/ablation_latex_rows.tex"
fi
