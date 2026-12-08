#include <chess/board.h>
#include <chess/fen.h>
#include <chess/move.h>
#include <chess/movegen.h>
#include <chess/san.h>

#include <gtest/gtest.h>

namespace chess {
namespace {

TEST(SAN, SimplePawnPush)
{
    auto board = Board::fromStartPos();
    Move m = doublePushMove(squareOf(File::E, Rank::R2), squareOf(File::E, Rank::R4));
    EXPECT_EQ(san::toSan(board, m), "e4");
}

TEST(SAN, SinglePawnPush)
{
    auto board = Board::fromStartPos();
    Move m = move(squareOf(File::D, Rank::R2), squareOf(File::D, Rank::R3));
    EXPECT_EQ(san::toSan(board, m), "d3");
}

TEST(SAN, PawnCapture)
{
    auto board = *Board::fromFen("rnbqkbnr/ppp1pppp/8/3p4/4P3/8/PPPP1PPP/RNBQKBNR w KQkq - 0 2");
    Move m = captureMove(squareOf(File::E, Rank::R4), squareOf(File::D, Rank::R5));
    EXPECT_EQ(san::toSan(board, m), "exd5");
}

TEST(SAN, KnightMove)
{
    auto board = Board::fromStartPos();
    Move m = move(squareOf(File::G, Rank::R1), squareOf(File::F, Rank::R3));
    EXPECT_EQ(san::toSan(board, m), "Nf3");
}

TEST(SAN, KnightCapture)
{
    auto board = *Board::fromFen("rnbqkbnr/pppp1ppp/8/4p3/4N3/8/PPPPPPPP/RNBQKB1R w KQkq - 0 2");
    Move m = captureMove(squareOf(File::E, Rank::R4), squareOf(File::D, Rank::R6));
    EXPECT_EQ(san::toSan(board, m), "Nxd6+");
}

TEST(SAN, DisambiguationByFile)
{
    auto board = *Board::fromFen("rnbqkbnr/pppppppp/8/8/8/2N1N3/PPPPPPPP/R1BQKB1R w KQkq - 0 1");
    Move m = move(squareOf(File::C, Rank::R3), squareOf(File::D, Rank::R5));
    EXPECT_EQ(san::toSan(board, m), "Ncd5");
}

TEST(SAN, DisambiguationByRank)
{
    auto board = *Board::fromFen("4k3/8/8/R7/8/8/8/R3K3 w - - 0 1");
    Move m = move(squareOf(File::A, Rank::R1), squareOf(File::A, Rank::R3));
    EXPECT_EQ(san::toSan(board, m), "R1a3");
}

TEST(SAN, CastlingKingSide)
{
    auto board = *Board::fromFen("r3k2r/pppppppp/8/8/8/8/PPPPPPPP/R3K2R w KQkq - 0 1");
    Move m = castleMove(squareOf(File::E, Rank::R1), squareOf(File::G, Rank::R1));
    EXPECT_EQ(san::toSan(board, m), "O-O");
}

TEST(SAN, CastlingQueenSide)
{
    auto board = *Board::fromFen("r3k2r/pppppppp/8/8/8/8/PPPPPPPP/R3K2R w KQkq - 0 1");
    Move m = castleMove(squareOf(File::E, Rank::R1), squareOf(File::C, Rank::R1));
    EXPECT_EQ(san::toSan(board, m), "O-O-O");
}

TEST(SAN, Promotion)
{
    auto board = *Board::fromFen("8/4P3/8/8/8/8/8/4K2k w - - 0 1");
    Move m = promotionMove(squareOf(File::E, Rank::R7), squareOf(File::E, Rank::R8), PieceType::Queen);
    EXPECT_EQ(san::toSan(board, m), "e8=Q");
}

TEST(SAN, PromotionCapture)
{
    auto board = *Board::fromFen("3r3k/4P3/8/8/8/8/8/4K3 w - - 0 1");
    Move m{squareOf(File::E, Rank::R7), squareOf(File::D, Rank::R8), Promotion | Capture};
    m.promotion = PieceType::Knight;
    EXPECT_EQ(san::toSan(board, m), "exd8=N");
}

TEST(SAN, Check)
{
    // White bishop on c4, black king on f8. Bc4 attacks f7 — move Bf7+ is check
    auto board = *Board::fromFen("rnbqk2r/pppp1ppp/5n2/4p3/2B1P3/5N2/PPPP1PPP/RNBQK2R w KQkq - 0 4");
    Move m = captureMove(squareOf(File::C, Rank::R4), squareOf(File::F, Rank::R7));
    EXPECT_EQ(san::toSan(board, m), "Bxf7+");
}

TEST(SAN, Checkmate)
{
    // Ra8# — back-rank mate
    auto board = *Board::fromFen("6k1/5ppp/8/8/8/8/8/R3K2R w KQ - 0 1");
    Move m = move(squareOf(File::A, Rank::R1), squareOf(File::A, Rank::R8));
    EXPECT_EQ(san::toSan(board, m), "Ra8#");
}

// --- fromSan tests ---

TEST(SAN, FromSanPawnPush)
{
    auto board = Board::fromStartPos();
    auto m = san::fromSan(board, "e4");
    ASSERT_TRUE(m.has_value());
    EXPECT_EQ(*m, doublePushMove(squareOf(File::E, Rank::R2), squareOf(File::E, Rank::R4)));
}

TEST(SAN, FromSanPawnShortPush)
{
    auto board = Board::fromStartPos();
    auto m = san::fromSan(board, "d3");
    ASSERT_TRUE(m.has_value());
    EXPECT_EQ(*m, move(squareOf(File::D, Rank::R2), squareOf(File::D, Rank::R3)));
}

TEST(SAN, FromSanPawnCapture)
{
    auto board = *Board::fromFen("rnbqkbnr/ppp1pppp/8/3p4/4P3/8/PPPP1PPP/RNBQKBNR w KQkq - 0 2");
    auto m = san::fromSan(board, "exd5");
    ASSERT_TRUE(m.has_value());
    EXPECT_EQ(*m, captureMove(squareOf(File::E, Rank::R4), squareOf(File::D, Rank::R5)));
}

TEST(SAN, FromSanKnightMove)
{
    auto board = Board::fromStartPos();
    auto m = san::fromSan(board, "Nf3");
    ASSERT_TRUE(m.has_value());
    EXPECT_EQ(*m, move(squareOf(File::G, Rank::R1), squareOf(File::F, Rank::R3)));
}

TEST(SAN, FromSanDisambiguationByFile)
{
    auto board = *Board::fromFen("rnbqkbnr/pppppppp/8/8/8/2N1N3/PPPPPPPP/R1BQKB1R w KQkq - 0 1");
    auto m = san::fromSan(board, "Ncd5");
    ASSERT_TRUE(m.has_value());
    EXPECT_EQ(*m, move(squareOf(File::C, Rank::R3), squareOf(File::D, Rank::R5)));
}

TEST(SAN, FromSanDisambiguationByRank)
{
    auto board = *Board::fromFen("4k3/8/8/R7/8/8/8/R3K3 w - - 0 1");
    auto m = san::fromSan(board, "R1a3");
    ASSERT_TRUE(m.has_value());
    EXPECT_EQ(*m, move(squareOf(File::A, Rank::R1), squareOf(File::A, Rank::R3)));
}

TEST(SAN, FromSanCastlingKingSide)
{
    auto board = *Board::fromFen("r3k2r/pppppppp/8/8/8/8/PPPPPPPP/R3K2R w KQkq - 0 1");
    auto m = san::fromSan(board, "O-O");
    ASSERT_TRUE(m.has_value());
    EXPECT_EQ(*m, castleMove(squareOf(File::E, Rank::R1), squareOf(File::G, Rank::R1)));
}

TEST(SAN, FromSanCastlingQueenSide)
{
    auto board = *Board::fromFen("r3k2r/pppppppp/8/8/8/8/PPPPPPPP/R3K2R w KQkq - 0 1");
    auto m = san::fromSan(board, "O-O-O");
    ASSERT_TRUE(m.has_value());
    EXPECT_EQ(*m, castleMove(squareOf(File::E, Rank::R1), squareOf(File::C, Rank::R1)));
}

TEST(SAN, FromSanPromotion)
{
    auto board = *Board::fromFen("8/4P3/8/8/8/8/8/4K2k w - - 0 1");
    auto m = san::fromSan(board, "e8=Q");
    ASSERT_TRUE(m.has_value());
    EXPECT_EQ(*m, promotionMove(squareOf(File::E, Rank::R7), squareOf(File::E, Rank::R8), PieceType::Queen));
}

TEST(SAN, FromSanPromotionCapture)
{
    auto board = *Board::fromFen("3r3k/4P3/8/8/8/8/8/4K3 w - - 0 1");
    auto m = san::fromSan(board, "exd8=N");
    ASSERT_TRUE(m.has_value());
    Move expected{squareOf(File::E, Rank::R7), squareOf(File::D, Rank::R8), Promotion | Capture};
    expected.promotion = PieceType::Knight;
    EXPECT_EQ(*m, expected);
}

TEST(SAN, FromSanCheckStripped)
{
    auto board = *Board::fromFen("rnbqk2r/pppp1ppp/5n2/4p3/2B1P3/5N2/PPPP1PPP/RNBQK2R w KQkq - 0 4");
    auto m = san::fromSan(board, "Bxf7+");
    ASSERT_TRUE(m.has_value());
    EXPECT_EQ(*m, captureMove(squareOf(File::C, Rank::R4), squareOf(File::F, Rank::R7)));
}

TEST(SAN, FromSanCheckmateStripped)
{
    auto board = *Board::fromFen("6k1/5ppp/8/8/8/8/8/R3K2R w KQ - 0 1");
    auto m = san::fromSan(board, "Ra8#");
    ASSERT_TRUE(m.has_value());
    EXPECT_EQ(*m, move(squareOf(File::A, Rank::R1), squareOf(File::A, Rank::R8)));
}

TEST(SAN, FromSanInvalidReturnsNullopt)
{
    auto board = Board::fromStartPos();
    EXPECT_FALSE(san::fromSan(board, "Z9").has_value());
    EXPECT_FALSE(san::fromSan(board, "").has_value());
    EXPECT_FALSE(san::fromSan(board, "e5").has_value());  // not a legal move from start
}

TEST(SAN, FromSanPieceCannotReach)
{
    // White queen on d1 cannot reach h5 (blocked by own pieces).
    auto board = *Board::fromFen("rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/R1BQKBNR w KQkq - 0 1");
    EXPECT_FALSE(san::fromSan(board, "Qh5").has_value());
}

// --- Round-trip tests ---

TEST(SAN, RoundTripStartPos)
{
    auto board = Board::fromStartPos();
    auto legal = generateLegalMoves(board);
    for (const auto& m : legal) {
        std::string s = san::toSan(board, m);
        auto parsed = san::fromSan(board, s);
        ASSERT_TRUE(parsed.has_value()) << "Failed round-trip for: " << s;
        EXPECT_EQ(*parsed, m) << "Round-trip mismatch for: " << s;
    }
}

TEST(SAN, RoundTripCastlingPosition)
{
    auto board = *Board::fromFen("r3k2r/pppppppp/8/8/8/8/PPPPPPPP/R3K2R w KQkq - 0 1");
    auto legal = generateLegalMoves(board);
    for (const auto& m : legal) {
        std::string s = san::toSan(board, m);
        auto parsed = san::fromSan(board, s);
        ASSERT_TRUE(parsed.has_value()) << "Failed round-trip for: " << s;
        EXPECT_EQ(*parsed, m) << "Round-trip mismatch for: " << s;
    }
}

// --- En passant SAN ---

TEST(SAN, ToSanEnPassant)
{
    auto board = *Board::fromFen("8/8/8/3pP3/8/8/8/8 w - d6 0 1");
    Move m = enPassantMove(squareOf(File::E, Rank::R5), squareOf(File::D, Rank::R6));
    EXPECT_EQ(san::toSan(board, m), "exd6");
}

TEST(SAN, FromSanEnPassant)
{
    auto board = *Board::fromFen("8/8/8/3pP3/8/8/8/8 w - d6 0 1");
    auto m = san::fromSan(board, "exd6");
    ASSERT_TRUE(m.has_value());
    EXPECT_EQ(*m, enPassantMove(squareOf(File::E, Rank::R5), squareOf(File::D, Rank::R6)));
}

// --- Disambiguation by both file and rank ---

TEST(SAN, ToSanDisambiguationByBoth)
{
    // Queens a1, a5, c1 all reach a3 (c1 diagonally via b2). For a1->a3
    // the file is ambiguous (a5) AND the rank is ambiguous (c1): standard
    // SAN needs both. Rooks can never produce this shape on a corner
    // square (a rank-clash rook would have to sit on the mover's own
    // file), which is why the old rook fixture pinned the over-emitted
    // "Ra1a3" for what is really a rank-unique case ("R1a3").
    auto board = *Board::fromFen("4k3/8/8/Q7/8/8/8/Q1Q1K3 w - - 0 1");
    Move m = move(squareOf(File::A, Rank::R1), squareOf(File::A, Rank::R3));
    EXPECT_EQ(san::toSan(board, m), "Qa1a3");
}

// --- Audit 5.5: standard minimal disambiguation ---

TEST(SAN, ToSanRankUniquePrefersRankOnly)
{
    // Knights b1, b5, a2 all reach c3. For b1->c3 the FILE is ambiguous
    // (b5 shares file b) but the RANK is unique (others on ranks 5 and 2):
    // standard SAN is "N1c3" — the old rule also appended the file and
    // emitted "Nb1c3".
    auto board = *Board::fromFen("4k3/8/8/1N6/8/8/N7/1N2K3 w - - 0 1");
    Move m = move(squareOf(File::B, Rank::R1), squareOf(File::C, Rank::R3));
    EXPECT_EQ(san::toSan(board, m), "N1c3");
}

TEST(SAN, ToSanRankUniqueSiblingsAlsoMinimal)
{
    // Same position: b5->c3 shares its FILE with b1 -> rank-only; a2->c3
    // shares NO file with the others (b, b vs a) -> file-only.
    auto board = *Board::fromFen("4k3/8/8/1N6/8/8/N7/1N2K3 w - - 0 1");
    EXPECT_EQ(san::toSan(board, move(squareOf(File::B, Rank::R5),
                                     squareOf(File::C, Rank::R3))),
              "N5c3");
    EXPECT_EQ(san::toSan(board, move(squareOf(File::A, Rank::R2),
                                     squareOf(File::C, Rank::R3))),
              "Nac3");
}

TEST(SAN, FromSanAcceptsMinimalRankOnly)
{
    auto board = *Board::fromFen("4k3/8/8/1N6/8/8/N7/1N2K3 w - - 0 1");
    auto m = san::fromSan(board, "N1c3");
    ASSERT_TRUE(m.has_value());
    EXPECT_EQ(*m, move(squareOf(File::B, Rank::R1), squareOf(File::C, Rank::R3)));
}

TEST(SAN, FromSanStillAcceptsOverDisambiguated)
{
    // Legacy archives may hold the old "Nb1c3" form; fromSan keeps
    // parsing it (file + rank is a valid, if non-minimal, qualifier).
    auto board = *Board::fromFen("4k3/8/8/1N6/8/8/N7/1N2K3 w - - 0 1");
    auto m = san::fromSan(board, "Nb1c3");
    ASSERT_TRUE(m.has_value());
    EXPECT_EQ(*m, move(squareOf(File::B, Rank::R1), squareOf(File::C, Rank::R3)));
}

TEST(SAN, RoundTripThreeKnightDisambiguation)
{
    // Every legal move in the 3-knight position round-trips through the
    // now-minimal toSan output.
    auto board = *Board::fromFen("4k3/8/8/1N6/8/8/N7/1N2K3 w - - 0 1");
    auto legal = generateLegalMoves(board);
    for (const auto& m : legal) {
        std::string s = san::toSan(board, m);
        auto parsed = san::fromSan(board, s);
        ASSERT_TRUE(parsed.has_value()) << "Failed round-trip for: " << s;
        EXPECT_EQ(*parsed, m) << "Round-trip mismatch for: " << s;
    }
}

// --- Black-side SAN ---

TEST(SAN, ToSanBlackPawnPush)
{
    auto board = *Board::fromFen("rnbqkbnr/pppppppp/8/8/4P3/8/PPPP1PPP/RNBQKBNR b KQkq - 0 1");
    Move m = doublePushMove(squareOf(File::D, Rank::R7), squareOf(File::D, Rank::R5));
    EXPECT_EQ(san::toSan(board, m), "d5");
}

TEST(SAN, ToSanBlackCastling)
{
    auto board = *Board::fromFen("r3k2r/pppppppp/8/8/8/8/PPPPPPPP/R3K2R b KQkq - 0 1");
    Move m = castleMove(squareOf(File::E, Rank::R8), squareOf(File::G, Rank::R8));
    EXPECT_EQ(san::toSan(board, m), "O-O");
}

TEST(SAN, FromSanBlackMove)
{
    auto board = *Board::fromFen("rnbqkbnr/pppppppp/8/8/4P3/8/PPPP1PPP/RNBQKBNR b KQkq - 0 1");
    auto m = san::fromSan(board, "d5");
    ASSERT_TRUE(m.has_value());
    EXPECT_EQ(*m, doublePushMove(squareOf(File::D, Rank::R7), squareOf(File::D, Rank::R5)));
}

// --- Promotion+check ---

TEST(SAN, ToSanPromotionCheck)
{
    // White pawn e7, black king f8. e8=Q+ (queen checks along 8th rank)
    auto board = *Board::fromFen("5k2/4P3/8/8/8/8/8/4K3 w - - 0 1");
    Move m = promotionMove(squareOf(File::E, Rank::R7), squareOf(File::E, Rank::R8), PieceType::Queen);
    EXPECT_EQ(san::toSan(board, m), "e8=Q+");
}

// --- fromSan castling legality ---

TEST(SAN, FromSanCastlingIllegalReturnsNullopt)
{
    // Black to move but no castling rights → O-O should fail.
    auto board = *Board::fromFen("4k3/pppppppp/8/8/8/8/PPPPPPPP/R3K2R b - - 0 1");
    auto m = san::fromSan(board, "O-O");
    EXPECT_FALSE(m.has_value());
}

// --- Round-trip with EP, promotion, disambiguation ---

TEST(SAN, RoundTripEnPassantPosition)
{
    // Position with en passant available
    auto board = *Board::fromFen("rnbqkbnr/ppp1p1pp/8/3pPp2/8/8/PPPP1PPP/RNBQKBNR w KQkq f6 0 3");
    auto legal = generateLegalMoves(board);
    for (const auto& m : legal) {
        std::string s = san::toSan(board, m);
        auto parsed = san::fromSan(board, s);
        ASSERT_TRUE(parsed.has_value()) << "Failed round-trip for: " << s;
        EXPECT_EQ(*parsed, m) << "Round-trip mismatch for: " << s;
    }
}

TEST(SAN, RoundTripPromotionPosition)
{
    auto board = *Board::fromFen("r1bqkb1r/ppppP2p/2n2n2/4p3/2B1P3/8/PPPP1PPP/RNBQK1NR w KQkq - 0 5");
    auto legal = generateLegalMoves(board);
    for (const auto& m : legal) {
        std::string s = san::toSan(board, m);
        auto parsed = san::fromSan(board, s);
        ASSERT_TRUE(parsed.has_value()) << "Failed round-trip for: " << s;
        EXPECT_EQ(*parsed, m) << "Round-trip mismatch for: " << s;
    }
}

// --- Game playthrough round-trip ---

TEST(SAN, GamePlaythroughRoundTrip)
{
    // Italian Game: 10 full moves covering pawn pushes, captures, knights,
    // bishops, disambiguation, check, and castling.
    const char* moves[] = {
        "e4", "e5", "Nf3", "Nc6", "Bc4", "Bc5",
        "c3", "Nf6", "d4", "exd4", "cxd4", "Bb4+",
        "Bd2", "Bxd2+", "Nbxd2", "d5", "exd5", "Nxd5",
        "O-O", "O-O",
    };

    auto board = Board::fromStartPos();
    for (const char* san : moves) {
        // Verify fromSan resolves
        auto m = san::fromSan(board, san);
        ASSERT_TRUE(m.has_value()) << "fromSan failed for: " << san
                                   << " at FEN: " << board.toFen();

        // Verify toSan round-trips
        std::string formatted = san::toSan(board, *m);
        auto reparsed = san::fromSan(board, formatted);
        ASSERT_TRUE(reparsed.has_value()) << "Round-trip reparse failed for: " << formatted;
        EXPECT_EQ(*reparsed, *m) << "Round-trip mismatch for: " << formatted;

        board.makeMove(*m);
    }
}

// --- fromSan disambiguation by both file and rank ---

TEST(SAN, FromSanDisambiguationByBoth)
{
    // Queens a1, a5, c1 can all reach a3. "Qa1a3" specifies both file and
    // rank (see ToSanDisambiguationByBoth for why rooks cannot).
    auto board = *Board::fromFen("4k3/8/8/Q7/8/8/8/Q1Q1K3 w - - 0 1");
    auto m = san::fromSan(board, "Qa1a3");
    ASSERT_TRUE(m.has_value());
    EXPECT_EQ(*m, move(squareOf(File::A, Rank::R1), squareOf(File::A, Rank::R3)));
}

// --- Ambiguous SAN returns nullopt ---

TEST(SAN, FromSanAmbiguousReturnsNullopt)
{
    // Two white knights (c3 and e3) can both reach d5. Plain "Nd5" is ambiguous.
    auto board = *Board::fromFen("rnbqkbnr/pppppppp/8/8/8/2N1N3/PPPPPPPP/R1BQKB1R w KQkq - 0 1");
    auto m = san::fromSan(board, "Nd5");
    EXPECT_FALSE(m.has_value());
}

// --- fromSan promotion with check/checkmate suffix ---

TEST(SAN, FromSanPromotionCheck)
{
    auto board = *Board::fromFen("5k2/4P3/8/8/8/8/8/4K3 w - - 0 1");
    auto m = san::fromSan(board, "e8=Q+");
    ASSERT_TRUE(m.has_value());
    EXPECT_EQ(*m, promotionMove(squareOf(File::E, Rank::R7), squareOf(File::E, Rank::R8), PieceType::Queen));
}

TEST(SAN, FromSanPromotionCaptureCheckmateSuffix)
{
    // Verifies fromSan strips '#' from promotion+capture (e.g. "bxa1=N#")
    auto board = *Board::fromFen("4k2K/8/8/8/8/8/1p6/R7 b - - 0 1");
    auto m = san::fromSan(board, "bxa1=N#");
    ASSERT_TRUE(m.has_value());
    Move expected{squareOf(File::B, Rank::R2), squareOf(File::A, Rank::R1), Promotion | Capture};
    expected.promotion = PieceType::Knight;
    EXPECT_EQ(*m, expected);
}

// Audit 3.5: NAG-style annotation glyphs ("!", "?", "!?", "?!") must not
// reject an otherwise valid SAN — annotated PGN movetext (e.g. the puzzle
// asset family's sources) failed to import whole under the old strip.
TEST(SAN, FromSanStripsAnnotationGlyphs)
{
    auto board = Board::fromStartPos();
    for (const std::string& annotated : {"e4!", "e4?", "e4!?", "e4?!"}) {
        auto m = san::fromSan(board, annotated);
        ASSERT_TRUE(m.has_value()) << annotated;
        EXPECT_EQ(*m, *san::fromSan(board, "e4")) << annotated;
    }
    // Annotation glyphs ride a check suffix too.
    auto checkBoard = *Board::fromFen("6k1/8/8/8/8/4Q3/8/4K3 w - - 0 1");
    EXPECT_TRUE(san::fromSan(checkBoard, "Qe6+!").has_value());
    EXPECT_TRUE(san::fromSan(checkBoard, "Qe6!?").has_value());
}

} // namespace

// --- Crazyhouse drops (20.3) ---

TEST(San, DropRoundTrip)
{
    auto board = fromFen("4k3/8/8/8/8/8/8/4K3 w - - 0 1");
    ASSERT_TRUE(board.has_value());
    board->setVariant(Variant::Crazyhouse);
    board->setPocketCount(Color::White, PieceType::Knight, 1);
    board->setPocketCount(Color::White, PieceType::Pawn, 1);

    const Move knight = dropMove(squareOf(File::F, Rank::R3), PieceType::Knight);
    EXPECT_EQ(san::toSan(*board, knight), "N@f3");

    const Move pawn = dropMove(squareOf(File::E, Rank::R4), PieceType::Pawn);
    EXPECT_EQ(san::toSan(*board, pawn), "P@e4");

    auto parsed = san::fromSan(*board, "N@f3");
    ASSERT_TRUE(parsed.has_value());
    EXPECT_TRUE(parsed->isDrop());
    EXPECT_EQ(parsed->promotion, PieceType::Knight);
    EXPECT_EQ(parsed->to, squareOf(File::F, Rank::R3));
}

TEST(San, DropIntoCheckCarriesTheMarker)
{
    auto board = fromFen("4k3/8/8/8/8/8/8/4K3 w - - 0 1");
    ASSERT_TRUE(board.has_value());
    board->setVariant(Variant::Crazyhouse);
    board->setPocketCount(Color::White, PieceType::Queen, 1);

    const Move q = dropMove(squareOf(File::E, Rank::R7), PieceType::Queen);
    EXPECT_EQ(san::toSan(*board, q), "Q@e7+");
    auto parsed = san::fromSan(*board, "Q@e7+");
    ASSERT_TRUE(parsed.has_value());
    EXPECT_EQ(*parsed, q);
}

} // namespace chess
