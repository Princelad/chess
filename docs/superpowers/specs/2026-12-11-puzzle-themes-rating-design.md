# Puzzle themes + tactics rating — 21.2 (design)

## Intent

Give the offline puzzle set searchable themes, a persistent tactics rating,
and a small dashboard, without inventing a login flow the puzzle screens do
not have.

## Decisions (approved)

- **Ratings are client-local for everyone in this slice.** Persisted in
  `Config`; the server-side account store is deferred until a puzzle entry
  point can hold an authenticated connection (login needs a password, and
  `App::profile()` only lives for one session).
- **Themes ride the existing PGN as `[Theme "..."]` headers.** Two per
  puzzle: a difficulty tag (`mateIn1`/`mateIn2`) and a motif (`backRank`,
  `ladder`, `smothered`, ...). Move lines are untouched, so the existing
  admission tests and the dev-only line probe remain valid.

## Goals

- `Puzzle` carries its themes; loader filters and lists them.
- Theme cycler in `PuzzleScreen`; the filtered set drives Next and the Rush
  pool; selection persists in `puzzle.theme_filter`.
- Elo-style per-attempt rating (solve = win, fail/hint/reveal/skip = loss),
  one rated attempt per puzzle load, persisted as `puzzle.rating` +
  `puzzle.rating_games`.
- Per-theme attempts/solves persisted as
  `puzzle.theme.<tag>.attempts` / `.solved`.
- Dashboard lines: rating, solved-of-attempts, daily streak, active-theme
  accuracy.

## Non-goals

- Server schema/protocol for tactics ratings (deferred).
- Per-theme ratings (one overall rating, per the TODO).
- Theme filters inside lessons/studies (21.4).
- Accurate motif detection: the tags are authored data, not inferred.

## Design

### Data (`client/src/puzzles.{h,cpp}`)

```cpp
struct Puzzle {
    std::string startFen;
    std::vector<chess::Move> solution;
    chess::Color solverColor;
    std::vector<std::string> themes; // trimmed, deduped, authored order
};
std::vector<std::string> puzzleThemes(const std::vector<Puzzle>&);
std::vector<int> puzzleIndicesForTheme(const std::vector<Puzzle>&,
                                       const std::string& theme); // empty = all
```

`puzzleFromPgn` reads every `Theme` header, skips empties, dedupes.

### Rating math (`client/src/puzzle_tactics.h`, header-only)

```cpp
namespace chess::client::tactics {
constexpr int kInitialRating = 1200;
constexpr int kRatingK = 32;
constexpr int kMinRating = 100;
constexpr int kMaxRating = 3000;

int puzzleDifficulty(int mateIn);                  // 900 + 500 * mateIn
double expectedScore(int player, int opponent);    // Elo expectation
int ratingAfter(int player, int opponent, bool solved, int k = kRatingK);
}
```

`ratingAfter` rounds and clamps; one attempt per puzzle load makes the
order of updates irrelevant to correctness.

### Screen (`PuzzleScreen`, `RushScreen`)

- `themeFilter_` (empty = All), `filtered_` indices, `attemptRated_`.
- `themeBtn_` at the top of the puzzle action column (`buttonY(5)`); hidden
  in daily mode, where the date-seeded puzzle always uses the full set.
- `loadPuzzle` clears `attemptRated_` only on a new load (a wrong-move
  restart keeps the attempt rated).
- `rateAttempt(bool solved)` runs on the first terminal event: solve, wrong
  move, first hint, solution reveal, or Rush skip. It updates the rating,
  the attempt count and every theme tally, then saves.
- `nextPuzzle` walks `filtered_`; Rush shuffles over `filtered_` and loops
  over the same filtered pool.
- Composer gains `puzzleThemeY = puzzleDailyY + 20` for the theme accuracy
  line; `board_layout_test` pins it.

### Config keys

`puzzle.rating`, `puzzle.rating_games`, `puzzle.theme_filter`,
`puzzle.theme.<tag>.attempts`, `puzzle.theme.<tag>.solved`. Unknown filter
values degrade to All (like every other persisted enum string).
