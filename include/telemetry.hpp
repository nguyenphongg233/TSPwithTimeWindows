#ifndef TELEMETRY_HPP
#define TELEMETRY_HPP

#include "solution.hpp"
#include "utils.hpp"
#include <cstdint>
#include <fstream>
#include <string>
#include <vector>

/**
 * Runtime configuration for structured JSONL solver telemetry:
 * - `streamStdout` : When true, emits compact JSONL event lines to `std::cout` with immediate flush.
 * - `tracePath`    : Optional filesystem path for writing an identical JSONL trace file.
 * - `intervalMs`   : Minimum wall-clock interval in milliseconds between periodic `telemetry` events,
 *                    clamped to `[20, 5000]` (default `100`).
 */
struct TelemetryConfig {
    bool streamStdout     = false;
    std::string tracePath = "";
    int intervalMs        = 100;
};

/**
 * Serializable summary statistics for a single ALNS Destroy or Repair operator.
 */
struct OperatorStatSnapshot {
    std::string name;
    int uses           = 0;
    int bestFound      = 0;
    double totalScore  = 0.0;
    double finalWeight = 1.0;
};

/**
 * Immutable snapshot of a feasible incumbent emitted as a `best_solution` JSONL event
 * and optionally embedded in the terminal `summary` event.
 */
struct BestSolutionSnapshot {
    int seq                = 0;
    int iter               = 0;
    double elapsedMs       = 0.0;
    int64_t travelCost     = 0;
    int64_t completionTime = 0;
    int64_t waitingTime    = 0;
    bool feasible          = false;
    std::string source;
    std::string destroyOp;
    std::string repairOp;
    std::vector<int> route;
    std::vector<int64_t> finishTime;
};

/**
 * Zero-dependency, schema-versioned (`v: 1`) JSONL telemetry writer for TSPTW solvers:
 * - Supports dual output sinks (`std::cout` and/or a trace file) with immediate flushing.
 * - Escapes JSON strings safely and maintains a strictly monotonic 1-based `seq` counter
 *   for every emitted `best_solution` snapshot.
 * - Tracks wall-clock throttling state for periodic `telemetry` emissions without touching PRNG state.
 */
class TelemetrySink {
public:
    explicit TelemetrySink(const TelemetryConfig &cfg);

    bool isEnabled() const noexcept;
    int intervalMs() const noexcept;
    int bestSequence() const noexcept;
    bool shouldEmitPeriodic(double elapsedMs) const noexcept;

    void emitInit(const std::string &solver,
                  int n,
                  uint32_t seed,
                  double timeLimitSec,
                  const std::vector<std::string> &destroyOps,
                  const std::vector<std::string> &repairOps,
                  const SolverConfig &cfg);

    BestSolutionSnapshot emitBestSolution(int iter,
                                          double elapsedMs,
                                          const Solution &sol,
                                          int64_t waitingTime,
                                          const std::string &source,
                                          const std::string &destroyOp,
                                          const std::string &repairOp);

    void emitTelemetry(int iter,
                       double elapsedMs,
                       int64_t currentCost,
                       int64_t bestCost,
                       double temp,
                       int uninsertedCount,
                       int elitePoolSize,
                       const std::vector<double> &destroyWeights,
                       const std::vector<double> &repairWeights,
                       int twpxAttempts,
                       int twpxImprovements);

    void emitSummary(const std::string &status,
                     int totalIters,
                     double totalMs,
                     double timeToBestMs,
                     int bestIter,
                     bool feasible,
                     int restarts,
                     int eliteRestarts,
                     int elitePoolSize,
                     const std::vector<OperatorStatSnapshot> &destroyStats,
                     const std::vector<OperatorStatSnapshot> &repairStats,
                     const BestSolutionSnapshot *bestSnapshot);

private:
    bool streamStdout_     = false;
    int intervalMs_        = 100;
    int seq_               = 0;
    double lastPeriodicMs_ = -1e18;
    std::ofstream traceOut_;

    void writeLine(const std::string &line);
};

#endif
