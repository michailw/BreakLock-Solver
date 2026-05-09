#include <asio.hpp>

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <numeric>
#include <optional>
#include <random>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_set>
#include <vector>

namespace {

constexpr int MINIMUM_ARGUMENT_COUNT = 3;
constexpr int HOST_ARGUMENT_INDEX = 1;
constexpr int PORT_ARGUMENT_INDEX = 2;
constexpr int ZERO_SOLUTIONS = 0;
constexpr int UNIQUE_SOLUTION = 1;
constexpr int TWO_SOLUTIONS_CAP = 2;
constexpr int MIN_EQUATIONS_BEFORE_SOLVE = 8;
constexpr int BIT_INDEX_OFFSET = 1;
constexpr std::uint64_t EMPTY_MASK = 0ULL;

struct IHandshakeInfo {
    int rows = 0;
    int cols = 0;
    int length = 0;
    int minValue = 0;
    int maxValue = 0;
    bool distinct = false;
};

struct ITryResponse {
    bool solved = false;
    int hits = 0;
    int exact = 0;
    int attempts = 0;
};

class BreakLockClient {
public:
    BreakLockClient(const std::string& host, const std::string& port)
        : socket_(ioContext_) {
        asio::ip::tcp::resolver resolver(ioContext_);
        const auto endpoints = resolver.resolve(host, port);
        asio::connect(socket_, endpoints);
    }

    IHandshakeInfo readHandshake() {
        IHandshakeInfo info{};
        while (true) {
            const std::string line = readLine();
            if (line == "ENDHELLO") {
                break;
            }
            parseHandshakeLine(line, info);
        }
        validateHandshake(info);
        return info;
    }

    ITryResponse sendTry(const std::vector<int>& guess) {
        std::ostringstream out;
        out << "TRY";
        for (const int value : guess) {
            out << ' ' << value;
        }
        out << '\n';
        const std::string message = out.str();
        asio::write(socket_, asio::buffer(message));

        const std::string line = readLine();
        return parseTryLine(line);
    }

    void sendQuit() {
        static constexpr std::string_view quitMessage = "QUIT\n";
        asio::write(socket_, asio::buffer(quitMessage.data(), quitMessage.size()));
    }

private:
    static void parseHandshakeLine(const std::string& line, IHandshakeInfo& info) {
        std::istringstream in(line);
        std::string key;
        in >> key;

        if (key == "HELLO") {
            return;
        }
        if (key == "BOARD") {
            in >> info.rows >> info.cols;
            return;
        }
        if (key == "LENGTH") {
            in >> info.length;
            return;
        }
        if (key == "NUMBERS" || key == "DIGITS") {
            in >> info.minValue >> info.maxValue;
            return;
        }
        if (key == "DISTINCT") {
            std::string value;
            in >> value;
            info.distinct = (value == "YES");
            return;
        }
    }

    static void validateHandshake(const IHandshakeInfo& info) {
        const int rangeSize = info.maxValue - info.minValue + BIT_INDEX_OFFSET;
        if (info.rows <= 0 || info.cols <= 0 || info.length <= 0 || rangeSize <= 0) {
            throw std::runtime_error("Invalid handshake parameters");
        }
        if (!info.distinct) {
            throw std::runtime_error("Server does not require distinct values");
        }
        if (rangeSize > static_cast<int>(std::numeric_limits<std::uint64_t>::digits)) {
            throw std::runtime_error("Range too large for bitmask solver");
        }
        if (info.length > rangeSize) {
            throw std::runtime_error("Pattern length exceeds number range");
        }
    }

    static ITryResponse parseTryLine(const std::string& line) {
        std::istringstream in(line);
        std::string key;
        in >> key;

        if (key == "RESULT") {
            ITryResponse response{};
            in >> response.hits >> response.exact;
            return response;
        }

        if (key == "SOLVED") {
            ITryResponse response{};
            response.solved = true;
            in >> response.attempts;
            return response;
        }

        if (key == "ERROR") {
            throw std::runtime_error("Server returned ERROR: " + line);
        }

        throw std::runtime_error("Unexpected server response: " + line);
    }

    std::string readLine() {
        asio::read_until(socket_, streamBuffer_, '\n');
        std::istream input(&streamBuffer_);
        std::string line;
        std::getline(input, line);
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        return line;
    }

    asio::io_context ioContext_;
    asio::ip::tcp::socket socket_;
    asio::streambuf streamBuffer_;
};

struct IEquation {
    std::uint64_t mask = EMPTY_MASK;
    int requiredHits = 0;
};

struct ISolveResult {
    int solutionCount = ZERO_SOLUTIONS;
    std::uint64_t firstSolutionMask = EMPTY_MASK;
};

class MembershipSolver {
public:
    MembershipSolver(int minValue, int maxValue, int targetCount)
        : minValue_(minValue),
          variableCount_(maxValue - minValue + BIT_INDEX_OFFSET),
          targetCount_(targetCount) {}

    void addEquation(const std::vector<int>& guess, int hits) {
        IEquation equation{};
        equation.requiredHits = hits;
        for (const int value : guess) {
            equation.mask |= bitForValue(value);
        }
        equations_.push_back(equation);
    }

    ISolveResult solveUnique() const {
        std::vector<int> variableOrder(variableCount_);
        std::iota(variableOrder.begin(), variableOrder.end(), 0);
        std::vector<int> frequency(variableCount_, 0);
        for (const IEquation& equation : equations_) {
            for (int idx = 0; idx < variableCount_; ++idx) {
                if ((equation.mask & bitForIndex(idx)) != EMPTY_MASK) {
                    ++frequency[idx];
                }
            }
        }
        std::sort(variableOrder.begin(), variableOrder.end(), [&](int a, int b) {
            return frequency[a] > frequency[b];
        });

        std::vector<int> equationAssignedCount(equations_.size(), 0);
        std::vector<int> equationAssignedHits(equations_.size(), 0);

        std::vector<std::vector<int>> variableToEquation(variableCount_);
        std::vector<int> equationBitCount(equations_.size(), 0);
        for (std::size_t equationIdx = 0; equationIdx < equations_.size(); ++equationIdx) {
            const IEquation& equation = equations_[equationIdx];
            equationBitCount[equationIdx] = std::popcount(equation.mask);
            for (int idx = 0; idx < variableCount_; ++idx) {
                if ((equation.mask & bitForIndex(idx)) != EMPTY_MASK) {
                    variableToEquation[idx].push_back(static_cast<int>(equationIdx));
                }
            }
        }

        ISolveResult result{};
        std::uint64_t currentMask = EMPTY_MASK;
        dfs(
            variableOrder,
            variableToEquation,
            equationBitCount,
            equationAssignedCount,
            equationAssignedHits,
            0,
            0,
            currentMask,
            result);
        return result;
    }

    static std::vector<int> maskToValues(std::uint64_t mask, int minValue, int maxValue) {
        std::vector<int> values;
        for (int value = minValue; value <= maxValue; ++value) {
            const int idx = value - minValue;
            if ((mask & bitForIndex(idx)) != EMPTY_MASK) {
                values.push_back(value);
            }
        }
        return values;
    }

private:
    static std::uint64_t bitForIndex(int idx) {
        return std::uint64_t{1} << idx;
    }

    std::uint64_t bitForValue(int value) const {
        return bitForIndex(value - minValue_);
    }

    bool constraintsSatisfiable(
        const std::vector<int>& equationBitCount,
        const std::vector<int>& equationAssignedCount,
        const std::vector<int>& equationAssignedHits) const {
        for (std::size_t equationIdx = 0; equationIdx < equations_.size(); ++equationIdx) {
            const IEquation& equation = equations_[equationIdx];
            const int assignedHits = equationAssignedHits[equationIdx];
            const int unknownCount = equationBitCount[equationIdx] - equationAssignedCount[equationIdx];
            if (assignedHits > equation.requiredHits) {
                return false;
            }
            if (assignedHits + unknownCount < equation.requiredHits) {
                return false;
            }
        }
        return true;
    }

    void dfs(
        const std::vector<int>& variableOrder,
        const std::vector<std::vector<int>>& variableToEquation,
        const std::vector<int>& equationBitCount,
        std::vector<int>& equationAssignedCount,
        std::vector<int>& equationAssignedHits,
        int depth,
        int selectedCount,
        std::uint64_t& currentMask,
        ISolveResult& result) const {
        if (result.solutionCount >= TWO_SOLUTIONS_CAP) {
            return;
        }
        if (depth == variableCount_) {
            if (selectedCount != targetCount_) {
                return;
            }
            if (!constraintsSatisfiable(equationBitCount, equationAssignedCount, equationAssignedHits)) {
                return;
            }
            ++result.solutionCount;
            if (result.solutionCount == UNIQUE_SOLUTION) {
                result.firstSolutionMask = currentMask;
            }
            return;
        }

        const int remainingVariables = variableCount_ - depth;
        if (selectedCount > targetCount_) {
            return;
        }
        if (selectedCount + remainingVariables < targetCount_) {
            return;
        }
        if (!constraintsSatisfiable(equationBitCount, equationAssignedCount, equationAssignedHits)) {
            return;
        }

        const int variableIndex = variableOrder[depth];
        const std::uint64_t variableBit = bitForIndex(variableIndex);

        std::array<int, TWO_SOLUTIONS_CAP> valuesToTry{};
        valuesToTry[0] = 1;
        valuesToTry[1] = 0;
        for (const int value : valuesToTry) {
            const int nextSelectedCount = selectedCount + value;
            if (nextSelectedCount > targetCount_) {
                continue;
            }
            const int nextRemainingVariables = variableCount_ - (depth + BIT_INDEX_OFFSET);
            if (nextSelectedCount + nextRemainingVariables < targetCount_) {
                continue;
            }

            for (const int equationIdx : variableToEquation[variableIndex]) {
                ++equationAssignedCount[equationIdx];
                equationAssignedHits[equationIdx] += value;
            }

            if (value == 1) {
                currentMask |= variableBit;
            } else {
                currentMask &= ~variableBit;
            }

            dfs(
                variableOrder,
                variableToEquation,
                equationBitCount,
                equationAssignedCount,
                equationAssignedHits,
                depth + BIT_INDEX_OFFSET,
                nextSelectedCount,
                currentMask,
                result);

            if (value == 1) {
                currentMask &= ~variableBit;
            }
            for (const int equationIdx : variableToEquation[variableIndex]) {
                --equationAssignedCount[equationIdx];
                equationAssignedHits[equationIdx] -= value;
            }
        }
    }

    int minValue_;
    int variableCount_;
    int targetCount_;
    std::vector<IEquation> equations_;
};

class GuessGenerator {
public:
    GuessGenerator(int minValue, int maxValue, int guessLength)
        : minValue_(minValue),
          maxValue_(maxValue),
          guessLength_(guessLength),
          rng_(std::random_device{}()) {
        for (int value = minValue_; value <= maxValue_; ++value) {
            universe_.push_back(value);
        }
    }

    std::vector<int> nextRandomUnused(std::unordered_set<std::uint64_t>& usedMasks) {
        constexpr int MAX_RANDOM_ATTEMPTS = 256;
        for (int attempt = 0; attempt < MAX_RANDOM_ATTEMPTS; ++attempt) {
            std::shuffle(universe_.begin(), universe_.end(), rng_);
            std::vector<int> guess(universe_.begin(), universe_.begin() + guessLength_);
            const std::uint64_t mask = toMask(guess);
            if (usedMasks.insert(mask).second) {
                return guess;
            }
        }

        for (int start = minValue_; start <= maxValue_ - guessLength_ + BIT_INDEX_OFFSET; ++start) {
            std::vector<int> guess;
            guess.reserve(guessLength_);
            for (int value = start; value < start + guessLength_; ++value) {
                guess.push_back(value);
            }
            const std::uint64_t mask = toMask(guess);
            if (usedMasks.insert(mask).second) {
                return guess;
            }
        }
        throw std::runtime_error("Failed to generate a new guess");
    }

private:
    std::uint64_t toMask(const std::vector<int>& guess) const {
        std::uint64_t mask = EMPTY_MASK;
        for (const int value : guess) {
            const int idx = value - minValue_;
            mask |= (std::uint64_t{1} << idx);
        }
        return mask;
    }

    int minValue_;
    int maxValue_;
    int guessLength_;
    std::mt19937 rng_;
    std::vector<int> universe_;
};

std::vector<int> buildProbeGuess(
    int fixedValue,
    int fixedPosition,
    const std::vector<int>& fillers,
    int length) {
    std::vector<int> guess(length, 0);
    guess[fixedPosition] = fixedValue;
    int fillerIndex = 0;
    for (int position = 0; position < length; ++position) {
        if (position == fixedPosition) {
            continue;
        }
        guess[position] = fillers[fillerIndex];
        ++fillerIndex;
    }
    return guess;
}

int runSolver(const std::string& host, const std::string& port) {
    BreakLockClient client(host, port);
    const IHandshakeInfo info = client.readHandshake();

    MembershipSolver membershipSolver(info.minValue, info.maxValue, info.length);
    GuessGenerator guessGenerator(info.minValue, info.maxValue, info.length);
    std::unordered_set<std::uint64_t> usedMasks;

    std::optional<std::vector<int>> secretSet;
    int equationCount = 0;
    while (!secretSet.has_value()) {
        const std::vector<int> guess = guessGenerator.nextRandomUnused(usedMasks);
        const ITryResponse response = client.sendTry(guess);
        if (response.solved) {
            std::cout << "Solved in " << response.attempts << " attempts\n";
            client.sendQuit();
            return EXIT_SUCCESS;
        }
        membershipSolver.addEquation(guess, response.hits);
        ++equationCount;
        if (equationCount < MIN_EQUATIONS_BEFORE_SOLVE) {
            continue;
        }

        const ISolveResult solveResult = membershipSolver.solveUnique();
        if (solveResult.solutionCount == UNIQUE_SOLUTION) {
            secretSet = MembershipSolver::maskToValues(
                solveResult.firstSolutionMask,
                info.minValue,
                info.maxValue);
        }
    }

    std::vector<int> nonSecretValues;
    nonSecretValues.reserve((info.maxValue - info.minValue + BIT_INDEX_OFFSET) - info.length);
    std::vector<bool> isSecret(info.maxValue - info.minValue + BIT_INDEX_OFFSET, false);
    for (const int value : *secretSet) {
        isSecret[value - info.minValue] = true;
    }
    for (int value = info.minValue; value <= info.maxValue; ++value) {
        if (!isSecret[value - info.minValue]) {
            nonSecretValues.push_back(value);
        }
    }
    if (static_cast<int>(nonSecretValues.size()) < info.length - BIT_INDEX_OFFSET) {
        throw std::runtime_error("Not enough non-secret values for positional probes");
    }

    std::vector<int> freePositions(info.length);
    std::iota(freePositions.begin(), freePositions.end(), 0);
    std::vector<int> finalGuess(info.length, 0);

    const int valuesToLocate = info.length - BIT_INDEX_OFFSET;
    for (int valueIndex = 0; valueIndex < valuesToLocate; ++valueIndex) {
        const int secretValue = (*secretSet)[valueIndex];
        bool located = false;

        for (std::size_t posIdx = 0; posIdx < freePositions.size(); ++posIdx) {
            const int position = freePositions[posIdx];
            const std::vector<int> probe =
                buildProbeGuess(secretValue, position, nonSecretValues, info.length);
            const ITryResponse probeResponse = client.sendTry(probe);
            if (probeResponse.solved) {
                std::cout << "Solved in " << probeResponse.attempts << " attempts\n";
                client.sendQuit();
                return EXIT_SUCCESS;
            }
            if (probeResponse.exact == UNIQUE_SOLUTION) {
                finalGuess[position] = secretValue;
                freePositions.erase(freePositions.begin() + static_cast<long>(posIdx));
                located = true;
                break;
            }
        }

        if (!located) {
            if (freePositions.size() != static_cast<std::size_t>(UNIQUE_SOLUTION)) {
                throw std::runtime_error("Failed to locate a secret value");
            }
            const int remainingPosition = freePositions.front();
            finalGuess[remainingPosition] = secretValue;
            freePositions.erase(freePositions.begin());
        }
    }

    if (freePositions.size() != static_cast<std::size_t>(UNIQUE_SOLUTION)) {
        throw std::runtime_error("Internal error while assigning final position");
    }
    finalGuess[freePositions.front()] = secretSet->back();

    const ITryResponse finalResponse = client.sendTry(finalGuess);
    if (!finalResponse.solved) {
        throw std::runtime_error("Final guess was not accepted as solved");
    }

    std::cout << "Solved in " << finalResponse.attempts << " attempts\n";
    client.sendQuit();
    return EXIT_SUCCESS;
}

}

int main(int argc, char* argv[]) {
    try {
        if (argc < MINIMUM_ARGUMENT_COUNT) {
            std::cerr << "Usage: BreakLock <host> <port>\n";
            return EXIT_FAILURE;
        }
        return runSolver(argv[HOST_ARGUMENT_INDEX], argv[PORT_ARGUMENT_INDEX]);
    } catch (const std::exception& ex) {
        std::cerr << "Error: " << ex.what() << '\n';
        return EXIT_FAILURE;
    }
}
