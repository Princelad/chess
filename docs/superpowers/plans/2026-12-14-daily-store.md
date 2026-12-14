# Daily / correspondence store (22.1) Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Land TODO 22.1: a persistent daily-game store (schema rev 8) plus a `DailyManager` that resumes open games across restarts, replays SAN through the rules engine, finishes completed games, rates them in a `daily` class, and sweeps move deadlines every server pass.

**Architecture:** SQL persistence lives in `db::DailyStore` (one migration, one transaction per accepted move). `server::DailyManager` owns the live boards, validates SAN, classifies endings through a new shared `classifyGameState` helper, and calls `PlayerStore::applyRatedGame` with the game's `"<days>d"` time control. The server creates the manager at startup and sweeps it beside the challenge/invite sweeps. No wire or client changes in this task (protocol is 22.3).

**Tech Stack:** C++17, CMake, GoogleTest, SQLite (C API via `db::Database`), core rules engine.

**Spec:** `TODO.md` phase 22.1; `AGENTS.md` account/rating, archive, and protocol append-only rules.

## Global Constraints

- Schema bump is rev 8; DDL is transactional (`database.cpp` migration chain discipline).
- Protocol is untouched; `MaxProfileClasses` only grows 5 -> 6 because a sixth rating class exists.
- Only accounts own daily games; rated iff both seats are accounts AND `variantIsRated(variant)`.
- Each accepted move writes the SAN list and the game's finishing result in one transaction.
- Tests are headless; no `RenderWindow`, textures, or engine processes.
- Full suite green, zero-warning GCC build before merge.

## Review Focus

- Double move / wrong seat / junk SAN must leave the persisted chain untouched.
- A move arriving after the deadline must not be accepted; the sweep must finish the game as a timeout for the side to move.
- Restart mid-game must recover the exact board and deadline from the database.
- Corrupt stored SAN must not crash startup or strand an open game.
- Finishing must be exactly once: the finishing move writes status+result and rates once; a timeout does the same.

---

### Task 1: Persistent store + daily rating class

**Files:**
- Create: `db/include/chess/db/daily_store.h`, `db/src/daily_store.cpp`
- Modify: `db/src/database.cpp` (SchemaVersion 8 + `daily_games` DDL), `db/src/database.cpp` comment header, `db/CMakeLists.txt`
- Modify: `db/include/chess/db/rating_class.h` ("<days>d" -> "daily", append to `kRatingClasses`)
- Modify: `net/include/chess/net/protocol.h` (`MaxProfileClasses = 6`)
- Test: `tests/db/daily_store_test.cpp` (new), `tests/db/rating_class_test.cpp`, `tests/db/player_store_test.cpp`, `tests/e2e/profile_test.cpp`
- Modify: `tests/CMakeLists.txt`

**Interfaces:**
- `struct chess::db::DailyGame` fields exactly as in the design below.
- `std::optional<std::int64_t> DailyStore::create(const DailyGame&)`
- `std::optional<DailyGame> DailyStore::byId(std::int64_t)`
- `std::vector<DailyGame> DailyStore::openGames()`
- `bool DailyStore::recordMove(std::int64_t, const DailyMoveWrite&)` (false when the row is missing or already finished)
- `bool DailyStore::finish(std::int64_t, int result, int reason)`
- `const char* classifyTimeControl(std::string_view)` now returns `"daily"` for `"1d"`, `"3d"`, `"7d"`, `"14d"`.

- [ ] **Step 1: Write the failing tests** — `DailyStore.RoundTripAndMoveTransaction` (create -> byId fields; recordMove appends `e4` then `e5` and updates deadlines; finish writes result/reason; a move after finish returns false and changes nothing), `DailyStore.RecordMoveCanFinishInOneWrite` (finished=true writes SAN+status+result, openGames drops it), `DailyStore.CreateRejectsUnknownPlayerId` (FK failure). Extend `rating_class_test` with `1d`/`14d` daily, `0d`/`d`/`1dd`/`1d+0` unlimited. Update the 5-class assertions to 6 with `"daily"` last.
- [ ] **Step 2: Run tests to verify they fail** (`ctest -R "DailyStore|RatingClass"`).
- [ ] **Step 3: Implement** the schema rev 8 table, `DailyStore`, the classifier branch, and the profile cap.
- [ ] **Step 4: Run tests to verify they pass.**
- [ ] **Step 5: Commit** `daily: persistent daily-game store (schema rev 8)`.

### Task 2: Daily manager + server wiring

**Files:**
- Create: `server/src/result_classify.h`, `server/src/daily.h`, `server/src/daily.cpp`
- Modify: `server/src/match.cpp` (use shared classifier), `server/src/server.cpp` (create/load/sweep), `server/CMakeLists.txt`
- Test: `tests/server/daily_test.cpp` (new), `tests/CMakeLists.txt`

**Interfaces:**
- `inline std::pair<chess::net::GameResult, chess::net::GameOverReason> chess::server::classifyGameState(const chess::Board&, chess::GameState)` (moved verbatim from `Match::classifyState`).
- `class chess::server::DailyManager` with:
  - `struct CreateRequest { std::string whiteName, blackName; std::int64_t whiteId = 0, blackId = 0; std::string variant, startFen; int daysPerMove = 1; };`
  - `enum class MoveResult { Ok, NotFound, NotYourTurn, IllegalMove, Error };`
  - `DailyManager(chess::db::DailyStore&, chess::db::PlayerStore* = nullptr)`
  - `int load()`, `std::optional<std::int64_t> create(const CreateRequest&, std::int64_t now, std::string* error = nullptr)`, `MoveResult playMove(std::int64_t id, std::int64_t playerId, const std::string& san, std::int64_t now, std::string* error = nullptr)`, `int sweep(std::int64_t now)`, `std::size_t openCount() const`.

- [ ] **Step 1: Write the failing tests** — `DailyManager.CreateValidatesAccountsTermsAndFen`, `DailyManager.PlaysAlternatingMovesAndRefusesJunk`, `DailyManager.RestartRecoveryResumesChain`, `DailyManager.CheckmateFinishesAndRatesDailyClass`, `DailyManager.SweepFlagsTheSideToMove`, `DailyManager.ConcurrentGamesKeepSeparateBoards`, `DailyManager.CorruptStoredChainIsAbortedOnLoad`.
- [ ] **Step 2: Run tests to verify they fail.**
- [ ] **Step 3: Implement** the classifier extraction, manager, and runServer wiring (create manager when `--db` is open; `load()` at startup; `sweep(nowSeconds())` every pass before the selector wait).
- [ ] **Step 4: Run tests; full suite green.**
- [ ] **Step 5: Commit** `server: daily manager resumes games and enforces deadlines (22.1)`.

### Task 3: Docs close-out and branch finish

**Files:**
- Modify: `TODO.md` (check 22.1 boxes), `AGENTS.md` (new "Daily / correspondence (22.1)" contract bullet).

- [ ] **Step 1:** Record the contract: schema rev 8 `daily_games`, one transaction per move, manager replay/abort rules, wall-clock deadline sweep, `"<days>d"` -> `"daily"` class, 6-class profiles, shared `classifyGameState`.
- [ ] **Step 2:** Run `cmake --build build` and `ctest --test-dir build --output-on-failure`.
- [ ] **Step 3:** Commit `docs: close 22.1`, merge `phase-22-daily-store` into `master` with `--no-ff`, push.
