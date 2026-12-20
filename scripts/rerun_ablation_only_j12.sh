#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="$(cd "$SCRIPT_DIR/.." && pwd)"
cd "$REPO_ROOT"

JOBS=12
ABLATION_TIME=30
ABLATION_SEEDS="42 43 44 45 46"
OUT_ROOT="results/rerun_post_audit_j12"
NO_CAFFEINATE=0
PYTHON_BIN="${PYTHON_BIN:-python3}"

while [[ $# -gt 0 ]]; do
  case "$1" in
    -j|--jobs)
      JOBS="$2"
      shift 2
      ;;
    --time)
      ABLATION_TIME="$2"
      shift 2
      ;;
    --seeds)
      ABLATION_SEEDS="$2"
      shift 2
      ;;
    --out-dir)
      OUT_ROOT="$2"
      shift 2
      ;;
    --no-caffeinate)
      NO_CAFFEINATE=1
      shift
      ;;
    -h|--help)
      cat <<EOF
Usage: ./scripts/rerun_ablation_only_j12.sh [options]

Runs ONLY the missed Step 5 (Multi-Seed 10-Config Ablation on N=1000) and
regenerates fig4_ablation.png using system python3.

Options:
  -j, --jobs N        Parallel worker processes (default: 12)
      --time SEC      Wall-clock budget per run in seconds (default: 30)
      --seeds "LIST"  Space-separated seed list (default: "42 43 44 45 46")
      --out-dir DIR   Output root (default: results/rerun_post_audit_j12)
      --no-caffeinate Disable macOS caffeinate wrapper
  -h, --help          Show this help message
EOF
      exit 0
      ;;
    *)
      echo "Unknown option: $1" >&2
      exit 1
      ;;
  esac
done

if [[ ! -x "./build/tsptw" ]]; then
  echo "ERROR: ./build/tsptw not found or not executable. Build first with:" >&2
  echo "  cmake -B build && cmake --build build" >&2
  exit 1
fi

if ! command -v "$PYTHON_BIN" >/dev/null 2>&1; then
  echo "ERROR: Python binary '$PYTHON_BIN' not found." >&2
  exit 1
fi

if ! "$PYTHON_BIN" -c "import matplotlib, numpy, scipy" >/dev/null 2>&1; then
  echo "ERROR: '$PYTHON_BIN' is missing matplotlib, numpy, or scipy." >&2
  exit 1
fi

ABLATION_DIR="$OUT_ROOT/ablation_n1000_multiseed"
FIG_DIR="$OUT_ROOT/figures"
PLOT_OUT="$FIG_DIR/fig4_ablation.png"
LOG_FILE="$OUT_ROOT/ablation_run.log"

mkdir -p "$ABLATION_DIR" "$FIG_DIR"

read -r -a SEED_ARR <<< "$ABLATION_SEEDS"
NUM_SEEDS="${#SEED_ARR[@]}"
TOTAL_RUNS=$((10 * 15 * NUM_SEEDS))
EST_MIN=$(( (TOTAL_RUNS * ABLATION_TIME + JOBS * 60 - 1) / (JOBS * 60) ))

echo "================================================================"
echo "Post-Audit Multi-Seed Ablation Catch-Up (N=1000)"
echo "  Python   : $PYTHON_BIN"
echo "  Jobs     : $JOBS"
echo "  Seeds    : $ABLATION_SEEDS ($NUM_SEEDS seeds)"
echo "  Time/run : ${ABLATION_TIME}s"
echo "  Est. wall: ~${EST_MIN} min ($TOTAL_RUNS runs / $JOBS workers)"
echo "  Out dir  : $ABLATION_DIR"
echo "  Plot out : $PLOT_OUT"
echo "  Log file : $LOG_FILE"
echo "  Started  : $(date '+%Y-%m-%d %H:%M:%S')"
echo "================================================================"

run_ablation() {
  "$PYTHON_BIN" scripts/run_ablation_multiseed.py \
    --seeds "${SEED_ARR[@]}" \
    --time "$ABLATION_TIME" \
    --jobs "$JOBS" \
    --binary ./build/tsptw \
    --out-dir "$ABLATION_DIR" \
    --plot-out "$PLOT_OUT" \
    --resume

  echo ""
  echo "Finished : $(date '+%Y-%m-%d %H:%M:%S')"
  echo "Outputs  :"
  echo "  - $ABLATION_DIR/ablation_raw.csv"
  echo "  - $ABLATION_DIR/ablation_summary.md"
  echo "  - $ABLATION_DIR/ablation_latex_rows.tex"
  echo "  - $PLOT_OUT"
  echo "Next     : Copy $PLOT_OUT to report/figures/fig4_ablation.png when ready."
}

if [[ "$NO_CAFFEINATE" != "1" ]] && command -v caffeinate >/dev/null 2>&1; then
  caffeinate -dims bash -c "$(declare -p PYTHON_BIN JOBS ABLATION_TIME ABLATION_DIR PLOT_OUT); $(declare -p SEED_ARR); $(declare -f run_ablation); run_ablation" 2>&1 | tee -a "$LOG_FILE"
else
  run_ablation 2>&1 | tee -a "$LOG_FILE"
fi
