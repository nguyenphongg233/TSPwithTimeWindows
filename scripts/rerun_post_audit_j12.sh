#!/usr/bin/env bash
set -euo pipefail

REPO_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$REPO_ROOT"

if [[ -x "./.venv/bin/python" ]]; then
  PYTHON_BIN="${PYTHON_BIN:-./.venv/bin/python}"
else
  PYTHON_BIN="${PYTHON_BIN:-python3}"
fi

JOBS=12
MODE="report"
OUT_ROOT="results/rerun_post_audit_j12"
DRY_RUN=0
NO_CAFFEINATE="${NO_CAFFEINATE:-0}"
ABLATION_SEEDS="42 43 44 45 46"
ABLATION_TIME=30
BENCH_TIME=120
GEN60_TIME=60

usage() {
  cat <<'EOF'
Usage: ./scripts/rerun_post_audit_j12.sh [options]

Re-runs post-audit experiments in a fresh directory (`results/rerun_post_audit_j12/`)
with parallel single-threaded workers (default: -j 12) and macOS caffeinate protection.

Modes (--mode):
  fast     Build + CTest + verify_cache_vs_full + Multi-seed Ablation (~32 min @ -j 12)
  report   All stages, ALNS-4VND-EP only in bench120 (reuses GVNS/GLS CSVs) (~138 min @ -j 12)
  full     All stages, re-runs ALNS-4VND-EP + GVNS + OR-Tools GLS at -j 12 (~318 min @ -j 12)

Options:
  --mode <fast|report|full>   Execution profile (default: report)
  -j, --jobs <N>              Parallel worker count (default: 12)
  --out-root <dir>            Output root directory (default: results/rerun_post_audit_j12)
  --ablation-seeds "S1 S2.."  Space-separated ablation seeds (default: "42 43 44 45 46")
  --ablation-time <sec>       Seconds per ablation run (default: 30)
  --dry-run                   Print planned stages and time estimates without executing
  -h, --help                  Show this help message
EOF
}

while [[ $# -gt 0 ]]; do
  case "$1" in
    --mode) MODE="$2"; shift 2 ;;
    -j|--jobs) JOBS="$2"; shift 2 ;;
    --out-root) OUT_ROOT="$2"; shift 2 ;;
    --ablation-seeds) ABLATION_SEEDS="$2"; shift 2 ;;
    --ablation-time) ABLATION_TIME="$2"; shift 2 ;;
    --dry-run) DRY_RUN=1; shift ;;
    -h|--help) usage; exit 0 ;;
    *) echo "Unknown option: $1"; usage; exit 1 ;;
  esac
done

case "$MODE" in
  fast|report|full) ;;
  *) echo "Invalid --mode '$MODE' (expected: fast | report | full)"; exit 1 ;;
esac

read -r -a SEED_ARR <<< "$ABLATION_SEEDS"
NUM_SEEDS="${#SEED_ARR[@]}"

BENCH_DIR="$OUT_ROOT/bench_120s"
GEN60_DIR="$OUT_ROOT/generated_60s"
SILVA60_DIR="$OUT_ROOT/literature_extra_60s"
ABLATION_DIR="$OUT_ROOT/ablation_n1000_multiseed"
CACHE_OUT="$OUT_ROOT/cache_validation.txt"
LOG_FILE="$OUT_ROOT/run.log"

print_plan() {
  echo "=== Post-Audit Experiment Runner ==="
  echo "Repo root       : $REPO_ROOT"
  echo "Python          : $PYTHON_BIN"
  echo "Mode            : $MODE"
  echo "Workers (-j)    : $JOBS"
  echo "Output root     : $OUT_ROOT"
  echo "Ablation        : 10 configs x 15 cases x $NUM_SEEDS seeds (${ABLATION_TIME}s/run)"
  echo ""
  "$PYTHON_BIN" - <<PY
jobs = max(1, int("$JOBS"))
mode = "$MODE"
num_seeds = int("$NUM_SEEDS")
ab_time = float("$ABLATION_TIME")
bench_time = float("$BENCH_TIME")
gen_time = float("$GEN60_TIME")

build_min = 0.5
ab_runs = 10 * 15 * num_seeds
ab_min = ab_runs * ab_time / jobs / 60.0
verify_min = 0.2
charts_min = 0.5

print("Estimated wall-clock time (-j %d, upper bound):" % jobs)
print(f"  [1] build + ctest + cache check         : ~{build_min:.1f} min")
total = build_min

if mode in ("report", "full"):
    solvers = 3 if mode == "full" else 1
    b_runs = 540 * solvers
    b_min = b_runs * bench_time / jobs / 60.0
    g_runs = 200
    g_min = g_runs * gen_time / jobs / 60.0
    print(f"  [2] bench120 ({b_runs:4d} runs @ {int(bench_time)}s)        : ~{b_min:.1f} min ({b_min/60:.2f} hr)")
    print(f"  [3] official check_solution (465 routes): ~{verify_min:.1f} min")
    print(f"  [4] gen60+silva ({g_runs} runs @ {int(gen_time)}s)        : ~{g_min:.1f} min")
    total += b_min + verify_min + g_min

print(f"  [5] ablation ({ab_runs:4d} runs @ {int(ab_time)}s)          : ~{ab_min:.1f} min")
print(f"  [6] charts & summary tables             : ~{charts_min:.1f} min")
total += ab_min + charts_min
print(f"  ----------------------------------------------------")
print(f"  TOTAL upper bound                       : ~{total:.1f} min ({total/60:.2f} hr)")
PY
}

if [[ "$DRY_RUN" -eq 1 ]]; then
  print_plan
  exit 0
fi

run_pipeline() {
  mkdir -p "$BENCH_DIR" "$GEN60_DIR" "$SILVA60_DIR" "$ABLATION_DIR"
  print_plan
  echo ""
  echo "Start: $(date '+%Y-%m-%d %H:%M:%S')"

  echo ""
  echo ">>> [1/6] Building Release C++20 binary, running CTest & verify_cache_vs_full..."
  cmake -B build -DCMAKE_BUILD_TYPE=Release
  cmake --build build -j "$JOBS"
  ctest --test-dir build --output-on-failure
  if [[ "$MODE" == "full" && -d baseline ]]; then
    cmake -B baseline/build baseline -DCMAKE_BUILD_TYPE=Release
    cmake --build baseline/build -j "$JOBS"
  fi
  clang++ -std=c++20 -O3 -Wall -Wextra -Iinclude scripts/verify_cache_vs_full.cpp build/libtsptw_core.a -o build/verify_cache_vs_full
  ./build/verify_cache_vs_full | tee "$CACHE_OUT"

  if [[ "$MODE" == "report" || "$MODE" == "full" ]]; then
    echo ""
    echo ">>> [2/6] Running 540-instance 120s benchmark (mode=$MODE, -j $JOBS)..."
    SOLVERS=("alns_v2")
    if [[ "$MODE" == "full" ]]; then
      SOLVERS=("alns_v2" "gvns" "ortools_gls")
    else
      for f in results/bench_120s/*_gvns_120s.csv results/bench_120s/*_ortools_gls_120s.csv; do
        [[ -e "$f" ]] && cp "$f" "$BENCH_DIR/"
      done
    fi
    "$PYTHON_BIN" scripts/run_benchmark_suite.py \
      --suites afg silva dumas gendreau ohlmann gen_all \
      --solvers "${SOLVERS[@]}" \
      --time "$BENCH_TIME" \
      --jobs "$JOBS" \
      --out-dir "$BENCH_DIR" \
      --resume

    echo ""
    echo ">>> [3/6] Verifying 465 literature routes with official check_solution.cpp..."
    "$PYTHON_BIN" scripts/verify_with_official_checker.py --routes-dir "$BENCH_DIR/routes_alns_v2"

    echo ""
    echo ">>> [4/6] Running 60s chart suite (75 generated + 125 SilvaUrrutia, -j $JOBS)..."
    "$PYTHON_BIN" scripts/run_gen60_alns_ep.py \
      --time "$GEN60_TIME" \
      --seed 42 \
      --jobs "$JOBS" \
      --gen-dir "$GEN60_DIR" \
      --silva-dir "$SILVA60_DIR" \
      --resume
  fi

  echo ""
  echo ">>> [5/6] Running Multi-Seed 10-Config Ablation ($NUM_SEEDS seeds, ${ABLATION_TIME}s, -j $JOBS)..."
  "$PYTHON_BIN" scripts/run_ablation_multiseed.py \
    --seeds "${SEED_ARR[@]}" \
    --time "$ABLATION_TIME" \
    --jobs "$JOBS" \
    --out-dir "$ABLATION_DIR" \
    --plot-out "$OUT_ROOT/fig4_ablation.png" \
    --resume

  echo ""
  echo ">>> [6/6] Regenerating charts & summary tables..."
  if [[ -f "$BENCH_DIR/comparison_merged.csv" ]]; then
    "$PYTHON_BIN" scripts/plot_report_v2_charts.py \
      --csv "$BENCH_DIR/comparison_merged.csv" \
      --out-dir "$OUT_ROOT/figures" \
      --summary-out "$BENCH_DIR/report_tables_summary.md"
  fi
  if [[ -f "$GEN60_DIR/alns_ep.csv" && -f "$SILVA60_DIR/silva_alns_ep.csv" ]]; then
    "$PYTHON_BIN" scripts/plot_charts.py \
      --out-dir "$OUT_ROOT/figures" \
      --alns-logs-dir "$GEN60_DIR/logs_alns_ep" \
      --alns-csv "$GEN60_DIR/alns_ep.csv" \
      --silva-alns-csv "$SILVA60_DIR/silva_alns_ep.csv" \
      --skip-fig4
  fi
  if [[ -f "$ABLATION_DIR/ablation_raw.csv" ]]; then
    "$PYTHON_BIN" scripts/run_ablation_multiseed.py \
      --out-dir "$ABLATION_DIR" \
      --plot-out "$OUT_ROOT/figures/fig4_ablation.png" \
      --report-only
  fi

  echo ""
  echo "Finished: $(date '+%Y-%m-%d %H:%M:%S')"
  echo "Outputs :"
  echo "  - $CACHE_OUT"
  echo "  - $ABLATION_DIR/ablation_summary.md"
  echo "  - $ABLATION_DIR/ablation_latex_rows.tex"
  [[ -f "$BENCH_DIR/report_tables_summary.md" ]] && echo "  - $BENCH_DIR/report_tables_summary.md"
  echo "Note    : Charts written to $OUT_ROOT/figures/ (non-destructive; copy to report/figures/ when ready)."
}

mkdir -p "$OUT_ROOT"
if [[ "$NO_CAFFEINATE" != "1" ]] && command -v caffeinate >/dev/null 2>&1; then
  caffeinate -dims bash -c "$(declare -p REPO_ROOT PYTHON_BIN JOBS MODE OUT_ROOT ABLATION_SEEDS ABLATION_TIME BENCH_TIME GEN60_TIME BENCH_DIR GEN60_DIR SILVA60_DIR ABLATION_DIR CACHE_OUT NUM_SEEDS); SEED_ARR=($ABLATION_SEEDS); $(declare -f print_plan run_pipeline); run_pipeline" 2>&1 | tee -a "$LOG_FILE"
else
  run_pipeline 2>&1 | tee -a "$LOG_FILE"
fi
