#pragma once

#include <chess/net/messages.h>

#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace chess::server {

// Swiss tournament (18.3). A join window closes, then the event plays a fixed
// number of rounds; every round pairs each member once (odd count = one bye
// worth a win) and advances only after every round game has finished. Scoring
// is stored in half-points (W=2, D=1, L=0, bye=2) so the wire's integer
// `points` field carries it unchanged — the client halves it for display.

struct SwissEntrant {
    std::int64_t id = 0;
    std::string name;
    int wins = 0;
    int losses = 0;
    int draws = 0;
    int byes = 0;
    bool inGame = false;
    // Set once this round has consumed the row (game seated or bye awarded):
    // the next pairing pass skips it, and the round counts as complete only
    // when every remaining row is so marked and no game is running.
    bool pairedThisRound = false;
    // Row ids already played: the pairing pass avoids a repeat while an
    // alternative exists.
    std::vector<std::int64_t> opponents;
};

int swissPoints(const SwissEntrant& entrant);
int swissGames(const SwissEntrant& entrant);

struct SwissPairing {
    // Indices into the `idle` vector passed to swissPair.
    std::vector<std::pair<std::size_t, std::size_t>> pairs;
    std::optional<std::size_t> bye;
};

// Pure pairing over one round's idle entrants: score groups (points DESC,
// wins DESC, id ASC), adjacent pairing, no repeat unless no alternative
// exists. An odd count gives the lowest-ranked entrant the bye.
SwissPairing swissPair(const std::vector<SwissEntrant>& idle);

enum class SwissPhase { Joining, Playing, Finished };

class SwissTournament {
public:
    // rounds < 1 collapses to 1.
    SwissTournament(std::string key, int rounds);

    const std::string& key() const { return key_; }
    int rounds() const { return rounds_; }
    SwissPhase phase() const { return phase_; }
    // 0 while joining, 1..rounds while playing/finished.
    int round() const { return round_; }

    // Adds a member during the join window. A join into a Finished event
    // starts a fresh generation (rows cleared); joining after the window
    // closed is refused.
    std::optional<std::int64_t> join(const std::string& name,
                                     std::string& errorOut);
    bool leave(std::int64_t id);

    bool has(std::int64_t id) const;
    SwissEntrant* entrant(std::int64_t id);
    const SwissEntrant* entrant(std::int64_t id) const;
    std::int64_t findByName(const std::string& name) const;

    const std::vector<SwissEntrant>& entrants() const { return entrants_; }

    // Join-window deadline on the server's steady clock. A join window is
    // over once `nowMs >= deadline` (checked by the caller's pass); the
    // pure event itself never reads a clock.
    void setJoinDeadline(std::int64_t ms) { joinDeadlineMs_ = ms; }
    bool joinWindowElapsed(std::int64_t nowMs) const
    {
        return phase_ == SwissPhase::Joining && nowMs >= joinDeadlineMs_;
    }

    // Join window closed: the first round is open (pairing is the caller's
    // job via swissPair). No-op outside Joining.
    void startEvent();

    // Records one finished game by seat name (arena parity: a reaped seat
    // simply contributes nothing) and clears both rows' inGame flags.
    bool applyResult(const std::string& whiteName, const std::string& blackName,
                     chess::net::GameResult result);

    bool roundComplete() const;

    // Seats a row for the current round / releases it.
    void markPlaying(std::int64_t id, bool playing);

    // Awards the round's bye: one win in the standings, no game.
    void giveBye(std::int64_t id);

    // Moves to the next round, or Finished after the last one. Returns false
    // while a round game is still running (or outside Playing).
    bool advance();

private:
    std::string key_;
    int rounds_ = 1;
    SwissPhase phase_ = SwissPhase::Joining;
    int round_ = 0;
    std::vector<SwissEntrant> entrants_;
    std::int64_t nextId_ = 1;
    std::int64_t joinDeadlineMs_ = 0;
};

} // namespace chess::server
