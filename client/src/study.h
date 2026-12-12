#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <chess/variant.h>

namespace chess::client::study {

// The longest mainline a study/import will replay (memory guard for local
// files; comfortably above real games — the 512-ply wire guard is separate).
inline constexpr std::size_t kMaxMoves = 2048;

// 21.3: a saved analysis (a "study") — the mainline SAN chain plus the 16.4
// per-ply annotation values, stored as one plain-text file under the config
// dir. `notes` is parallel to plies: notes.size() == sans.size() + 1.
struct Study {
    std::string startFen;
    std::string result;
    std::string variant; // canonical tag; empty = standard
    std::vector<std::string> sans;
    std::vector<std::string> notes;
};

// Canonical tag -> rules; "standard", empty and unknown tags degrade to the
// standard game (same convention as the wire).
Variant variantForTag(std::string_view tag);

// Line format:
//   chess-study 1
//   start <fen>
//   result <pgn result or *>
//   variant <tag or standard>
//   note <ply> <16.4 annotation tokens>     (zero or more)
//   moves <space-separated SAN mainline>
std::string serialize(const Study& study);

// Whole-chain validation: a bad header, FEN or SAN token refuses the whole
// study. Malformed note lines are skipped (best effort, like 16.4).
std::optional<Study> parse(std::string_view text);

// <config dir>/studies/<name>.chessstudy; empty when the name is unusable
// (empty, >48 chars, or anything but letters/digits/space/-/_). The name
// needs at least one letter or digit, so it never degrades to blanks.
std::string pathFor(const std::string& name);

} // namespace chess::client::study
