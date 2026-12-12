#include "study.h"

#include "config.h"

#include <chess/board.h>
#include <chess/san.h>

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <sstream>
#include <utility>

namespace chess::client::study {

namespace {

constexpr std::size_t MaxNameLength = 48;

std::string trim(std::string s)
{
    const auto isSpace = [](char c) {
        return c == ' ' || c == '\t' || c == '\r';
    };
    const auto first = std::find_if_not(s.begin(), s.end(), isSpace);
    s.erase(s.begin(), first);
    if (!s.empty()) {
        const auto last = std::find_if_not(s.rbegin(), s.rend(), isSpace).base();
        s.erase(last, s.end());
    }
    return s;
}

// Text after the first whitespace-separated token.
std::string afterToken(const std::string& line, std::size_t tokenEnd)
{
    if (tokenEnd >= line.size()) return {};
    while (tokenEnd < line.size() && (line[tokenEnd] == ' ' || line[tokenEnd] == '\t'))
        ++tokenEnd;
    return trim(line.substr(tokenEnd));
}

} // namespace

Variant variantForTag(std::string_view tag)
{
    if (tag.empty() || tag == "standard") return Variant::Standard;
    return variantFromTag(tag).value_or(Variant::Standard);
}

std::string serialize(const Study& study)
{
    std::ostringstream out;
    out << "chess-study 1\n";
    out << "start " << study.startFen << "\n";
    out << "result " << (study.result.empty() ? "*" : study.result) << "\n";
    out << "variant " << (study.variant.empty() ? "standard" : study.variant)
        << "\n";
    for (std::size_t ply = 0; ply < study.notes.size(); ++ply) {
        if (study.notes[ply].empty()) continue;
        out << "note " << ply << ' ' << study.notes[ply] << "\n";
    }
    out << "moves";
    for (const std::string& san : study.sans)
        out << ' ' << san;
    out << "\n";
    return out.str();
}

std::optional<Study> parse(std::string_view text)
{
    Study study;
    bool sawStart = false;
    bool sawMoves = false;
    std::vector<std::pair<int, std::string>> rawNotes;

    std::size_t pos = 0;
    bool first = true;
    while (pos <= text.size()) {
        const std::size_t end = text.find('\n', pos);
        std::string line(text.substr(
            pos, end == std::string_view::npos ? std::string_view::npos : end - pos));
        if (!line.empty() && line.back() == '\r') line.pop_back();

        if (first) {
            if (line != "chess-study 1") return std::nullopt;
            first = false;
        } else if (line.empty()) {
            // blank separators are harmless
        } else {
            const std::size_t space = line.find_first_of(" \t");
            const std::string key = line.substr(0, space);
            if (key == "start") {
                study.startFen = afterToken(line, space);
                sawStart = true;
            } else if (key == "result") {
                study.result = afterToken(line, space);
            } else if (key == "variant") {
                study.variant = afterToken(line, space);
            } else if (key == "note") {
                const std::string rest = afterToken(line, space);
                const std::size_t plyEnd = rest.find_first_of(" \t");
                const std::string plyText = rest.substr(0, plyEnd);
                if (!plyText.empty() && plyText.size() <= 6
                    && std::all_of(plyText.begin(), plyText.end(), [](char c) {
                           return std::isdigit(static_cast<unsigned char>(c));
                       })) {
                    const int ply = std::stoi(plyText);
                    const std::string value =
                        plyEnd == std::string::npos ? std::string{}
                                                    : trim(rest.substr(plyEnd));
                    if (!value.empty())
                        rawNotes.emplace_back(ply, value);
                }
                // A malformed note line never refuses a study.
            } else if (key == "moves") {
                std::istringstream tokens(afterToken(line, space));
                std::string san;
                while (tokens >> san) study.sans.push_back(san);
                sawMoves = true;
            } else {
                return std::nullopt; // junk line
            }
        }

        if (end == std::string_view::npos) break;
        pos = end + 1;
    }

    if (!sawStart || !sawMoves || study.startFen.empty()
        || study.sans.size() > kMaxMoves)
        return std::nullopt;

    auto board = Board::fromFen(study.startFen);
    if (!board) return std::nullopt;
    board->setVariant(variantForTag(study.variant));
    for (const std::string& san : study.sans) {
        auto move = san::fromSan(*board, san);
        if (!move) return std::nullopt;
        board->makeMove(*move);
    }

    if (study.result.empty()) study.result = "*";
    if (study.variant.empty()) study.variant = "standard";
    study.notes.assign(study.sans.size() + 1, std::string{});
    for (const auto& [ply, value] : rawNotes) {
        if (ply >= 0 && static_cast<std::size_t>(ply) < study.notes.size())
            study.notes[ply] = value; // out-of-range plys are ignored
    }
    return study;
}

std::string pathFor(const std::string& name)
{
    if (name.empty() || name.size() > MaxNameLength) return {};
    bool hasAlnum = false;
    for (char c : name) {
        const unsigned char u = static_cast<unsigned char>(c);
        if (std::isalnum(u)) {
            hasAlnum = true;
        } else if (c != ' ' && c != '-' && c != '_') {
            return {};
        }
    }
    if (!hasAlnum) return {};

    const std::string configPath = Config::defaultPath();
    if (configPath.empty()) return {};
    const auto dir = std::filesystem::path(configPath).parent_path() / "studies";
    return (dir / (name + ".chessstudy")).string();
}

} // namespace chess::client::study
