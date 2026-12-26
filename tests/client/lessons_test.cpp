#include "lessons.h"

#include <chess/pgn.h>
#include <chess/types.h>

#include <gtest/gtest.h>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

using namespace chess;
using namespace chess::client;

namespace {

constexpr const char* kOneLesson =
    "[Event \"Ladder mate\"]\n"
    "[Description \"Rooks finish on the back rank.\"]\n"
    "[Result \"1-0\"]\n"
    "[SetUp \"1\"]\n"
    "[FEN \"7k/R7/8/8/8/8/8/1R5K w - - 0 1\"]\n"
    "\n"
    "{Spot the escape squares. [%csl Gh8,Gg8] [%cal Gb1b8]} 1. Rb8# {Mate. [%csl Rh8]} 1-0\n";

} // namespace

TEST(LessonComment, ParsesDirectivesAndStripsThemFromText)
{
    ParsedComment parsed = parseLessonComment(
        "  Control   the center. [%cal Ge2e4,Gd2d4] [%csl Gd4,Gd5,Ge4]  ");
    EXPECT_EQ(parsed.text, "Control the center.");
    ASSERT_EQ(parsed.arrows.size(), 2u);
    EXPECT_EQ(parsed.arrows[0], (AnnotatedArrow{{4, 1}, {4, 3}}));
    EXPECT_EQ(parsed.arrows[1], (AnnotatedArrow{{3, 1}, {3, 3}}));
    ASSERT_EQ(parsed.circles.size(), 3u);
    EXPECT_EQ(parsed.circles[0], (std::pair<int, int>{3, 3}));
    EXPECT_EQ(parsed.circles[1], (std::pair<int, int>{3, 4}));
    EXPECT_EQ(parsed.circles[2], (std::pair<int, int>{4, 3}));
}

TEST(LessonComment, DedupesInvalidAndUnknownDirectives)
{
    ParsedComment parsed = parseLessonComment(
        "Text [%cal Ge2e4,Ge2e4,Bad,Gh1h1] [%foo bar] [%csl Gh8,Gh8,Zz9]");
    EXPECT_EQ(parsed.text, "Text");
    ASSERT_EQ(parsed.arrows.size(), 1u);
    ASSERT_EQ(parsed.circles.size(), 1u);
    EXPECT_EQ(parsed.circles[0], (std::pair<int, int>{7, 7}));
}

TEST(LessonComment, WrapsAtWordBoundaries)
{
    auto lines = wrapLessonText("one two three four", 10);
    ASSERT_EQ(lines.size(), 2u);
    EXPECT_EQ(lines[0], "one two");
    EXPECT_EQ(lines[1], "three four");

    auto hard = wrapLessonText("abcdefgh", 3);
    ASSERT_EQ(hard.size(), 3u);
    EXPECT_EQ(hard[0], "abc");
    EXPECT_EQ(hard[1], "def");
    EXPECT_EQ(hard[2], "gh");
}

TEST(LessonPgn, RejectsMissingEventOrMoves)
{
    PgnGame noEvent;
    noEvent.moves = {Move{}};
    EXPECT_FALSE(lessonFromPgn(noEvent).has_value());

    PgnGame noMoves;
    noMoves.headers = {{"Event", "Empty"}};
    EXPECT_FALSE(lessonFromPgn(noMoves).has_value());

    PgnGame badFen;
    badFen.headers = {{"Event", "Bad"}, {"FEN", "not a fen"}};
    badFen.startPosition = "not a fen";
    badFen.moves = {Move{}};
    EXPECT_FALSE(lessonFromPgn(badFen).has_value());
}

TEST(LessonPgn, AlignsCommentsWithPositions)
{
    auto game = parsePgn(
        "[Event \"Test lesson\"]\n"
        "[Description \"desc\"]\n"
        "[Result \"*\"]\n"
        "\n"
        "{Start note} 1. e4 {After e4 [%cal Ge2e4]} e5 2. Nf3 {After Nf3} *\n");
    ASSERT_TRUE(game.has_value());
    auto lesson = lessonFromPgn(*game);
    ASSERT_TRUE(lesson.has_value());
    EXPECT_EQ(lesson->title, "Test lesson");
    EXPECT_EQ(lesson->description, "desc");
    ASSERT_EQ(lesson->steps.size(), 4u);
    EXPECT_EQ(lesson->steps[0].comment, "Start note");
    EXPECT_EQ(lesson->steps[1].comment, "After e4");
    ASSERT_EQ(lesson->steps[1].arrows.size(), 1u);
    EXPECT_EQ(lesson->steps[1].arrows[0], (AnnotatedArrow{{4, 1}, {4, 3}}));
    EXPECT_EQ(lesson->steps[2].comment, "");
    EXPECT_EQ(lesson->steps[3].comment, "After Nf3");
}

TEST(LessonPgn, BoardAtStepClampsAndAdvances)
{
    auto games = parsePgnMulti(kOneLesson);
    auto lessons = lessonsFromPgn(games);
    ASSERT_EQ(lessons.size(), 1u);
    const Lesson& lesson = lessons.front();

    Board start = boardAtStep(lesson, 0);
    EXPECT_EQ(start.pieceAt(squareOf(0, 6)).type, PieceType::Rook);
    EXPECT_EQ(start.pieceAt(squareOf(7, 7)).type, PieceType::King);

    Board after = boardAtStep(lesson, 99);
    EXPECT_TRUE(after.pieceAt(squareOf(1, 0)).isNone());
    EXPECT_EQ(after.pieceAt(squareOf(1, 7)).type, PieceType::Rook);
}

TEST(LessonLoad, ReadsFirstAvailableDirAndSkipsMissing)
{
    auto dir = std::filesystem::temp_directory_path() /
               ("chess_lesson_test_" +
                std::to_string(std::chrono::steady_clock::now()
                                   .time_since_epoch()
                                   .count()));
    auto other = dir / "second";
    std::filesystem::create_directories(other);

    EXPECT_TRUE(loadLessonsFromDirs({dir.string() + "/"}).empty());
    EXPECT_TRUE(loadLessonsFromDirs({"no/such/dir/"}).empty());

    {
        std::ofstream out(dir / "lessons.pgn");
        out << kOneLesson;
    }
    {
        std::ofstream out(other / "lessons.pgn");
        out << kOneLesson << "\n" << kOneLesson;
    }
    auto first = loadLessonsFromDirs({dir.string() + "/", other.string() + "/"});
    ASSERT_EQ(first.size(), 1u);
    EXPECT_EQ(first.front().title, "Ladder mate");
    auto second = loadLessonsFromDirs({other.string() + "/"});
    ASSERT_EQ(second.size(), 2u);

    std::filesystem::remove_all(dir);
}

TEST(LessonAsset, BundledLessonsLoadWithStepsAndHighlights)
{
    auto lessons = loadLessonsFromDirs({std::string(CHESS_ASSETS_DIR) + "/"});
    ASSERT_GE(lessons.size(), 3u);

    bool sawArrow = false;
    bool sawCircle = false;
    for (const auto& lesson : lessons) {
        EXPECT_FALSE(lesson.title.empty());
        EXPECT_EQ(lesson.steps.size(), lesson.moves.size() + 1);
        bool sawComment = false;
        for (const auto& step : lesson.steps) {
            if (!step.comment.empty())
                sawComment = true;
            if (!step.arrows.empty())
                sawArrow = true;
            if (!step.circles.empty())
                sawCircle = true;
        }
        EXPECT_TRUE(sawComment) << lesson.title;
    }
    EXPECT_TRUE(sawArrow);
    EXPECT_TRUE(sawCircle);
}
