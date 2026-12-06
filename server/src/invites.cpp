#include "invites.h"

#include <algorithm>
#include <cctype>
#include <random>

namespace {

bool nameEquals(const std::string& a, const std::string& b)
{
    if (a.size() != b.size())
        return false;
    for (std::size_t i = 0; i < a.size(); ++i)
        if (std::tolower(static_cast<unsigned char>(a[i]))
            != std::tolower(static_cast<unsigned char>(b[i])))
            return false;
    return true;
}

} // namespace

std::optional<InviteRegistry::Invite> InviteRegistry::create(
    Client& owner, std::string fromName, std::string targetName,
    std::string timeControl, std::string variant, chess::Color color,
    std::int64_t nowMs)
{
    sweep(nowMs);
    for (const auto& invite : invites_)
        if (invite.from == &owner)
            return std::nullopt;

    Invite invite;
    invite.from = &owner;
    invite.fromName = std::move(fromName);
    invite.targetName = std::move(targetName);
    invite.timeControl = std::move(timeControl);
    invite.variant = std::move(variant);
    if (color == chess::Color::None) {
        static std::mt19937 rng{std::random_device{}()};
        color = (rng() & 1) ? chess::Color::Black : chess::Color::White;
    }
    invite.color = color;
    invite.expiresAtMs = nowMs + LifetimeMs;
    invites_.push_back(invite);
    return invite;
}

InviteRegistry::Invite* InviteRegistry::find(const std::string& fromName,
    const std::string& targetName, std::int64_t nowMs)
{
    for (auto& invite : invites_)
        if (nameEquals(invite.fromName, fromName)
            && nameEquals(invite.targetName, targetName)
            && nowMs < invite.expiresAtMs)
            return &invite;
    return nullptr;
}

InviteRegistry::Invite* InviteRegistry::findForOwner(const Client& owner,
                                                     std::int64_t nowMs)
{
    for (auto& invite : invites_)
        if (invite.from == &owner && nowMs < invite.expiresAtMs)
            return &invite;
    return nullptr;
}

std::optional<InviteRegistry::Invite> InviteRegistry::removeFor(
    const Client& owner)
{
    auto it = std::find_if(invites_.begin(), invites_.end(),
        [&](const Invite& invite) { return invite.from == &owner; });
    if (it == invites_.end())
        return std::nullopt;
    Invite removed = *it;
    invites_.erase(it);
    return removed;
}

std::optional<InviteRegistry::Invite> InviteRegistry::removeTo(
    const std::string& targetName)
{
    auto it = std::find_if(invites_.begin(), invites_.end(),
        [&](const Invite& invite) {
            return nameEquals(invite.targetName, targetName);
        });
    if (it == invites_.end())
        return std::nullopt;
    Invite removed = *it;
    invites_.erase(it);
    return removed;
}

void InviteRegistry::sweep(std::int64_t nowMs)
{
    invites_.erase(
        std::remove_if(invites_.begin(), invites_.end(),
            [&](const Invite& invite) {
                return nowMs >= invite.expiresAtMs;
            }),
        invites_.end());
}
