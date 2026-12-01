#include "challenges.h"

#include <algorithm>
#include <cctype>

namespace {

// Unambiguous code alphabet (18.1): no I/O/0/1 to keep shared codes readable.
constexpr const char* CodeAlphabet = "ABCDEFGHJKLMNPQRSTUVWXYZ23456789";
constexpr std::size_t AlphabetSize = 32;

std::string normalizedCode(const std::string& code)
{
    std::string out = code;
    for (char& c : out)
        c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return out;
}

} // namespace

std::optional<ChallengeRegistry::Challenge> ChallengeRegistry::create(
    Client& owner, std::string timeControl, std::string variant,
    chess::Color color, std::int64_t nowMs)
{
    sweep(nowMs);
    for (const auto& challenge : challenges_)
        if (challenge.owner == &owner)
            return std::nullopt;

    Challenge challenge;
    challenge.owner = &owner;
    challenge.timeControl = std::move(timeControl);
    challenge.variant = std::move(variant);
    challenge.color = color == chess::Color::None
        ? ((rng_() & 1) ? chess::Color::Black : chess::Color::White)
        : color;
    challenge.expiresAtMs = nowMs + LifetimeMs;

    for (int attempt = 0; attempt < 100 && challenge.code.empty(); ++attempt) {
        std::string code = freshCode();
        const bool taken = std::any_of(
            challenges_.begin(), challenges_.end(),
            [&](const Challenge& other) { return other.code == code; });
        if (!taken)
            challenge.code = std::move(code);
    }
    if (challenge.code.empty())
        return std::nullopt;

    challenges_.push_back(challenge);
    return challenge;
}

ChallengeRegistry::Challenge* ChallengeRegistry::find(const std::string& code,
                                                      std::int64_t nowMs)
{
    const std::string wanted = normalizedCode(code);
    auto it = std::find_if(
        challenges_.begin(), challenges_.end(),
        [&](const Challenge& challenge) { return challenge.code == wanted; });
    if (it == challenges_.end())
        return nullptr;
    if (nowMs >= it->expiresAtMs) {
        challenges_.erase(it);
        return nullptr;
    }
    return &*it;
}

bool ChallengeRegistry::remove(const std::string& code)
{
    const std::string wanted = normalizedCode(code);
    auto it = std::find_if(
        challenges_.begin(), challenges_.end(),
        [&](const Challenge& challenge) { return challenge.code == wanted; });
    if (it == challenges_.end())
        return false;
    challenges_.erase(it);
    return true;
}

void ChallengeRegistry::removeFor(const Client& owner)
{
    challenges_.erase(
        std::remove_if(challenges_.begin(), challenges_.end(),
                       [&](const Challenge& challenge) {
                           return challenge.owner == &owner;
                       }),
        challenges_.end());
}

void ChallengeRegistry::sweep(std::int64_t nowMs)
{
    challenges_.erase(
        std::remove_if(challenges_.begin(), challenges_.end(),
                       [&](const Challenge& challenge) {
                           return nowMs >= challenge.expiresAtMs;
                       }),
        challenges_.end());
}

std::string ChallengeRegistry::freshCode()
{
    std::string code;
    code.reserve(CodeLength);
    for (std::size_t i = 0; i < CodeLength; ++i)
        code += CodeAlphabet[rng_() % AlphabetSize];
    return code;
}
