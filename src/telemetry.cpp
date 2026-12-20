#include "telemetry.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <iomanip>
#include <iostream>
#include <sstream>

namespace {

void appendEscapedString(std::string &out, const std::string &value) {
    out.push_back('"');
    for (unsigned char ch : value) {
        switch (ch) {
            case '"':
                out.append("\\\"");
                break;
            case '\\':
                out.append("\\\\");
                break;
            case '\b':
                out.append("\\b");
                break;
            case '\f':
                out.append("\\f");
                break;
            case '\n':
                out.append("\\n");
                break;
            case '\r':
                out.append("\\r");
                break;
            case '\t':
                out.append("\\t");
                break;
            default:
                if (ch < 0x20) {
                    char buf[7];
                    std::snprintf(buf, sizeof(buf), "\\u%04x", static_cast<unsigned int>(ch));
                    out.append(buf);
                } else {
                    out.push_back(static_cast<char>(ch));
                }
                break;
        }
    }
    out.push_back('"');
}

void appendNullableString(std::string &out, const std::string &value) {
    if (value.empty()) {
        out.append("null");
    } else {
        appendEscapedString(out, value);
    }
}

void appendFixedDouble(std::string &out, double value, int precision) {
    const double safeVal = std::isfinite(value) ? value : 0.0;
    char buf[64];
    std::snprintf(buf, sizeof(buf), "%.*f", precision, safeVal);
    out.append(buf);
}

void appendBool(std::string &out, bool value) {
    out.append(value ? "true" : "false");
}

void appendStringArray(std::string &out, const std::vector<std::string> &items) {
    out.push_back('[');
    for (size_t i = 0; i < items.size(); i++) {
        if (i > 0) out.push_back(',');
        appendEscapedString(out, items[i]);
    }
    out.push_back(']');
}

void appendDoubleArray(std::string &out, const std::vector<double> &items, int precision) {
    out.push_back('[');
    for (size_t i = 0; i < items.size(); i++) {
        if (i > 0) out.push_back(',');
        appendFixedDouble(out, items[i], precision);
    }
    out.push_back(']');
}

void appendIntArray(std::string &out, const std::vector<int> &items) {
    out.push_back('[');
    for (size_t i = 0; i < items.size(); i++) {
        if (i > 0) out.push_back(',');
        out.append(std::to_string(items[i]));
    }
    out.push_back(']');
}

void appendInt64Array(std::string &out, const std::vector<int64_t> &items) {
    out.push_back('[');
    for (size_t i = 0; i < items.size(); i++) {
        if (i > 0) out.push_back(',');
        out.append(std::to_string(items[i]));
    }
    out.push_back(']');
}

void appendOperatorStatsArray(std::string &out, const std::vector<OperatorStatSnapshot> &stats) {
    out.push_back('[');
    for (size_t i = 0; i < stats.size(); i++) {
        if (i > 0) out.push_back(',');
        out.append("{\"name\":");
        appendEscapedString(out, stats[i].name);
        out.append(",\"uses\":");
        out.append(std::to_string(stats[i].uses));
        out.append(",\"bestFound\":");
        out.append(std::to_string(stats[i].bestFound));
        out.append(",\"totalScore\":");
        appendFixedDouble(out, stats[i].totalScore, 2);
        out.append(",\"finalWeight\":");
        appendFixedDouble(out, stats[i].finalWeight, 4);
        out.push_back('}');
    }
    out.push_back(']');
}

void appendBestSolutionFields(std::string &out, const BestSolutionSnapshot &snap) {
    out.append("\"seq\":");
    out.append(std::to_string(snap.seq));
    out.append(",\"iter\":");
    out.append(std::to_string(snap.iter));
    out.append(",\"elapsedMs\":");
    appendFixedDouble(out, snap.elapsedMs, 3);
    out.append(",\"travelCost\":");
    out.append(std::to_string(snap.travelCost));
    out.append(",\"completionTime\":");
    out.append(std::to_string(snap.completionTime));
    out.append(",\"waitingTime\":");
    out.append(std::to_string(snap.waitingTime));
    out.append(",\"feasible\":");
    appendBool(out, snap.feasible);
    out.append(",\"source\":");
    appendEscapedString(out, snap.source);
    out.append(",\"destroyOp\":");
    appendNullableString(out, snap.destroyOp);
    out.append(",\"repairOp\":");
    appendNullableString(out, snap.repairOp);
    out.append(",\"route\":");
    appendIntArray(out, snap.route);
    out.append(",\"finishTime\":");
    appendInt64Array(out, snap.finishTime);
}

}

TelemetrySink::TelemetrySink(const TelemetryConfig &cfg)
    : streamStdout_(cfg.streamStdout),
      intervalMs_(std::clamp(cfg.intervalMs, 20, 5000)) {
    if (!cfg.tracePath.empty()) {
        std::error_code ec;
        const std::filesystem::path p(cfg.tracePath);
        if (p.has_parent_path()) {
            std::filesystem::create_directories(p.parent_path(), ec);
        }
        traceOut_.open(cfg.tracePath, std::ios::out | std::ios::trunc);
    }
}

bool TelemetrySink::isEnabled() const noexcept {
    return streamStdout_ || traceOut_.is_open();
}

int TelemetrySink::intervalMs() const noexcept {
    return intervalMs_;
}

int TelemetrySink::bestSequence() const noexcept {
    return seq_;
}

bool TelemetrySink::shouldEmitPeriodic(double elapsedMs) const noexcept {
    if (!isEnabled()) return false;
    return (elapsedMs - lastPeriodicMs_) >= static_cast<double>(intervalMs_);
}

void TelemetrySink::writeLine(const std::string &line) {
    if (streamStdout_) {
        std::cout << line << '\n' << std::flush;
    }
    if (traceOut_.is_open()) {
        traceOut_ << line << '\n' << std::flush;
    }
}

void TelemetrySink::emitInit(const std::string &solver,
                             int n,
                             uint32_t seed,
                             double timeLimitSec,
                             const std::vector<std::string> &destroyOps,
                             const std::vector<std::string> &repairOps,
                             const SolverConfig &cfg) {
    if (!isEnabled()) return;

    std::string out;
    out.reserve(512);
    out.append("{\"v\":1,\"type\":\"init\",\"solver\":");
    appendEscapedString(out, solver);
    out.append(",\"n\":");
    out.append(std::to_string(n));
    out.append(",\"seed\":");
    out.append(std::to_string(seed));
    out.append(",\"timeLimitSec\":");
    appendFixedDouble(out, timeLimitSec, 3);
    out.append(",\"telemetryMs\":");
    out.append(std::to_string(intervalMs_));
    out.append(",\"destroyOperators\":");
    appendStringArray(out, destroyOps);
    out.append(",\"repairOperators\":");
    appendStringArray(out, repairOps);
    out.append(",\"config\":{\"useLocalSearch\":");
    appendBool(out, cfg.useLocalSearch);
    out.append(",\"useAdaptiveWeights\":");
    appendBool(out, cfg.useAdaptiveWeights);
    out.append(",\"useElitePool\":");
    appendBool(out, cfg.useElitePool);
    out.append(",\"enablePartitionCrossover\":");
    appendBool(out, cfg.enablePartitionCrossover);
    out.append("}}");

    writeLine(out);
}

BestSolutionSnapshot TelemetrySink::emitBestSolution(int iter,
                                                     double elapsedMs,
                                                     const Solution &sol,
                                                     int64_t waitingTime,
                                                     const std::string &source,
                                                     const std::string &destroyOp,
                                                     const std::string &repairOp) {
    BestSolutionSnapshot snap;
    snap.seq            = ++seq_;
    snap.iter           = iter;
    snap.elapsedMs      = elapsedMs;
    snap.travelCost     = sol.travelCost;
    snap.completionTime = sol.completionTime;
    snap.waitingTime    = waitingTime;
    snap.feasible       = sol.feasible;
    snap.source         = source;
    snap.destroyOp      = destroyOp;
    snap.repairOp       = repairOp;
    snap.route          = sol.route;
    snap.finishTime     = sol.finishTime;

    if (!isEnabled()) return snap;

    std::string out;
    out.reserve(256 + sol.route.size() * 14);
    out.append("{\"v\":1,\"type\":\"best_solution\",");
    appendBestSolutionFields(out, snap);
    out.push_back('}');

    writeLine(out);
    return snap;
}

void TelemetrySink::emitTelemetry(int iter,
                                  double elapsedMs,
                                  int64_t currentCost,
                                  int64_t bestCost,
                                  double temp,
                                  int uninsertedCount,
                                  int elitePoolSize,
                                  const std::vector<double> &destroyWeights,
                                  const std::vector<double> &repairWeights,
                                  int twpxAttempts,
                                  int twpxImprovements) {
    if (!isEnabled()) return;

    lastPeriodicMs_ = elapsedMs;

    std::string out;
    out.reserve(384);
    out.append("{\"v\":1,\"type\":\"telemetry\",\"iter\":");
    out.append(std::to_string(iter));
    out.append(",\"elapsedMs\":");
    appendFixedDouble(out, elapsedMs, 3);
    out.append(",\"currentCost\":");
    out.append(std::to_string(currentCost));
    out.append(",\"bestCost\":");
    out.append(std::to_string(bestCost));
    out.append(",\"temp\":");
    appendFixedDouble(out, temp, 4);
    out.append(",\"uninsertedCount\":");
    out.append(std::to_string(uninsertedCount));
    out.append(",\"elitePoolSize\":");
    out.append(std::to_string(elitePoolSize));
    out.append(",\"destroyWeights\":");
    appendDoubleArray(out, destroyWeights, 4);
    out.append(",\"repairWeights\":");
    appendDoubleArray(out, repairWeights, 4);
    out.append(",\"twpxStats\":{\"attempts\":");
    out.append(std::to_string(twpxAttempts));
    out.append(",\"improvements\":");
    out.append(std::to_string(twpxImprovements));
    out.append("}}");

    writeLine(out);
}

void TelemetrySink::emitSummary(const std::string &status,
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
                                const BestSolutionSnapshot *bestSnapshot) {
    if (!isEnabled()) return;

    std::string out;
    out.reserve(1024 + (bestSnapshot ? bestSnapshot->route.size() * 14 : 0));
    out.append("{\"v\":1,\"type\":\"summary\",\"status\":");
    appendEscapedString(out, status);
    out.append(",\"totalIters\":");
    out.append(std::to_string(totalIters));
    out.append(",\"totalMs\":");
    appendFixedDouble(out, totalMs, 3);
    out.append(",\"timeToBestMs\":");
    appendFixedDouble(out, timeToBestMs, 3);
    out.append(",\"bestIter\":");
    out.append(std::to_string(bestIter));
    out.append(",\"feasible\":");
    appendBool(out, feasible);
    out.append(",\"restarts\":");
    out.append(std::to_string(restarts));
    out.append(",\"eliteRestarts\":");
    out.append(std::to_string(eliteRestarts));
    out.append(",\"elitePoolSize\":");
    out.append(std::to_string(elitePoolSize));
    out.append(",\"destroyStats\":");
    appendOperatorStatsArray(out, destroyStats);
    out.append(",\"repairStats\":");
    appendOperatorStatsArray(out, repairStats);
    out.append(",\"bestSolution\":");
    if (bestSnapshot != nullptr) {
        out.push_back('{');
        appendBestSolutionFields(out, *bestSnapshot);
        out.push_back('}');
    } else {
        out.append("null");
    }
    out.push_back('}');

    writeLine(out);
}
