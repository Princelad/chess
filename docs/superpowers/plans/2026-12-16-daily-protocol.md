# Daily protocol (22.3) Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:executing-plans (native execution chosen by the user). Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Ship the append-only daily/correspondence wire protocol: eight client verbs, three server replies, persistent draw offers with a 24 h expiry, and a "your move in N daily games" figure on the login reply.

**Architecture:** Open-seat daily games (creator = White, Black empty) so `DailyJoin{id}` claims the empty seat and starts the clock. `DailyManager` owns live boards; `DailyStore` persists every accepted move, the seats, and the pending draw offer. Server handlers sit in the top-level dispatch (any connection state, accounts only), like the archive/friend reads.

**Tech Stack:** C++17, SFML `sf::Packet`, SQLite (schema rev 9), GoogleTest.

**Spec:** `TODO.md` phase 22.3 + the AGENTS.md daily bullets.

## Global Constraints

- Protocol v2: append-only tags and trailing fields; never renumber.
- Wire guards on both sides; the server clamps to the same maxima.
- User-facing/log strings are ASCII only (dash `-`, no middle dot).
- No client screen (22.4) and no daily e2e (22.5) in this plan.
- `DailyManager` stays pure over injected timestamps; no sockets.

## Review Focus

1. A guest sends a daily verb -> clear `ErrorMsg`, no crash.
2. A non-seat opens/plays/joins/resigns -> refused, no state change.
3. An expired (24 h) draw offer is answered -> refused and cleared.
4. A waiting game (no Black) -> moves refused, no clock sweep.
5. A chain near `MaxResumeMoves` -> never emit a packet the client rejects.

---

### Task 1: Wire protocol

**Files:**
- Modify: `net/include/chess/net/messages.h`
- Modify: `net/src/protocol.cpp`
- Test: `tests/net/protocol_test.cpp`

**Interfaces:**
- Produces client structs: `DailyCreateMsg{std::string variant; int daysPerMove=1;}`, `DailyJoinMsg{std::int64_t id=0;}`, `DailyListRequestMsg{}`, `DailyOpenMsg{std::int64_t id=0;}`, `DailyMoveMsg{std::int64_t id=0; std::string san;}`, `DailyResignMsg{std::int64_t id=0;}`, `DailyDrawOfferMsg{std::int64_t id=0;}`, `DailyDrawAnswerMsg{std::int64_t id=0; bool accept=false;}`. Tags 40-47.
- Produces server structs: `DailyGameRowMsg`, `DailyListMsg`, `DailyStateMsg`, `DailyNoticeMsg`. Tags 33-35.
- `ProfileMsg` gains trailing `std::int32_t dailyYourMove = 0;`.
- Guards: `MaxDailyGames = 100`, names 64, term 16, SAN 16, id > 0, `daysPerMove` 1..14, `yourColor` 0/1, `drawOfferBy` 0..2, `sanMoves.size() <= MaxDailySanBytes (4096)`, result/reason validated by the existing helpers.

- [ ] **Step 1: Write round-trip tests** `ProtocolRoundTrip.ClientDailyCreate`, `ClientDailyJoin`, `ClientDailyListRequest`, `ClientDailyOpen`, `ClientDailyMove`, `ClientDailyResign`, `ClientDailyDrawOffer`, `ClientDailyDrawAnswer`, `ServerDailyList`, `ServerDailyState`, `ServerDailyNotice`, `ServerProfileCarriesDailyCount`; plus `ProtocolGarbage.DailyCreateBadDaysRefused`, `DailyMoveOversizeSanRefused`, `DailyStateBadOfferSeatRefused`.
- [ ] **Step 2: Run them; expect compile failures.**
- [ ] **Step 3: Add the structs, tags, write/read cases, debug strings, guards.**
- [ ] **Step 4: Run the protocol tests; expect PASS.**
- [ ] **Step 5: Commit.**

### Task 2: Schema rev 9 + DailyStore

**Files:**
- Modify: `db/src/database.cpp` (SchemaVersion 9; guarded ALTERs)
- Modify: `db/include/chess/db/daily_store.h` (`DailyGame` gains `int drawOfferBy = 0; std::int64_t drawOfferAt = 0;`)
- Modify: `db/src/daily_store.cpp`
- Test: `tests/db/daily_store_test.cpp`

**Interfaces:**
- Produces `bool DailyStore::join(std::int64_t id, std::int64_t blackId, const std::string& blackName, bool rated, std::int64_t nextDeadline);`
- Produces `bool setDrawOffer(std::int64_t id, int seat /*1 white,2 black*/, std::int64_t at);`
- Produces `bool clearDrawOffer(std::int64_t id);`
- Produces `std::vector<DailyGame> listForPlayer(std::int64_t playerId);` (newest first)
- `recordMove` and `finish` clear the offer columns.

- [ ] **Step 1: Write store tests** `OpenSeatJoinStartsTheGame`, `ListForPlayerFiltersBySeat`, `DrawOfferPersistsAndClearsOnMove`.
- [ ] **Step 2: Run; expect failures.**
- [ ] **Step 3: Implement columns, migration, methods.**
- [ ] **Step 4: Run `DailyStore.*`; expect PASS.**
- [ ] **Step 5: Commit.**

### Task 3: DailyManager

**Files:**
- Modify: `server/src/daily.h`
- Modify: `server/src/daily.cpp`
- Test: `tests/server/daily_test.cpp`

**Interfaces:**
- `create` allows `blackId == 0` (empty Black, `rated=false`, `nextDeadline=0`).
- `enum class DailyJoinResult { Ok, NotFound, OwnGame, AlreadyFull, Finished };`
- `enum class DailyActionResult { Ok, NotFound, NotSeat, Finished, NoOffer, Expired, AlreadyOffered };`
- `DailyJoinResult join(std::int64_t id, std::int64_t playerId, const std::string& playerName, std::int64_t now, std::string* error = nullptr);`
- `DailyActionResult resign(...)`, `offerDraw(...)`, `answerDraw(..., bool accept, ...)`.
- `struct DailyGameView { chess::db::DailyGame row; std::optional<chess::Color> yourColor; bool yourTurn; };`
- `std::optional<DailyGameView> stateOf(std::int64_t id, std::int64_t playerId, std::int64_t now);`
- `std::vector<DailyGameView> listFor(std::int64_t playerId, std::int64_t now);`
- `int yourMoveCount(std::int64_t playerId) const;`
- `DailyMoveResult` gains `WaitingForOpponent` and `TooLong`.
- `constexpr std::int64_t DrawOfferTtlSeconds = 86400;`

- [ ] **Step 1: Write manager tests** `OpenSeatCreateAndJoinStartsClock`, `MoveBeforeJoinIsRefused`, `ResignFinishesAndRates`, `DrawOfferExpiresAfter24h`, `DrawAnswerAgreesAndClears`, `YourMoveCountCountsOnlyYourTurn`, `CancelWaitingGame`.
- [ ] **Step 2: Run; expect failures.**
- [ ] **Step 3: Implement the manager methods (offer clears on move/finish; your-turn needs both seats and the side to move).**
- [ ] **Step 4: Run `DailyManager.*`; expect PASS.**
- [ ] **Step 5: Commit.**

### Task 4: Server dispatch + docs

**Files:**
- Modify: `server/src/server.cpp`
- Modify: `tick` docs: `AGENTS.md`, `TODO.md`

**Interfaces:**
- Handlers in the top-level dispatch: create/join/list/open/move/resign/draw-offer/draw-answer; actors get `DailyStateMsg`, the other seat (when online) gets `DailyNoticeMsg{id, kind}` (0 joined, 1 moved, 2 finished, 3 offer, 4 declined).
- `sendProfileTo(Client&, const Player&, int dailyYourMove = 0)`; `handleLogin` and `handleResume` take a `DailyManager*` and stamp `yourMoveCount`.

- [ ] **Step 1: Add handlers + Profile count + notices.**
- [ ] **Step 2: Build + run the full suite (`cmake --build build && ctest --test-dir build`).**
- [ ] **Step 3: Update AGENTS.md (daily protocol contract) and TODO.md (tick 22.3; add skipped list).**
- [ ] **Step 4: Commit, merge `--no-ff` into master, push.**
