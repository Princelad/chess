#include "swiss.h"

#include <algorithm>
#include <numeric>

namespace chess::server {

int swissPoints(const SwissEntrant& entrant)
{
    return 2 * entrant.wins + entrant.draws + 2 * entrant.byes;
}

int swissGames(const SwissEntrant& entrant)
{
    return entrant.wins + entrant.losses + entrant.draws + entrant.byes;
}

namespace {

bool playedBefore(const SwissEntrant& entrant, std::int64_t opponentId)
{
    return std::find(entrant.opponents.begin(), entrant.opponents.end(),
                     opponentId) != entrant.opponents.end();
}

} // namespace

SwissPairing swissPair(const std::vector<SwissEntrant>& idle)
{
    SwissPairing pairing;
    if (idle.empty())
        return pairing;

    std::vector<std::size_t> order(idle.size());
    std::iota(order.begin(), order.end(), std::size_t{0});
    std::sort(order.begin(), order.end(),
              [&idle](std::size_t a, std::size_t b) {
                  const int pa = swissPoints(idle[a]);
                  const int pb = swissPoints(idle[b]);
                  if (pa != pb) return pa > pb;
                  if (idle[a].wins != idle[b].wins)
                      return idle[a].wins > idle[b].wins;
                  return idle[a].id < idle[b].id;
              });

    if (order.size() % 2 == 1) {
        // Lowest-ranked (last in score order) sits the round out.
        pairing.bye = order.back();
        order.pop_back();
    }

    std::vector<bool> used(idle.size(), false);
    for (std::size_t i = 0; i < order.size(); ++i) {
        const std::size_t first = order[i];
        if (used[first])
            continue;

        std::size_t pick = idle.size();
        for (std::size_t j = i + 1; j < order.size(); ++j) {
            const std::size_t candidate = order[j];
            if (used[candidate])
                continue;
            if (!playedBefore(idle[first], idle[candidate].id)) {
                pick = candidate;
                break;
            }
        }
        if (pick == idle.size()) {
            // Rematch unavoidable: take the next unpaired entrant.
            for (std::size_t j = i + 1; j < order.size(); ++j) {
                if (!used[order[j]]) {
                    pick = order[j];
                    break;
                }
            }
        }
        // `order` is even-sized and fully paired from here on.
        if (pick == idle.size())
            break;

        used[first] = true;
        used[pick] = true;
        pairing.pairs.emplace_back(first, pick);
    }
    return pairing;
}

SwissTournament::SwissTournament(std::string key, int rounds)
    : key_(std::move(key))
    , rounds_(std::max(rounds, 1))
{
}

std::optional<std::int64_t> SwissTournament::join(const std::string& name,
                                                  std::string& errorOut)
{
    // A finished event reopens as a fresh generation, arena parity.
    if (phase_ == SwissPhase::Finished) {
        entrants_.clear();
        phase_ = SwissPhase::Joining;
        round_ = 0;
    }
    if (phase_ != SwissPhase::Joining) {
        errorOut = "The tournament has already started";
        return std::nullopt;
    }
    if (entrants_.size() >= 100) {
        errorOut = "The tournament is full";
        return std::nullopt;
    }
    if (findByName(name) != 0) {
        errorOut = "That name is already in the tournament";
        return std::nullopt;
    }
    SwissEntrant entrant;
    entrant.id = nextId_++;
    entrant.name = name;
    entrants_.push_back(entrant);
    return entrant.id;
}

bool SwissTournament::leave(std::int64_t id)
{
    auto it = std::find_if(entrants_.begin(), entrants_.end(),
                           [id](const SwissEntrant& e) { return e.id == id; });
    if (it == entrants_.end())
        return false;
    entrants_.erase(it);
    return true;
}

bool SwissTournament::has(std::int64_t id) const
{
    return entrant(id) != nullptr;
}

SwissEntrant* SwissTournament::entrant(std::int64_t id)
{
    auto it = std::find_if(entrants_.begin(), entrants_.end(),
                           [id](const SwissEntrant& e) { return e.id == id; });
    return it == entrants_.end() ? nullptr : &*it;
}

const SwissEntrant* SwissTournament::entrant(std::int64_t id) const
{
    auto it = std::find_if(entrants_.begin(), entrants_.end(),
                           [id](const SwissEntrant& e) { return e.id == id; });
    return it == entrants_.end() ? nullptr : &*it;
}

std::int64_t SwissTournament::findByName(const std::string& name) const
{
    auto it = std::find_if(
        entrants_.begin(), entrants_.end(),
        [&name](const SwissEntrant& e) { return e.name == name; });
    return it == entrants_.end() ? 0 : it->id;
}

void SwissTournament::startEvent()
{
    if (phase_ != SwissPhase::Joining)
        return;
    phase_ = SwissPhase::Playing;
    round_ = 1;
    for (auto& entrant : entrants_)
        entrant.pairedThisRound = false;
}

bool SwissTournament::applyResult(const std::string& whiteName,
                                  const std::string& blackName,
                                  chess::net::GameResult result)
{
    SwissEntrant* white = nullptr;
    SwissEntrant* black = nullptr;
    for (auto& entrant : entrants_) {
        if (entrant.name == whiteName) white = &entrant;
        else if (entrant.name == blackName) black = &entrant;
    }
    if (white == nullptr && black == nullptr)
        return false;

    switch (result) {
        case chess::net::GameResult::WhiteWins:
            if (white) ++white->wins;
            if (black) ++black->losses;
            break;
        case chess::net::GameResult::BlackWins:
            if (white) ++white->losses;
            if (black) ++black->wins;
            break;
        case chess::net::GameResult::Draw:
            if (white) ++white->draws;
            if (black) ++black->draws;
            break;
        default:
            break;
    }

    if (white) white->inGame = false;
    if (black) black->inGame = false;
    return true;
}

bool SwissTournament::roundComplete() const
{
    if (phase_ != SwissPhase::Playing)
        return false;
    // A fresh round has nobody paired yet: not complete until the pairing
    // pass has consumed every remaining row (game or bye) and every game
    // has resolved.
    for (const auto& entrant : entrants_) {
        if (entrant.inGame || !entrant.pairedThisRound)
            return false;
    }
    return true;
}

void SwissTournament::markPlaying(std::int64_t id, bool playing)
{
    if (auto* row = entrant(id)) {
        row->inGame = playing;
        if (playing) row->pairedThisRound = true;
    }
}

void SwissTournament::giveBye(std::int64_t id)
{
    if (auto* row = entrant(id)) {
        ++row->byes;
        row->pairedThisRound = true;
    }
}

bool SwissTournament::advance()
{
    if (!roundComplete())
        return false;
    if (round_ >= rounds_) {
        phase_ = SwissPhase::Finished;
        return true;
    }
    ++round_;
    for (auto& entrant : entrants_)
        entrant.pairedThisRound = false;
    return true;
}

} // namespace chess::server
