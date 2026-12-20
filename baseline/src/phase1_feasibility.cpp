#include "phase1_feasibility.hpp"
#include <algorithm>
#include <utility>

namespace baseline {

Phase1Feasibility::Phase1Feasibility(const Instance &inst)
    : inst_(inst),
      finishPrefix_(inst.n + 1, 0),
      penaltyPrefix_(inst.n + 1, 0),
      dirtyFromPos_(1) {
    violatedPositions_.reserve(inst.n);
    satisfiedPositions_.reserve(inst.n);
}

RouteSolution Phase1Feasibility::createRandomTour(std::mt19937 &rng) {
    const int n = inst_.n;
    RouteSolution sol(n);
    if (n <= 1) {
        dirtyFromPos_ = 1;
        return sol;
    }

    std::uniform_int_distribution<int> posDist(1, n);
    const int numSwaps = std::max(1, n / 2);
    for (int i = 0; i < numSwaps; i++) {
        int p1 = posDist(rng);
        int p2 = posDist(rng);
        std::swap(sol.tour[p1], sol.tour[p2]);
    }
    dirtyFromPos_ = 1;
    return sol;
}

int64_t Phase1Feasibility::recomputePenaltyIncremental(const std::vector<int> &tour) noexcept {
    const int n = inst_.n;
    if (n == 0) return 0;

    finishPrefix_[0] = 0;
    penaltyPrefix_[0] = 0;

    const int startPos = std::clamp(dirtyFromPos_, 1, n + 1);
    int64_t currFinish = finishPrefix_[startPos - 1];
    int64_t currPenalty = penaltyPrefix_[startPos - 1];

    for (int k = startPos; k <= n; k++) {
        const int u = tour[k - 1];
        const int v = tour[k];
        const int64_t arrivalV = currFinish + inst_.travel(u, v);
        const int64_t startV = std::max<int64_t>(arrivalV, inst_.earliest[v]);
        currFinish = startV + inst_.service[v];
        finishPrefix_[k] = currFinish;

        if (currFinish > inst_.latest[v]) {
            currPenalty += (currFinish - inst_.latest[v]);
        }
        penaltyPrefix_[k] = currPenalty;
    }

    dirtyFromPos_ = n + 1;
    return penaltyPrefix_[n];
}

void Phase1Feasibility::shiftAndMarkDirty(std::vector<int> &tour, int fromPos, int toPos) noexcept {
    if (fromPos == toPos) return;
    const int minPos = std::min(fromPos, toPos);
    if (minPos < dirtyFromPos_) {
        dirtyFromPos_ = minPos;
    }
    apply1ShiftMove(tour, fromPos, toPos);
}

void Phase1Feasibility::partitionPositions(const std::vector<int> &tour) noexcept {
    violatedPositions_.clear();
    satisfiedPositions_.clear();

    const int n = inst_.n;
    int64_t currFinish = 0;
    for (int k = 1; k <= n; k++) {
        const int u = tour[k - 1];
        const int v = tour[k];
        const int64_t arrivalV = currFinish + inst_.travel(u, v);
        currFinish = std::max<int64_t>(arrivalV, inst_.earliest[v]) + inst_.service[v];

        if (currFinish > inst_.latest[v]) {
            violatedPositions_.push_back(k);
        } else {
            satisfiedPositions_.push_back(k);
        }
    }
}

int64_t Phase1Feasibility::runPenaltyLocalSearch(std::vector<int> &tour,
                                                 std::mt19937 &rng,
                                                 const WallTimer &timer,
                                                 double timeLimitSec) noexcept {
    const int n = inst_.n;
    int64_t bestPenalty = recomputePenaltyIncremental(tour);
    if (bestPenalty == 0 || n <= 1) return bestPenalty;

    partitionPositions(tour);
    int vSize = static_cast<int>(violatedPositions_.size());
    int sSize = static_cast<int>(satisfiedPositions_.size());

    int stepCounter = 0;
    while (bestPenalty > 0 && (vSize > 0 || sSize > 0)) {
        if ((++stepCounter & 15) == 0 && timer.elapsedSeconds() >= timeLimitSec) {
            break;
        }

        bool keepStage = true;
        const int savedVSize = vSize;
        const int savedSSize = sSize;

        while (keepStage && vSize > 0) {
            if ((++stepCounter & 31) == 0 && timer.elapsedSeconds() >= timeLimitSec) {
                keepStage = false;
                break;
            }
            int pick = static_cast<int>(rng() % static_cast<uint32_t>(vSize));
            int fromPos = violatedPositions_[pick];
            int movedNode = tour[fromPos];

            bool improved = false;
            for (int toPos = fromPos - 1; toPos >= 1; toPos--) {
                if (!inst_.isCompatible(movedNode, tour[toPos])) {
                    break;
                }
                shiftAndMarkDirty(tour, fromPos, toPos);
                int64_t candPenalty = recomputePenaltyIncremental(tour);
                if (candPenalty < bestPenalty) {
                    bestPenalty = candPenalty;
                    improved = true;
                    break;
                }
                shiftAndMarkDirty(tour, toPos, fromPos);
            }

            if (improved) {
                if (bestPenalty == 0) {
                    keepStage = false;
                    break;
                }
                partitionPositions(tour);
                vSize = static_cast<int>(violatedPositions_.size());
                sSize = static_cast<int>(satisfiedPositions_.size());
            } else {
                vSize--;
                std::swap(violatedPositions_[pick], violatedPositions_[vSize]);
            }
        }

        while (keepStage && sSize > 0) {
            if ((++stepCounter & 31) == 0 && timer.elapsedSeconds() >= timeLimitSec) {
                keepStage = false;
                break;
            }
            int pick = static_cast<int>(rng() % static_cast<uint32_t>(sSize));
            int fromPos = satisfiedPositions_[pick];
            int movedNode = tour[fromPos];

            bool improved = false;
            for (int toPos = fromPos + 1; toPos <= n; toPos++) {
                if (!inst_.isCompatible(tour[toPos], movedNode)) {
                    break;
                }
                shiftAndMarkDirty(tour, fromPos, toPos);
                int64_t candPenalty = recomputePenaltyIncremental(tour);
                if (candPenalty < bestPenalty) {
                    bestPenalty = candPenalty;
                    improved = true;
                    break;
                }
                shiftAndMarkDirty(tour, toPos, fromPos);
            }

            if (improved) {
                if (bestPenalty == 0) {
                    keepStage = false;
                    break;
                }
                partitionPositions(tour);
                vSize = static_cast<int>(violatedPositions_.size());
                sSize = static_cast<int>(satisfiedPositions_.size());
            } else {
                sSize--;
                std::swap(satisfiedPositions_[pick], satisfiedPositions_[sSize]);
            }
        }

        if (!keepStage || bestPenalty == 0) break;
        if (timer.elapsedSeconds() >= timeLimitSec) break;

        if (vSize == 0 && sSize == 0) {
            vSize = savedVSize;
            sSize = savedSSize;
        }

        while (keepStage && vSize > 0) {
            if ((++stepCounter & 31) == 0 && timer.elapsedSeconds() >= timeLimitSec) {
                keepStage = false;
                break;
            }
            int pick = static_cast<int>(rng() % static_cast<uint32_t>(vSize));
            int fromPos = violatedPositions_[pick];
            int movedNode = tour[fromPos];

            bool improved = false;
            for (int toPos = fromPos + 1; toPos <= n; toPos++) {
                if (!inst_.isCompatible(tour[toPos], movedNode)) {
                    break;
                }
                shiftAndMarkDirty(tour, fromPos, toPos);
                int64_t candPenalty = recomputePenaltyIncremental(tour);
                if (candPenalty < bestPenalty) {
                    bestPenalty = candPenalty;
                    improved = true;
                    break;
                }
                shiftAndMarkDirty(tour, toPos, fromPos);
            }

            if (improved) {
                if (bestPenalty == 0) {
                    keepStage = false;
                    break;
                }
                partitionPositions(tour);
                vSize = static_cast<int>(violatedPositions_.size());
                sSize = static_cast<int>(satisfiedPositions_.size());
            } else {
                vSize--;
                std::swap(violatedPositions_[pick], violatedPositions_[vSize]);
            }
        }

        while (keepStage && sSize > 0) {
            if ((++stepCounter & 31) == 0 && timer.elapsedSeconds() >= timeLimitSec) {
                keepStage = false;
                break;
            }
            int pick = static_cast<int>(rng() % static_cast<uint32_t>(sSize));
            int fromPos = satisfiedPositions_[pick];
            int movedNode = tour[fromPos];

            bool improved = false;
            for (int toPos = fromPos - 1; toPos >= 1; toPos--) {
                if (!inst_.isCompatible(movedNode, tour[toPos])) {
                    break;
                }
                shiftAndMarkDirty(tour, fromPos, toPos);
                int64_t candPenalty = recomputePenaltyIncremental(tour);
                if (candPenalty < bestPenalty) {
                    bestPenalty = candPenalty;
                    improved = true;
                    break;
                }
                shiftAndMarkDirty(tour, toPos, fromPos);
            }

            if (improved) {
                if (bestPenalty == 0) {
                    keepStage = false;
                    break;
                }
                partitionPositions(tour);
                vSize = static_cast<int>(violatedPositions_.size());
                sSize = static_cast<int>(satisfiedPositions_.size());
            } else {
                sSize--;
                std::swap(satisfiedPositions_[pick], satisfiedPositions_[sSize]);
            }
        }
    }

    return recomputePenaltyIncremental(tour);
}

RouteSolution Phase1Feasibility::construct(std::mt19937 &rng,
                                           const WallTimer &timer,
                                           double timeLimitSec) {
    const int n = inst_.n;
    RouteSolution current = createRandomTour(rng);
    int64_t currPenalty = runPenaltyLocalSearch(current.tour, rng, timer, timeLimitSec);

    if (currPenalty == 0 || n <= 1 || timer.elapsedSeconds() >= timeLimitSec) {
        evaluateFullRoute(inst_, current, false);
        return current;
    }

    RouteSolution bestCand = current;
    int64_t bestOverallPenalty = currPenalty;

    std::vector<int> candidateTour = current.tour;
    int level = 1;
    const int levelMax = std::max(2, n / 2);
    std::uniform_int_distribution<int> posDist(1, n);

    while (currPenalty > 0 && timer.elapsedSeconds() < timeLimitSec) {
        dirtyFromPos_ = 1;
        for (int s = 0; s < level; s++) {
            int p1 = posDist(rng);
            int p2 = posDist(rng);
            apply1ShiftMove(candidateTour, p1, p2);
        }
        dirtyFromPos_ = 1;

        int64_t candPenalty = runPenaltyLocalSearch(candidateTour, rng, timer, timeLimitSec);
        if (candPenalty < currPenalty) {
            currPenalty = candPenalty;
            current.tour = candidateTour;
            if (candPenalty < bestOverallPenalty) {
                bestOverallPenalty = candPenalty;
                bestCand.tour = candidateTour;
            }
            if (candPenalty == 0) {
                evaluateFullRoute(inst_, current, false);
                return current;
            }
            level = 1;
        } else {
            level++;
            if (level < levelMax) {
                candidateTour = current.tour;
            } else {
                current = createRandomTour(rng);
                currPenalty = runPenaltyLocalSearch(current.tour, rng, timer, timeLimitSec);
                if (currPenalty < bestOverallPenalty) {
                    bestOverallPenalty = currPenalty;
                    bestCand.tour = current.tour;
                }
                if (currPenalty == 0) {
                    evaluateFullRoute(inst_, current, false);
                    return current;
                }
                level = 1;
                candidateTour = current.tour;
            }
        }
    }

    evaluateFullRoute(inst_, bestCand, false);
    return bestCand;
}

}
