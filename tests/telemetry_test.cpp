#include "alns.hpp"
#include "evaluator.hpp"
#include "problem.hpp"
#include "solution.hpp"
#include "telemetry.hpp"
#include "utils.hpp"
#include <csignal>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

namespace {

void require(bool condition, const char *message) {
    if (!condition) {
        std::cerr << "[FAIL] " << message << "\n";
        std::exit(1);
    }
}

std::vector<std::string> readLines(const std::filesystem::path &path) {
    std::ifstream in(path);
    require(in.is_open(), "Failed to open telemetry trace file");
    std::vector<std::string> lines;
    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty()) {
            lines.push_back(line);
        }
    }
    return lines;
}

int64_t extractIntField(const std::string &json, const std::string &key) {
    const std::string needle = "\"" + key + "\":";
    const size_t pos = json.find(needle);
    require(pos != std::string::npos, "Missing expected integer JSON field");
    const char *start = json.c_str() + pos + needle.size();
    char *end = nullptr;
    const long long val = std::strtoll(start, &end, 10);
    require(end != start, "Invalid integer JSON field");
    return static_cast<int64_t>(val);
}

std::vector<int> extractIntArrayField(const std::string &json, const std::string &key) {
    const std::string needle = "\"" + key + "\":[";
    const size_t pos = json.find(needle);
    require(pos != std::string::npos, "Missing expected array JSON field");
    size_t cur = pos + needle.size();
    const size_t endBracket = json.find(']', cur);
    require(endBracket != std::string::npos, "Unterminated array JSON field");

    std::vector<int> result;
    while (cur < endBracket) {
        char *end = nullptr;
        const long val = std::strtol(json.c_str() + cur, &end, 10);
        require(end != json.c_str() + cur, "Invalid integer element in JSON array");
        result.push_back(static_cast<int>(val));
        cur = static_cast<size_t>(end - json.c_str());
        if (cur < endBracket && json[cur] == ',') {
            cur++;
        }
    }
    return result;
}

void testConfigClampingAndEscaping() {
    TelemetryConfig disabledCfg;
    TelemetrySink disabledSink(disabledCfg);
    require(!disabledSink.isEnabled(), "Disabled TelemetrySink must report isEnabled() == false");

    TelemetryConfig lowCfg;
    lowCfg.intervalMs = 5;
    TelemetrySink lowSink(lowCfg);
    require(lowSink.intervalMs() == 20, "intervalMs must clamp lower bound to 20");

    TelemetryConfig highCfg;
    highCfg.intervalMs = 99999;
    TelemetrySink highSink(highCfg);
    require(highSink.intervalMs() == 5000, "intervalMs must clamp upper bound to 5000");

    const std::filesystem::path tracePath =
        std::filesystem::temp_directory_path() / "tsptw_telemetry_escape_test.jsonl";
    std::error_code ec;
    std::filesystem::remove(tracePath, ec);

    TelemetryConfig escCfg;
    escCfg.tracePath = tracePath.string();
    TelemetrySink escSink(escCfg);
    require(escSink.isEnabled(), "Trace-file TelemetrySink must be enabled");

    SolverConfig solverCfg;
    escSink.emitInit("alns", 3, 1, 1.0, {"Op \"Quoted\"\\Slash\nLine"}, {"Repair"}, solverCfg);
    const auto lines = readLines(tracePath);
    require(lines.size() == 1, "Escaping test must emit exactly one line");
    require(lines[0].find("Op \\\"Quoted\\\"\\\\Slash\\nLine") != std::string::npos,
            "JSON string escaping must escape quotes, backslashes, and newlines");

    std::filesystem::remove(tracePath, ec);
}

void testTraceSchemaFeasibilityAndDeterminism() {
    TestGenConfig genCfg;
    genCfg.seed = 2026;
    genCfg.windowSlack = 320;
    Problem prob = generateTestCase(25, genCfg);

    int64_t totalServiceTime = 0;
    for (int i = 1; i <= prob.n; i++) {
        totalServiceTime += prob.customers[i].s;
    }

    SolverConfig cfg;
    cfg.seed = 12345;
    cfg.timeLimitSec = 0.25;

    const std::filesystem::path tracePath =
        std::filesystem::temp_directory_path() / "tsptw_telemetry_trace_test.jsonl";
    std::error_code ec;
    std::filesystem::remove(tracePath, ec);

    TelemetryConfig tCfg;
    tCfg.tracePath = tracePath.string();
    tCfg.intervalMs = 25;
    TelemetrySink sink(tCfg);

    const Solution solWithTelemetry = solveALNS(prob, cfg, "", &sink, nullptr);
    require(solWithTelemetry.feasible, "ALNS with TelemetrySink must find a feasible solution");

    const auto lines = readLines(tracePath);
    require(lines.size() >= 3, "Expected at least init, best_solution, and summary lines");
    require(lines.front().find("\"v\":1,\"type\":\"init\"") != std::string::npos,
            "First JSONL line must be v1 init event");
    require(lines.back().find("\"v\":1,\"type\":\"summary\"") != std::string::npos,
            "Final JSONL line must be v1 summary event");
    require(lines.back().find("\"status\":\"completed\"") != std::string::npos,
            "Summary status must be completed for feasible non-cancelled run");

    int expectedSeq = 0;
    int64_t prevBestCost = INT64_MAX;
    int telemetryCount = 0;
    int64_t lastEmittedBestCost = -1;

    for (const auto &line : lines) {
        require(line.find("\"v\":1") != std::string::npos, "Every JSONL line must include schema version v:1");
        if (line.find("\"type\":\"best_solution\"") != std::string::npos) {
            expectedSeq++;
            const int64_t seq = extractIntField(line, "seq");
            const int64_t travelCost = extractIntField(line, "travelCost");
            const int64_t completionTime = extractIntField(line, "completionTime");
            const int64_t waitingTime = extractIntField(line, "waitingTime");
            require(seq == expectedSeq, "best_solution seq must be strictly monotonic starting at 1");
            require(travelCost <= prevBestCost, "best_solution travelCost must be non-increasing");
            require(waitingTime == completionTime - travelCost - totalServiceTime,
                    "waitingTime must equal completionTime - travelCost - totalServiceTime");
            prevBestCost = travelCost;
            lastEmittedBestCost = travelCost;

            Solution parsedSol;
            parsedSol.route = extractIntArrayField(line, "route");
            evaluateSolution(prob, parsedSol, true);
            require(parsedSol.feasible, "Emitted best_solution route must be feasible");
            require(parsedSol.travelCost == travelCost, "Emitted travelCost must match evaluateSolution");
            require(parsedSol.completionTime == completionTime, "Emitted completionTime must match evaluateSolution");
        } else if (line.find("\"type\":\"telemetry\"") != std::string::npos) {
            telemetryCount++;
        }
    }

    require(expectedSeq >= 1, "At least one best_solution event must be emitted");
    require(telemetryCount >= 1, "At least one periodic telemetry event must be emitted");
    require(lastEmittedBestCost == solWithTelemetry.travelCost,
            "Last best_solution travelCost must match returned Solution");

    const size_t bestObjPos = lines.back().find("\"bestSolution\":{");
    require(bestObjPos != std::string::npos, "Summary must embed final bestSolution object");
    const int64_t summaryBestCost = extractIntField(lines.back().substr(bestObjPos), "travelCost");
    require(summaryBestCost == solWithTelemetry.travelCost,
            "Summary bestSolution.travelCost must match returned Solution");

    std::filesystem::remove(tracePath, ec);

    volatile std::sig_atomic_t initOnlyStop = 1;
    SolverConfig parityCfg;
    parityCfg.seed = 4242;
    parityCfg.timeLimitSec = 1.0;

    const std::filesystem::path parityTrace =
        std::filesystem::temp_directory_path() / "tsptw_telemetry_parity_test.jsonl";
    std::filesystem::remove(parityTrace, ec);
    TelemetryConfig parityTCfg;
    parityTCfg.tracePath = parityTrace.string();
    TelemetrySink paritySink(parityTCfg);

    const Solution baseSol = solveALNS(prob, parityCfg, "", nullptr, &initOnlyStop);
    const Solution teleSol = solveALNS(prob, parityCfg, "", &paritySink, &initOnlyStop);

    require(baseSol.feasible == teleSol.feasible, "Determinism parity: feasible mismatch");
    require(baseSol.travelCost == teleSol.travelCost, "Determinism parity: travelCost mismatch");
    require(baseSol.completionTime == teleSol.completionTime, "Determinism parity: completionTime mismatch");
    require(baseSol.route == teleSol.route, "Determinism parity: route mismatch");
    require(baseSol.finishTime == teleSol.finishTime, "Determinism parity: finishTime mismatch");

    const auto cancelLines = readLines(parityTrace);
    require(!cancelLines.empty(), "Cancelled run must still emit JSONL events");
    require(cancelLines.back().find("\"type\":\"summary\"") != std::string::npos,
            "Cancelled run must end with summary event");
    require(cancelLines.back().find("\"status\":\"cancelled\"") != std::string::npos,
            "Pre-stopped run must emit status:cancelled");

    std::filesystem::remove(parityTrace, ec);
}

}

int main() {
    testConfigClampingAndEscaping();
    testTraceSchemaFeasibilityAndDeterminism();
    std::cout << "[PASS] TelemetryTest passed!\n";
    return 0;
}
