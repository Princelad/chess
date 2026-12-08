#pragma once

#include <optional>
#include <string_view>

namespace chess {

// Game rules variant. The wire/persisted spelling is the exact tag from
// variantTag(); every other string must degrade to the standard game.
enum class Variant : int {
    Standard,
    Chess960,
    KingOfTheHill,
    ThreeCheck,
    Antichess,
    Crazyhouse,
};

constexpr std::string_view variantTag(Variant variant) noexcept
{
    switch (variant) {
        case Variant::Standard:      return "";
        case Variant::Chess960:      return "chess960";
        case Variant::KingOfTheHill: return "kingofthehill";
        case Variant::ThreeCheck:    return "threecheck";
        case Variant::Antichess:     return "antichess";
        case Variant::Crazyhouse:    return "crazyhouse";
    }
    return "";
}

inline std::optional<Variant> variantFromTag(std::string_view tag)
{
    // Exact match only — an alias, casing variation or unknown future tag
    // degrades to the standard game rather than guessing.
    for (Variant variant : {Variant::Standard, Variant::Chess960,
                            Variant::KingOfTheHill, Variant::ThreeCheck,
                            Variant::Antichess, Variant::Crazyhouse}) {
        if (variantTag(variant) == tag)
            return variant;
    }
    return std::nullopt;
}

// Only the classic game and Chess960 feed the rating tables (20.5).
constexpr bool variantIsRated(Variant variant) noexcept
{
    return variant == Variant::Standard || variant == Variant::Chess960;
}

// A UCI engine plays these two boards correctly; the rule-changing variants
// have no engine voice, so Analyze/Report stay hidden for them.
constexpr bool variantEnginePlayable(Variant variant) noexcept
{
    return variantIsRated(variant);
}

constexpr std::string_view variantDisplayName(Variant variant) noexcept
{
    switch (variant) {
        case Variant::Standard:      return "Standard";
        case Variant::Chess960:      return "Chess960";
        case Variant::KingOfTheHill: return "King of the Hill";
        case Variant::ThreeCheck:    return "Three-check";
        case Variant::Antichess:     return "Antichess";
        case Variant::Crazyhouse:    return "Crazyhouse";
    }
    return "Standard";
}

} // namespace chess
