#include "lessons.h"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <sstream>

#include <chess/fen.h>
#include <chess/san.h>

namespace chess::client {

namespace {

bool validSquareToken(char file, char rank, int& f, int& r)
{
    if (file < 'a' || file > 'h' || rank < '1' || rank > '8')
        return false;
    f = file - 'a';
    r = rank - '1';
    return true;
}

bool isColorLetter(char c)
{
    return c == 'G' || c == 'R' || c == 'Y' || c == 'B';
}

void parseDirective(const std::string& body, ParsedComment& out)
{
    std::size_t split = 0;
    while (split < body.size() && !std::isspace(static_cast<unsigned char>(body[split])))
        ++split;
    const std::string kind = body.substr(0, split);
    if (kind != "cal" && kind != "csl")
        return;

    std::string tokens = body.substr(split);
    for (char& c : tokens) {
        if (c == ',')
            c = ' ';
    }
    std::istringstream iss(tokens);
    std::string token;
    while (iss >> token) {
        if (kind == "cal") {
            if (token.size() < 5 || !isColorLetter(token[0]))
                continue;
            int ff = 0, fr = 0, tf = 0, tr = 0;
            if (!validSquareToken(token[1], token[2], ff, fr)
                || !validSquareToken(token[3], token[4], tf, tr))
                continue;
            if (ff == tf && fr == tr)
                continue;
            AnnotatedArrow arrow{{ff, fr}, {tf, tr}};
            if (std::find(out.arrows.begin(), out.arrows.end(), arrow)
                == out.arrows.end())
                out.arrows.push_back(arrow);
        } else {
            if (token.size() < 3 || !isColorLetter(token[0]))
                continue;
            int f = 0, r = 0;
            if (!validSquareToken(token[1], token[2], f, r))
                continue;
            const std::pair<int, int> sq{f, r};
            if (std::find(out.circles.begin(), out.circles.end(), sq)
                == out.circles.end())
                out.circles.push_back(sq);
        }
    }
}

std::string foldWhitespace(const std::string& text)
{
    std::string out;
    bool pendingSpace = false;
    for (char c : text) {
        if (std::isspace(static_cast<unsigned char>(c))) {
            pendingSpace = !out.empty();
            continue;
        }
        if (pendingSpace) {
            out += ' ';
            pendingSpace = false;
        }
        out += c;
    }
    return out;
}

std::string headerValue(const chess::PgnGame& game, const std::string& key)
{
    for (const auto& [k, v] : game.headers) {
        if (k == key)
            return v;
    }
    return {};
}

chess::Board startBoardOf(const Lesson& lesson)
{
    if (lesson.startFen.empty())
        return chess::Board::fromStartPos();
    auto board = chess::Board::fromFen(lesson.startFen);
    return board ? *board : chess::Board::fromStartPos();
}

} // namespace

ParsedComment parseLessonComment(const std::string& comment)
{
    ParsedComment out;
    std::string text;
    std::size_t i = 0;
    while (i < comment.size()) {
        const std::size_t start = comment.find("[%", i);
        if (start == std::string::npos) {
            text.append(comment, i, std::string::npos);
            break;
        }
        text.append(comment, i, start - i);
        const std::size_t end = comment.find(']', start + 2);
        if (end == std::string::npos) {
            text.append(comment, start, std::string::npos);
            break;
        }
        parseDirective(comment.substr(start + 2, end - start - 2), out);
        text += ' ';
        i = end + 1;
    }
    out.text = foldWhitespace(text);
    return out;
}

std::optional<Lesson> lessonFromPgn(const chess::PgnGame& game)
{
    const std::string title = headerValue(game, "Event");
    if (title.empty() || game.moves.empty())
        return std::nullopt;

    chess::Board board;
    if (game.startPosition.empty()) {
        board = chess::Board::fromStartPos();
    } else {
        auto parsed = chess::Board::fromFen(game.startPosition);
        if (!parsed)
            return std::nullopt;
        board = *parsed;
    }

    Lesson lesson;
    lesson.title = title;
    lesson.description = headerValue(game, "Description");
    lesson.startFen = game.startPosition;
    lesson.moves = game.moves;
    lesson.steps.resize(lesson.moves.size() + 1);

    auto fillComment = [&](std::size_t step) {
        const std::string raw = step < game.comments.size()
            ? game.comments[step] : std::string();
        ParsedComment parsed = parseLessonComment(raw);
        lesson.steps[step].comment = std::move(parsed.text);
        lesson.steps[step].arrows = std::move(parsed.arrows);
        lesson.steps[step].circles = std::move(parsed.circles);
    };

    fillComment(0);
    for (std::size_t i = 0; i < lesson.moves.size(); ++i) {
        lesson.steps[i + 1].san = chess::san::toSan(board, lesson.moves[i]);
        board.makeMove(lesson.moves[i]);
        fillComment(i + 1);
    }
    return lesson;
}

std::vector<Lesson> lessonsFromPgn(const std::vector<chess::PgnGame>& games)
{
    std::vector<Lesson> lessons;
    lessons.reserve(games.size());
    for (const auto& game : games) {
        if (auto lesson = lessonFromPgn(game))
            lessons.push_back(std::move(*lesson));
    }
    return lessons;
}

std::vector<Lesson> loadLessonsFromDirs(const std::vector<std::string>& dirs)
{
    for (const auto& dir : dirs) {
        std::ifstream file(dir + "lessons.pgn");
        if (!file)
            continue;
        std::ostringstream buffer;
        buffer << file.rdbuf();
        return lessonsFromPgn(chess::parsePgnMulti(buffer.str()));
    }
    return {};
}

std::vector<std::string> wrapLessonText(const std::string& text,
                                        std::size_t maxChars)
{
    if (maxChars == 0)
        maxChars = 1;
    std::vector<std::string> lines;
    std::string current;
    std::size_t i = 0;
    while (i < text.size()) {
        while (i < text.size()
               && std::isspace(static_cast<unsigned char>(text[i])))
            ++i;
        if (i >= text.size())
            break;
        const std::size_t start = i;
        while (i < text.size()
               && !std::isspace(static_cast<unsigned char>(text[i])))
            ++i;
        std::string word = text.substr(start, i - start);
        if (!current.empty() && current.size() + 1 + word.size() > maxChars) {
            lines.push_back(current);
            current.clear();
        }
        while (word.size() > maxChars) {
            if (!current.empty()) {
                lines.push_back(current);
                current.clear();
            }
            lines.push_back(word.substr(0, maxChars));
            word.erase(0, maxChars);
        }
        if (!word.empty()) {
            if (!current.empty())
                current += ' ';
            current += word;
        }
    }
    if (!current.empty())
        lines.push_back(current);
    return lines;
}

chess::Board boardAtStep(const Lesson& lesson, int step)
{
    chess::Board board = startBoardOf(lesson);
    const int count = std::clamp(step, 0, static_cast<int>(lesson.moves.size()));
    for (int i = 0; i < count; ++i)
        board.makeMove(lesson.moves[static_cast<std::size_t>(i)]);
    return board;
}

} // namespace chess::client
