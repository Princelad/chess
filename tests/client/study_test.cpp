#include "study.h"

#include <chess/board.h>

#include <string>
#include <vector>

#include <gtest/gtest.h>

using namespace chess;
using namespace chess::client;
namespace study = chess::client::study;

namespace {

study::Study sampleStudy()
{
    study::Study s;
    s.startFen = Board::fromStartPos().toFen();
    s.result = "1-0";
    s.sans = {"e4", "e5", "Nf3", "Nc6"};
    s.notes = {"c44", "a0404 a1414", "", "c25", ""};
    return s;
}

} // namespace

TEST(Study, SerializeParseRoundTrip)
{
    const study::Study original = sampleStudy();
    const auto parsed = study::parse(study::serialize(original));
    ASSERT_TRUE(parsed.has_value());

    EXPECT_EQ(parsed->startFen, original.startFen);
    EXPECT_EQ(parsed->result, original.result);
    EXPECT_EQ(parsed->sans, original.sans);
    EXPECT_EQ(parsed->notes, original.notes);
    EXPECT_EQ(parsed->variant, "standard");
}

TEST(Study, NonStandardStartSurvivesRoundTrip)
{
    study::Study s;
    s.startFen = "r3k2r/8/8/8/8/8/8/R3K2R w KQkq - 0 12";
    s.result = "*";
    s.sans = {"O-O", "O-O-O"};
    s.notes.assign(3, "");

    const auto parsed = study::parse(study::serialize(s));
    ASSERT_TRUE(parsed.has_value());
    EXPECT_EQ(parsed->startFen, s.startFen);
    EXPECT_EQ(parsed->sans, s.sans);
}

TEST(Study, VariantTagRoundTripsAndUnknownDegradesOnReplay)
{
    study::Study s = sampleStudy();
    s.variant = "chess960";
    auto parsed = study::parse(study::serialize(s));
    ASSERT_TRUE(parsed.has_value());
    EXPECT_EQ(parsed->variant, "chess960");

    // The stored tag is preserved verbatim; replay validation degrades an
    // unknown tag to standard (the wire convention).
    s.variant = "unknown-future";
    parsed = study::parse(study::serialize(s));
    ASSERT_TRUE(parsed.has_value());
    EXPECT_EQ(parsed->variant, "unknown-future");
    EXPECT_EQ(study::variantForTag("unknown-future"), Variant::Standard);
    EXPECT_EQ(study::variantForTag("standard"), Variant::Standard);
    EXPECT_EQ(study::variantForTag("kingofthehill"), Variant::KingOfTheHill);
}

TEST(Study, RefusesJunkHeadersFensAndIllegalChains)
{
    EXPECT_FALSE(study::parse("not a study\n").has_value());
    EXPECT_FALSE(study::parse("").has_value());

    study::Study illegal = sampleStudy();
    illegal.sans = {"e4", "e5", "Nf6"}; // Nf6 is not legal for White
    EXPECT_FALSE(study::parse(study::serialize(illegal)).has_value());

    study::Study noMovesLine = sampleStudy();
    std::string text = study::serialize(noMovesLine);
    text.erase(text.find("moves"));
    EXPECT_FALSE(study::parse(text).has_value());

    EXPECT_FALSE(study::parse(
        "chess-study 1\nstart " + Board::fromStartPos().toFen()
        + "\nvariant standard\nmoves e4\nbogus line\n").has_value());
}

TEST(Study, MalformedNotesAreSkippedAndOutOfRangePlysIgnored)
{
    study::Study s = sampleStudy();
    std::string text = study::serialize(s);
    text += "note 99 c00\n"; // beyond the chain: ignored
    text += "note x c00\n";  // no numeric ply: skipped

    const auto parsed = study::parse(text);
    ASSERT_TRUE(parsed.has_value());
    ASSERT_EQ(parsed->notes.size(), s.sans.size() + 1);
    EXPECT_EQ(parsed->notes[0], "c44");
    EXPECT_EQ(parsed->notes[1], "a0404 a1414");
}

TEST(Study, ValuelessLinesAreHarmless)
{
    // A hand-edited file with a bare key must degrade, never throw.
    const std::string text =
        "chess-study 1\nstart " + Board::fromStartPos().toFen()
        + "\nresult\nvariant\nnote 0\nmoves\n";
    const auto parsed = study::parse(text);
    ASSERT_TRUE(parsed.has_value());
    EXPECT_TRUE(parsed->sans.empty());
    EXPECT_EQ(parsed->result, "*");
    EXPECT_EQ(parsed->notes.size(), 1u);
}

TEST(Study, PathForSanitizesNames)
{
    const std::string good = study::pathFor("My study-1");
    ASSERT_FALSE(good.empty());
    EXPECT_NE(good.find("/studies/"), std::string::npos);
    EXPECT_NE(good.find(".chessstudy"), std::string::npos);

    EXPECT_TRUE(study::pathFor("").empty());
    EXPECT_TRUE(study::pathFor("a/b").empty());
    EXPECT_TRUE(study::pathFor("...").empty()); // no letter or digit
    EXPECT_TRUE(study::pathFor(std::string(49, 'a')).empty());
}
