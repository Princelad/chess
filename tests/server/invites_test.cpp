// Unit tests for the 19.4 direct-invite registry (pure, no server loop).
#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "client.h"
#include "invites.h"

TEST(InviteRegistryTest, CreateStoresTheFullOffer)
{
    InviteRegistry registry;
    Client alice;

    auto invite = registry.create(alice, "Alice", "Bob", "5+3", "chess960",
                                  chess::Color::Black, 1000);
    ASSERT_TRUE(invite.has_value());
    EXPECT_EQ(invite->from, &alice);
    EXPECT_EQ(invite->fromName, "Alice");
    EXPECT_EQ(invite->targetName, "Bob");
    EXPECT_EQ(invite->timeControl, "5+3");
    EXPECT_EQ(invite->variant, "chess960");
    EXPECT_EQ(invite->color, chess::Color::Black);
    EXPECT_EQ(registry.size(), 1u);
}

TEST(InviteRegistryTest, OneLiveInvitePerConnection)
{
    InviteRegistry registry;
    Client alice;

    ASSERT_TRUE(registry.create(alice, "Alice", "Bob", "", "",
                                chess::Color::White, 0).has_value());
    EXPECT_FALSE(registry.create(alice, "Alice", "Carol", "", "",
                                 chess::Color::White, 0).has_value());
    EXPECT_EQ(registry.size(), 1u);
}

TEST(InviteRegistryTest, RandomColorIsResolvedAtCreation)
{
    InviteRegistry registry;
    std::vector<Client> owners(16);
    for (int i = 0; i < 16; ++i) {
        auto invite = registry.create(owners[static_cast<std::size_t>(i)],
            "P" + std::to_string(i), "T" + std::to_string(i), "", "",
            chess::Color::None, 0);
        ASSERT_TRUE(invite.has_value());
        EXPECT_NE(invite->color, chess::Color::None);
    }
}

TEST(InviteRegistryTest, FindMatchesBothNamesCaseInsensitively)
{
    InviteRegistry registry;
    Client alice;
    ASSERT_TRUE(registry.create(alice, "Alice", "Bob", "5+3", "",
                                chess::Color::White, 0).has_value());

    EXPECT_NE(registry.find("alice", "BOB", 0), nullptr);
    EXPECT_EQ(registry.find("Bob", "Alice", 0), nullptr)
        << "the pair is directional";
    EXPECT_EQ(registry.find("Alice", "Carol", 0), nullptr);
}

TEST(InviteRegistryTest, ExpiredInviteIsUnreachableAndSwept)
{
    InviteRegistry registry;
    Client alice;
    auto invite = registry.create(alice, "Alice", "Bob", "", "",
                                  chess::Color::White, 1000);
    ASSERT_TRUE(invite.has_value());

    EXPECT_NE(registry.find("Alice", "Bob", invite->expiresAtMs - 1),
              nullptr);
    EXPECT_EQ(registry.find("Alice", "Bob", invite->expiresAtMs), nullptr);
    registry.sweep(invite->expiresAtMs);
    EXPECT_EQ(registry.size(), 0u);
}

TEST(InviteRegistryTest, RemoveForDropsTheOwnersInviteOnly)
{
    InviteRegistry registry;
    Client alice;
    Client carol;
    ASSERT_TRUE(registry.create(alice, "Alice", "Bob", "", "",
                                chess::Color::White, 0).has_value());
    ASSERT_TRUE(registry.create(carol, "Carol", "Dave", "", "",
                                chess::Color::Black, 0).has_value());

    const auto removed = registry.removeFor(alice);
    ASSERT_TRUE(removed.has_value());
    EXPECT_EQ(removed->targetName, "Bob");
    EXPECT_FALSE(registry.removeFor(alice).has_value());
    EXPECT_EQ(registry.size(), 1u);
}

TEST(InviteRegistryTest, RemoveToMatchesTheTargetCaseInsensitively)
{
    InviteRegistry registry;
    Client alice;
    ASSERT_TRUE(registry.create(alice, "Alice", "Bob", "", "",
                                chess::Color::White, 0).has_value());

    auto removed = registry.removeTo("bOb");
    ASSERT_TRUE(removed.has_value());
    EXPECT_EQ(removed->fromName, "Alice");
    EXPECT_FALSE(registry.removeTo("Bob").has_value());
    EXPECT_EQ(registry.size(), 0u);
}
