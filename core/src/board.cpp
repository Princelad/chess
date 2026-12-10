#include <chess/board.h>
#include <chess/move.h>
#include <chess/movegen.h>

namespace chess {

Board Board::fromStartPos()
{
    Board board;

    const PieceType backRank[8] = {
        PieceType::Rook, PieceType::Knight, PieceType::Bishop,
        PieceType::Queen, PieceType::King,
        PieceType::Bishop, PieceType::Knight, PieceType::Rook,
    };

    for (int file = 0; file < 8; ++file) {
        board.setPiece(squareOf(file, 0), Piece::of(Color::White, backRank[file]));
        board.setPiece(squareOf(file, 1), Piece::of(Color::White, PieceType::Pawn));
        board.setPiece(squareOf(file, 6), Piece::of(Color::Black, PieceType::Pawn));
        board.setPiece(squareOf(file, 7), Piece::of(Color::Black, backRank[file]));
    }

    board.setCastlingRights(AllCastling);
    return board;
}

void Board::makeMove(const Move& m)
{
    pushSnapshot();

    const Color side = m_state.sideToMove;
    // A drop has no origin square; everything else does.
    const Piece movingPiece = m.isDrop() ? Piece::None() : pieceAt(m.from);

    // Crazyhouse: the captured piece flips into the capturer's pocket. A
    // promoted piece goes back as a pawn, so remember that before clearing.
    const Square capturedSquare = m.isEnPassant()
        ? squareOf(m.to & 7, (m.from >> 4) & 7)
        : m.to;
    const bool capturedWasPromoted =
        m.isCapture() && isPromoted(capturedSquare);
    Piece capturedPiece;
    if (m.isCapture())
        capturedPiece = pieceAt(capturedSquare);

    // --- Move piece(s) based on flags ---

    if (m.isDrop()) {
        setPiece(m.to, Piece(side, m.promotion));
        clearPromoted(m.to); // a dropped piece is its original type
        const int p = static_cast<int>(m.promotion);
        if (p >= 0 && p < 5)
            --m_state.pockets[static_cast<int>(side)][static_cast<std::size_t>(p)];
    } else if (m.isCastle()) {
        // FRC castling: the king finishes on the g/c-file of its own rank and the
        // rook on the f/d-file. King and rook may pass over each other's start
        // squares, so all four set/clear calls are ordered to tolerate overlap.
        const bool kingside = (m.to & 7) == 6;
        const CastlingRights right = kingside
            ? (side == Color::White ? WhiteKingSide : BlackKingSide)
            : (side == Color::White ? WhiteQueenSide : BlackQueenSide);
        const Square rookFrom = m_state.castlingRooksFrom[castlingRightIndex(right)];
        const int rankBase = m.to & 0xF0;
        const Square rookTo = kingside ? rankBase + 5 : rankBase + 3;

        const Piece rook = pieceAt(rookFrom);
        clearSquare(rookFrom);      // rook vacates (square may be the king's destination)
        clearSquare(m.from);        // king vacates (square may be the rook's destination)
        setPiece(m.to, movingPiece);
        setPiece(rookTo, rook);
        clearPromoted(m.from);
        clearPromoted(m.to);
    } else if (m.isEnPassant()) {
        // Move pawn to target, remove captured pawn (same rank as from, same file as to)
        setPiece(m.to, movingPiece);
        clearSquare(m.from);
        clearSquare(squareOf(m.to & 7, (m.from >> 4) & 7));
        clearPromoted(m.from);
        clearPromoted(capturedSquare);
        clearPromoted(m.to);
    } else if (m.isPromotion()) {
        // Move pawn to target, replace with promoted piece
        setPiece(m.to, Piece(side, m.promotion));
        clearSquare(m.from);
        clearPromoted(m.from);
        clearPromoted(m.to);
        setPromoted(m.to);
    } else {
        // Quiet or capture — just move the piece. A promoted piece keeps its
        // identity when it walks, so carry the flag with it.
        const bool wasPromoted = isPromoted(m.from);
        setPiece(m.to, movingPiece);
        clearSquare(m.from);
        clearPromoted(m.from);
        clearPromoted(m.to);
        if (wasPromoted)
            setPromoted(m.to);
    }

    if (!capturedPiece.isNone() && capturedPiece.type != PieceType::King
        && m_state.variant == Variant::Crazyhouse) {
        // A captured promoted piece reverts to a pawn in the pocket.
        const PieceType pocketType = capturedWasPromoted
            ? PieceType::Pawn : capturedPiece.type;
        const int p = static_cast<int>(pocketType);
        if (p >= 0 && p < 5)
            ++m_state.pockets[static_cast<int>(side)][static_cast<std::size_t>(p)];
    }

    // --- Update castling rights ---

    int newRights = m_state.castlingRights;

    // King moved
    if (movingPiece.type == PieceType::King) {
        if (side == Color::White) {
            newRights &= ~(WhiteKingSide | WhiteQueenSide);
        } else {
            newRights &= ~(BlackKingSide | BlackQueenSide);
        }
    }

    // Rook moved from its owning-right home square (per rook array, not fixed files)
    if (movingPiece.type == PieceType::Rook) {
        const int base = (side == Color::White) ? 0 : 2;
        for (int i = base; i < base + 2; ++i) {
            if (m_state.castlingRooksFrom[i] == m.from) {
                newRights &= ~(1 << i);
            }
        }
    }

    // Capture on a rook home square
    if (m.isCapture() && !m.isEnPassant()) {
        const int base = (side == Color::White) ? 2 : 0;  // the captured (opponent's) rooks
        for (int i = base; i < base + 2; ++i) {
            if (m_state.castlingRooksFrom[i] == m.to) {
                newRights &= ~(1 << i);
            }
        }
    }

    m_state.castlingRights = newRights;

    // --- En passant square ---

    if (m.isDoublePush()) {
        const int pushDir = (side == Color::White) ? 1 : -1;
        m_state.enPassant = squareOf(m.from & 7, ((m.from >> 4) & 7) + pushDir);
    } else {
        m_state.enPassant = SquareNone;
    }

    // --- Clocks ---

    // A drop adds material, so it is irreversible like a pawn move/capture.
    if (movingPiece.type == PieceType::Pawn || m.isCapture() || m.isDrop()) {
        m_state.halfmoveClock = 0;
    } else {
        ++m_state.halfmoveClock;
    }

    if (side == Color::Black) {
        ++m_state.fullmoveNumber;
    }

    // --- Side to move ---

    m_state.sideToMove = opposite(side);

    // Three-check counts a check once per move, after the side to move
    // flips: the side now in check is exactly the one just checked.
    // Standard/960 boards never pay for this.
    if (m_state.variant == Variant::ThreeCheck
        && inCheck(*this, m_state.sideToMove)) {
        ++m_state.checksDelivered[static_cast<int>(side)];
    }
}

void Board::undoMove(const Move& /*m*/)
{
    popSnapshot();
}

std::string squareToString(Square sq)
{
    const char file = "abcdefgh"[sq & 7];
    const char rank = '1' + ((sq >> 4) & 7);
    return {file, rank};
}

Square stringToSquare(std::string_view name)
{
    if (name.size() != 2) {
        return SquareNone;
    }
    const char file = name[0];
    const char rank = name[1];
    if (file < 'a' || file > 'h' || rank < '1' || rank > '8') {
        return SquareNone;
    }
    return squareOf(file - 'a', rank - '1');
}

bool Board::isRepetition(int count) const
{
    // shortcut: the repetition key ignores Crazyhouse pockets (board + side +
    // castling + ep only); upgrade if pocket-aware repetition disputes matter.
    int matches = 1; // current position counts as one occurrence
    for (std::size_t i = 0; i < m_history.size(); ++i) {
        const auto& snap = m_history[i];
        if (m_board != snap.pieces) continue;
        if (m_state.sideToMove != snap.state.sideToMove) continue;
        if (m_state.castlingRights != snap.state.castlingRights) continue;
        if (m_state.enPassant != snap.state.enPassant) continue;
        ++matches;
        if (matches >= count) return true;
    }
    return false;
}

} // namespace chess
