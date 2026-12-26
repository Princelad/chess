// 12.4 spectator roster formatting: compact "Watching: ..." line with
// name-boundary truncation, plus the Spanish catalog entry.
#include "spectators.h"

#include <gtest/gtest.h>

namespace chess::client {
namespace {

TEST(SpectatorLine, EmptyNamesYieldEmptyLine)
{
    EXPECT_EQ(spectators::spectatorLine({}), "");
}

TEST(SpectatorLine, JoinsNamesWithCommas)
{
    EXPECT_EQ(spectators::spectatorLine({"Alice"}), "Watching: Alice");
    EXPECT_EQ(spectators::spectatorLine({"Alice", "Bob"}),
              "Watching: Alice, Bob");
}

TEST(SpectatorLine, TruncatesAtNameBoundary)
{
    EXPECT_EQ(spectators::spectatorLine({"Alice", "Bob", "Carol", "Dave"}),
              "Watching: Alice, Bob, Carol...");
    EXPECT_EQ(spectators::spectatorLine({"Alice", "Bob"}, 9),
              "Watching: Alice...");
}

TEST(SpectatorLine, SingleLongNameHardCuts)
{
    EXPECT_EQ(spectators::spectatorLine({"VeryLongNameWithoutComma"}, 10),
              "Watching: VeryLon...");
}

TEST(SpectatorLine, SpanishLocale)
{
    ui::strings::setLanguage("es");
    EXPECT_EQ(spectators::spectatorLine({"Alice"}), "Mirando: Alice");
    ui::strings::setLanguage("en");
}

} // namespace
} // namespace chess::client
