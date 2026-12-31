# Multi-PV engine lines (25.1) - design

## Intent

Expose the UCI engine's top principal variations in the Analysis screen:
configure `MultiPV`, parse the `multipv` field, and render clickable lines
(score, depth/nodes, SAN) in the right panel beside the board.

## Scope

- `uci::SearchInfo` gains `int multipv = 1` (UCI omits the token for single
  PV; default 1 keeps existing engines/single-PV callers unchanged).
- `UciEngine::readerLoop` parses `multipv <n>` from `info` lines.
- `AnalysisScreen` sets engine option `MultiPV` to a fixed 3 and collects the
  latest `SearchInfo` per multipv index under `evalMutex_`.
  Only `multipv == 1` feeds the existing per-ply `evals_` (graph, bar,
  arrows, eval text), so multi-line updates cannot flap the single best eval.
- A `Lines` checkbox joins `PV arrows` and `Explorer` in the analysis toggle
  row (split into three equal cells). It is persisted as `analysis.lines`
  (default on) and mutually exclusive with Explorer; both panels reuse the
  move-list rect beside the board.
- When Lines is active the list rect shows a header, then up to the visible
  number of engine lines: rank, score (existing mate/pawn formatting),
  depth, node count, and the PV as SAN tokens. SAN conversion replays UCI
  tokens from the navigator position via `fromUci`/`toSan`; junk tokens stop
  the line (same degrade-to-nothing rule as the PV arrows).
- Clicking a SAN token previews the position after that move on the board by
  replaying the clicked prefix onto the existing scratch-line board (shared
  with explorer previews). Esc or any navigator step returns to the game
  line; the engine keeps analyzing the navigator position.

## Pure helper

Header-only `client/src/analysis_lines.h` in `chess::client::analysis_lines`:

```cpp
constexpr int kMultiPv = 3;   // engine option value
constexpr int kMaxLines = 8;  // highest multipv index accepted from engine
struct SanToken { std::string san; std::string uci; };
std::vector<SanToken> sanLine(const Board& board, const std::vector<std::string>& pv);
```

`sanLine` replays `pv` on a scratch board, stopping at the first token that
does not parse as a legal UCI move.

## Contracts kept

- `theme.h` tokens only; token audit clean.
- All new labels through `ui::strings` (`Engine lines`, `Lines`,
  `No engine lines yet`, meta format); ASCII English keys/values.
- All text via `ui::ScaledText`.
- No composer row changes (existing analysis move-list rect is the panel).
- No wire/protocol/DB changes; `kAppVersion` stays `2.7.0` (release is 25.3).

## Tests

- UCI test against a new canned-line mock (`mock_engine_multipv.py`, plus the
  Windows `mock_engine_main.cpp` sibling): asserts multipv index, score,
  mate, depth, nodes, and PV tokens for three lines; default `multipv == 1`
  for single-PV engines.
- Pure `analysis_lines_test`: SAN conversion of a legal line and stop-on-junk
  behavior. Register in `tests/CMakeLists.txt`.
- Existing suite + token audit stay green.

## Non-goals

- Configurable line count, free-play/Navigator PV replay, whole-game review
  (25.2), board editing (25.3), engine-independent layout changes.
