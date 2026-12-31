// Windows-compiled mock UCI engines for the test suite. CreateProcess cannot
// execute the shebang Python mocks directly, so CMake builds this executable
// once and copies it to the sibling stems the tests select. Behavior is chosen
// from the executable's own basename, mirroring tests/uci/mock_engine*.py.
#include <algorithm>
#include <chrono>
#include <cctype>
#include <iostream>
#include <string>
#include <thread>
#include <vector>

namespace {

std::string basenameNoExt(const char* path)
{
    std::string s = path ? path : "";
    const auto slash = s.find_last_of("/\\");
    if (slash != std::string::npos) s = s.substr(slash + 1);
    const auto dot = s.find_last_of('.');
    if (dot != std::string::npos) s = s.substr(0, dot);
    std::transform(s.begin(), s.end(), s.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}

std::string trim(std::string s)
{
    if (!s.empty() && s.back() == '\r') s.pop_back();
    const auto notSpace = [](unsigned char c) { return !std::isspace(c); };
    const auto first = std::find_if(s.begin(), s.end(), notSpace);
    const auto last = std::find_if(s.rbegin(), s.rend(), notSpace).base();
    if (first >= last) return {};
    return std::string(first, last);
}

void sendLine(const std::string& line)
{
    std::cout << line << '\n' << std::flush;
}

std::vector<std::string> split(const std::string& line)
{
    std::vector<std::string> out;
    std::string token;
    for (char c : line) {
        if (std::isspace(static_cast<unsigned char>(c))) {
            if (!token.empty()) { out.push_back(token); token.clear(); }
        } else {
            token += c;
        }
    }
    if (!token.empty()) out.push_back(token);
    return out;
}

std::vector<std::string> fenRows(const std::string& placement)
{
    std::vector<std::string> rows;
    std::string row;
    for (char c : placement) {
        if (c == '/') { rows.push_back(row); row.clear(); }
        else row += c;
    }
    rows.push_back(row);
    return rows;
}

struct PositionState {
    std::string placement = "rnbqkbnr";
    bool whiteToMove = true;

    void update(const std::string& line)
    {
        const auto parts = split(line);
        if (parts.empty()) return;
        if (parts[0] != "position") return;
        std::size_t i = 1;
        if (i < parts.size() && parts[i] == "startpos") {
            placement = "rnbqkbnr";
            whiteToMove = true;
            ++i;
        } else if (i < parts.size() && parts[i] == "fen") {
            ++i;
            if (i < parts.size()) placement = parts[i++];
            if (i < parts.size()) {
                whiteToMove = (parts[i] == "w");
                ++i;
            }
        }
        if (i < parts.size() && parts[i] == "moves") {
            ++i;
            for (; i < parts.size(); ++i) whiteToMove = !whiteToMove;
        }
    }
};

std::string defaultMove(bool white)
{
    return white ? "e2e4" : "e7e5";
}

int runDefault()
{
    PositionState pos;
    for (std::string line; std::getline(std::cin, line);) {
        line = trim(line);
        if (line.empty()) continue;
        if (line == "uci") {
            sendLine("id name MockEngine 1.0");
            sendLine("id author Test");
            sendLine("uciok");
        } else if (line == "isready") {
            sendLine("readyok");
        } else if (line == "ucinewgame") {
            pos.whiteToMove = true;
            sendLine("readyok");
        } else if (line.compare(0, 8, "position") == 0) {
            pos.update(line);
        } else if (line.compare(0, 2, "go") == 0) {
            const auto parts = split(line);
            int depth = 1;
            for (std::size_t i = 1; i + 1 < parts.size(); ++i) {
                if (parts[i] == "depth") depth = std::stoi(parts[i + 1]);
            }
            const std::string bm = defaultMove(pos.whiteToMove);
            sendLine("info depth " + std::to_string(depth) + " score cp 10 pv " + bm);
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
            sendLine("bestmove " + bm);
        } else if (line == "stop") {
            sendLine("bestmove " + defaultMove(pos.whiteToMove));
        } else if (line == "quit") {
            break;
        }
    }
    return 0;
}

int runFen()
{
    PositionState pos;
    for (std::string line; std::getline(std::cin, line);) {
        line = trim(line);
        if (line.empty()) continue;
        if (line == "uci") {
            sendLine("id name MockFenEngine 1.0");
            sendLine("uciok");
        } else if (line == "isready") {
            sendLine("readyok");
        } else if (line.compare(0, 8, "position") == 0) {
            pos.update(line);
        } else if (line.compare(0, 2, "go") == 0) {
            const auto rows = fenRows(pos.placement);
            std::string bm;
            if (pos.whiteToMove) {
                const std::string& rank1 = rows.back();
                bm = (rank1.size() > 1 && rank1[1] == 'N') ? "b1c3" : "e2e4";
            } else {
                const std::string& rank8 = rows.front();
                bm = (rank8.size() > 1 && rank8[1] == 'n') ? "b8c6" : "e7e5";
            }
            sendLine("info depth 1 score cp 10 pv " + bm);
            sendLine("bestmove " + bm);
        } else if (line == "quit") {
            break;
        }
    }
    return 0;
}

int runNone()
{
    for (std::string line; std::getline(std::cin, line);) {
        line = trim(line);
        if (line.empty()) continue;
        if (line == "uci") {
            sendLine("id name MockNoneEngine 1.0");
            sendLine("uciok");
        } else if (line == "isready") {
            sendLine("readyok");
        } else if (line.compare(0, 2, "go") == 0) {
            sendLine("info depth 1 score cp 0");
            sendLine("bestmove (none)");
        } else if (line == "quit") {
            break;
        }
    }
    return 0;
}

int runOnce()
{
    for (std::string line; std::getline(std::cin, line);) {
        line = trim(line);
        if (line.empty()) continue;
        if (line == "uci") {
            sendLine("id name MockOnceEngine 1.0");
            sendLine("uciok");
        } else if (line == "isready") {
            sendLine("readyok");
        } else if (line.compare(0, 2, "go") == 0) {
            sendLine("info depth 1 score cp 10 pv e7e5");
            sendLine("bestmove e7e5");
            return 0;
        } else if (line == "quit") {
            break;
        }
    }
    return 0;
}

int runStale()
{
    bool firstGo = true;
    for (std::string line; std::getline(std::cin, line);) {
        line = trim(line);
        if (line.empty()) continue;
        if (line == "uci") {
            sendLine("id name MockStaleEngine 1.0");
            sendLine("uciok");
            sendLine("bestmove b1c3");
        } else if (line == "isready") {
            sendLine("readyok");
        } else if (line.compare(0, 2, "go") == 0) {
            if (firstGo) {
                firstGo = false;
                std::this_thread::sleep_for(std::chrono::milliseconds(500));
                sendLine("bestmove e2e4");
            } else {
                sendLine("bestmove a2a3");
            }
        } else if (line == "quit") {
            break;
        }
    }
    return 0;
}

int runMultipv()
{
    for (std::string line; std::getline(std::cin, line);) {
        line = trim(line);
        if (line.empty()) continue;
        if (line == "uci") {
            sendLine("id name MockMultiPvEngine 1.0");
            sendLine("uciok");
        } else if (line == "isready") {
            sendLine("readyok");
        } else if (line.compare(0, 2, "go") == 0) {
            sendLine("info depth 12 seldepth 15 multipv 1 score cp 35 nodes 1200 nps 60000 time 20 pv e2e4 e7e5 g1f3");
            sendLine("info depth 12 seldepth 15 multipv 2 score cp -18 nodes 1200 nps 60000 time 20 pv d2d4 g8f6");
            sendLine("info depth 10 seldepth 12 multipv 3 score mate -2 nodes 900 nps 45000 time 20 pv f1c4 g8f6");
            sendLine("bestmove e2e4");
        } else if (line == "quit") {
            break;
        }
    }
    return 0;
}

int runSlow()
{
    for (std::string line; std::getline(std::cin, line);) {
        line = trim(line);
        if (line.empty()) continue;
        if (line == "uci") {
            std::this_thread::sleep_for(std::chrono::seconds(1));
            sendLine("id name MockSlowEngine 1.0");
            sendLine("uciok");
        } else if (line == "isready") {
            sendLine("readyok");
        } else if (line == "quit") {
            break;
        }
    }
    return 0;
}

int runMute()
{
    for (;;) std::this_thread::sleep_for(std::chrono::seconds(1));
}

int runLateDie()
{
    for (std::string line; std::getline(std::cin, line);) {
        line = trim(line);
        if (line.empty()) continue;
        if (line == "uci") {
            sendLine("id name MockLateDieEngine 1.0");
            sendLine("uciok");
        } else if (line == "isready") {
            sendLine("readyok");
        } else if (line.compare(0, 2, "go") == 0) {
            std::this_thread::sleep_for(std::chrono::milliseconds(500));
            sendLine("bestmove e2e4");
            return 0;
        } else if (line == "quit") {
            break;
        }
    }
    return 0;
}

} // namespace

int main(int argc, char** argv)
{
    std::ios::sync_with_stdio(false);
    const std::string stem = basenameNoExt(argc > 0 ? argv[0] : nullptr);
    if (stem == "mock_engine_fen") return runFen();
    if (stem == "mock_engine_none") return runNone();
    if (stem == "mock_engine_once") return runOnce();
    if (stem == "mock_engine_stale") return runStale();
    if (stem == "mock_engine_multipv") return runMultipv();
    if (stem == "mock_engine_slow") return runSlow();
    if (stem == "mock_engine_mute") return runMute();
    if (stem == "mock_engine_late_die") return runLateDie();
    return runDefault();
}
