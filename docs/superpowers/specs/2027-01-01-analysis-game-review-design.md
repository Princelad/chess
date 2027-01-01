# Whole-game review in Analysis (25.2) - design

## Intent

Let the Analysis screen review the loaded game with the App-owned
`EvalHarness`, streaming per-ply evals and class markers into the existing
move list / eval graph and providing jump-to-mistake navigation.

## Scope

- `AnalysisScreen` gains a `Review` button (right side of the title row) that
  lazily ensures the eval engine, builds `evalNodes` for the loaded game, and
  calls `stop()` then `start(key_, nodes, kEvalMovetimeMs)`.
- While the harness runs, `update()` polls `progress(key_)` and applies each
  changed report snapshot: valid node evals seed `evals_`/`evalDone_` (graph,
  bar, arrows) and a pure review builder classifies the valid prefix into
  `classLayer_` (move-list underline markers) plus a mistake-ply list.
- The same polling path replaces the old cached-only `refreshClassLayer()`:
  a report cached by the Report screen still colors the replay without
  spawning anything, and a partial report classifies the moves whose
  after-node is already scored (the final move needs the full report).
- `Prev mistake` / `Next mistake` buttons (right side of the analysis-info
  row) jump the navigator to the position after the previous/next
  Inaccuracy/Mistake/Blunder, wrapping around the game. They stay disabled
  when no mistakes are known.
- Hint line shows `Analyzing {done} / {total}` while running; completing or
  failing a user-started review shows a timed status. Engine-less presses
  report `No chess engine found - review unavailable`.
- `loadGame` resets review state and parks any old harness job; the screen
  destructor parks the job too (cached nodes resume on the next Review).

## Pure helper

Header-only `client/src/game_review.h` in `chess::client::review`:

```cpp
struct Snapshot {
    quality::GameQuality quality;          // classified valid prefix
    std::vector<signed char> classLayer;   // -1 Good, else MoveClass ordinal
    std::vector<int> mistakes;             // ply indices, game order
    bool complete = false;                 // whole report classified
};

Snapshot build(const EvalReport& report, const Board& initialBoard,
               const std::vector<chess::Move>& moves,
               const std::vector<std::string>& sans,
               const std::vector<bool>& bookFlags);

int jumpMistake(const std::vector<int>& mistakes, int currentPly, bool forward);
```

`build` refuses shape mismatches and empty games, counts the leading valid
nodes, classifies `max(0, valid - 1)` moves while streaming (a move's class
needs its before and after node), and on a complete report delegates to
`move_quality`'s canonical full-report path. Mistake plies are the moves
classed Inaccuracy/Mistake/Blunder, in ply order. `jumpMistake` navigates
target positions (`mistakePly + 1`, the board after the move), wraps around,
and returns -1 for an empty list.

## Contracts kept

- `theme.h` tokens only; token audit clean.
- New labels go through `ui::strings` (`Review`, `Prev mistake`,
  `Next mistake`, `No chess engine found - review unavailable`,
  `No moves to review`, `Review complete`, `Review failed - press Review to
  retry`); ASCII English keys/values.
- Text via `ui::ScaledText` (labels/buttons); existing composer rows are
  reused with no layout row changes.
- One harness job at a time: `stop()` before `start()`; engine spawn only on
  explicit Review press (or reused cached harness engine).
- No wire/protocol/DB changes; `kAppVersion` stays `2.7.0` (release is 25.3).

## Tests

- `tests/client/game_review_test.cpp`: streaming classifies only complete
  move pairs; full report matches `classLayerFor` and marks mistakes in game
  order; book flags map to Book markers; malformed shapes/empty games return
  empty; jump-to-mistake wraps forward/backward and targets the position
  after the move.
- Existing suite + token audit stay green.

## Non-goals

- Free play / board editing (25.3).
- Configurable review depth or time budget (`kEvalMovetimeMs` stays fixed).
- Screen render tests (headless suite standing gap).
