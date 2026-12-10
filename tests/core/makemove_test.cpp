#include <chess/board.h>
#include <chess/fen.h>
#include <chess/move.h>
#include <chess/movegen.h>

#include <gtest/gtest.h>

namespace chess {

// --- Quiet moves ---

TEST(MakeMove, QuietKnight)
{
    auto board = Board::fromStartPos();
    Square b1 = squareOf(File::B, Rank::R1);
    Square c3 = squareOf(File::C, Rank::R3);
    board.makeMove(move(b1, c3));

    EXPECT_TRUE(board.isEmpty(b1));
    EXPECT_EQ(board.pieceAt(c3), Piece::of(Color::White, PieceType::Knight));
    EXPECT_EQ(board.sideToMove(), Color::Black);
}

TEST(MakeMove, QuietPawnPush)
{
    auto board = Board::fromStartPos();
    Square e2 = squareOf(File::E, Rank::R2);
    Square e3 = squareOf(File::E, Rank::R3);
    board.makeMove(move(e2, e3));

    EXPECT_TRUE(board.isEmpty(e2));
    EXPECT_EQ(board.pieceAt(e3), Piece::of(Color::White, PieceType::Pawn));
}

// --- Capture ---

TEST(MakeMove, Capture)
{
    auto board = *Board::fromFen("rnbqkbnr/pppppppp/8/8/4P3/8/PPPP1PPP/RNBQKBNR b KQkq - 0 1");
    Square d7 = squareOf(File::D, Rank::R7);
    Square e5 = squareOf(File::E, Rank::R5);
    board.makeMove(captureMove(d7, e5));

    EXPECT_TRUE(board.isEmpty(d7));
    EXPECT_EQ(board.pieceAt(e5), Piece::of(Color::Black, PieceType::Pawn));
    EXPECT_EQ(board.halfmoveClock(), 0);
}

// --- Double pawn push ---

TEST(MakeMove, DoublePushSetsEnPassant)
{
    auto board = Board::fromStartPos();
    Square e2 = squareOf(File::E, Rank::R2);
    Square e4 = squareOf(File::E, Rank::R4);
    board.makeMove(doublePushMove(e2, e4));

    EXPECT_TRUE(board.isEmpty(e2));
    EXPECT_EQ(board.pieceAt(e4), Piece::of(Color::White, PieceType::Pawn));
    EXPECT_EQ(board.enPassantSquare(), squareOf(File::E, Rank::R3));
}

TEST(MakeMove, BlackDoublePushSetsEnPassant)
{
    auto board = *Board::fromFen("rnbqkbnr/pppppppp/8/8/4P3/8/PPPP1PPP/RNBQKBNR b KQkq - 0 1");
    Square d7 = squareOf(File::D, Rank::R7);
    Square d5 = squareOf(File::D, Rank::R5);
    board.makeMove(doublePushMove(d7, d5));

    EXPECT_TRUE(board.isEmpty(d7));
    EXPECT_EQ(board.pieceAt(d5), Piece::of(Color::Black, PieceType::Pawn));
    EXPECT_EQ(board.enPassantSquare(), squareOf(File::D, Rank::R6));
}

TEST(MakeMove, EnPassantSquareClearedOnNonDoublePush)
{
    auto board = Board::fromStartPos();
    Square e2 = squareOf(File::E, Rank::R2);
    Square e4 = squareOf(File::E, Rank::R4);
    board.makeMove(doublePushMove(e2, e4));
    EXPECT_EQ(board.enPassantSquare(), squareOf(File::E, Rank::R3));

    // Black plays a non-double-push move
    Square a7 = squareOf(File::A, Rank::R7);
    Square a6 = squareOf(File::A, Rank::R6);
    board.makeMove(move(a7, a6));
    EXPECT_EQ(board.enPassantSquare(), SquareNone);
}

// --- En passant capture ---

TEST(MakeMove, EnPassantCapture)
{
    // Position after 1.e4 e5 2.e5 d5: white pawn e5, black pawn d5, EP target d6
    auto board = *Board::fromFen("rnbqkbnr/ppp1p1pp/8/3pP3/8/8/PPPP1PPP/RNBQKBNR w KQkq d6 0 3");
    Square e5 = squareOf(File::E, Rank::R5);
    Square d6 = squareOf(File::D, Rank::R6);
    Square d5 = squareOf(File::D, Rank::R5);
    board.makeMove(enPassantMove(e5, d6));

    EXPECT_TRUE(board.isEmpty(e5));    // white pawn moved away
    EXPECT_TRUE(board.isEmpty(d5));    // black pawn captured (en passant)
    EXPECT_EQ(board.pieceAt(d6), Piece::of(Color::White, PieceType::Pawn));  // white pawn on d6
}

TEST(MakeMove, BlackEnPassantCapture)
{
    // After 1.d4: black pawn on e4 can capture en passant on d3
    auto board = *Board::fromFen("rnbqkbnr/pppp1ppp/8/8/3Pp3/8/PPP1PPPP/RNBQKBNR b KQkq d3 0 1");
    Square e4 = squareOf(File::E, Rank::R4);
    Square d3 = squareOf(File::D, Rank::R3);
    Square d4 = squareOf(File::D, Rank::R4);
    board.makeMove(enPassantMove(e4, d3));

    EXPECT_TRUE(board.isEmpty(e4));    // black pawn moved away
    EXPECT_TRUE(board.isEmpty(d4));    // white pawn captured (en passant)
    EXPECT_EQ(board.pieceAt(d3), Piece::of(Color::Black, PieceType::Pawn));
}

TEST(MakeMove, EnPassantResetsHalfmoveClock)
{
    auto board = *Board::fromFen("rnbqkbnr/ppp1p1pp/8/3pP3/8/8/PPPP1PPP/RNBQKBNR w KQkq d6 0 3");
    board.setHalfmoveClock(15);

    Square e5 = squareOf(File::E, Rank::R5);
    Square d6 = squareOf(File::D, Rank::R6);
    board.makeMove(enPassantMove(e5, d6));

    EXPECT_EQ(board.halfmoveClock(), 0);
}

// --- Promotion ---

TEST(MakeMove, QuietPromotion)
{
    auto board = *Board::fromFen("8/4P3/8/8/8/8/8/4K2k w - - 0 1");
    Square e7 = squareOf(File::E, Rank::R7);
    Square e8 = squareOf(File::E, Rank::R8);
    board.makeMove(promotionMove(e7, e8, PieceType::Queen));

    EXPECT_TRUE(board.isEmpty(e7));
    EXPECT_EQ(board.pieceAt(e8), Piece::of(Color::White, PieceType::Queen));
}

TEST(MakeMove, CapturePromotion)
{
    auto board = *Board::fromFen("3r3k/4P3/8/8/8/8/8/4K3 w - - 0 1");
    Square e7 = squareOf(File::E, Rank::R7);
    Square d8 = squareOf(File::D, Rank::R8);
    board.makeMove(promotionMove(e7, d8, PieceType::Rook));

    EXPECT_TRUE(board.isEmpty(e7));
    EXPECT_EQ(board.pieceAt(d8), Piece::of(Color::White, PieceType::Rook));
}

TEST(MakeMove, QuietPromotionKnight)
{
    auto board = *Board::fromFen("8/4P3/8/8/8/8/8/4K2k w - - 0 1");
    Square e7 = squareOf(File::E, Rank::R7);
    Square e8 = squareOf(File::E, Rank::R8);
    board.makeMove(promotionMove(e7, e8, PieceType::Knight));

    EXPECT_TRUE(board.isEmpty(e7));
    EXPECT_EQ(board.pieceAt(e8), Piece::of(Color::White, PieceType::Knight));
}

TEST(MakeMove, QuietPromotionBishop)
{
    auto board = *Board::fromFen("8/4P3/8/8/8/8/8/4K2k w - - 0 1");
    Square e7 = squareOf(File::E, Rank::R7);
    Square e8 = squareOf(File::E, Rank::R8);
    board.makeMove(promotionMove(e7, e8, PieceType::Bishop));

    EXPECT_TRUE(board.isEmpty(e7));
    EXPECT_EQ(board.pieceAt(e8), Piece::of(Color::White, PieceType::Bishop));
}

TEST(MakeMove, QuietPromotionRook)
{
    auto board = *Board::fromFen("8/4P3/8/8/8/8/8/4K2k w - - 0 1");
    Square e7 = squareOf(File::E, Rank::R7);
    Square e8 = squareOf(File::E, Rank::R8);
    board.makeMove(promotionMove(e7, e8, PieceType::Rook));

    EXPECT_TRUE(board.isEmpty(e7));
    EXPECT_EQ(board.pieceAt(e8), Piece::of(Color::White, PieceType::Rook));
}

TEST(MakeMove, BlackQuietPromotion)
{
    auto board = *Board::fromFen("4k2K/8/8/8/8/8/4p3/8 b - - 0 1");
    Square e2 = squareOf(File::E, Rank::R2);
    Square e1 = squareOf(File::E, Rank::R1);
    board.makeMove(promotionMove(e2, e1, PieceType::Queen));

    EXPECT_TRUE(board.isEmpty(e2));
    EXPECT_EQ(board.pieceAt(e1), Piece::of(Color::Black, PieceType::Queen));
}

TEST(MakeMove, BlackCapturePromotion)
{
    auto board = *Board::fromFen("4k2K/8/8/8/8/8/1p6/R7 b - - 0 1");
    Square b2 = squareOf(File::B, Rank::R2);
    Square a1 = squareOf(File::A, Rank::R1);
    board.makeMove(promotionMove(b2, a1, PieceType::Knight));

    EXPECT_TRUE(board.isEmpty(b2));
    EXPECT_EQ(board.pieceAt(a1), Piece::of(Color::Black, PieceType::Knight));
}

// --- Castling ---

TEST(MakeMove, WhiteKingSideCastling)
{
    auto board = *Board::fromFen("r3k2r/pppppppp/8/8/8/8/PPPPPPPP/R3K2R w KQkq - 0 1");
    Square e1 = squareOf(File::E, Rank::R1);
    Square g1 = squareOf(File::G, Rank::R1);
    board.makeMove(castleMove(e1, g1));

    EXPECT_TRUE(board.isEmpty(e1));
    EXPECT_EQ(board.pieceAt(g1), Piece::of(Color::White, PieceType::King));
    // Rook: h1 → f1
    EXPECT_TRUE(board.isEmpty(squareOf(File::H, Rank::R1)));
    EXPECT_EQ(board.pieceAt(squareOf(File::F, Rank::R1)), Piece::of(Color::White, PieceType::Rook));
}

TEST(MakeMove, WhiteQueenSideCastling)
{
    auto board = *Board::fromFen("r3k2r/pppppppp/8/8/8/8/PPPPPPPP/R3K2R w KQkq - 0 1");
    Square e1 = squareOf(File::E, Rank::R1);
    Square c1 = squareOf(File::C, Rank::R1);
    board.makeMove(castleMove(e1, c1));

    EXPECT_TRUE(board.isEmpty(e1));
    EXPECT_EQ(board.pieceAt(c1), Piece::of(Color::White, PieceType::King));
    // Rook: a1 → d1
    EXPECT_TRUE(board.isEmpty(squareOf(File::A, Rank::R1)));
    EXPECT_EQ(board.pieceAt(squareOf(File::D, Rank::R1)), Piece::of(Color::White, PieceType::Rook));
}

TEST(MakeMove, BlackKingSideCastling)
{
    auto board = *Board::fromFen("r3k2r/pppppppp/8/8/8/8/PPPPPPPP/R3K2R b KQkq - 0 1");
    Square e8 = squareOf(File::E, Rank::R8);
    Square g8 = squareOf(File::G, Rank::R8);
    board.makeMove(castleMove(e8, g8));

    EXPECT_TRUE(board.isEmpty(e8));
    EXPECT_EQ(board.pieceAt(g8), Piece::of(Color::Black, PieceType::King));
    EXPECT_TRUE(board.isEmpty(squareOf(File::H, Rank::R8)));
    EXPECT_EQ(board.pieceAt(squareOf(File::F, Rank::R8)), Piece::of(Color::Black, PieceType::Rook));
}

TEST(MakeMove, BlackQueenSideCastling)
{
    auto board = *Board::fromFen("r3k2r/pppppppp/8/8/8/8/PPPPPPPP/R3K2R b KQkq - 0 1");
    Square e8 = squareOf(File::E, Rank::R8);
    Square c8 = squareOf(File::C, Rank::R8);
    board.makeMove(castleMove(e8, c8));

    EXPECT_TRUE(board.isEmpty(e8));
    EXPECT_EQ(board.pieceAt(c8), Piece::of(Color::Black, PieceType::King));
    EXPECT_TRUE(board.isEmpty(squareOf(File::A, Rank::R8)));
    EXPECT_EQ(board.pieceAt(squareOf(File::D, Rank::R8)), Piece::of(Color::Black, PieceType::Rook));
}

// --- Castling rights ---

TEST(MakeMove, KingMoveRevokesCastlingRights)
{
    auto board = *Board::fromFen("r3k2r/pppppppp/8/8/8/8/PPPPPPPP/R3K2R w KQkq - 0 1");
    Square e1 = squareOf(File::E, Rank::R1);
    Square f1 = squareOf(File::F, Rank::R1);
    board.makeMove(move(e1, f1));

    EXPECT_EQ(board.castlingRights() & (WhiteKingSide | WhiteQueenSide), 0);
    EXPECT_TRUE(canCastle(board.castlingRights(), BlackKingSide));
    EXPECT_TRUE(canCastle(board.castlingRights(), BlackQueenSide));
}

TEST(MakeMove, RookMoveRevokesOwnCastlingRight)
{
    auto board = *Board::fromFen("r3k2r/pppppppp/8/8/8/8/PPPPPPPP/R3K2R w KQkq - 0 1");
    Square h1 = squareOf(File::H, Rank::R1);
    Square h2 = squareOf(File::H, Rank::R2);
    board.makeMove(move(h1, h2));

    EXPECT_FALSE(canCastle(board.castlingRights(), WhiteKingSide));
    EXPECT_TRUE(canCastle(board.castlingRights(), WhiteQueenSide));
    EXPECT_TRUE(canCastle(board.castlingRights(), BlackKingSide));
    EXPECT_TRUE(canCastle(board.castlingRights(), BlackQueenSide));
}

TEST(MakeMove, CaptureOnRookHomeRevokesRights)
{
    auto board = *Board::fromFen("r3k2r/pppppppp/8/8/8/8/PPPPPPPP/R3K2R w KQkq - 0 1");
    // White captures on h8 (black rook home)
    Square g6 = squareOf(File::G, Rank::R6);
    Square h8 = squareOf(File::H, Rank::R8);
    // Set up a white queen at g6 to capture
    board.setPiece(g6, Piece::of(Color::White, PieceType::Queen));
    board.makeMove(captureMove(g6, h8));

    EXPECT_FALSE(canCastle(board.castlingRights(), BlackKingSide));
    EXPECT_TRUE(canCastle(board.castlingRights(), BlackQueenSide));
    EXPECT_TRUE(canCastle(board.castlingRights(), WhiteKingSide));
    EXPECT_TRUE(canCastle(board.castlingRights(), WhiteQueenSide));
}

TEST(MakeMove, QueenSideRookMoveRevokesOwnCastlingRight)
{
    auto board = *Board::fromFen("r3k2r/pppppppp/8/8/8/8/PPPPPPPP/R3K2R w KQkq - 0 1");
    Square a1 = squareOf(File::A, Rank::R1);
    Square a2 = squareOf(File::A, Rank::R2);
    board.makeMove(move(a1, a2));

    EXPECT_FALSE(canCastle(board.castlingRights(), WhiteQueenSide));
    EXPECT_TRUE(canCastle(board.castlingRights(), WhiteKingSide));
    EXPECT_TRUE(canCastle(board.castlingRights(), BlackKingSide));
    EXPECT_TRUE(canCastle(board.castlingRights(), BlackQueenSide));
}

TEST(MakeMove, CaptureOnA1RevokesWhiteQueenSide)
{
    auto board = *Board::fromFen("r3k2r/pppppppp/8/8/8/8/PPPPPPPP/R3K2R w KQkq - 0 1");
    Square b3 = squareOf(File::B, Rank::R3);
    Square a1 = squareOf(File::A, Rank::R1);
    board.setPiece(b3, Piece::of(Color::Black, PieceType::Knight));
    // Rights are attributed per mover color, so the fixture must treat the
    // knight capture as Black's move.
    board.setSideToMove(Color::Black);
    board.makeMove(captureMove(b3, a1));

    EXPECT_FALSE(canCastle(board.castlingRights(), WhiteQueenSide));
    EXPECT_TRUE(canCastle(board.castlingRights(), WhiteKingSide));
    EXPECT_TRUE(canCastle(board.castlingRights(), BlackKingSide));
    EXPECT_TRUE(canCastle(board.castlingRights(), BlackQueenSide));
}

TEST(MakeMove, CaptureOnA8RevokesBlackQueenSide)
{
    auto board = *Board::fromFen("r3k2r/pppppppp/8/8/8/8/PPPPPPPP/R3K2R w KQkq - 0 1");
    Square b6 = squareOf(File::B, Rank::R6);
    Square a8 = squareOf(File::A, Rank::R8);
    board.setPiece(b6, Piece::of(Color::White, PieceType::Knight));
    board.makeMove(captureMove(b6, a8));

    EXPECT_FALSE(canCastle(board.castlingRights(), BlackQueenSide));
    EXPECT_TRUE(canCastle(board.castlingRights(), BlackKingSide));
    EXPECT_TRUE(canCastle(board.castlingRights(), WhiteKingSide));
    EXPECT_TRUE(canCastle(board.castlingRights(), WhiteQueenSide));
}

TEST(MakeMove, CastlingRightsSurviveUnrelatedMove)
{
    auto board = *Board::fromFen("r3k2r/pppppppp/8/8/8/8/PPPPPPPP/R3K2R w KQkq - 0 1");
    int before = board.castlingRights();
    // White knight moves — no castling rights affected
    board.makeMove(move(squareOf(File::B, Rank::R1), squareOf(File::C, Rank::R3)));
    EXPECT_EQ(board.castlingRights(), before);
}

// --- Side to move ---

TEST(MakeMove, SideToMoveToggles)
{
    auto board = Board::fromStartPos();
    EXPECT_EQ(board.sideToMove(), Color::White);

    board.makeMove(move(squareOf(File::E, Rank::R2), squareOf(File::E, Rank::R3)));
    EXPECT_EQ(board.sideToMove(), Color::Black);

    board.makeMove(move(squareOf(File::E, Rank::R7), squareOf(File::E, Rank::R6)));
    EXPECT_EQ(board.sideToMove(), Color::White);
}

// --- Halfmove clock ---

TEST(MakeMove, HalfmoveClockResetsOnPawnMove)
{
    auto board = Board::fromStartPos();
    board.setHalfmoveClock(10);

    board.makeMove(move(squareOf(File::E, Rank::R2), squareOf(File::E, Rank::R3)));
    EXPECT_EQ(board.halfmoveClock(), 0);
}

TEST(MakeMove, HalfmoveClockResetsOnCapture)
{
    auto board = *Board::fromFen("rnbqkbnr/pppppppp/8/8/4P3/8/PPPP1PPP/RNBQKBNR b KQkq - 5 1");
    board.setHalfmoveClock(10);

    board.makeMove(captureMove(squareOf(File::D, Rank::R7), squareOf(File::E, Rank::R5)));
    EXPECT_EQ(board.halfmoveClock(), 0);
}

TEST(MakeMove, HalfmoveClockIncrementsOnNonPawnNonCapture)
{
    auto board = Board::fromStartPos();
    board.setHalfmoveClock(5);

    board.makeMove(move(squareOf(File::B, Rank::R1), squareOf(File::C, Rank::R3)));
    EXPECT_EQ(board.halfmoveClock(), 6);
}

// --- Fullmove number ---

TEST(MakeMove, FullmoveNumberIncrementsAfterBlack)
{
    auto board = Board::fromStartPos();
    EXPECT_EQ(board.fullmoveNumber(), 1);

    board.makeMove(move(squareOf(File::E, Rank::R2), squareOf(File::E, Rank::R3)));
    EXPECT_EQ(board.fullmoveNumber(), 1);  // still white's turn conceptually

    board.makeMove(move(squareOf(File::E, Rank::R7), squareOf(File::E, Rank::R6)));
    EXPECT_EQ(board.fullmoveNumber(), 2);
}

// --- Snapshot pushed for undo ---

TEST(MakeMove, PushesSnapshot)
{
    auto board = Board::fromStartPos();
    EXPECT_EQ(board.snapshotCount(), 0u);

    board.makeMove(move(squareOf(File::E, Rank::R2), squareOf(File::E, Rank::R3)));
    EXPECT_EQ(board.snapshotCount(), 1u);
}

// --- Restore via snapshot (smoke test for undo infrastructure) ---

TEST(MakeMove, SnapshotPreservesPreviousState)
{
    auto board = Board::fromStartPos();
    board.makeMove(move(squareOf(File::E, Rank::R2), squareOf(File::E, Rank::R3)));

    const Snapshot& snap = board.snapshotAt(0);
    EXPECT_EQ(snap.pieces[squareOf(File::E, Rank::R2)], Piece::of(Color::White, PieceType::Pawn));
    EXPECT_TRUE(snap.pieces[squareOf(File::E, Rank::R3)].isNone());
    EXPECT_EQ(snap.state.sideToMove, Color::White);
    EXPECT_EQ(snap.state.castlingRights, AllCastling);
}

// --- Round-trip: makeMove then popSnapshot restores original ---

TEST(MakeMove, RoundTripRestore)
{
    auto board = Board::fromStartPos();
    std::string originalFen = board.toFen();

    board.makeMove(move(squareOf(File::E, Rank::R2), squareOf(File::E, Rank::R3)));
    board.popSnapshot();

    EXPECT_EQ(board.toFen(), originalFen);
}

// --- Undo via undoMove ---

TEST(MakeMove, UndoQuietKnight)
{
    auto board = Board::fromStartPos();
    std::string originalFen = board.toFen();

    board.makeMove(move(squareOf(File::B, Rank::R1), squareOf(File::C, Rank::R3)));
    board.undoMove(move(squareOf(File::B, Rank::R1), squareOf(File::C, Rank::R3)));

    EXPECT_EQ(board.toFen(), originalFen);
}

TEST(MakeMove, UndoCapture)
{
    auto board = *Board::fromFen("rnbqkbnr/pppppppp/8/8/4P3/8/PPPP1PPP/RNBQKBNR b KQkq - 0 1");
    std::string originalFen = board.toFen();

    board.makeMove(captureMove(squareOf(File::D, Rank::R7), squareOf(File::E, Rank::R5)));
    board.undoMove(captureMove(squareOf(File::D, Rank::R7), squareOf(File::E, Rank::R5)));

    EXPECT_EQ(board.toFen(), originalFen);
}

TEST(MakeMove, UndoDoublePush)
{
    auto board = Board::fromStartPos();
    std::string originalFen = board.toFen();

    board.makeMove(doublePushMove(squareOf(File::E, Rank::R2), squareOf(File::E, Rank::R4)));
    board.undoMove(doublePushMove(squareOf(File::E, Rank::R2), squareOf(File::E, Rank::R4)));

    EXPECT_EQ(board.toFen(), originalFen);
}

TEST(MakeMove, UndoEnPassant)
{
    // Position after 1.e4 e5 2.e5 d5: EP target d6
    auto board = *Board::fromFen("rnbqkbnr/ppp1p1pp/8/3pP3/8/8/PPPP1PPP/RNBQKBNR w KQkq d6 0 3");
    std::string beforeEpFen = board.toFen();

    Square e5 = squareOf(File::E, Rank::R5);
    Square d6 = squareOf(File::D, Rank::R6);
    board.makeMove(enPassantMove(e5, d6));
    board.undoMove(enPassantMove(e5, d6));

    EXPECT_EQ(board.toFen(), beforeEpFen);
}

TEST(MakeMove, UndoPromotion)
{
    auto board = *Board::fromFen("8/4P3/8/8/8/8/8/4K2k w - - 0 1");
    std::string originalFen = board.toFen();

    board.makeMove(promotionMove(squareOf(File::E, Rank::R7), squareOf(File::E, Rank::R8), PieceType::Queen));
    board.undoMove(promotionMove(squareOf(File::E, Rank::R7), squareOf(File::E, Rank::R8), PieceType::Queen));

    EXPECT_EQ(board.toFen(), originalFen);
}

TEST(MakeMove, UndoCapturePromotion)
{
    auto board = *Board::fromFen("3r3k/4P3/8/8/8/8/8/4K3 w - - 0 1");
    std::string originalFen = board.toFen();

    board.makeMove(promotionMove(squareOf(File::E, Rank::R7), squareOf(File::D, Rank::R8), PieceType::Rook));
    board.undoMove(promotionMove(squareOf(File::E, Rank::R7), squareOf(File::D, Rank::R8), PieceType::Rook));

    EXPECT_EQ(board.toFen(), originalFen);
}

TEST(MakeMove, UndoKingSideCastle)
{
    auto board = *Board::fromFen("r3k2r/pppppppp/8/8/8/8/PPPPPPPP/R3K2R w KQkq - 0 1");
    std::string originalFen = board.toFen();

    board.makeMove(castleMove(squareOf(File::E, Rank::R1), squareOf(File::G, Rank::R1)));
    board.undoMove(castleMove(squareOf(File::E, Rank::R1), squareOf(File::G, Rank::R1)));

    EXPECT_EQ(board.toFen(), originalFen);
}

TEST(MakeMove, UndoQueenSideCastle)
{
    auto board = *Board::fromFen("r3k2r/pppppppp/8/8/8/8/PPPPPPPP/R3K2R w KQkq - 0 1");
    std::string originalFen = board.toFen();

    board.makeMove(castleMove(squareOf(File::E, Rank::R1), squareOf(File::C, Rank::R1)));
    board.undoMove(castleMove(squareOf(File::E, Rank::R1), squareOf(File::C, Rank::R1)));

    EXPECT_EQ(board.toFen(), originalFen);
}

// --- Round-trip all generated moves from start position ---

TEST(MakeMove, UndoAllMovesFromStart)
{
    auto board = Board::fromStartPos();
    auto moves = generateMoves(board);
    std::string originalFen = board.toFen();

    for (const auto& m : moves) {
        board.makeMove(m);
        board.undoMove(m);
        EXPECT_EQ(board.toFen(), originalFen) << "Failed to restore after move " << m;
    }
}

// --- Round-trip all generated moves from a complex position ---

TEST(MakeMove, UndoAllMovesFromComplexPosition)
{
    auto board = *Board::fromFen("r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1");
    auto moves = generateMoves(board);
    std::string originalFen = board.toFen();

    for (const auto& m : moves) {
        board.makeMove(m);
        board.undoMove(m);
        EXPECT_EQ(board.toFen(), originalFen) << "Failed to restore after move " << m;
    }
}

// --- Undo restores castling rights ---

TEST(MakeMove, UndoRestoresCastlingRights)
{
    auto board = *Board::fromFen("r3k2r/pppppppp/8/8/8/8/PPPPPPPP/R3K2R w KQkq - 0 1");
    int originalRights = board.castlingRights();

    board.makeMove(move(squareOf(File::E, Rank::R1), squareOf(File::F, Rank::R1)));
    board.undoMove(move(squareOf(File::E, Rank::R1), squareOf(File::F, Rank::R1)));

    EXPECT_EQ(board.castlingRights(), originalRights);
}

// --- Undo restores snapshot count ---

TEST(MakeMove, UndoRestoresSnapshotCount)
{
    auto board = Board::fromStartPos();
    board.makeMove(move(squareOf(File::E, Rank::R2), squareOf(File::E, Rank::R3)));
    EXPECT_EQ(board.snapshotCount(), 1u);

    board.undoMove(move(squareOf(File::E, Rank::R2), squareOf(File::E, Rank::R3)));
    EXPECT_EQ(board.snapshotCount(), 0u);
}

// --- Crazyhouse pockets (20.3) ---

TEST(MakeMove, PocketsTakeCapturedPieces)
{
    auto board = fromFen("4k3/8/8/8/8/8/3b4/4K3 w - - 0 1");
    ASSERT_TRUE(board.has_value());
    board->setVariant(Variant::Crazyhouse);
    // White king e1 takes the black bishop on d2.
    board->makeMove(captureMove(squareOf(File::E, Rank::R1),
                                squareOf(File::D, Rank::R2)));
    EXPECT_EQ(board->pocketCount(Color::White, PieceType::Bishop), 1);
    EXPECT_EQ(board->pocketCount(Color::Black, PieceType::Bishop), 0);
}

TEST(MakeMove, EnPassantCaptureFillsThePocket)
{
    auto board = fromFen("4k3/8/8/3pP3/8/8/8/4K3 w - d6 0 1");
    ASSERT_TRUE(board.has_value());
    board->setVariant(Variant::Crazyhouse);
    board->makeMove(enPassantMove(squareOf(File::E, Rank::R5),
                                  squareOf(File::D, Rank::R6)));
    EXPECT_EQ(board->pocketCount(Color::White, PieceType::Pawn), 1);
    EXPECT_TRUE(board->isEmpty(squareOf(File::D, Rank::R5)));
}

TEST(MakeMove, CapturedPromotedPieceRevertsToPawnInThePocket)
{
    // Crazyhouse: a promoted queen captured later goes back as a pawn.
    auto board = fromFen("k7/1P6/8/8/8/8/8/1r5K w - - 0 1");
    ASSERT_TRUE(board.has_value());
    board->setVariant(Variant::Crazyhouse);

    const Square b8 = squareOf(File::B, Rank::R8);
    board->makeMove(promotionMove(squareOf(File::B, Rank::R7), b8,
                                  PieceType::Queen));
    EXPECT_TRUE(board->isPromoted(b8));

    // The flag follows the piece when it moves.
    const Square b5 = squareOf(File::B, Rank::R5);
    board->setSideToMove(Color::White); // test-only: give White a second move
    board->makeMove(move(b8, b5));
    EXPECT_FALSE(board->isPromoted(b8));
    EXPECT_TRUE(board->isPromoted(b5));

    board->setSideToMove(Color::Black);
    board->makeMove(captureMove(squareOf(File::B, Rank::R1), b5));
    EXPECT_EQ(board->pocketCount(Color::Black, PieceType::Pawn), 1);
    EXPECT_EQ(board->pocketCount(Color::Black, PieceType::Queen), 0);
    EXPECT_FALSE(board->isPromoted(b5));
}

TEST(MakeMove, DropPlacesFromPocketAndUndoRestores)
{
    auto board = fromFen("4k3/8/8/8/8/8/8/4K3 w - - 0 1");
    ASSERT_TRUE(board.has_value());
    board->setVariant(Variant::Crazyhouse);
    board->setPocketCount(Color::White, PieceType::Knight, 1);

    const Move drop = dropMove(squareOf(File::F, Rank::R3), PieceType::Knight);
    board->makeMove(drop);
    EXPECT_EQ(board->pieceAt(squareOf(File::F, Rank::R3)),
              Piece::of(Color::White, PieceType::Knight));
    EXPECT_EQ(board->pocketCount(Color::White, PieceType::Knight), 0);
    EXPECT_EQ(board->sideToMove(), Color::Black);

    board->undoMove(drop);
    EXPECT_EQ(board->pocketCount(Color::White, PieceType::Knight), 1);
    EXPECT_TRUE(board->isEmpty(squareOf(File::F, Rank::R3)));
}

} // namespace chess
