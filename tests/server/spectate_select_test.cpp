// 18.4 TV/auto-spectate selection: the empty SpectateMsg sentinel picks the
// highest combined-rated live match, while a named lookup keeps the 12.4
// either-seat behavior. Pure Match objects — no sockets are opened.

#include <gtest/gtest.h>

#include "client.h"
#include "match.h"
#include "spectate_select.h"

#include <memory>
#include <vector>

namespace {

using Matches = std::vector<std::unique_ptr<Match>>;

struct SeatNames {
    const char* white;
    const char* black;
};

Client makeClient(const char* name)
{
    Client client;
    client.name = name;
    return client;
}

// Match keeps references to its two Client objects, so the clients must
// outlive the Matches (the fixtures below own them).
std::unique_ptr<Match> makeMatch(Client& white, Client& black,
                                 double whiteRating, double blackRating)
{
    auto match = std::make_unique<Match>(white, black);
    match->seedRatings({whiteRating, 100.0}, {blackRating, 100.0});
    return match;
}

} // namespace

TEST(SpectateSelectTest, TvPrefersHigherCombinedRating)
{
    Client a1 = makeClient("A1");
    Client a2 = makeClient("A2");
    Client b1 = makeClient("B1");
    Client b2 = makeClient("B2");

    Matches matches;
    matches.push_back(makeMatch(a1, a2, 1400, 1400));
    matches.push_back(makeMatch(b1, b2, 1900, 1800));
    Match* expected = matches.back().get();

    EXPECT_EQ(chess::server::selectSpectateTarget(matches, ""), expected);
}

TEST(SpectateSelectTest, TvTieKeepsMatchOrder)
{
    Client a1 = makeClient("A1");
    Client a2 = makeClient("A2");
    Client b1 = makeClient("B1");
    Client b2 = makeClient("B2");

    Matches matches;
    matches.push_back(makeMatch(a1, a2, 1500, 1500));
    matches.push_back(makeMatch(b1, b2, 1600, 1400));
    Match* first = matches.front().get();

    EXPECT_EQ(chess::server::selectSpectateTarget(matches, ""), first);
}

TEST(SpectateSelectTest, TvSkipsFinishedMatches)
{
    Client a1 = makeClient("A1");
    Client a2 = makeClient("A2");
    Client b1 = makeClient("B1");
    Client b2 = makeClient("B2");

    Matches matches;
    matches.push_back(makeMatch(a1, a2, 2400, 2400));
    matches.push_back(makeMatch(b1, b2, 1500, 1500));
    // Both seats drop: the high-rated match ends (Abort) and is no longer
    // live, so TV must fall through to the running one.
    matches.front()->handleDisconnect(a1);
    matches.front()->handleDisconnect(a2);
    Match* expected = matches.back().get();

    EXPECT_EQ(chess::server::selectSpectateTarget(matches, ""), expected);
}

TEST(SpectateSelectTest, NamedLookupIsCaseInsensitive)
{
    Client a1 = makeClient("Alice");
    Client a2 = makeClient("Bob");
    Client b1 = makeClient("Carol");
    Client b2 = makeClient("Dave");

    Matches matches;
    matches.push_back(makeMatch(a1, a2, 1200, 1200));
    matches.push_back(makeMatch(b1, b2, 2200, 2200));
    Match* aliceMatch = matches.front().get();

    // A named request stays a named request even when the other game is
    // rated higher: TV's ranking only applies to the empty sentinel.
    EXPECT_EQ(chess::server::selectSpectateTarget(matches, "aLiCe"),
              aliceMatch);
    EXPECT_EQ(chess::server::selectSpectateTarget(matches, "dave"),
              matches.back().get());
    EXPECT_EQ(chess::server::selectSpectateTarget(matches, "Nobody"), nullptr);
}
