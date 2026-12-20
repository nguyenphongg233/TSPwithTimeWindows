#!/usr/bin/env bash
set -euo pipefail

# Unattended benchmark runner (each solver runs single-threaded):
# Runs alns_v2 -> gvns -> ortools_gls with 120s budget per instance across all suites.
# Parallelism: 15 workers for suites with N <= 1000, 5 workers for XL suites (N > 1000).
# Supports --resume automatically and prevents macOS sleep via caffeinate.

REPO_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$REPO_ROOT"

PYTHON_BIN="${PYTHON_BIN:-./.venv/bin/python}"
TIME_LIMIT="${TIME_LIMIT:-120}"
SEED="${SEED:-42}"
OUT_DIR="${OUT_DIR:-results/bench_120s}"
GVNS_MAX_N="${GVNS_MAX_N:-100000}"
JOBS_SMALL="${JOBS_SMALL:-15}"
JOBS_LARGE="${JOBS_LARGE:-5}"
EXTRA_ARGS="${EXTRA_ARGS:-}"

# Ordered from highest priority comparison suites first
SUITES=(${SUITES:-xl_rep gen1000 afg silva dumas gendreau ohlmann gen_all xl_all})
SOLVERS=(${SOLVERS:-alns_v2 gvns ortools_gls})

mkdir -p "$OUT_DIR"
LOG_FILE="$OUT_DIR/run_${TIME_LIMIT}s.log"

jobs_for_suite() {
  case "$1" in
    xl_rep|xl_all) echo "$JOBS_LARGE" ;;
    *)             echo "$JOBS_SMALL" ;;
  esac
}

run_all() {
  echo "============================================================"
  echo "Start      : $(date '+%Y-%m-%d %H:%M:%S')"
  echo "Solvers    : ${SOLVERS[*]}"
  echo "Suites     : ${SUITES[*]}"
  echo "Budget     : ${TIME_LIMIT}s/instance | Jobs: N<=1000 -> ${JOBS_SMALL}, N>1000 -> ${JOBS_LARGE} | Resume: ON"
  echo "Output dir : $OUT_DIR"
  echo "============================================================"

  for suite in "${SUITES[@]}"; do
    local jobs
    jobs="$(jobs_for_suite "$suite")"
    for solver in "${SOLVERS[@]}"; do
      echo ""
      echo ">>> [$(date '+%H:%M:%S')] Running suite=$suite solver=$solver (${TIME_LIMIT}s, -j $jobs)"
      "$PYTHON_BIN" scripts/run_benchmark_suite.py \
        --suites "$suite" \
        --solvers "$solver" \
        -t "$TIME_LIMIT" \
        --seed "$SEED" \
        --out-dir "$OUT_DIR" \
        --gvns-max-n "$GVNS_MAX_N" \
        -j "$jobs" \
        --resume \
        $EXTRA_ARGS
    done
  done

  echo ""
  echo "============================================================"
  echo "Finished   : $(date '+%Y-%m-%d %H:%M:%S')"
  echo "Summary MD : $OUT_DIR/comparison_summary.md"
  echo "Merged CSV : $OUT_DIR/comparison_merged.csv"
  echo "============================================================"
}

if command -v caffeinate >/dev/null 2>&1; then
  caffeinate -dims bash -c "$(declare -f jobs_for_suite run_all); $(declare -p PYTHON_BIN TIME_LIMIT SEED OUT_DIR GVNS_MAX_N JOBS_SMALL JOBS_LARGE EXTRA_ARGS SUITES SOLVERS); run_all" 2>&1 | tee -a "$LOG_FILE"
else
  run_all 2>&1 | tee -a "$LOG_FILE"
fi
