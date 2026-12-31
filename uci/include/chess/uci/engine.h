#pragma once

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include <chess/board.h>
#include <chess/move.h>

namespace chess::uci {

struct EngineInfo {
    std::string name;
    std::string author;
};

struct SearchInfo {
    int depth = 0;
    int seldepth = 0;
    int multipv = 1; // UCI omits the token for single-PV engines
    int score_cp = 0;
    bool score_is_mate = false;
    int mate_in = 0;
    std::vector<std::string> pv;
    int time_ms = 0;
    uint64_t nodes = 0;
    uint64_t nps = 0;
};

class UciEngine {
public:
    explicit UciEngine(std::string enginePath);
    ~UciEngine();

    UciEngine(const UciEngine&) = delete;
    UciEngine& operator=(const UciEngine&) = delete;

    EngineInfo init(std::chrono::milliseconds timeout = std::chrono::seconds(5));
    void setOption(const std::string& name, const std::string& value);
    void newGame();
    void position(const std::string& fen,
                  const std::vector<std::string>& moves = {});
    void go(int depth = 0, int movetime_ms = 0, bool infinite = false);
    void stop();
    void quit();

    std::optional<Move> waitBestMove(const Board& board,
                                     std::chrono::milliseconds timeout = std::chrono::seconds(30));
    std::optional<Move> tryGetBestMove(const Board& board);

    // Tri-state poll (audit 1.3): tryGetBestMove cannot distinguish
    // "engine still searching" from "answer consumed but unusable" and
    // "engine died" — a caller that treats nullopt as not-yet wedges
    // forever once a bad bestmove has been consumed (the answer is gone
    // from the buffer, so every later poll returns empty too).
    enum class PollResult {
        NoAnswer, // still searching — poll again later
        Move,     // out carries a legal move for the given board
        Rejected, // bestmove consumed but illegal/(none) for this board
        Dead,     // engine process is gone
    };
    PollResult pollBestMove(const Board& board, Move& out);

    void onInfo(std::function<void(const SearchInfo&)> cb);
    void onLine(std::function<void(const std::string&)> cb);

    bool isRunning() const;

private:
    void send(const std::string& cmd);
    void readerLoop();
    void closeProcess();

    enum class SyncSignal { None, UciOk, ReadyOk };

    std::string m_enginePath;
#if defined(_WIN32)
    void* m_stdinHandle = nullptr;
    void* m_stdoutHandle = nullptr;
    void* m_process = nullptr;
    void* m_job = nullptr;
#else
    int m_stdinFd = -1;
    int m_stdoutFd = -1;
    int m_pid = -1;
#endif

    std::thread m_reader;
    std::atomic<bool> m_running{false};

    mutable std::mutex m_mutex;
    std::condition_variable m_cv;
    std::string m_bestmove;
    // Audit 7.3: a bestmove is stamped with the search generation it
    // answers; every consumer requires an exact match, so an answer of an
    // OLDER search (one that outlived its consumer's timeout, or an
    // unsolicited reply to a flush stop) is discarded instead of surfacing
    // as the answer for the current position. 0 = no search started.
    std::uint64_t m_searchGen = 0;
    std::uint64_t m_bestmoveGen = 0;
    SyncSignal m_syncSignal = SyncSignal::None;
    std::string m_engineName;
    std::string m_engineAuthor;

    std::mutex m_cbMutex;
    std::function<void(const SearchInfo&)> m_onInfo;
    std::function<void(const std::string&)> m_onLine;
};

} // namespace chess::uci
