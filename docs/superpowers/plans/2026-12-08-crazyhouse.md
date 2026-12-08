# Crazyhouse (20.3) Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Ship Crazyhouse as the fifth variant — pockets, drops (`N@f3`), pocket UI — closing phase 20 (`v2.3.0` in-progress item 20.3) without touching standard or Chess960 behavior.

**Architecture:** Rules live in `chesscore`: pockets on `Board::State` (never FEN, same rule as the variant tag), drops encoded as a `Move` with a `Drop` flag and no origin square, capture-to-pocket inside `makeMove` (undo is snapshot-based, so it comes free). SAN carries `P@e4`; the server/protocol layer already forwards any `variantFromTag` tag and SAN, so no wire change. Client adds a click-to-drop pocket strip beside the local player card; spectator mode displays it read-only.

**Tech Stack:** C++17, SFML 3.1, GoogleTest via ctest.

**Deliberately out:** drag-from-pocket (click-to-drop ships; the TODO's "click/drag" is satisfied by click, drag is polish), pocket premoves, and pockets in the repetition key.

**Spec:** `TODO.md` Phase 20.3 + `AGENTS.md` (variant contract: rules origin on `Board::State`, append-only wire tags, unrated rule-changing variants, tokens-only UI).

## Global Constraints

- Never reorder `Variant` or `PieceType` enums — names/ordinals are persisted (`board.colors`, tags) or indexed (`pockets`).
- Standard/Chess960 behavior byte-identical: all existing tests and perft pins stay green.
- No protocol change: `variantFromTag("crazyhouse")`, `sanitizeVariant`, `WelcomeMsg.variant`, archive `variant`, PGN `Variant` header all follow automatically.
- `variantIsRated(Crazyhouse) == false` (20.5 policy) and `variantEnginePlayable(Crazyhouse) == false` (no engine voice).
- Pockets are NOT in FEN and NOT in repetition keys; document the repetition shortcut in code (`shortcut:` comment).
- ASCII only in user-facing strings.
- Tokens only for any new paint (`ui::pal`, `type`, `space`); no new colors.

## Review Focus

- A drop on a non-empty square, or a pawn drop on rank 1/8, must never be generated or accepted — silent acceptance corrupts the board.
- A capture must fill the *capturer's* pocket once, and only for P/B/N/R/Q (never King); en-passant and promotion captures included.
- Drops must pass the self-check filter (a drop that does not block a check stays illegal) — the shared `makeMove`+`inCheck` path must cover drops.
- `toSan`/`fromSan` must handle drops without reading `pieceAt(SquareNone)`; SAN round-trip must stay stable through the server's canonical echo.
- Client: pocket selection must clear on every rebuild path (resume, takeback, game over, deselect), or a stale drop commits against a stale board.

---

### Task 1: Register the variant and the pocket state

**Files:**
- Modify: `core/include/chess/variant.h`
- Modify: `core/include/chess/move.h`
- Modify: `core/include/chess/board.h`
- Test: `tests/core/variant_test.cpp`, `tests/core/state_test.cpp`

**Interfaces:**
- Produces: `Variant::Crazyhouse` (appended last), `variantTag()` → `"crazyhouse"`, `variantDisplayName()` → `"Crazyhouse"`; `MoveFlag::Drop = 1 << 5`, `Move::isDrop()`, `dropMove(Square to, PieceType piece)` (from = `SquareNone`, `promotion` = dropped type); `State::pockets` / `Board::pocket(Color)`, `Board::pocketCount(Color, PieceType)`, `Board::setPocketCount(Color, PieceType, int)` (source of truth: `State::pockets[2][5]`).

- [ ] **Step 1: Write the failing tests**

In `tests/core/variant_test.cpp` extend the existing tag/display tests:

```cpp
TEST(VariantTagTest, CrazyhouseTagRoundTrips)
{
    EXPECT_EQ(chess::variantTag(chess::Variant::Crazyhouse), "crazyhouse");
    auto back = chess::variantFromTag("crazyhouse");
    ASSERT_TRUE(back.has_value());
    EXPECT_EQ(*back, chess::Variant::Crazyhouse);
    EXPECT_EQ(chess::variantDisplayName(chess::Variant::Crazyhouse), "Crazyhouse");
}

TEST(VariantTagTest, CrazyhouseIsUnratedAndEngineBlind)
{
    EXPECT_FALSE(chess::variantIsRated(chess::Variant::Crazyhouse));
    EXPECT_FALSE(chess::variantEnginePlayable(chess::Variant::Crazyhouse));
}
```

In `tests/core/state_test.cpp`:

```cpp
TEST(PocketTest, DropsCarryNoOriginAndDefaultPocketsAreEmpty)
{
    const chess::Move drop = chess::dropMove(chess::squareOf(chess::File::F, chess::Rank::R3),
                                             chess::PieceType::Knight);
    EXPECT_TRUE(drop.isDrop());
    EXPECT_FALSE(drop.isNone());
    EXPECT_EQ(drop.from, chess::SquareNone);
    EXPECT_EQ(drop.to, chess::squareOf(chess::File::F, chess::Rank::R3));
    EXPECT_EQ(drop.promotion, chess::PieceType::Knight);

    chess::Board board = chess::Board::fromStartPos();
    for (chess::PieceType t : {chess::PieceType::Pawn, chess::PieceType::Knight,
                               chess::PieceType::Bishop, chess::PieceType::Rook,
                               chess::PieceType::Queen})
        EXPECT_EQ(board.pocketCount(chess::Color::White, t), 0);
    board.setPocketCount(chess::Color::Black, chess::PieceType::Rook, 2);
    EXPECT_EQ(board.pocketCount(chess::Color::Black, chess::PieceType::Rook), 2);
    EXPECT_EQ(board.pocketCount(chess::Color::White, chess::PieceType::Rook), 0);
}
```

- [ ] **Step 2: Run to verify failure**

Run: `cmake --build build --target chess-tests && ctest --test-dir build -R "VariantTagTest|PocketTest" --output-on-failure`
Expected: compile error (`Variant::Crazyhouse`, `dropMove`, `pocketCount` missing).

- [ ] **Step 3: Implement**

`variant.h`: append `Crazyhouse` to the enum, add its `variantTag`/`variantDisplayName` switch arms, and add it to the `variantFromTag` list. Leave `variantIsRated`/`variantEnginePlayable` untouched (they default to false).

`move.h`:
```cpp
    Promotion  = 1 << 4,
    Drop       = 1 << 5,
...
    constexpr bool isDrop() const noexcept { return (flags & Drop) != 0; }
    constexpr bool isNone() const noexcept { return from == SquareNone && !isDrop(); }
...
constexpr Move dropMove(Square to, PieceType piece) noexcept
{
    Move m{SquareNone, to, Drop};
    m.promotion = piece;
    return m;
}
```
Also guard `toUci`: return `pieceLetter + "@" + squareToString(to)` when `isDrop()` (no `squareToString(SquareNone)`).

`board.h`: add to `State`:
```cpp
    // Crazyhouse pockets, indexed [Color][PieceType 0..4 = pawn..queen].
    // Never in FEN and never in the repetition key (see Board::isRepetition).
    std::array<std::array<int, 5>, 2> pockets = {};
```
and to `Board`:
```cpp
    const std::array<int, 5>& pocket(Color color) const
    {
        return m_state.pockets[static_cast<int>(color) & 1];
    }
    int pocketCount(Color color, PieceType type) const
    {
        const int i = static_cast<int>(type);
        return (i >= 0 && i < 5) ? pocket(color)[static_cast<std::size_t>(i)] : 0;
    }
    void setPocketCount(Color color, PieceType type, int count)
    {
        const int i = static_cast<int>(type);
        if (i >= 0 && i < 5)
            m_state.pockets[static_cast<int>(color) & 1][static_cast<std::size_t>(i)] = count;
    }
```

- [ ] **Step 4: Run to verify pass**

Run: `cmake --build build --target chess-tests && ctest --test-dir build -R "VariantTagTest|PocketTest" --output-on-failure`
Expected: PASS.

- [ ] **Step 5: Commit**

```bash
git add core/include/chess/variant.h core/include/chess/move.h core/include/chess/board.h tests/core/variant_test.cpp tests/core/state_test.cpp
git commit -m "core: register Crazyhouse and the pocket state"
```

---

### Task 2: Capture-to-pocket and drop execution in `makeMove`

**Files:**
- Modify: `core/src/board.cpp` (`makeMove` only; `undoMove` is snapshot-based)
- Test: `tests/core/makemove_test.cpp`

**Interfaces:**
- Consumes: `dropMove`, `pocketCount`, `setPocketCount` (Task 1).
- Produces: after any capturing move the mover's pocket holds the captured piece type; after a drop the pocket count decreases and the piece sits on `to`.

- [ ] **Step 1: Write the failing tests**

```cpp
TEST(MakeMove.PocketsTakeCapturedPieces)
{
    auto board = chess::Board::fromFen("4k3/8/8/8/8/8/3b4/4K3 w - - 0 1");
    ASSERT_TRUE(board.has_value());
    // White king e1 takes the black bishop on d2.
    board->makeMove(chess::captureMove(chess::squareOf(chess::File::E, chess::Rank::R1),
                                       chess::squareOf(chess::File::D, chess::Rank::R2)));
    EXPECT_EQ(board->pocketCount(chess::Color::White, chess::PieceType::Bishop), 1);
    EXPECT_EQ(board->pocketCount(chess::Color::Black, chess::PieceType::Bishop), 0);
}

TEST(MakeMove.EnPassantCaptureFillsThePocket)
{
    auto board = chess::Board::fromFen("4k3/8/8/3pP3/8/8/8/4K3 w - d6 0 1");
    ASSERT_TRUE(board.has_value());
    board->makeMove(chess::enPassantMove(chess::squareOf(chess::File::E, chess::Rank::R5),
                                         chess::squareOf(chess::File::D, chess::Rank::R6)));
    EXPECT_EQ(board->pocketCount(chess::Color::White, chess::PieceType::Pawn), 1);
    EXPECT_TRUE(board->isEmpty(chess::squareOf(chess::File::D, chess::Rank::R5)));
}

TEST(MakeMove.DropPlacesFromPocketAndUndoRestores)
{
    auto board = chess::Board::fromFen("4k3/8/8/8/8/8/8/4K3 w - - 0 1");
    ASSERT_TRUE(board.has_value());
    board->setVariant(chess::Variant::Crazyhouse);
    board->setPocketCount(chess::Color::White, chess::PieceType::Knight, 1);

    const chess::Move drop = chess::dropMove(
        chess::squareOf(chess::File::F, chess::Rank::R3), chess::PieceType::Knight);
    board->makeMove(drop);
    EXPECT_EQ(board->pieceAt(chess::squareOf(chess::File::F, chess::Rank::R3)),
              chess::Piece::of(chess::Color::White, chess::PieceType::Knight));
    EXPECT_EQ(board->pocketCount(chess::Color::White, chess::PieceType::Knight), 0);
    EXPECT_EQ(board->sideToMove(), chess::Color::Black);

    board->undoMove(drop);
    EXPECT_EQ(board->pocketCount(chess::Color::White, chess::PieceType::Knight), 1);
    EXPECT_TRUE(board->isEmpty(chess::squareOf(chess::File::F, chess::Rank::R3)));
}
```

- [ ] **Step 2: Run to verify failure**

Run: `ctest --test-dir build -R "MakeMove.Pockets|MakeMove.EnPassantCaptureFills|MakeMove.Drop" --output-on-failure`
Expected: FAIL (no pocket writes / drop branch missing).

- [ ] **Step 3: Implement in `Board::makeMove`**

Capture the victim once, before mutating:
```cpp
    Piece capturedPiece;
    if (m.isEnPassant())
        capturedPiece = pieceAt(squareOf(m.to & 7, (m.from >> 4) & 7));
    else if (m.isCapture())
        capturedPiece = pieceAt(m.to);
```
Handle drop before the castle branch:
```cpp
    if (m.isDrop()) {
        setPiece(m.to, Piece(side, m.promotion));
        const int p = static_cast<int>(m.promotion);
        if (p >= 0 && p < 5)
            --m_state.pockets[static_cast<int>(side)][static_cast<std::size_t>(p)];
    } else if (m.isCastle()) { ...
```
After the move branches, before castling-right updates:
```cpp
    if (!capturedPiece.isNone() && capturedPiece.type != PieceType::King
        && m_state.variant == Variant::Crazyhouse) {
        const int p = static_cast<int>(capturedPiece.type);
        if (p >= 0 && p < 5)
            ++m_state.pockets[static_cast<int>(side)][static_cast<std::size_t>(p)];
    }
```
Clocks: a drop is irreversible, so fold it into the existing reset condition:
```cpp
    if (movingPiece.type == PieceType::Pawn || m.isCapture() || m.isDrop())
```
Note `movingPiece` is `pieceAt(m.from)` = none for a drop; that is fine because the condition is OR-ed and the promotion/castle branches never see a drop.

- [ ] **Step 4: Run to verify pass**

Run: `ctest --test-dir build -R "MakeMove" --output-on-failure`
Expected: PASS (existing MakeMove tests too).

- [ ] **Step 5: Commit**

```bash
git add core/src/board.cpp tests/core/makemove_test.cpp
git commit -m "core: pockets take captures, drops place pieces"
```

---

### Task 3: Generate drops and keep them legal

**Files:**
- Modify: `core/src/movegen.cpp` (`genDrops`, `generateMoves` dispatch; the shared self-check loop in `generateLegalMoves` already covers non-castle moves)
- Test: `tests/core/variant_test.cpp`

**Interfaces:**
- Consumes: `dropMove`, `isDrop`, `pocketCount` (Tasks 1–2).
- Produces: `generateLegalMoves` on a Crazyhouse board includes every empty square (pawn drops only ranks 2–7) for each non-empty pocket kind, and excludes a drop that leaves the mover in check.

- [ ] **Step 1: Write the failing tests**

```cpp
TEST(CrazyhouseTest, DropsUseEveryEmptySquareAndSkipPawnRanks)
{
    auto board = chess::Board::fromFen("4k3/8/8/8/8/8/8/4K3 w - - 0 1");
    ASSERT_TRUE(board.has_value());
    board->setVariant(chess::Variant::Crazyhouse);
    board->setPocketCount(chess::Color::White, chess::PieceType::Knight, 1);
    board->setPocketCount(chess::Color::White, chess::PieceType::Pawn, 1);

    int knightDrops = 0, pawnDrops = 0;
    for (const auto& m : chess::generateLegalMoves(*board)) {
        if (!m.isDrop()) continue;
        if (m.promotion == chess::PieceType::Knight) ++knightDrops;
        if (m.promotion == chess::PieceType::Pawn) {
            ++pawnDrops;
            EXPECT_NE((m.to >> 4) & 7, 0);
            EXPECT_NE((m.to >> 4) & 7, 7);
        }
        EXPECT_TRUE(board->isEmpty(m.to));
    }
    EXPECT_EQ(knightDrops, 62);  // 64 minus the two kings
    EXPECT_EQ(pawnDrops, 48);    // 6 allowed ranks x 8 files (kings sit on barred ranks)
}

TEST(CrazyhouseTest, DropMustBlockACheckToBeLegal)
{
    auto board = chess::Board::fromFen("k3r3/8/8/8/8/8/8/4K3 w - - 0 1");
    ASSERT_TRUE(board.has_value());
    board->setVariant(chess::Variant::Crazyhouse);
    board->setPocketCount(chess::Color::White, chess::PieceType::Rook, 1);

    int totalDrops = 0;
    for (const auto& m : chess::generateLegalMoves(*board)) {
        if (!m.isDrop()) continue;
        ++totalDrops;
        EXPECT_EQ(m.to & 7, 4);  // e-file only: e2..e7 block the check
    }
    EXPECT_EQ(totalDrops, 6);
}
```

- [ ] **Step 2: Run to verify failure**

Run: `ctest --test-dir build -R "CrazyhouseTest" --output-on-failure`
Expected: FAIL (zero drops generated).

- [ ] **Step 3: Implement**

```cpp
void genDrops(Color color, const Board& board, MoveFilter filter, std::vector<Move>& moves)
{
    if (filter == MoveFilter::CapturesOnly) return;  // drops never capture
    for (int t = 0; t < 5; ++t) {
        if (board.pocketCount(color, static_cast<PieceType>(t)) <= 0) continue;
        for (int sq = 0; sq < BoardSize; ++sq) {
            if (offBoard(sq) || !board.isEmpty(sq)) continue;
            if (t == 0) {
                const int rank = (sq >> 4) & 7;
                if (rank == 0 || rank == 7) continue;  // pawns never drop on the back ranks
            }
            moves.push_back(dropMove(sq, static_cast<PieceType>(t)));
        }
    }
}
```
Call it at the end of `generateMoves`, guarded by `board.variant() == Variant::Crazyhouse`. Add a `shortcut:` comment on `isRepetition` in `board.cpp`: pockets are not part of the repetition key, upgrade if Crazyhouse repetition disputes matter.

- [ ] **Step 4: Run to verify pass**

Run: `ctest --test-dir build -R "CrazyhouseTest" --output-on-failure`
Expected: PASS.

- [ ] **Step 5: Commit**

```bash
git add core/src/movegen.cpp core/src/board.cpp tests/core/variant_test.cpp
git commit -m "core: generate and validate Crazyhouse drops"
```

---

### Task 4: Drop SAN round-trip

**Files:**
- Modify: `core/src/san.cpp`
- Test: `tests/core/san_test.cpp`

**Interfaces:**
- Consumes: `Move::isDrop`, `dropMove`, `generateLegalMoves` (Task 3).
- Produces: `toSan` → `"N@f3"` (plus `+`/`#`), `fromSan("N@f3")` → that drop; `"P@e4"` for pawns.

- [ ] **Step 1: Write the failing tests**

```cpp
TEST(San.DropRoundTrip)
{
    auto board = chess::Board::fromFen("4k3/8/8/8/8/8/8/4K3 w - - 0 1");
    ASSERT_TRUE(board.has_value());
    board->setVariant(chess::Variant::Crazyhouse);
    board->setPocketCount(chess::Color::White, chess::PieceType::Knight, 1);
    board->setPocketCount(chess::Color::White, chess::PieceType::Pawn, 1);

    const chess::Move knight = chess::dropMove(
        chess::squareOf(chess::File::F, chess::Rank::R3), chess::PieceType::Knight);
    EXPECT_EQ(chess::san::toSan(*board, knight), "N@f3");

    const chess::Move pawn = chess::dropMove(
        chess::squareOf(chess::File::E, chess::Rank::R4), chess::PieceType::Pawn);
    EXPECT_EQ(chess::san::toSan(*board, pawn), "P@e4");

    auto parsed = chess::san::fromSan(*board, "N@f3");
    ASSERT_TRUE(parsed.has_value());
    EXPECT_TRUE(parsed->isDrop());
    EXPECT_EQ(parsed->promotion, chess::PieceType::Knight);
    EXPECT_EQ(parsed->to, chess::squareOf(chess::File::F, chess::Rank::R3));
}

TEST(San.DropIntoCheckCarriesTheMarker)
{
    auto board = chess::Board::fromFen("4k3/8/8/8/8/8/8/4K3 w - - 0 1");
    ASSERT_TRUE(board.has_value());
    board->setVariant(chess::Variant::Crazyhouse);
    board->setPocketCount(chess::Color::White, chess::PieceType::Queen, 1);

    const chess::Move q = chess::dropMove(
        chess::squareOf(chess::File::E, chess::Rank::R7), chess::PieceType::Queen);
    EXPECT_EQ(chess::san::toSan(*board, q), "Q@e7+");
    auto parsed = chess::san::fromSan(*board, "Q@e7+");
    ASSERT_TRUE(parsed.has_value());
    EXPECT_EQ(*parsed, q);
}
```

- [ ] **Step 2: Run to verify failure**

Run: `ctest --test-dir build -R "San.Drop" --output-on-failure`
Expected: FAIL (toSan reads `pieceAt(SquareNone)` / fromSan rejects `@`).

- [ ] **Step 3: Implement**

`toSan`, before the castle branch:
```cpp
    if (m.isDrop()) {
        std::string san = promoLetter(m.promotion);  // P is empty here; add it below
        san = std::string(pieceLetter(m.promotion)) + "@" + squareToString(m.to);
        Board b = board;
        b.makeMove(m);
        if (inCheck(b, opposite(board.sideToMove())))
            san += generateLegalMoves(b).empty() ? '#' : '+';
        return san;
    }
```
`pieceLetter(Pawn)` returns `""`, so give drops their own letter helper or special-case pawn → `"P"`.

`fromSan`, before the castling branch:
```cpp
    // Crazyhouse drop: "<piece>@<square>", e.g. "N@f3" / "P@e4".
    if (s.size() == 4 && s[1] == '@') {
        PieceType dropType = PieceType::None;
        switch (s[0]) {
            case 'P': dropType = PieceType::Pawn;   break;
            case 'N': dropType = PieceType::Knight; break;
            case 'B': dropType = PieceType::Bishop; break;
            case 'R': dropType = PieceType::Rook;   break;
            case 'Q': dropType = PieceType::Queen;  break;
            default: return std::nullopt;
        }
        const int f = s[2] - 'a';
        const int r = s[3] - '1';
        if (f < 0 || f > 7 || r < 0 || r > 7) return std::nullopt;
        const Square dest = squareOf(f, r);
        for (const auto& m : generateLegalMoves(board))
            if (m.isDrop() && m.promotion == dropType && m.to == dest) return m;
        return std::nullopt;
    }
```
Note `s.size() == 4` must be checked after the `+`/`#` strip (already above), and `fromSan`'s `s.size() < 2` guard is after this block — move nothing else.

- [ ] **Step 4: Run to verify pass**

Run: `ctest --test-dir build -R "San\." --output-on-failure`
Expected: PASS.

- [ ] **Step 5: Commit**

```bash
git add core/src/san.cpp tests/core/san_test.cpp
git commit -m "core: Crazyhouse drop SAN round-trip"
```

---

### Task 5: Pocket strip geometry (client, pure)

**Files:**
- Modify: `client/src/widgets/player_card.h`, `client/src/widgets/player_card.cpp`
- Test: `tests/client/widget_test.cpp`

**Interfaces:**
- Produces: `constexpr int kPocketKinds = 5;` and `sf::FloatRect pocketSlot(const sf::FloatRect& band, int index)` — index 0..4, 18 px square, packed from the band's right edge, vertically centred, second row above when five do not fit? (No: one row, 5 × 20 px = 100 px fits every band width ≥ 140. Clamp start x to the band's left edge.)

- [ ] **Step 1: Write the failing test**

```cpp
TEST(PocketStrip, SlotsSitInsideTheBandWithoutOverlap)
{
    const sf::FloatRect band{ 420.f, 100.f, 200.f, 44.f };
    sf::FloatRect prev{};
    for (int i = 0; i < chess::client::kPocketKinds; ++i) {
        const sf::FloatRect slot = chess::client::pocketSlot(band, i);
        EXPECT_GE(slot.position.x, band.position.x);
        EXPECT_LE(slot.position.x + slot.size.x, band.position.x + band.size.x);
        EXPECT_GE(slot.position.y, band.position.y);
        EXPECT_LE(slot.position.y + slot.size.y, band.position.y + band.size.y);
        if (i > 0) EXPECT_GE(slot.position.x, prev.position.x + prev.size.x);
        prev = slot;
    }
}
```

- [ ] **Step 2: Run to verify failure**

Run: `ctest --test-dir build -R "PocketStrip" --output-on-failure`
Expected: FAIL (missing symbols).

- [ ] **Step 3: Implement** in `player_card.h/.cpp` beside the existing pure helpers:

```cpp
// needs <algorithm> in player_card.cpp
constexpr int kPocketKinds = 5;

sf::FloatRect pocketSlot(const sf::FloatRect& band, int index)
{
    constexpr float slot = 20.f;
    constexpr float gap = 1.f;
    const float total = kPocketKinds * slot + (kPocketKinds - 1) * gap;
    const float startX = std::max(band.position.x + 4.f,
                                  band.position.x + band.size.x - 6.f - total);
    return { startX + index * (slot + gap),
             band.position.y + (band.size.y - slot) / 2.f, slot, slot };
}
```

- [ ] **Step 4: Run to verify pass**

Run: `ctest --test-dir build -R "PocketStrip" --output-on-failure`
Expected: PASS.

- [ ] **Step 5: Commit**

```bash
git add client/src/widgets/player_card.h client/src/widgets/player_card.cpp tests/client/widget_test.cpp
git commit -m "client: pocket strip geometry"
```

---

### Task 6: Pocket strip in `GameScreen` (click-to-drop)

**Files:**
- Modify: `client/src/screens/game_screen.h`, `client/src/screens/game_screen.cpp`
- Test: none headless (`App` owns a `RenderWindow`) — the pure geometry is Task 5; verify by build + full suite + a manual sanity read of every `selectedPocket_` reset.

**Interfaces:**
- Consumes: `board.pocketCount`, `san::toSan`, `dropMove`, `player_card.h::pocketSlot`.
- Produces: click a pocket piece → its drop squares appear as `legalMoveTargets`; click an empty square → the drop is sent as SAN; clicking the same pocket piece (or `deselect`) cancels.

- [ ] **Step 1: Add the member and helpers**

`std::optional<chess::PieceType> selectedPocket_;`, plus:
```cpp
    void selectPocket(chess::PieceType type);
    std::optional<chess::PieceType> pocketAt(sf::Vector2f local) const;
    void drawPockets(sf::RenderWindow& window);
```
`selectPocket` fills `hl_.legalMoveTargets` from `generateLegalMoves(hud_.navigator().board())` filtered to `isDrop() && promotion == type`, clears `hl_.selectedSquare`, sets `selectedPocket_`.

- [ ] **Step 2: Wire input and commit**

- `handleEvent` left press (inside the existing spectator/gameOver/help gates, before the board press): `if (auto type = pocketAt(pos)) { selectedPocket_ == type ? deselect() : selectPocket(type); return; }`, but only when `myTurn_` and not spectator; otherwise set status `"Pockets wait for your turn"` (no pocket premoves — add a `shortcut:` comment).
- `trySendMove(file, rank)`: if `selectedPocket_`, look for the drop in the current legal list and `commitMove(*found)` (else status `"Illegal drop"`), then `return` before the piece-selection path.
- `commitMove` is unchanged (it derives SAN from `hud_.navigator().finalBoard()`).

- [ ] **Step 3: Wire drawing and clears**

- `draw()` after the board: `drawPockets(window)` — own color on `panelLayout_.localCard`, opponent on `panelLayout_.opponentCard`; sprite from `app_.pieceTexture(color, type)` scaled to the slot, count as a tiny `sf::Text` when > 1, selected slot tinted with `ui::pal::selectionBlue`.
- Clear `selectedPocket_` in `deselect()`, `clearBoardInput()`, `applyResume`, `applyTakeback`, and the `GameOverMsg` handler (alongside the premove/promotion clears already there).

- [ ] **Step 4: Build and run the suite**

Run: `cmake --build build && ctest --test-dir build`
Expected: build clean (no warnings), all tests pass.

- [ ] **Step 5: Commit**

```bash
git add client/src/screens/game_screen.h client/src/screens/game_screen.cpp
git commit -m "client: Crazyhouse pocket strip with click-to-drop"
```

---

### Task 7: Variant preset + release bookkeeping

**Files:**
- Modify: `client/src/screens/connect_screen.h` (`VariantCount` 5 → 6), `client/src/screens/connect_screen.cpp` (`variants_` gains `"crazyhouse"`, comment drops "Crazyhouse waits for ship B")
- Modify: `client/src/version.h` (`kAppVersion = "2.3.1"`)
- Modify: `TODO.md` (20.3 checked; version row `Crazyhouse (20.3)` → `v2.3.1`)
- Modify: `AGENTS.md` (append a Crazyhouse bullet under the variants bullet: pockets on `State`, `Drop` flag with `from == SquareNone`, capture-to-pocket in `makeMove`, pawn drops barred ranks 1/8, drops pass the shared self-check filter, pockets absent from FEN/repetition, unrated + engine-blind, click-to-drop only)

- [ ] **Step 1: Add the preset**

`ConnectScreen::variants_` (in the ctor) appends `std::string(chess::variantTag(chess::Variant::Crazyhouse))` as the sixth entry; bump `VariantCount` to 6. The label already renders via `variantDisplayName(variantFromTag(...))`.

- [ ] **Step 2: Verify the server path needs nothing**

Read `server/src/server.cpp` bot-spawn guard (~line 2241) and confirm Crazyhouse does not spawn a bot, and that `variantIsRated` keeps it unrated. No code change expected; if the guard tests `== "chess960"` explicitly, leave it.

- [ ] **Step 3: Bookkeeping + full suite**

Run: `cmake --build build && ctest --test-dir build`
Expected: all tests pass, zero warnings.

- [ ] **Step 4: Commit**

```bash
git add client/src/screens/connect_screen.h client/src/screens/connect_screen.cpp client/src/version.h TODO.md AGENTS.md
git commit -m "release: ship Crazyhouse v2.3.1"
```
