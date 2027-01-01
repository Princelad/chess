#include "game_review.h"

#include <chess/board.h>
#include <chess/san.h>

#include <gtest/gtest.h>

using namespace chess;
using namespace chess::client;

namespace {

std::vector<Move> movesFor(Board board, const std::vector<std::string>& sans)
{
    std::vector<Move> moves;
    for (const std::string& san : sans) {
        auto move = san::fromSan(board, san);
        EXPECT_TRUE(move);
        if (!move) break;
        moves.push_back(*move);
        board.makeMove(*move);
    }
    return moves;
}

NodeEval evalWith(int cp, const std::string& best = "")
{
    NodeEval out;
    out.scoreCp = cp;
    out.bestSan = best;
    return out;
}

EvalReport reportFor(const std::vector<std::string>& sans)
{
    EvalReport report;
    auto nodes = evalNodes("", sans);
    EXPECT_TRUE(nodes);
    report.nodes = nodes ? std::move(*nodes) : std::vector<EvalNode>{};
    report.evals.assign(report.nodes.size(), NodeResult{});
    return report;
}

void setScored(EvalReport& report, std::size_t index, int cp,
               const std::string& best = "")
{
    report.evals[index].eval = evalWith(cp, best);
    report.evals[index].valid = true;
}

} // namespace

TEST(GameReview, StreamingClassifiesOnlyCompletedMovePairs)
{
    const std::vector<std::string> sans = {"e4", "e5", "Nf3"};
    const Board start = Board::fromStartPos();
    const auto moves = movesFor(start, sans);
    EvalReport report = reportFor(sans);

    setScored(report, 0, 0, "e4");
    setScored(report, 1, 0);

    auto partial = review::build(report, start, moves, sans, {false, false, false});
    EXPECT_FALSE(partial.complete);
    ASSERT_EQ(partial.quality.moves.size(), 1u);
    ASSERT_EQ(partial.classLayer.size(), 1u);
    EXPECT_EQ(partial.classLayer[0],
              static_cast<signed char>(quality::MoveClass::Best));
    EXPECT_TRUE(partial.mistakes.empty());

    // A single valid node cannot finish any move pair yet.
    EvalReport oneNode = report;
    oneNode.evals[1].valid = false;
    auto none = review::build(oneNode, start, moves, sans,
                              {false, false, false});
    EXPECT_FALSE(none.complete);
    EXPECT_TRUE(none.quality.moves.empty());
    EXPECT_TRUE(none.classLayer.empty());
    EXPECT_TRUE(none.mistakes.empty());
}

TEST(GameReview, FullReportMatchesCanonicalLayerAndListsMistakes)
{
    const std::vector<std::string> sans = {"e4", "e5", "Nf3"};
    const Board start = Board::fromStartPos();
    const auto moves = movesFor(start, sans);
    EvalReport report = reportFor(sans);
    setScored(report, 0, 0, "e4");
    setScored(report, 1, 0);
    setScored(report, 2, 500, "Nf3");

    const std::vector<bool> book = {false, false, false};
    auto full = review::build(report, start, moves, sans, book);
    EXPECT_TRUE(full.complete);
    ASSERT_EQ(full.quality.moves.size(), 3u);
    EXPECT_EQ(full.quality.moves[1].klass, quality::MoveClass::Blunder);
    EXPECT_EQ(full.mistakes, (std::vector<int>{1}));
    EXPECT_EQ(full.classLayer,
              quality::classLayerFor(report, start, moves, sans, book));
}

TEST(GameReview, BookFlagMapsToBookMarkerWithoutMistake)
{
    const std::vector<std::string> sans = {"e4"};
    const Board start = Board::fromStartPos();
    const auto moves = movesFor(start, sans);
    EvalReport report = reportFor(sans);
    setScored(report, 0, 0, "e4");

    auto snap = review::build(report, start, moves, sans, {true});
    EXPECT_TRUE(snap.complete);
    ASSERT_EQ(snap.classLayer.size(), 1u);
    EXPECT_EQ(snap.classLayer[0],
              static_cast<signed char>(quality::MoveClass::Book));
    EXPECT_TRUE(snap.mistakes.empty());
}

TEST(GameReview, RefusesMalformedAndEmptyInputs)
{
    const Board start = Board::fromStartPos();
    EvalReport empty;
    auto emptySnap = review::build(empty, start, {}, {}, {});
    EXPECT_FALSE(emptySnap.complete);
    EXPECT_TRUE(emptySnap.quality.moves.empty());

    const std::vector<std::string> sans = {"e4"};
    const auto moves = movesFor(start, sans);
    EvalReport shape = reportFor(sans);
    shape.evals.push_back(NodeResult{});
    auto badShape = review::build(shape, start, moves, sans, {false});
    EXPECT_FALSE(badShape.complete);
    EXPECT_TRUE(badShape.quality.moves.empty());

    EvalReport shortMoves = reportFor(sans);
    setScored(shortMoves, 0, 0);
    auto badMoves = review::build(shortMoves, start, {}, sans, {false});
    EXPECT_TRUE(badMoves.quality.moves.empty());
}

TEST(GameReview, JumpMistakeTargetsPositionAfterMoveAndWraps)
{
    const std::vector<int> mistakes = {1, 4};
    EXPECT_EQ(review::jumpMistake(mistakes, 0, true), 2);
    EXPECT_EQ(review::jumpMistake(mistakes, 2, true), 5);
    EXPECT_EQ(review::jumpMistake(mistakes, 5, true), 2);
    EXPECT_EQ(review::jumpMistake(mistakes, 6, false), 5);
    EXPECT_EQ(review::jumpMistake(mistakes, 5, false), 2);
    EXPECT_EQ(review::jumpMistake(mistakes, 2, false), 5);
    EXPECT_EQ(review::jumpMistake({}, 0, true), -1);
    EXPECT_EQ(review::jumpMistake({}, 0, false), -1);
}
