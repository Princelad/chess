# Multi-PV Engine Lines Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Configure UCI `MultiPV`, parse `multipv`, and show clickable engine lines (score, depth/nodes, SAN) in the Analysis panel.

**Architecture:** `SearchInfo` gains `multipv` (default 1) parsed from `info` lines. A header-only `analysis_lines.h` converts UCI PV tokens to SAN against a board. `AnalysisScreen` sets `MultiPV 3`, keeps the latest line per multipv index under `evalMutex_` (only multipv 1 updates the existing single-eval arrays), and renders a toggleable Lines panel in the existing move-list rect using the scratch board for clickable SAN previews.

**Tech Stack:** C++17, SFML 3.1, GoogleTest.

**Spec:** `docs/superpowers/specs/2026-12-31-multipv-engine-lines-design.md`

## Global Constraints

- `SearchInfo.multipv` defaults to 1 so engines omitting the token stay single-PV.
- Only `multipv == 1` writes `evals_[ply]`; multi-line info must not flap graph/bar/arrow data.
- Fixed engine option `MultiPV` value 3; reject multipv indices outside 1..`kMaxLines` (8).
- All user-facing text ASCII and in `ui::strings`; render via `ui::ScaledText`; paint only `theme.h` tokens.
- No composer row changes; Lines panel uses `panelLayout_.moveList`, mutually exclusive with Explorer.
- Headless tests only; no version bump.

## Review Focus

- Engine emits info without `multipv`: default 1, existing single-PV behavior unchanged.
- Engine emits `multipv 2/3` before `multipv 1` or only a subset: panel lists non-empty PVs in index order without crashing on gaps.
- Engine emits junk/illegal UCI token in a PV: SAN conversion stops at the junk token, rendered line degrades to the valid prefix; clicking only replays valid prefix.
- Navigation during a live search / after loadGame: old lines cleared so stale line positions cannot be clicked for the new ply.
- Scratch PV preview vs Explorer toggle: switching modes clears the scratch line; Esc/nav step returns to the navigator board; eval bar/arrows remain suppressed while previewing.

---

### Task 1: UCI multipv parsing

**Files:**
- Modify: `uci/include/chess/uci/engine.h`, `uci/src/engine.cpp`
- Create: `tests/uci/mock_engine_multipv.py` (executable)
- Modify: `tests/uci/mock_engine_main.cpp`, `tests/CMakeLists.txt`
- Test: `tests/uci/engine_test.cpp`

**Interfaces:**
- Produces: `uci::SearchInfo::multipv` (`int`, default 1).

- [ ] **Step 1: Write the failing test** in `tests/uci/engine_test.cpp`:

```cpp
TEST(UciEngine, MultiPvInfoParsing)
{
    uci::UciEngine engine(mockEngineSibling("mock_engine_multipv"));
    ASSERT_FALSE(engine.init(3s).name.empty());
    std::mutex mutex;
    std::vector<uci::SearchInfo> infos;
    engine.onInfo([&](const uci::SearchInfo& si) {
        std::lock_guard<std::mutex> lock(mutex);
        infos.push_back(si);
    });
    engine.position("startpos");
    engine.go(1);
    ASSERT_TRUE(engine.waitBestMove(Board::fromStartPos(), 3s).has_value());
    engine.quit();
    ASSERT_EQ(infos.size(), 3u);
    EXPECT_EQ(infos[0].multipv, 1);
    EXPECT_EQ(infos[0].depth, 12);
    EXPECT_EQ(infos[0].score_cp, 35);
    EXPECT_EQ(infos[0].nodes, 1200u);
    EXPECT_EQ(infos[0].pv, (std::vector<std::string>{"e2e4", "e7e5", "g1f3"}));
    EXPECT_EQ(infos[1].multipv, 2);
    EXPECT_EQ(infos[1].score_cp, -18);
    EXPECT_EQ(infos[2].multipv, 3);
    EXPECT_TRUE(infos[2].score_is_mate);
    EXPECT_EQ(infos[2].mate_in, -2);
}
```

Also assert `EXPECT_EQ(si.multipv, 1)` inside the existing `InfoCallback` test.

- [ ] **Step 2: Run test to verify it fails**: `cmake --build build --target chess-tests` (or full build) then `ctest --test-dir build -R "UciEngine.MultiPvInfoParsing" --output-on-failure`. Expected: compile failure (`multipv` missing) or mock missing.

- [ ] **Step 3: Implement**
  - Add `int multipv = 1;` to `SearchInfo`.
  - In `readerLoop`'s info parser add `else if (token == "multipv" && iss >> si.multipv) {}`.
  - Add `tests/uci/mock_engine_multipv.py` (shebang, `chmod +x`) answering `uci`/`isready`/`quiet` and on `go` printing the three canned lines above plus `bestmove e2e4`.
  - Mirror as `runMultipv()` in `tests/uci/mock_engine_main.cpp`, dispatch on basename `mock_engine_multipv`, and add it to the `foreach(_mock_stem ...)` copy list in `tests/CMakeLists.txt`.

- [ ] **Step 4: Run test to verify it passes**: `cmake --build build --target chess-tests && ctest --test-dir build -R "UciEngine" --output-on-failure`.

- [ ] **Step 5: Commit**: `git add uci/include/chess/uci/engine.h uci/src/engine.cpp tests/uci tests/CMakeLists.txt && git commit -m "feat(uci): parse multipv in search info"`.

---

### Task 2: SAN line helper

**Files:**
- Create: `client/src/analysis_lines.h`
- Test: `tests/client/analysis_lines_test.cpp`, register in `tests/CMakeLists.txt`

**Interfaces:**
- Produces: `chess::client::analysis_lines::kMultiPv` (3), `kMaxLines` (8), `SanToken { san, uci }`, `sanLine(const Board&, const std::vector<std::string>&) -> std::vector<SanToken>`.

- [ ] **Step 1: Write the failing test** `tests/client/analysis_lines_test.cpp`:
  - `SanLineConvertsLegalPv`: start board `{"e2e4","e7e5","g1f3"}` -> SAN `e4`, `e5`, `Nf3`; uci echoes tokens.
  - `SanLineStopsAtJunkToken`: start board `{"e2e4","e2e4","g1f3"}` -> size 1 (`e4`); empty PV -> empty.
- [ ] **Step 2: Run** focused test; expect missing header failure.
- [ ] **Step 3: Implement** header-only `analysis_lines.h` including `<chess/board.h>`, `<chess/san.h>`, `<chess/uci_move.h>`: replay on a scratch `Board` via `fromUci`, stop on failure, push `{san::toSan(scratch, *move), token}` then `makeMove`.
- [ ] **Step 4: Run** `ctest --test-dir build -R AnalysisLines --output-on-failure`.
- [ ] **Step 5: Commit**: `git add client/src/analysis_lines.h tests/client/analysis_lines_test.cpp tests/CMakeLists.txt && git commit -m "feat(client): add engine PV-to-SAN helper"`.

---

### Task 3: AnalysisScreen engine config + Lines panel

**Files:**
- Modify: `client/src/screens/analysis_screen.h`, `client/src/screens/analysis_screen.cpp`, `client/src/ui/strings.cpp`

**Interfaces:**
- Consumes: `analysis_lines::kMultiPv`/`kMaxLines`/`sanLine`; `SearchInfo::multipv`.

- [ ] **Step 1: Engine wiring**
  - After `Threads`/`Hash`, call `setOption("MultiPV", std::to_string(analysis_lines::kMultiPv))` before `newGame()`.
  - Add `std::vector<uci::SearchInfo> lines_;` guarded by `evalMutex_`, plus `Checkbox linesToggle_;` and `std::vector<LineHit> lineHits_;` (`struct LineHit { sf::FloatRect rect; std::vector<std::string> prefix; };`).
  - In `onInfo`: under lock, validate `si.multipv >= 1 && <= kMaxLines`, `resize` and assign `lines_[si.multipv - 1] = si`. Only when `si.multipv == 1` update `evals_[ply]` as before.
  - Clear `lines_` under `evalMutex_` in `startEngineAnalysis()` and `loadGame()` (also clear `lineHits_`).
- [ ] **Step 2: Toggle row**
  - Construct `linesToggle_` label `tr("Lines")`, checked from `analysis.lines` default true, persisted in onToggle, mutually exclusive with `explorerToggle_` (lines on -> uncheck explorer; explorer on -> uncheck lines), clearing the scratch preview when switching off modes. Split the row into three equal cells (4 px gaps).
- [ ] **Step 3: Panel rendering / input**
  - Add `drawLines(sf::RenderWindow&)` replacing the move-grid visibility when checked (else `drawExplorer`): header `tr("Engine lines")`, note `tr("No engine lines yet")` when empty, snapshot `lines_` under lock, per non-empty PV row render meta via `format("{0}. {1}  d{2}  {3} nodes", ...)` using existing score formatting (`formatScore` refactor) and `tr`, then SAN tokens from `sanLine(navigator_.board(), si.pv)` via `ui::ScaledText`; truncate tokens that would cross the list right edge; record hit rects + move prefixes.
  - In `handleEvent`, when Lines is active consume clicks in `panelLayout_.moveList` and preview the clicked token's prefix on `exploreBoard_` (replay via `fromUci` from `navigator_.board()`, set `exploreBasePly_ = navigator_.currentPly()`, clear explorer request/rows so the scratch line is shared cleanly); Explorer click branch only when Lines off.
  - Add new strings to `client/src/ui/strings.cpp` with Spanish translations: `Engine lines`, `Lines`, `No engine lines yet`, `{0}. {1}  d{2}  {3} nodes`.
- [ ] **Step 4: Build + tests + token audit**: `cmake --build build`, `ctest --test-dir build`, `cmake --build build --target token-audit` (configure `-DCHESS_TOKEN_AUDIT=ON` if target absent). Update `tests/client/board_layout_test.cpp` only if existing pins break (none expected).
- [ ] **Step 5: Commit**: `git add client/src/screens/analysis_screen.* client/src/ui/strings.cpp && git commit -m "feat(client): show multi-PV engine lines in analysis"`.

---

### Task 4: Docs, verification, merge

**Files:**
- Modify: `TODO.md`, `AGENTS.md`

- [ ] Mark 25.1 checkboxes done; add a skipped/deferred note that line count is fixed at 3 and headless tests cover parsing/SAN only (no screen render tests, existing 24.2 gap).
- [ ] Add concise AGENTS contract bullet (SearchInfo.multipv default 1, only multipv 1 writes evals_, MultiPV=3, Lines panel mutual exclusion/scratch preview, pure `analysis_lines.h`).
- [ ] Full strict build/test (at least GCC debug suite + token audit); fix any warnings.
- [ ] Commit docs; merge `--no-ff` `feature/multipv-engine-lines` into `master`; push `master`.
