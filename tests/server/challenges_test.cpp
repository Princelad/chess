#include <gtest/gtest.h>

#include <cctype>
#include <string>
#include <vector>

#include "challenges.h"
#include "client.h"

namespace {

constexpr const char* Alphabet = "ABCDEFGHJKLMNPQRSTUVWXYZ23456789";

bool codeIsUnambiguous(const std::string& code)
{
    for (char ch : code)
        if (std::string(Alphabet).find(ch) == std::string::npos)
            return false;
    return true;
}

} // namespace

TEST(ChallengeRegistryTest, CreateReturnsShareableCode)
{
    ChallengeRegistry registry;
    Client owner;

    auto challenge = registry.create(
        owner, "5+3", "", chess::Color::White, 1000);

    ASSERT_TRUE(challenge.has_value());
    EXPECT_EQ(challenge->code.size(), ChallengeRegistry::CodeLength);
    EXPECT_TRUE(codeIsUnambiguous(challenge->code));
    EXPECT_EQ(challenge->timeControl, "5+3");
    EXPECT_EQ(challenge->color, chess::Color::White);
    EXPECT_EQ(registry.size(), 1u);
}

TEST(ChallengeRegistryTest, OneLiveChallengePerConnection)
{
    ChallengeRegistry registry;
    Client owner;

    ASSERT_TRUE(registry.create(owner, "5+3", "", chess::Color::White, 0)
                    .has_value());
    EXPECT_FALSE(registry.create(owner, "10+0", "", chess::Color::Black, 0)
                     .has_value());
    EXPECT_EQ(registry.size(), 1u);
}

TEST(ChallengeRegistryTest, RandomColorIsResolvedAtCreation)
{
    ChallengeRegistry registry;
    std::vector<Client> owners(16);
    for (int i = 0; i < 16; ++i) {
        auto challenge = registry.create(
            owners[static_cast<std::size_t>(i)], "", "", chess::Color::None, 0);
        ASSERT_TRUE(challenge.has_value());
        EXPECT_NE(challenge->color, chess::Color::None);
    }
}

TEST(ChallengeRegistryTest, FindIsCaseInsensitive)
{
    ChallengeRegistry registry;
    Client owner;
    auto challenge =
        registry.create(owner, "", "", chess::Color::White, 0);
    ASSERT_TRUE(challenge.has_value());

    std::string lower = challenge->code;
    for (char& ch : lower)
        ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));

    auto* found = registry.find(lower, 0);
    ASSERT_NE(found, nullptr);
    EXPECT_EQ(found->owner, &owner);
}

TEST(ChallengeRegistryTest, ExpiredCodeIsGone)
{
    ChallengeRegistry registry;
    Client owner;
    auto challenge =
        registry.create(owner, "", "", chess::Color::White, 1000);
    ASSERT_TRUE(challenge.has_value());

    EXPECT_NE(registry.find(challenge->code,
                            challenge->expiresAtMs - 1), nullptr);
    EXPECT_EQ(registry.find(challenge->code, challenge->expiresAtMs), nullptr);
    EXPECT_EQ(registry.size(), 0u);
}

TEST(ChallengeRegistryTest, RemoveDeletesOnlyThatCode)
{
    ChallengeRegistry registry;
    Client a;
    Client b;
    auto first = registry.create(a, "", "", chess::Color::White, 0);
    auto second = registry.create(b, "", "", chess::Color::Black, 0);
    ASSERT_TRUE(first.has_value());
    ASSERT_TRUE(second.has_value());

    EXPECT_TRUE(registry.remove(first->code));
    EXPECT_FALSE(registry.remove(first->code));
    EXPECT_EQ(registry.size(), 1u);
}

TEST(ChallengeRegistryTest, RemoveForOwnerDropsTheirCode)
{
    ChallengeRegistry registry;
    Client a;
    Client b;
    ASSERT_TRUE(registry.create(a, "", "", chess::Color::White, 0)
                    .has_value());
    ASSERT_TRUE(registry.create(b, "", "", chess::Color::Black, 0)
                    .has_value());

    registry.removeFor(a);
    EXPECT_EQ(registry.size(), 1u);
    registry.removeFor(a); // no-op, owner already gone
    EXPECT_EQ(registry.size(), 1u);
}
