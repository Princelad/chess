#include <gtest/gtest.h>

#include <cctype>
#include <string>

#include "harness.h"

namespace chess {
namespace e2e {
namespace {

// 18.1 e2e: private challenge create -> accept -> ordinary WelcomeMsg pair
// with the creator's chosen seat and the agreed time control.
class ChallengeE2eTest : public E2eHarness {};

TEST_F(ChallengeE2eTest, CreateAcceptStartsMatchWithChosenTerms)
{
    auto host = connectClient();
    auto guest = connectClient();

    // The creator picks Black; guests carry their display names.
    sendMsg(host, chess::net::ChallengeCreateMsg{"3+2", "", 1, "Host"});
    auto created = await<chess::net::ChallengeCreatedMsg>(host);
    ASSERT_TRUE(created.has_value());
    EXPECT_EQ(created->timeControl, "3+2");
    EXPECT_EQ(created->variant, "");
    ASSERT_EQ(created->code.size(), 6u);

    // Codes are matched case-insensitively.
    std::string lower = created->code;
    for (char& c : lower)
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));

    sendMsg(guest, chess::net::ChallengeAcceptMsg{lower, "Guest"});

    auto hostWelcome = await<chess::net::WelcomeMsg>(host);
    auto guestWelcome = await<chess::net::WelcomeMsg>(guest);
    ASSERT_TRUE(hostWelcome.has_value());
    ASSERT_TRUE(guestWelcome.has_value());

    EXPECT_EQ(hostWelcome->color, chess::Color::Black);
    EXPECT_EQ(hostWelcome->opponent, "Guest");
    EXPECT_EQ(hostWelcome->timeControl, "3+2");
    EXPECT_FALSE(hostWelcome->rated); // both guests

    EXPECT_EQ(guestWelcome->color, chess::Color::White);
    EXPECT_EQ(guestWelcome->opponent, "Host");
    EXPECT_EQ(guestWelcome->timeControl, "3+2");
}

TEST_F(ChallengeE2eTest, CreateAcceptCarriesRuleChangingVariant)
{
    auto host = connectClient();
    auto guest = connectClient();

    sendMsg(host, chess::net::ChallengeCreateMsg{
                      "3+2", "crazyhouse", 0, "Host"});
    auto created = await<chess::net::ChallengeCreatedMsg>(host);
    ASSERT_TRUE(created.has_value());
    EXPECT_EQ(created->variant, "crazyhouse");

    sendMsg(guest, chess::net::ChallengeAcceptMsg{created->code, "Guest"});
    auto hostWelcome = await<chess::net::WelcomeMsg>(host);
    auto guestWelcome = await<chess::net::WelcomeMsg>(guest);
    ASSERT_TRUE(hostWelcome.has_value());
    ASSERT_TRUE(guestWelcome.has_value());
    EXPECT_EQ(hostWelcome->variant, "crazyhouse");
    EXPECT_EQ(guestWelcome->variant, "crazyhouse");
}

TEST_F(ChallengeE2eTest, RefusedCreateKeepsTheConnectionQueued)
{
    // A second create fails ("already have a challenge") and must not
    // silently remove a waiting player from the matchmaking queue.
    auto host = connectClient();
    sendMsg(host, chess::net::ChallengeCreateMsg{"1+0", "", 0, "Host"});
    ASSERT_TRUE(await<chess::net::ChallengeCreatedMsg>(host).has_value());

    sendMsg(host, chess::net::JoinMsg{"Host", "1+0", ""});
    sendMsg(host, chess::net::ChallengeCreateMsg{"1+0", "", 0, "Host"});
    auto refused = await<chess::net::ErrorMsg>(host);
    ASSERT_TRUE(refused.has_value());
    EXPECT_EQ(refused->message, "You already have a challenge");

    // Still in the queue: a second player on the same terms pairs at once.
    auto guest = connectClient();
    sendMsg(guest, chess::net::JoinMsg{"Guest", "1+0", ""});
    ASSERT_TRUE(await<chess::net::WelcomeMsg>(host).has_value());
    ASSERT_TRUE(await<chess::net::WelcomeMsg>(guest).has_value());
}

TEST_F(ChallengeE2eTest, UnknownOwnAndDuplicateCodesAreRefused)
{
    auto host = connectClient();
    auto guest = connectClient();

    // Unknown code.
    sendMsg(guest, chess::net::ChallengeAcceptMsg{"ZZZZZZ", "Guest"});
    auto unknown = await<chess::net::ErrorMsg>(guest);
    ASSERT_TRUE(unknown.has_value());
    EXPECT_EQ(unknown->message, "Unknown or expired code");

    // The creator cannot accept their own code.
    sendMsg(host, chess::net::ChallengeCreateMsg{"5+3", "", 2, "Host"});
    auto created = await<chess::net::ChallengeCreatedMsg>(host);
    ASSERT_TRUE(created.has_value());
    sendMsg(host, chess::net::ChallengeAcceptMsg{created->code, "Host"});
    auto own = await<chess::net::ErrorMsg>(host);
    ASSERT_TRUE(own.has_value());
    EXPECT_EQ(own->message, "That is your own challenge");

    // One live challenge per connection.
    sendMsg(host, chess::net::ChallengeCreateMsg{"5+3", "", 2, "Host"});
    auto duplicate = await<chess::net::ErrorMsg>(host);
    ASSERT_TRUE(duplicate.has_value());
    EXPECT_EQ(duplicate->message, "You already have a challenge");

    // Cancel frees the slot; the old code is gone for good.
    sendMsg(host, chess::net::ChallengeCancelMsg{created->code});
    sendMsg(host, chess::net::ChallengeCreateMsg{"10+0", "", 0, "Host"});
    auto fresh = await<chess::net::ChallengeCreatedMsg>(host);
    ASSERT_TRUE(fresh.has_value());
    EXPECT_EQ(fresh->timeControl, "10+0");
    EXPECT_NE(fresh->code, created->code);
}

} // namespace
} // namespace e2e
} // namespace chess
