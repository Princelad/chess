#pragma once

#include "board_interaction.h"

#include <chess/board.h>
#include <chess/move.h>
#include <chess/pgn.h>

#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace chess::client {

// 21.4: one step of a lesson = a position plus the comment and highlight
// annotations attached to it. steps[0] is the initial position (san empty);
// steps[k] is after the k-th move of the mainline.
struct LessonStep {
    std::string san;
    std::string comment;
    std::vector<AnnotatedArrow> arrows;
    std::vector<std::pair<int, int>> circles;
};

struct Lesson {
    std::string title;
    std::string description;
    std::string startFen; // empty = standard start
    std::vector<chess::Move> moves;
    std::vector<LessonStep> steps; // size moves.size() + 1
};

struct ParsedComment {
    std::string text;
    std::vector<AnnotatedArrow> arrows;
    std::vector<std::pair<int, int>> circles;
};

// Strips Lichess-style `[%csl ...]` circles and `[%cal ...]` arrows out of a
// PGN comment; everything else becomes the display text (whitespace folded).
ParsedComment parseLessonComment(const std::string& comment);

// Converts one parsed PGN game into a lesson: requires a non-empty Event
// header and at least one legal mainline move. parsePgn already validated
// the move chain; anything missing is skipped rather than failing.
std::optional<Lesson> lessonFromPgn(const chess::PgnGame& game);
std::vector<Lesson> lessonsFromPgn(const std::vector<chess::PgnGame>& games);

// First `lessons.pgn` found under `dirs` (the assetRoots() list); a missing
// file yields an EMPTY set, never an error.
std::vector<Lesson> loadLessonsFromDirs(const std::vector<std::string>& dirs);

// Word-wrapped display lines for a lesson comment (overlong words are
// hard-split at maxChars).
std::vector<std::string> wrapLessonText(const std::string& text,
                                        std::size_t maxChars);

// Board after `step` plies (clamped to the lesson's ply range).
chess::Board boardAtStep(const Lesson& lesson, int step);

} // namespace chess::client
