#include "gvns_model.hpp"
#include "gvns_solver.hpp"
#include <atomic>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

using namespace baseline;

namespace {

void runBenchmark(const std::string &mode,
                  double timeLimitSec,
                  bool paperFixedStarts,
                  int numThreads) {
    const std::string inDir = "data/input/";
    const std::string outDir = "data/output/gvns_baseline/";
    const std::string resDir = "results/";
    const std::string logDir = "results/logs_gvns/";

    std::filesystem::create_directories(outDir);
    std::filesystem::create_directories(resDir);
    std::filesystem::create_directories(logDir);

    const std::vector<int> smallN = {10, 20, 50};
    const std::vector<std::string> smallIds = {"01", "02", "03", "04", "05", "06", "07", "08", "09", "10"};

    const std::vector<int> bigN = {200, 500, 1000};
    const std::vector<std::string> types = {"tight", "med", "wide"};
    const std::vector<std::string> bigIds = {"01", "02", "03", "04", "05"};

    struct BenchCase {
        std::string name;
        std::string group;
    };
    std::vector<BenchCase> cases;

    if (mode == "all" || mode == "small") {
        for (int n : smallN) {
            for (const auto &id : smallIds) {
                cases.push_back({"n" + std::to_string(n) + "_" + id, "small"});
            }
        }
    }
    if (mode == "all" || mode == "big") {
        for (int n : bigN) {
            for (const auto &tp : types) {
                for (const auto &id : bigIds) {
                    cases.push_back({"n" + std::to_string(n) + "_" + tp + "_" + id, tp});
                }
            }
        }
    }

    if (numThreads <= 0) {
        int hw = static_cast<int>(std::thread::hardware_concurrency());
        numThreads = (hw > 0) ? hw : 4;
    }
    numThreads = std::min(numThreads, std::max(1, static_cast<int>(cases.size())));

    std::cout << "[GVNS Baseline Benchmark] Paper: da Silva & Urrutia (2010)"
              << " | Mode: " << mode
              << " | Threads: " << numThreads
              << " | TimeLimit: " << timeLimitSec << "s"
              << (paperFixedStarts ? " (max 30 starts)" : " (continuous multi-start)") << "\n";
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
        int64_t penalty = 0;
        double elapsed = 0.0;
    };

    std::vector<CaseResult> results(cases.size());
    std::atomic<size_t> nextIdx{0};
    std::mutex printMutex;
    WallTimer wallTimer;

    auto worker = [&]() {
        while (true) {
            size_t idx = nextIdx.fetch_add(1);
            if (idx >= cases.size()) break;

            const auto &tc = cases[idx];
            const std::string inPath = inDir + tc.name + ".inp";
            const std::string outPath = outDir + tc.name + ".out";
            const std::string logPath = logDir + tc.name + ".log";

            Instance inst;
            if (!inst.loadFromFile(inPath)) {
                std::lock_guard<std::mutex> lock(printMutex);
                std::cerr << "[Skip] Cannot load " << inPath << "\n";
                continue;
            }

            GVNSConfig cfg;
            cfg.timeLimitSec = timeLimitSec;
            cfg.runUntilTimeLimit = !paperFixedStarts;
            cfg.seed = 42;

            WallTimer timer;
            RouteSolution sol = solveGVNS(inst, cfg, logPath);
            double elapsed = timer.elapsedSeconds();

            evaluateFullRoute(inst, sol, true);

            if (sol.feasible) {
                std::ofstream outFile(outPath);
                if (outFile.is_open()) {
                    sol.printOpenRoute(outFile);
                }
            }

            results[idx] = {true, inst.n, sol.feasible, sol.travelCost, sol.completionTime, sol.penalty, elapsed};

            {
                std::lock_guard<std::mutex> lock(printMutex);
                std::cout << std::left
                          << std::setw(22) << tc.name
                          << std::setw(8)  << inst.n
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
    const std::string csvPath = resDir + "gvns_baseline_benchmark_results.csv";
    std::ofstream csvOut(csvPath);
    csvOut << "instance,n,group,feasible,travel_cost,completion_time,penalty,runtime_sec\n";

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
               << r.penalty << ","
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

}

int main(int argc, char *argv[]) {
    double timeLimitSec = 3.0;
    int numThreads = 0;
    uint32_t seed = 42;
    bool paperFixedStarts = false;
    std::string customLogPath;
    std::vector<std::string> args;

    for (int i = 1; i < argc; i++) {
        std::string a = argv[i];
        if ((a == "-t" || a == "--time") && i + 1 < argc) {
            timeLimitSec = std::stod(argv[++i]);
        } else if ((a == "-j" || a == "--threads") && i + 1 < argc) {
            numThreads = std::stoi(argv[++i]);
        } else if (a == "--seed" && i + 1 < argc) {
            seed = static_cast<uint32_t>(std::stoul(argv[++i]));
        } else if (a == "--log" && i + 1 < argc) {
            customLogPath = argv[++i];
        } else if (a == "--paper-starts") {
            paperFixedStarts = true;
        } else {
            args.push_back(a);
        }
    }

    if (!args.empty() && args[0] == "--bench") {
        std::string mode = (args.size() >= 2) ? args[1] : "all";
        runBenchmark(mode, timeLimitSec, paperFixedStarts, numThreads);
        return 0;
    }

    if (args.size() >= 1) {
        const std::string inPath = args[0];
        const std::string outPath = (args.size() >= 2) ? args[1] : "";

        Instance inst;
        if (!inst.loadFromFile(inPath)) {
            std::cerr << "Error: Cannot load input file '" << inPath << "'\n";
            return 1;
        }

        if (!customLogPath.empty()) {
            auto parentDir = std::filesystem::path(customLogPath).parent_path();
            if (!parentDir.empty()) {
                std::filesystem::create_directories(parentDir);
            }
        }

        GVNSConfig cfg;
        cfg.timeLimitSec = timeLimitSec;
        cfg.runUntilTimeLimit = !paperFixedStarts;
        cfg.seed = seed;

        WallTimer timer;
        RouteSolution sol = solveGVNS(inst, cfg, customLogPath);
        double elapsed = timer.elapsedSeconds();

        if (!outPath.empty()) {
            if (sol.feasible) {
                auto outParent = std::filesystem::path(outPath).parent_path();
                if (!outParent.empty()) {
                    std::filesystem::create_directories(outParent);
                }
                std::ofstream outFile(outPath);
                if (!outFile.is_open()) {
                    std::cerr << "Error: Cannot write output file '" << outPath << "'\n";
                    return 1;
                }
                sol.printOpenRoute(outFile);
            }
        } else {
            sol.printOpenRoute(std::cout);
        }

        std::cerr << "[GVNS Baseline] Feasible=" << (sol.feasible ? "YES" : "NO")
                  << " | TravelCost=" << sol.travelCost
                  << " | CompletionTime=" << sol.completionTime
                  << " | Penalty=" << sol.penalty
                  << " | Time=" << std::fixed << std::setprecision(4) << elapsed << "s\n";
        return sol.feasible ? 0 : 2;
    }

    std::cerr << "Usage:\n"
              << "  ./baseline/build/gvns_baseline <input.inp> [output.out] [-t <sec>] [--paper-starts]\n"
              << "  ./baseline/build/gvns_baseline --bench [all|small|big] [-t <sec>] [-j <threads>] [--paper-starts]\n";
    return 1;
}
