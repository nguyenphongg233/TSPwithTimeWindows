#include "model.hpp"
#include "sa_solver.hpp"
#include "tabu_solver.hpp"
#include <atomic>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

using namespace metaheuristics;

namespace {

RouteSolution solveWithAlgorithm(const Instance &inst,
                                 const std::string &algo,
                                 double timeLimitSec,
                                 uint32_t seed,
                                 const std::string &logPath,
                                 uint64_t &outIters,
                                 double &outTtb) {
    if (algo == "ts" || algo == "tabu") {
        TabuConfig cfg;
        cfg.timeLimitSec = timeLimitSec;
        cfg.seed = seed;
        cfg.logFilePath = logPath;
        TabuStats stats;
        RouteSolution sol = solveTabu(inst, cfg, &stats);
        outIters = stats.iterations;
        outTtb = stats.timeToBestSec;
        return sol;
    }

    SAConfig cfg;
    cfg.timeLimitSec = timeLimitSec;
    cfg.seed = seed;
    cfg.logFilePath = logPath;
    SAStats stats;
    RouteSolution sol = solveSA(inst, cfg, &stats);
    outIters = stats.iterations;
    outTtb = stats.timeToBestSec;
    return sol;
}

double defaultTimeLimit(int n) noexcept {
    if (n <= 50) return 0.5;
    if (n <= 200) return 2.0;
    return 5.0;
}

void runBenchmark(const std::string &mode,
                  const std::string &algo,
                  double customTimeLimit,
                  int numThreads,
                  uint32_t seed,
                  const std::string &customCsvTag) {
    const std::string solverKey = (algo == "ts" || algo == "tabu") ? "ts" : "sa";
    const std::string inDir = "data/input/";
    const std::string outDir = "data/output/" + solverKey + "/";
    const std::string resDir = "results/";
    const std::string logDir = "results/logs_" + solverKey + "/";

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

    std::cout << "[Metaheuristics Benchmark] Solver: " << solverKey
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

            const double limit = (customTimeLimit > 0.0) ? customTimeLimit : defaultTimeLimit(inst.n);
            WallTimer caseTimer;
            uint64_t iters = 0;
            double ttb = 0.0;
            RouteSolution sol = solveWithAlgorithm(inst, solverKey, limit, seed, logPath, iters, ttb);
            const double elapsed = caseTimer.elapsedSeconds();

            evaluateFullRoute(inst, sol, true);

            if (sol.feasible) {
                std::ofstream outFile(outPath);
                if (outFile.is_open()) {
                    sol.printOpenRoute(outFile);
                }
            }

            results[idx] = {true, inst.n, sol.feasible, sol.travelCost, sol.completionTime, elapsed};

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
    const std::string csvName = customCsvTag.empty()
        ? (solverKey + "_benchmark_results.csv")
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

void printUsage(const char *prog) {
    std::cerr << "Usage:\n"
              << "  1. Run benchmark:  " << prog << " --bench [all|small|big] [sa|ts] [-t <sec>] [-j <threads>] [--seed <u32>] [--tag <name>]\n"
              << "  2. Solve instance: " << prog << " <input.inp> [output.out] [sa|ts] [-t <sec>] [--seed <u32>] [--log <file.log>]\n";
}

} // namespace

int main(int argc, char *argv[]) {
    double customTimeLimit = -1.0;
    int numThreads = 0;
    uint32_t seed = 42;
    std::string customLogPath;
    std::string customCsvTag;
    std::vector<std::string> args;

    for (int i = 1; i < argc; i++) {
        std::string a = argv[i];
        if ((a == "-t" || a == "--time") && i + 1 < argc) {
            customTimeLimit = std::stod(argv[++i]);
        } else if ((a == "-j" || a == "--threads") && i + 1 < argc) {
            numThreads = std::stoi(argv[++i]);
        } else if (a == "--seed" && i + 1 < argc) {
            seed = static_cast<uint32_t>(std::stoul(argv[++i]));
        } else if (a == "--log" && i + 1 < argc) {
            customLogPath = argv[++i];
        } else if (a == "--tag" && i + 1 < argc) {
            customCsvTag = argv[++i];
        } else {
            args.push_back(a);
        }
    }

    if (args.empty()) {
        printUsage(argv[0]);
        return 1;
    }

    if (args[0] == "--bench") {
        std::string mode = (args.size() >= 2) ? args[1] : "all";
        std::string algo = (args.size() >= 3) ? args[2] : "sa";
        if (args.size() >= 4 && customTimeLimit < 0.0) {
            customTimeLimit = std::stod(args[3]);
        }
        runBenchmark(mode, algo, customTimeLimit, numThreads, seed, customCsvTag);
        return 0;
    }

    const std::string inputFile = args[0];
    std::string outputFile;
    std::string algo = "sa";

    for (size_t i = 1; i < args.size(); i++) {
        if (args[i] == "sa" || args[i] == "ts" || args[i] == "tabu") {
            algo = args[i];
        } else if (outputFile.empty()) {
            outputFile = args[i];
        }
    }

    WallTimer loadTimer;
    Instance inst;
    if (!inst.loadFromFile(inputFile)) {
        std::cerr << "Error: Cannot load input file '" << inputFile << "'\n";
        return 1;
    }
    std::cerr << "[Info] Loaded N = " << inst.n << " from '" << inputFile
              << "' in " << loadTimer.elapsedSeconds() << "s\n";

    if (!customLogPath.empty()) {
        auto parentDir = std::filesystem::path(customLogPath).parent_path();
        if (!parentDir.empty()) {
            std::filesystem::create_directories(parentDir);
        }
    }

    const double limit = (customTimeLimit > 0.0) ? customTimeLimit : defaultTimeLimit(inst.n);
    uint64_t iters = 0;
    double ttb = 0.0;
    RouteSolution sol = solveWithAlgorithm(inst, algo, limit, seed, customLogPath, iters, ttb);
    evaluateFullRoute(inst, sol, true);

    std::cerr << "[Solver] algo=" << ((algo == "ts" || algo == "tabu") ? "ts" : "sa")
              << " | iters=" << iters
              << " | ttb=" << std::fixed << std::setprecision(4) << ttb << "s\n";
    sol.debug(std::cerr);

    if (!outputFile.empty()) {
        auto parentDir = std::filesystem::path(outputFile).parent_path();
        if (!parentDir.empty()) {
            std::filesystem::create_directories(parentDir);
        }
        std::ofstream outFile(outputFile);
        if (!outFile.is_open()) {
            std::cerr << "Error: Cannot open output file '" << outputFile << "'\n";
            return 1;
        }
        sol.printOpenRoute(outFile);
    } else {
        sol.printOpenRoute(std::cout);
    }

    return 0;
}
