#include <chess/pgn.h>

#include <algorithm>
#include <sstream>

#include <chess/fen.h>
#include <chess/movegen.h>
#include <chess/san.h>

namespace chess {

namespace {

constexpr std::size_t LineWidth = 80;

bool isResultToken(const std::string& token)
{
    return token == "1-0" || token == "0-1" || token == "1/2-1/2" || token == "*";
}

constexpr char CommentMarker = '\x01';

std::string trimComment(const std::string& text)
{
    const auto first = text.find_first_not_of(" \t\r\n");
    if (first == std::string::npos)
        return {};
    const auto last = text.find_last_not_of(" \t\r\n");
    return text.substr(first, last - first + 1);
}

std::string cleanMovetext(std::string_view movetext,
                          std::vector<std::string>& comments)
{
    std::string result;
    result.reserve(movetext.size());

    int commentDepth = 0;
    int variationDepth = 0;
    bool capture = false;
    std::string captured;
    std::size_t i = 0;

    while (i < movetext.size()) {
        char c = movetext[i];

        if (c == '{') {
            if (commentDepth == 0 && variationDepth == 0) {
                capture = true;
                captured.clear();
            }
            ++commentDepth;
            ++i;
            continue;
        }
        if (c == '}') {
            if (commentDepth > 0) {
                --commentDepth;
                if (commentDepth == 0 && capture) {
                    comments.push_back(trimComment(captured));
                    result += ' ';
                    result += CommentMarker;
                    result += std::to_string(comments.size() - 1);
                    result += CommentMarker;
                    result += ' ';
                    capture = false;
                    captured.clear();
                }
            }
            ++i;
            continue;
        }
        if (commentDepth > 0) {
            if (capture)
                captured += c;
            ++i;
            continue;
        }

        if (c == '(') {
            ++variationDepth;
            ++i;
            continue;
        }
        if (c == ')') {
            if (variationDepth > 0) --variationDepth;
            ++i;
            continue;
        }
        if (variationDepth > 0) {
            ++i;
            continue;
        }

        if (c == '$') {
            ++i;
            while (i < movetext.size() && std::isdigit(static_cast<unsigned char>(movetext[i])))
                ++i;
            continue;
        }

        result += c;
        ++i;
    }

    return result;
}

std::vector<std::string> tokenize(const std::string& text)
{
    std::vector<std::string> tokens;
    std::istringstream iss(text);
    std::string token;
    while (iss >> token) {
        if (token.size() >= 3 && token.front() == CommentMarker
            && token.back() == CommentMarker) {
            tokens.push_back(token);
            continue;
        }
        if (isResultToken(token))
            continue;

        bool isMoveNumber = true;
        std::size_t i = 0;
        while (i < token.size() && std::isdigit(static_cast<unsigned char>(token[i])))
            ++i;
        if (i == 0 || i >= token.size()) isMoveNumber = false;
        while (i < token.size() && token[i] == '.')
            ++i;
        if (i < token.size()) isMoveNumber = false;

        if (!isMoveNumber)
            tokens.push_back(token);
    }
    return tokens;
}

std::string emitHeaders(const std::vector<std::pair<std::string, std::string>>& headers)
{
    std::ostringstream out;

    static const char* order[] = {
        "Event", "Site", "Date", "Round", "White", "Black", "Result"
    };

    for (const char* key : order) {
        for (const auto& [k, v] : headers) {
            if (k == key) {
                out << "[" << k << " \"" << v << "\"]\n";
                break;
            }
        }
    }

    for (const auto& [k, v] : headers) {
        bool isStandard = false;
        for (const char* s : order) {
            if (k == s) { isStandard = true; break; }
        }
        if (!isStandard)
            out << "[" << k << " \"" << v << "\"]\n";
    }

    return out.str();
}

} // namespace

std::optional<PgnGame> parsePgn(std::string_view pgn)
{
    PgnGame game;
    std::string_view remaining = pgn;

    while (!remaining.empty()) {
        auto lineEnd = remaining.find('\n');
        std::string_view line = (lineEnd == std::string_view::npos)
            ? remaining
            : remaining.substr(0, lineEnd);

        auto trimStart = line.find_first_not_of(" \t\r");
        if (trimStart != std::string_view::npos)
            line = line.substr(trimStart);

        if (!line.empty() && line.front() == '[') {
            auto closeBracket = line.find(']');
            if (closeBracket == std::string_view::npos)
                return std::nullopt;

            std::string_view tagContent = line.substr(1, closeBracket - 1);
            auto spacePos = tagContent.find(' ');
            if (spacePos == std::string_view::npos)
                return std::nullopt;

            std::string key = std::string(tagContent.substr(0, spacePos));
            std::string_view valuePart = tagContent.substr(spacePos + 1);

            if (valuePart.size() < 2 || valuePart.front() != '"' || valuePart.back() != '"')
                return std::nullopt;

            std::string value = std::string(valuePart.substr(1, valuePart.size() - 2));
            game.headers.emplace_back(std::move(key), std::move(value));
        } else {
            break;
        }

        if (lineEnd != std::string_view::npos)
            remaining = remaining.substr(lineEnd + 1);
        else
            break;
    }

    std::string movetext(remaining);
    std::vector<std::string> commentTexts;
    std::string cleaned = cleanMovetext(movetext, commentTexts);

    auto resultPos = cleaned.rfind("1/2-1/2");
    if (resultPos == std::string::npos) {
        resultPos = cleaned.rfind("1-0");
        if (resultPos == std::string::npos) {
            resultPos = cleaned.rfind("0-1");
            if (resultPos == std::string::npos) {
                auto starPos = cleaned.rfind('*');
                if (starPos != std::string::npos)
                    resultPos = starPos;
            }
        }
    }

    if (resultPos != std::string::npos) {
        if (cleaned[resultPos] == '1' && resultPos + 3 <= cleaned.size()
            && cleaned.substr(resultPos, 3) == "1/2") {
            game.result = "1/2-1/2";
            cleaned.erase(resultPos, 7);
        } else if (cleaned[resultPos] == '1' && resultPos + 3 <= cleaned.size()
                   && cleaned.substr(resultPos, 3) == "1-0") {
            game.result = "1-0";
            cleaned.erase(resultPos, 3);
        } else if (cleaned[resultPos] == '0' && resultPos + 3 <= cleaned.size()
                   && cleaned.substr(resultPos, 3) == "0-1") {
            game.result = "0-1";
            cleaned.erase(resultPos, 3);
        } else if (cleaned[resultPos] == '*') {
            game.result = "*";
            cleaned.erase(resultPos, 1);
        }
    }

    auto sanTokens = tokenize(cleaned);

    for (const auto& [k, v] : game.headers) {
        if (k == "FEN" && v != "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1") {
            game.startPosition = v;
            break;
        }
    }

    Board board;
    if (game.startPosition.empty()) {
        board = Board::fromStartPos();
    } else {
        auto b = Board::fromFen(game.startPosition);
        if (!b) return std::nullopt;
        board = *b;
    }

    // Comment markers ride the cleaned text between SAN tokens; each lands on
    // the position slot for the plies already parsed. A slot may collect more
    // than one comment (before/after a move number, for example).
    game.comments.emplace_back();
    for (const auto& token : sanTokens) {
        if (token.size() >= 3 && token.front() == CommentMarker
            && token.back() == CommentMarker) {
            const int index = std::stoi(token.substr(1, token.size() - 2));
            if (index >= 0 && index < static_cast<int>(commentTexts.size())
                && !commentTexts[index].empty()) {
                std::string& slot = game.comments.back();
                if (!slot.empty())
                    slot += ' ';
                slot += commentTexts[index];
            }
            continue;
        }

        auto move = san::fromSan(board, token);
        if (!move.has_value())
            return std::nullopt;

        game.moves.push_back(*move);
        board.makeMove(*move);
        game.comments.emplace_back();
    }

    return game;
}

std::string toPgn(std::vector<std::pair<std::string, std::string>> headers,
                  const std::vector<std::string>& SANmoves,
                  std::string_view result,
                  std::string_view startPosition)
{
    std::string output;

    auto hdrs = std::move(headers);

    if (!startPosition.empty() && startPosition != "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1") {
        bool hasFen = false;
        for (auto& [k, v] : hdrs) {
            if (k == "FEN") { v = std::string(startPosition); hasFen = true; break; }
        }
        if (!hasFen)
            hdrs.emplace(hdrs.begin(), "FEN", std::string(startPosition));

        bool hasSetup = false;
        for (auto& [k, v] : hdrs) {
            if (k == "SetUp") { v = "1"; hasSetup = true; break; }
        }
        if (!hasSetup) {
            auto it = hdrs.begin();
            for (; it != hdrs.end(); ++it) {
                if (it->first == "FEN") { ++it; break; }
            }
            hdrs.emplace(it, "SetUp", "1");
        }
    }

    output += emitHeaders(hdrs);
    output += "\n";

    int moveNum = 1;
    if (!startPosition.empty()) {
        auto startBoard = Board::fromFen(startPosition);
        if (startBoard) moveNum = startBoard->fullmoveNumber();
    }

    std::ostringstream moveText;

    for (std::size_t i = 0; i < SANmoves.size(); ++i) {
        if (i % 2 == 0) {
            moveText << moveNum << ". ";
            ++moveNum;
        }
        moveText << SANmoves[i];

        if (i + 1 < SANmoves.size())
            moveText << " ";
    }

    if (!result.empty()) {
        if (!SANmoves.empty())
            moveText << " ";
        moveText << result;
    }

    std::string raw = moveText.str();
    std::string wrapped;
    std::size_t col = 0;
    std::size_t i = 0;

    while (i < raw.size()) {
        if (raw[i] == '\n') {
            wrapped += '\n';
            col = 0;
            ++i;
            continue;
        }

        if (raw[i] == ' ') {
            std::size_t wordEnd = raw.find_first_not_of(' ', i);
            if (wordEnd == std::string::npos) wordEnd = raw.size();
            std::size_t wordLen = wordEnd - i;
            if (col + wordLen > LineWidth && col > 0) {
                wrapped += '\n';
                col = 0;
            }
            while (i < wordEnd) {
                wrapped += raw[i];
                ++col;
                ++i;
            }
            continue;
        }

        std::size_t wordStart = i;
        while (i < raw.size() && raw[i] != ' ' && raw[i] != '\n')
            ++i;
        std::size_t wordLen = i - wordStart;
        if (col + wordLen > LineWidth && col > 0) {
            wrapped += '\n';
            col = 0;
        }
        for (std::size_t j = wordStart; j < i; ++j) {
            wrapped += raw[j];
            ++col;
        }
    }

    output += wrapped;
    if (!wrapped.empty() && wrapped.back() != '\n')
        output += "\n";

    return output;
}

std::optional<Board> replayMoves(const std::vector<Move>& moves,
                                 std::string_view startPosition)
{
    Board board;
    if (startPosition.empty()) {
        board = Board::fromStartPos();
    } else {
        auto b = Board::fromFen(startPosition);
        if (!b) return std::nullopt;
        board = *b;
    }

    for (const auto& move : moves) {
        auto legal = generateLegalMoves(board);
        const Move* found = nullptr;
        for (const auto& m : legal) {
            if (m.from == move.from && m.to == move.to
                && m.promotion == move.promotion) {
                found = &m;
                break;
            }
        }
        if (!found)
            return std::nullopt;
        board.makeMove(*found);
    }

    return board;
}

std::vector<PgnGame> parsePgnMulti(std::string_view pgn)
{
    std::vector<PgnGame> games;

    std::string chunk;
    bool sawMovetext = false;

    auto flush = [&] {
        if (chunk.find_first_not_of(" \t\r\n") == std::string::npos) {
            chunk.clear();
            sawMovetext = false;
            return;
        }
        // Best-effort parsing: a malformed game is skipped, the file lives on.
        if (auto game = parsePgn(chunk))
            games.push_back(std::move(*game));
        chunk.clear();
        sawMovetext = false;
    };

    std::string_view remaining = pgn;
    while (!remaining.empty()) {
        auto lineEnd = remaining.find('\n');
        std::string_view line = (lineEnd == std::string_view::npos)
            ? remaining
            : remaining.substr(0, lineEnd);

        auto trimStart = line.find_first_not_of(" \t\r");
        const bool headerLine = trimStart != std::string_view::npos
            && line[trimStart] == '[';
        const bool movetextLine = trimStart != std::string_view::npos
            && !headerLine;

        if (headerLine && sawMovetext) {
            // A header block after movetext has begun: that is the start of
            // the next game.
            flush();
        }

        if (movetextLine)
            sawMovetext = true;

        chunk.append(line);
        chunk += '\n';

        if (lineEnd != std::string_view::npos)
            remaining = remaining.substr(lineEnd + 1);
        else
            break;
    }
    flush();

    return games;
}

} // namespace chess

