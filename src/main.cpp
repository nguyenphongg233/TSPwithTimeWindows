#include "alns.hpp"
#include "evaluator.hpp"
#include "exact_search.hpp"
#include "heuristic.hpp"
#include "problem.hpp"
#include "solution.hpp"
#include "spatio_temporal_graph.hpp"
#include "tabu_search.hpp"
#include "telemetry.hpp"
#include "utils.hpp"
#include <algorithm>
#include <atomic>
#include <csignal>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

namespace {

volatile std::sig_atomic_t gStopRequested = 0;

void handleTerminationSignal(int) {
    gStopRequested = 1;
}

bool parseStrictInt(const std::string &text, int &outVal) {
    if (text.empty()) return false;
    char *endPtr = nullptr;
    const long parsed = std::strtol(text.c_str(), &endPtr, 10);
    if (endPtr == nullptr || *endPtr != '\0') return false;
    outVal = static_cast<int>(parsed);
    return true;
}

bool parseStrictDouble(const std::string &text, double &outVal) {
    if (text.empty()) return false;
    char *endPtr = nullptr;
    const double parsed = std::strtod(text.c_str(), &endPtr);
    if (endPtr == nullptr || *endPtr != '\0') return false;
    outVal = parsed;
    return true;
}

}

bool isKnownSolverName(const std::string &name) {
    return name == "heuristic" || name == "alns" || name == "tabu" ||
           name == "bnb" || name == "dp" || name == "astar" || name == "beam";
}

Solution solveInstance(const Problem &problem,
                       const std::string &solverName = "heuristic",
                       const std::string &logPath = "",
                       double customTimeLimit = -1.0,
                       const SolverConfig &baseCfg = SolverConfig{},
                       const TabuConfig &baseTabuCfg = TabuConfig{},
                       int beamWidth = 64,
                       TelemetrySink *telemetry = nullptr,
                       const volatile std::sig_atomic_t *stopFlag = nullptr) {
    if (solverName == "heuristic") {
        const double initLimit = (customTimeLimit > 0.0) ? customTimeLimit : 2.0;
        Timer timer;
        TelemetrySink *activeTelemetry = (telemetry != nullptr && telemetry->isEnabled()) ? telemetry : nullptr;
        if (activeTelemetry != nullptr) {
            activeTelemetry->emitInit("heuristic", problem.n, baseCfg.seed, initLimit, {}, {}, baseCfg);
        }
        SpatioTemporalGraph graph(problem);
        Solution sol = buildInitialSolution(problem, baseCfg.seed, initLimit, &graph);
        if (activeTelemetry != nullptr) {
            if (sol.feasible) {
                evaluateSolution(problem, sol, true);
            }
            const double elapsedMs = timer.elapsedSeconds() * 1000.0;
            BestSolutionSnapshot snap;
            bool hasBest = false;
            if (sol.feasible) {
                int64_t totalServiceTime = 0;
                for (int i = 1; i <= problem.n; i++) {
                    totalServiceTime += problem.customers[i].s;
                }
                const int64_t waitingTime = sol.completionTime - sol.travelCost - totalServiceTime;
                snap = activeTelemetry->emitBestSolution(0, elapsedMs, sol, waitingTime, "initial_heuristic", "", "");
                hasBest = true;
            }
            const std::string status = (stopFlag != nullptr && *stopFlag != 0)
                ? "cancelled"
                : (sol.feasible ? "completed" : "infeasible");
            activeTelemetry->emitSummary(status,
                                         0,
                                         elapsedMs,
                                         sol.feasible ? elapsedMs : 0.0,
                                         0,
                                         sol.feasible,
                                         0,
                                         0,
                                         0,
                                         {},
                                         {},
                                         hasBest ? &snap : nullptr);
        }
        return sol;
    }
    if (solverName == "tabu") {
        TabuConfig tcfg = baseTabuCfg;
        tcfg.seed = baseCfg.seed;
        if (customTimeLimit > 0.0) {
            tcfg.timeLimitSec = customTimeLimit;
        } else if (problem.n <= 50) {
            tcfg.timeLimitSec = 0.5;
        } else if (problem.n <= 200) {
            tcfg.timeLimitSec = 2.0;
        } else {
            tcfg.timeLimitSec = 5.0;
        }
        return solveTabu(problem, tcfg, logPath);
    }
    if (solverName == "bnb" || solverName == "dp" || solverName == "astar" || solverName == "beam") {
        ExactSearchConfig ecfg;
        ecfg.seed = baseCfg.seed;
        ecfg.timeLimitSec = (customTimeLimit > 0.0) ? customTimeLimit : 10.0;
        ecfg.beamWidth = beamWidth;
        if (solverName == "bnb")   return solveBranchAndBound(problem, ecfg);
        if (solverName == "dp")    return solveDominanceDP(problem, ecfg);
        if (solverName == "astar") return solveAStar(problem, ecfg);
        return solveBeamSearch(problem, ecfg);
    }
    SolverConfig cfg = baseCfg;
    if (customTimeLimit > 0.0) {
        cfg.timeLimitSec = customTimeLimit;
    } else if (problem.n <= 50) {
        cfg.timeLimitSec = 0.5;
    } else if (problem.n <= 200) {
        cfg.timeLimitSec = 2.0;
    } else {
        cfg.timeLimitSec = 5.0;
    }
    return solveALNS(problem, cfg, logPath, telemetry, stopFlag);
}

void benchmark(const std::string &mode = "all",
               const std::string &solverName = "heuristic",
               double customTimeLimit = -1.0,
               int numThreads = 0,
               const SolverConfig &baseCfg = SolverConfig{},
               const TabuConfig &baseTabuCfg = TabuConfig{},
               const std::string &customCsvTag = "",
               int beamWidth = 64) {
    const std::string inDir = "data/input/";
    const std::string outDir = "data/output/" + solverName + "/";
    const std::string resDir = "results/";
    const std::string logDir = "results/logs/";

    std::filesystem::create_directories(outDir);
    std::filesystem::create_directories(resDir);
    if (solverName == "alns" || solverName == "tabu") {
        std::filesystem::create_directories(logDir);
    }

    const std::vector<int> nC = {10, 20, 50};
    const std::vector<std::string> nT = {"01", "02", "03", "04", "05", "06", "07", "08", "09", "10"};
    const std::vector<int> bnC = {200, 500, 1000};
    const std::vector<std::string> type = {"tight", "med", "wide"};
    const std::vector<std::string> bnT = {"01", "02", "03", "04", "05"};

    struct BenchCase {
        std::string name;
        std::string group;
    };
    std::vector<BenchCase> cases;

    if (mode == "all" || mode == "small") {
        for (int n : nC) {
            for (const auto &id : nT) {
                cases.push_back({"n" + std::to_string(n) + "_" + id, "small"});
            }
        }
    }

    if (mode == "all" || mode == "big") {
        for (int n : bnC) {
            for (const auto &tp : type) {
                for (const auto &id : bnT) {
                    cases.push_back({"n" + std::to_string(n) + "_" + tp + "_" + id, tp});
                }
            }
        }
    }

    if (numThreads <= 0) {
        const int hw = static_cast<int>(std::thread::hardware_concurrency());
        numThreads = (hw > 0) ? hw : 4;
    }
    numThreads = std::min(numThreads, std::max(1, static_cast<int>(cases.size())));

    std::cout << "[Benchmark] Solver: " << solverName
              << " | Mode: " << mode
              << " | Threads: " << numThreads;
    if (customTimeLimit > 0.0) {
        std::cout << " | TimeLimit: " << customTimeLimit << "s";
    }
    std::cout << "\n";
    std::cout << std::left
              << std::setw(22) << "Instance"
              << std::setw(8)  << "N"
              << std::setw(10) << "Group"
              << std::setw(10) << "Feasible"
              << std::setw(14) << "TravelCost"
              << std::setw(16) << "CompletionTime"
              << std::setw(12) << "Time(s)" << "\n";
    std::cout << std::string(92, '-') << "\n";

    struct CaseResult {
        bool loaded = false;
        int n = 0;
        bool feasible = false;
        int64_t travelCost = 0;
        int64_t completionTime = 0;
        double elapsed = 0.0;
    };

    std::vector<CaseResult> results(cases.size());
    std::atomic<size_t> nextIdx{0};
    std::mutex printMutex;
    Timer wallTimer;

    auto worker = [&]() {
        while (true) {
            const size_t idx = nextIdx.fetch_add(1);
            if (idx >= cases.size()) break;

            const auto &tc = cases[idx];
            const std::string inPath = inDir + tc.name + ".inp";
            const std::string outPath = outDir + tc.name + ".out";

            Problem problem;
            if (!problem.loadFromFile(inPath)) {
                std::lock_guard<std::mutex> lock(printMutex);
                std::cerr << "[Skip] Cannot load " << inPath << " (run --gen first)\n";
                continue;
            }

            Timer timer;
            const std::string logPath = (solverName == "alns" || solverName == "tabu")
                ? (logDir + solverName + "_" + tc.name + ".log")
                : "";
            Solution sol = solveInstance(problem, solverName, logPath, customTimeLimit, baseCfg, baseTabuCfg, beamWidth);
            const double elapsed = timer.elapsedSeconds();

            evaluateSolution(problem, sol, true);

            if (sol.feasible) {
                std::ofstream outFile(outPath);
                if (outFile.is_open()) {
                    sol.print(outFile);
                }
            }

            results[idx] = {true, problem.n, sol.feasible, sol.travelCost, sol.completionTime, elapsed};

            {
                std::lock_guard<std::mutex> lock(printMutex);
                std::cout << std::left
                          << std::setw(22) << tc.name
                          << std::setw(8)  << problem.n
                          << std::setw(10) << tc.group
                          << std::setw(10) << (sol.feasible ? "YES" : "NO")
                          << std::setw(14) << (sol.feasible ? std::to_string(sol.travelCost) : "-")
                          << std::setw(16) << (sol.feasible ? std::to_string(sol.completionTime) : "-")
                          << std::fixed << std::setprecision(4) << std::setw(12) << elapsed << "\n";
            }
        }
    };

    std::vector<std::thread> threads;
    threads.reserve(numThreads);
    for (int t = 0; t < numThreads; t++) {
        threads.emplace_back(worker);
    }
    for (auto &th : threads) {
        th.join();
    }

    const double wallElapsed = wallTimer.elapsedSeconds();

    const std::string csvName = customCsvTag.empty()
        ? (solverName + "_benchmark_results.csv")
        : (customCsvTag + "_benchmark_results.csv");
    const std::string csvPath = resDir + csvName;
    std::ofstream csvOut(csvPath);
    csvOut << "instance,n,group,feasible,travel_cost,completion_time,runtime_sec\n";

    int totalCases = 0;
    int feasibleCases = 0;
    int64_t sumFeasibleCost = 0;
    double totalCpuTime = 0.0;

    for (size_t i = 0; i < cases.size(); i++) {
        const auto &tc = cases[i];
        const auto &r = results[i];
        if (!r.loaded) continue;

        totalCases++;
        totalCpuTime += r.elapsed;
        if (r.feasible) {
            feasibleCases++;
            sumFeasibleCost += r.travelCost;
        }

        csvOut << tc.name << ","
               << r.n << ","
               << tc.group << ","
               << (r.feasible ? 1 : 0) << ","
               << r.travelCost << ","
               << r.completionTime << ","
               << std::fixed << std::setprecision(6) << r.elapsed << "\n";
    }

    std::cout << std::string(92, '-') << "\n";
    std::cout << "[Summary] Feasible: " << feasibleCases << "/" << totalCases
              << " | Avg Feasible Cost: " << (feasibleCases > 0 ? sumFeasibleCost / feasibleCases : 0)
              << " | Wall Time: " << std::fixed << std::setprecision(4) << wallElapsed
              << "s (CPU sum: " << totalCpuTime << "s)\n";
    std::cout << "[Saved]   Routes  -> '" << outDir << "'\n";
    std::cout << "[Saved]   CSV     -> '" << csvPath << "'\n";
}

int main(int argc, char *argv[]) {
    double customTimeLimit = -1.0;
    int numThreads = 0;
    int beamWidth = 64;
    std::string customLogPath;
    std::string customCsvTag;
    SolverConfig baseCfg;
    TabuConfig baseTabuCfg;
    TelemetryConfig telemetryCfg;
    std::vector<std::string> args;

    for (int i = 1; i < argc; i++) {
        const std::string a = argv[i];
        if ((a == "-t" || a == "--time") && i + 1 < argc) {
            customTimeLimit = std::stod(argv[++i]);
        } else if ((a == "-j" || a == "--threads") && i + 1 < argc) {
            numThreads = std::stoi(argv[++i]);
        } else if (a == "--log" && i + 1 < argc) {
            customLogPath = argv[++i];
        } else if (a == "--tag" && i + 1 < argc) {
            customCsvTag = argv[++i];
        } else if (a == "--beam-width" && i + 1 < argc) {
            beamWidth = std::max(1, std::stoi(argv[++i]));
        } else if (a == "--seed" && i + 1 < argc) {
            baseCfg.seed = static_cast<uint32_t>(std::stoul(argv[++i]));
            baseTabuCfg.seed = baseCfg.seed;
        } else if (a == "--stream-json") {
            telemetryCfg.streamStdout = true;
        } else if (a == "--trace-jsonl") {
            if (i + 1 >= argc) {
                std::cerr << "Error: Missing path argument for --trace-jsonl\n";
                return 1;
            }
            telemetryCfg.tracePath = argv[++i];
        } else if (a == "--telemetry-ms") {
            if (i + 1 >= argc) {
                std::cerr << "Error: Missing integer argument for --telemetry-ms\n";
                return 1;
            }
            int parsedMs = 0;
            if (!parseStrictInt(argv[++i], parsedMs)) {
                std::cerr << "Error: Invalid integer for --telemetry-ms\n";
                return 1;
            }
            telemetryCfg.intervalMs = std::clamp(parsedMs, 20, 5000);
        } else if (a == "--tabu-v1") {
            baseTabuCfg = TabuConfig::presetV1(baseCfg.seed);
        } else if (a == "--tabu-v2") {
            baseTabuCfg = TabuConfig::presetV2(baseCfg.seed);
        } else if (a == "--tabu-v3") {
            baseTabuCfg = TabuConfig::presetV3(baseCfg.seed);
        } else if (a == "--tabu-v4") {
            baseTabuCfg = TabuConfig::presetV4(baseCfg.seed);
        } else if (a == "--tabu-v5") {
            baseTabuCfg = TabuConfig::presetV5(baseCfg.seed);
        } else if (a == "--tabu-v6") {
            baseTabuCfg = TabuConfig::presetV6(baseCfg.seed);
        } else if (a == "--move-strat" && i + 1 < argc) {
            const std::string ms = argv[++i];
            if (ms == "all" || ms == "union") {
                baseTabuCfg.moveStrategy = MoveStrategy::Union;
            } else if (ms == "rr" || ms == "roundrobin") {
                baseTabuCfg.moveStrategy = MoveStrategy::RoundRobin;
            } else if (ms == "ring" || ms == "tokenring") {
                baseTabuCfg.moveStrategy = MoveStrategy::TokenRing;
            }
        } else if (a == "--no-rev-oropt") {
            baseTabuCfg.useRevOrOpt = false;
        } else if (a == "--no-double-bridge") {
            baseTabuCfg.useDoubleBridgeEsc = false;
        } else if (a == "--no-timewarp") {
            baseTabuCfg.useTimeWarpO1 = false;
        } else if (a == "--no-oropt-swap") {
            baseTabuCfg.useOrOptAndSwap = false;
        } else if (a == "--no-granular") {
            baseTabuCfg.useGranularSearch = false;
        } else if (a == "--no-osc") {
            baseTabuCfg.useOscillation = false;
        } else if (a == "--no-reactive") {
            baseTabuCfg.useReactiveTabu = false;
        } else if (a == "--no-div") {
            baseTabuCfg.useDiversification = false;
        } else if (a == "--no-pr") {
            baseTabuCfg.usePathRelinking = false;
        } else if (a == "--no-ejection") {
            baseTabuCfg.useEjectionChain = false;
        } else if (a == "--tabu-k" && i + 1 < argc) {
            baseTabuCfg.candidateK = std::stoi(argv[++i]);
        } else if (a == "--no-ls") {
            baseCfg.useLocalSearch = false;
        } else if (a == "--no-adaptive") {
            baseCfg.useAdaptiveWeights = false;
        } else if (a == "--no-random") {
            baseCfg.enableRandomRemoval = false;
        } else if (a == "--no-segment") {
            baseCfg.enableSegmentRemoval = false;
        } else if (a == "--no-related") {
            baseCfg.enableRelatedRemoval = false;
        } else if (a == "--no-elite-edge") {
            baseCfg.enableEliteEdgeRemoval = false;
        } else if (a == "--no-elite") {
            baseCfg.useElitePool = false;
            baseCfg.enableEliteEdgeRemoval = false;
        } else if (a == "--no-greedy") {
            baseCfg.enableGreedyInsertion = false;
        } else if (a == "--no-regret2") {
            baseCfg.enableTwoRegret = false;
        } else if (a == "--no-regret3") {
            baseCfg.enableThreeRegret = false;
        } else if (a == "--no-twpx") {
            baseCfg.enablePartitionCrossover = false;
        } else if (a == "--elite-pool-size" && i + 1 < argc) {
            int val = 0;
            if (!parseStrictInt(argv[++i], val)) {
                std::cerr << "Error: Invalid integer for --elite-pool-size\n";
                return 1;
            }
            baseCfg.elitePoolSize = std::clamp(val, 1, 200);
        } else if (a == "--candidate-k" && i + 1 < argc) {
            int val = 0;
            if (!parseStrictInt(argv[++i], val)) {
                std::cerr << "Error: Invalid integer for --candidate-k\n";
                return 1;
            }
            baseCfg.candidateListSize = std::clamp(val, 4, 128);
        } else if (a == "--initial-temp" && i + 1 < argc) {
            double val = 0.0;
            if (!parseStrictDouble(argv[++i], val)) {
                std::cerr << "Error: Invalid number for --initial-temp\n";
                return 1;
            }
            baseCfg.initialTemp = std::clamp(val, 1.0, 100000.0);
        } else if (a == "--cooling-rate" && i + 1 < argc) {
            double val = 0.0;
            if (!parseStrictDouble(argv[++i], val)) {
                std::cerr << "Error: Invalid number for --cooling-rate\n";
                return 1;
            }
            baseCfg.coolingRate = std::clamp(val, 0.9, 0.99999);
        } else if (a == "--min-destroy" && i + 1 < argc) {
            double val = 0.0;
            if (!parseStrictDouble(argv[++i], val)) {
                std::cerr << "Error: Invalid number for --min-destroy\n";
                return 1;
            }
            baseCfg.minDestroyRatio = std::clamp(val, 0.01, 0.5);
        } else if (a == "--max-destroy" && i + 1 < argc) {
            double val = 0.0;
            if (!parseStrictDouble(argv[++i], val)) {
                std::cerr << "Error: Invalid number for --max-destroy\n";
                return 1;
            }
            baseCfg.maxDestroyRatio = std::clamp(val, 0.02, 0.6);
        } else if (a == "--elite-restart-prob" && i + 1 < argc) {
            double val = 0.0;
            if (!parseStrictDouble(argv[++i], val)) {
                std::cerr << "Error: Invalid number for --elite-restart-prob\n";
                return 1;
            }
            baseCfg.eliteRestartProb = std::clamp(val, 0.0, 1.0);
        } else {
            args.push_back(a);
        }
    }

    if (baseCfg.minDestroyRatio > baseCfg.maxDestroyRatio) {
        baseCfg.minDestroyRatio = baseCfg.maxDestroyRatio;
    }

    if (!args.empty() && args[0] == "--gen") {
        const std::string outDir = (args.size() >= 2) ? args[1] : "data/input";
        Timer timer;
        if (!generateDataset(outDir)) {
            std::cerr << "Error: Failed to generate dataset in " << outDir << "\n";
            return 1;
        }
        std::cout << "[Dataset] Done in " << timer.elapsedSeconds() << "s\n";
        return 0;
    }

    if (!args.empty() && args[0] == "--bench") {
        const std::string mode = (args.size() >= 2) ? args[1] : "all";
        const std::string solverName = (args.size() >= 3) ? args[2] : "heuristic";
        if (!isKnownSolverName(solverName)) {
            std::cerr << "Error: Unknown solver '" << solverName
                      << "'. Expected one of: heuristic, alns, tabu, bnb, dp, astar, beam\n";
            return 1;
        }
        if (args.size() >= 4 && customTimeLimit < 0.0) {
            customTimeLimit = std::stod(args[3]);
        }
        benchmark(mode, solverName, customTimeLimit, numThreads, baseCfg, baseTabuCfg, customCsvTag, beamWidth);
        return 0;
    }

    if (args.empty()) {
        std::cerr << "Usage:\n"
                  << "  1. Generate dataset: " << argv[0] << " --gen [output_dir]\n"
                  << "  2. Run benchmark:    " << argv[0] << " --bench [all|small|big] [heuristic|alns|tabu|bnb|dp|astar|beam] [-t <sec>] [-j <threads>] [--seed <u32>] [--tabu-v1..v6] [--beam-width <W>]\n"
                  << "  3. Solve instance:   " << argv[0] << " <input.inp> [output.out] [heuristic|alns|tabu|bnb|dp|astar|beam] [-t <sec>] [--log <file.log>] [--seed <u32>] [--beam-width <W>]\n";
        return 1;
    }

    const std::string inputFile = args[0];
    const std::string outputFile = (args.size() >= 2 && !isKnownSolverName(args[1])) ? args[1] : "";
    std::string solverName = "heuristic";
    for (size_t i = 1; i < args.size(); i++) {
        if (isKnownSolverName(args[i])) {
            solverName = args[i];
        }
    }

    Timer timer;
    Problem problem;
    if (!problem.loadFromFile(inputFile)) {
        std::cerr << "Error: Cannot load input file '" << inputFile << "'\n";
        return 1;
    }
    std::cerr << "[Info] Loaded N = " << problem.n << " from '" << inputFile
              << "' in " << timer.elapsedSeconds() << "s\n";

    std::string singleLog;
    if (solverName == "alns" || solverName == "tabu") {
        if (!customLogPath.empty()) {
            auto parentDir = std::filesystem::path(customLogPath).parent_path();
            if (!parentDir.empty()) {
                std::filesystem::create_directories(parentDir);
            }
            singleLog = customLogPath;
        } else if (!telemetryCfg.streamStdout && telemetryCfg.tracePath.empty()) {
            std::filesystem::create_directories("results/logs");
            singleLog = "results/logs/last_run.log";
        }
    }

    gStopRequested = 0;
    std::signal(SIGINT, handleTerminationSignal);
    std::signal(SIGTERM, handleTerminationSignal);

    TelemetrySink telemetrySink(telemetryCfg);
    TelemetrySink *sinkPtr = telemetrySink.isEnabled() ? &telemetrySink : nullptr;

    Solution sol = solveInstance(problem, solverName, singleLog, customTimeLimit, baseCfg, baseTabuCfg, beamWidth, sinkPtr, &gStopRequested);

    if (!telemetryCfg.streamStdout) {
        sol.debug();
    }

    if (!outputFile.empty()) {
        std::ofstream outFile(outputFile);
        if (!outFile.is_open()) {
            std::cerr << "Error: Cannot open output file '" << outputFile << "'\n";
            return 1;
        }
        sol.print(outFile);
    } else if (!telemetryCfg.streamStdout) {
        sol.print(std::cout);
    }

    return 0;
}
