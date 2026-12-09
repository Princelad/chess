#include <chess/movegen.h>

namespace chess {

namespace {

constexpr int knightOffsets[8] = {33, 18, -14, -31, -33, -18, 14, 31};
constexpr int kingOffsets[8] = {1, 17, 16, 15, -1, -17, -16, -15};
constexpr int rookDirs[4] = {16, -16, 1, -1};
constexpr int bishopDirs[4] = {17, 15, -15, -17};

bool sideHasPieces(const Board& board, Color color)
{
    for (int sq = 0; sq < BoardSize; ++sq) {
        if (offBoard(sq)) continue;
        const Piece p = board.pieceAt(sq);
        if (!p.isNone() && p.color == color)
            return true;
    }
    return false;
}

Square kingSquareOf(const Board& board, Color color)
{
    for (int sq = 0; sq < BoardSize; ++sq) {
        if (offBoard(sq)) continue;
        const Piece p = board.pieceAt(sq);
        if (p.color == color && p.type == PieceType::King)
            return sq;
    }
    return SquareNone;
}

// King of the Hill: d4, e4, d5, e5.
bool onHillSquare(Square sq)
{
    if (sq == SquareNone) return false;
    const int file = sq & 7;
    const int rank = (sq >> 4) & 7;
    return file >= 3 && file <= 4 && rank >= 3 && rank <= 4;
}

void genKnight(Square from, Color color, const Board& board, MoveFilter filter,
               std::vector<Move>& moves)
{
    for (int offset : knightOffsets) {
        const Square to = from + offset;
        if (offBoard(to)) continue;
        const Piece target = board.pieceAt(to);
        if (target.color == color) continue;
        if (filter == MoveFilter::CapturesOnly && target.isNone()) continue;
        if (target.isNone()) {
            moves.push_back(move(from, to));
        } else {
            moves.push_back(captureMove(from, to));
        }
    }
}

void genKing(Square from, Color color, const Board& board, MoveFilter filter,
             std::vector<Move>& moves)
{
    for (int offset : kingOffsets) {
        const Square to = from + offset;
        if (offBoard(to)) continue;
        const Piece target = board.pieceAt(to);
        if (target.color == color) continue;
        if (filter == MoveFilter::CapturesOnly && target.isNone()) continue;
        if (target.isNone()) {
            moves.push_back(move(from, to));
        } else {
            moves.push_back(captureMove(from, to));
        }
    }
}

constexpr bool isPromotionRank(Color color, Rank rank)
{
    return (color == Color::White && rank == Rank::R8)
        || (color == Color::Black && rank == Rank::R1);
}

constexpr Rank pawnStartRank(Color color)
{
    return color == Color::White ? Rank::R2 : Rank::R7;
}

constexpr int pawnPush(Color color)
{
    return color == Color::White ? 16 : -16;
}

constexpr int pawnDoublePush(Color color)
{
    return color == Color::White ? 32 : -32;
}

constexpr int pawnCaptureLeft(Color color)
{
    return color == Color::White ? 15 : -15;
}

constexpr int pawnCaptureRight(Color color)
{
    return color == Color::White ? 17 : -17;
}

void addPawnMove(Square from, Square to, Color color, std::vector<Move>& moves)
{
    if (isPromotionRank(color, rankOf(to))) {
        moves.push_back(promotionMove(from, to, PieceType::Knight));
        moves.push_back(promotionMove(from, to, PieceType::Bishop));
        moves.push_back(promotionMove(from, to, PieceType::Rook));
        moves.push_back(promotionMove(from, to, PieceType::Queen));
    } else {
        moves.push_back(move(from, to));
    }
}

void addPawnCapture(Square from, Square to, Color color, std::vector<Move>& moves)
{
    if (isPromotionRank(color, rankOf(to))) {
        Move m;
        m.from = from;
        m.to = to;
        m.flags = Capture | Promotion;

        m.promotion = PieceType::Knight;
        moves.push_back(m);
        m.promotion = PieceType::Bishop;
        moves.push_back(m);
        m.promotion = PieceType::Rook;
        moves.push_back(m);
        m.promotion = PieceType::Queen;
        moves.push_back(m);
    } else {
        moves.push_back(captureMove(from, to));
    }
}

void genPawn(Square from, Color color, const Board& board, MoveFilter filter,
             std::vector<Move>& moves)
{
    const int push = pawnPush(color);
    const Rank startRank = pawnStartRank(color);

    if (filter == MoveFilter::All) {
        const Square singleTo = from + push;
        if (!offBoard(singleTo) && board.isEmpty(singleTo)) {
            addPawnMove(from, singleTo, color, moves);

            if (rankOf(from) == startRank) {
                const Square doubleTo = from + pawnDoublePush(color);
                if (board.isEmpty(doubleTo)) {
                    moves.push_back(doublePushMove(from, doubleTo));
                }
            }
        }
    }

    const int captureOffsets[2] = {pawnCaptureLeft(color), pawnCaptureRight(color)};
    for (int offset : captureOffsets) {
        const Square to = from + offset;
        if (offBoard(to)) continue;
        if (board.enPassantSquare() == to) {
            // Audit 6.1: the EP frame is only real when an enemy pawn sits
            // on the victim square (same file as `to`, same rank as `from`)
            // and the EP square itself is empty. fromFen validates only the
            // EP rank, so a crafted/inconsistent FEN otherwise produces an
            // EP move that makeMove executes blindly — clearing an
            // ARBITRARY square, including a king.
            const Piece victim = board.pieceAt(squareOf(to & 7, (from >> 4) & 7));
            if (victim.type == PieceType::Pawn && victim.color != color
                && board.isEmpty(to)) {
                moves.push_back(enPassantMove(from, to));
                continue;
            }
            // No fall-through skip: an inconsistent FEN may legally hold a
            // piece ON the EP square, and the normal capture below must
            // still fire for it.
        }
        const Piece target = board.pieceAt(to);
        if (target.isNone()) continue;
        if (target.color == color) continue;
        addPawnCapture(from, to, color, moves);
    }
}

void genSliding(Square from, Color color, const Board& board, MoveFilter filter,
                const int* dirs, int dirCount, std::vector<Move>& moves)
{
    for (int d = 0; d < dirCount; ++d) {
        const int dir = dirs[d];
        Square to = from + dir;
        while (!offBoard(to)) {
            const Piece target = board.pieceAt(to);
            if (target.color == color) break;
            if (target.isNone()) {
                if (filter != MoveFilter::CapturesOnly) {
                    moves.push_back(move(from, to));
                }
            } else {
                moves.push_back(captureMove(from, to));
                break;
            }
            to += dir;
        }
    }
}

constexpr CastlingRights ksRight(Color color) { return color == Color::White ? WhiteKingSide : BlackKingSide; }
constexpr CastlingRights qsRight(Color color) { return color == Color::White ? WhiteQueenSide : BlackQueenSide; }

// Chess960 castling is a simultaneous king/rook jump: the king finishes on the
// g/c-file and the rook on the f/d-file of the same rank, whichever square they
// started on. Emptiness rule (X-FEN/FRC): every square on the king's path
// (origin excluded, destination included) and the rook's path (same) must be
// empty — the two castling pieces themselves may obstruct each other, so their
// origin squares are exempt.

bool castleCellClear(const Board& board, Square sq, Square kingFrom, Square rookFrom)
{
    return board.isEmpty(sq) || sq == kingFrom || sq == rookFrom;
}

bool castlePathsClear(const Board& board, Square kingFrom, Square kingTo,
                      Square rookFrom, Square rookTo)
{
    auto pathClear = [&](Square from, Square to) {
        if (from == to) return true;
        const int step = (to > from) ? 1 : -1;
        for (Square sq = from + step; sq != to + step; sq += step) {
            if (!castleCellClear(board, sq, kingFrom, rookFrom)) return false;
        }
        return true;
    };
    return pathClear(kingFrom, kingTo) && pathClear(rookFrom, rookTo);
}

void genCastling(Square from, Color color, const Board& board, MoveFilter filter,
                 std::vector<Move>& moves)
{
    if (filter == MoveFilter::CapturesOnly) return;
    const int rights = board.castlingRights();
    const int rankBase = (color == Color::White) ? 0 : 112;

    for (int wing = 0; wing < 2; ++wing) {
        const CastlingRights right = (wing == 0) ? ksRight(color) : qsRight(color);
        if (!canCastle(rights, right)) continue;

        const Square rookFrom = board.castlingRookSquare(right);
        if (board.pieceAt(rookFrom) != Piece::of(color, PieceType::Rook)) continue;

        const Square kingTo = rankBase + (wing == 0 ? 6 : 2);
        const Square rookTo = rankBase + (wing == 0 ? 5 : 3);
        if (!castlePathsClear(board, from, kingTo, rookFrom, rookTo)) continue;

        moves.push_back(castleMove(from, kingTo));
    }
}

// Crazyhouse drops: place a pocket piece on any empty square. Pawns never
// drop on the first/eighth rank; drops are never captures.
void genDrops(Color color, const Board& board, MoveFilter filter,
              std::vector<Move>& moves)
{
    if (filter == MoveFilter::CapturesOnly) return;
    for (int t = 0; t < 5; ++t) {
        if (board.pocketCount(color, static_cast<PieceType>(t)) <= 0) continue;
        for (int sq = 0; sq < BoardSize; ++sq) {
            if (offBoard(sq) || !board.isEmpty(sq)) continue;
            if (t == 0) {
                const int rank = (sq >> 4) & 7;
                if (rank == 0 || rank == 7) continue;
            }
            moves.push_back(dropMove(sq, static_cast<PieceType>(t)));
        }
    }
}

} // namespace

bool isAttacked(const Board& board, Square sq, Color byColor)
{
    // Knight attacks
    for (int offset : knightOffsets) {
        const Square to = sq + offset;
        if (offBoard(to)) continue;
        const Piece p = board.pieceAt(to);
        if (p.color == byColor && p.type == PieceType::Knight) return true;
    }

    // King attacks
    for (int offset : kingOffsets) {
        const Square to = sq + offset;
        if (offBoard(to)) continue;
        const Piece p = board.pieceAt(to);
        if (p.color == byColor && p.type == PieceType::King) return true;
    }

    // Pawn attacks — check the two squares a pawn of byColor would attack from
    // White pawns capture at +15/+17, so attackers are at sq-15/sq-17
    // Black pawns capture at -15/-17, so attackers are at sq+15/sq+17
    const int pawnDir = (byColor == Color::White) ? -1 : 1;
    const int pawnAttackOffsets[2] = {15 * pawnDir, 17 * pawnDir};
    for (int offset : pawnAttackOffsets) {
        const Square to = sq + offset;
        if (offBoard(to)) continue;
        const Piece p = board.pieceAt(to);
        if (p.color == byColor && p.type == PieceType::Pawn) return true;
    }

    // Sliding attacks — rook rays
    for (int d = 0; d < 4; ++d) {
        Square to = sq + rookDirs[d];
        while (!offBoard(to)) {
            const Piece p = board.pieceAt(to);
            if (!p.isNone()) {
                if (p.color == byColor && (p.type == PieceType::Rook || p.type == PieceType::Queen))
                    return true;
                break;
            }
            to += rookDirs[d];
        }
    }

    // Sliding attacks — bishop rays
    for (int d = 0; d < 4; ++d) {
        Square to = sq + bishopDirs[d];
        while (!offBoard(to)) {
            const Piece p = board.pieceAt(to);
            if (!p.isNone()) {
                if (p.color == byColor && (p.type == PieceType::Bishop || p.type == PieceType::Queen))
                    return true;
                break;
            }
            to += bishopDirs[d];
        }
    }

    return false;
}

bool inCheck(const Board& board, Color color)
{
    for (int sq = 0; sq < BoardSize; ++sq) {
        if (offBoard(sq)) continue;
        const Piece p = board.pieceAt(sq);
        if (p.color == color && p.type == PieceType::King)
            return isAttacked(board, sq, opposite(color));
    }
    return false;
}

std::vector<Move> generateMoves(const Board& board, MoveFilter filter)
{
    std::vector<Move> moves;
    const Color side = board.sideToMove();

    for (int sq = 0; sq < BoardSize; ++sq) {
        if (offBoard(sq)) continue;
        const Piece piece = board.pieceAt(sq);
        if (piece.isNone() || piece.color != side) continue;

        switch (piece.type) {
            case PieceType::Knight:
                genKnight(sq, side, board, filter, moves);
                break;
            case PieceType::Bishop:
                genSliding(sq, side, board, filter, bishopDirs, 4, moves);
                break;
            case PieceType::Rook:
                genSliding(sq, side, board, filter, rookDirs, 4, moves);
                break;
            case PieceType::Queen:
                genSliding(sq, side, board, filter, rookDirs, 4, moves);
                genSliding(sq, side, board, filter, bishopDirs, 4, moves);
                break;
            case PieceType::King:
                genKing(sq, side, board, filter, moves);
                // Antichess has no castling.
                if (board.variant() != Variant::Antichess)
                    genCastling(sq, side, board, filter, moves);
                break;
            case PieceType::Pawn:
                genPawn(sq, side, board, filter, moves);
                break;
            default:
                break;
        }
    }

    if (board.variant() == Variant::Crazyhouse)
        genDrops(side, board, filter, moves);

    return moves;
}

std::vector<Move> generateLegalMoves(const Board& board, MoveFilter filter)
{
    auto pseudo = generateMoves(board, filter);

    // Antichess: the king is an ordinary capturable piece, so there is no
    // self-check filter — and a capture is compulsory whenever one exists.
    if (board.variant() == Variant::Antichess) {
        std::vector<Move> captures;
        for (const auto& m : pseudo) {
            if (m.isCapture())
                captures.push_back(m);
        }
        return captures.empty() ? pseudo : captures;
    }

    Board b = board;
    std::vector<Move> legal;
    const Color side = b.sideToMove();
    const Color enemy = opposite(side);

    for (const auto& m : pseudo) {
        if (m.isCastle()) {
            if (inCheck(b, side)) continue;
            // FRC: check every square on the king's hop (origin excluded, destination
            // included) with the castling king AND rook lifted off the board — in
            // Chess960 both pieces can sit on the path, and an attacker may see
            // through their vacated squares.
            const bool kingside = (m.to & 7) == 6;
            const CastlingRights right = kingside
                ? (side == Color::White ? WhiteKingSide : BlackKingSide)
                : (side == Color::White ? WhiteQueenSide : BlackQueenSide);
            Square rookFrom = b.castlingRookSquare(right);
            Board lifted = b;
            lifted.clearSquare(m.from);
            lifted.clearSquare(rookFrom);
            const int step = (m.to > m.from) ? 1 : -1;
            Square sq = m.from;
            bool attacked = false;
            while (sq != m.to) {
                sq += step;
                if (isAttacked(lifted, sq, enemy)) {
                    attacked = true;
                    break;
                }
            }
            if (attacked) continue;
        } else {
            b.makeMove(m);
            bool leftInCheck = inCheck(b, side);
            b.undoMove(m);
            if (leftInCheck) continue;
        }
        legal.push_back(m);
    }

    return legal;
}

GameState evaluateGameState(const Board& board)
{
    // Antichess (losing chess): the player with no pieces — king included —
    // wins, and so does the player left without a legal move. Check and
    // checkmate carry no meaning, and insufficient material is not a draw.
    if (board.variant() == Variant::Antichess) {
        if (!sideHasPieces(board, Color::White)
            || !sideHasPieces(board, Color::Black))
            return GameState::AntichessWin;
        if (generateLegalMoves(board).empty())
            return GameState::AntichessWin;
        if (threefoldRepetition(board) || fiftyMoveRule(board))
            return GameState::Draw;
        return GameState::Ongoing;
    }

    // King of the Hill / Three-check end the game on the move that lands the
    // king in the centre or delivers the third check.
    const Color mover = opposite(board.sideToMove());
    if (board.variant() == Variant::KingOfTheHill
        && onHillSquare(kingSquareOf(board, mover)))
        return GameState::KingToCenter;
    if (board.variant() == Variant::ThreeCheck
        && board.checksDelivered(mover) >= 3)
        return GameState::ThreeChecks;

    const auto legal = generateLegalMoves(board);

    // Crazyhouse: pocket pieces are droppable material, so a bare board is
    // not a dead draw while either side still holds one.
    const bool pocketMaterial =
        board.variant() == Variant::Crazyhouse
        && ([&board] {
               for (Color c : { Color::White, Color::Black })
                   for (int t = 0; t < 5; ++t)
                       if (board.pocketCount(c, static_cast<PieceType>(t)) > 0)
                           return true;
               return false;
           })();

    // Audit 6.2: FIDE 9.6.2 is explicit — "If the last move resulted in
    // checkmate, that shall take precedence." A quiet mating move can
    // land on halfmove clock 100 and still wins. Every other precedence
    // keeps its old shape: stalemate still defers to the auto-draws (a
    // K-vs-K stalemate stays Draw).
    if (legal.empty() && inCheck(board, board.sideToMove()))
        return GameState::Checkmate;

    if (threefoldRepetition(board)) return GameState::Draw;
    if (fiftyMoveRule(board)) return GameState::Draw;
    if (insufficientMaterial(board) && !pocketMaterial) return GameState::Draw;

    if (legal.empty()) return GameState::Stalemate;
    return GameState::Ongoing;
}

std::optional<Color> variantWinner(const Board& board)
{
    switch (evaluateGameState(board)) {
        case GameState::Checkmate:
        case GameState::KingToCenter:
        case GameState::ThreeChecks:
            return opposite(board.sideToMove());
        case GameState::AntichessWin:
            if (!sideHasPieces(board, Color::White)) return Color::White;
            if (!sideHasPieces(board, Color::Black)) return Color::Black;
            return board.sideToMove();  // stalemated side wins
        case GameState::Ongoing:
        case GameState::Stalemate:
        case GameState::Draw:
            return std::nullopt;
    }
    return std::nullopt;
}

bool threefoldRepetition(const Board& board)
{
    return board.isRepetition(3);
}

bool fiftyMoveRule(const Board& board)
{
    return board.halfmoveClock() >= 100;
}

bool insufficientMaterial(const Board& board)
{
    int whiteBishops = 0, blackBishops = 0;
    int whiteKnights = 0, blackKnights = 0;
    int whiteOthers = 0, blackOthers = 0;
    int whiteBishopSquareColor = 0, blackBishopSquareColor = 0;

    for (int sq = 0; sq < BoardSize; ++sq) {
        if (offBoard(sq)) continue;
        const Piece p = board.pieceAt(sq);
        if (p.isNone() || p.type == PieceType::King) continue;

        int sqColor = ((sq & 7) + (sq >> 4)) & 1;

        if (p.color == Color::White) {
            switch (p.type) {
                case PieceType::Bishop: ++whiteBishops; whiteBishopSquareColor = sqColor; break;
                case PieceType::Knight: ++whiteKnights; break;
                default: ++whiteOthers; break;
            }
        } else {
            switch (p.type) {
                case PieceType::Bishop: ++blackBishops; blackBishopSquareColor = sqColor; break;
                case PieceType::Knight: ++blackKnights; break;
                default: ++blackOthers; break;
            }
        }
    }

    // K vs K
    if (whiteBishops == 0 && whiteKnights == 0 && whiteOthers == 0
        && blackBishops == 0 && blackKnights == 0 && blackOthers == 0)
        return true;

    // K+B vs K or K+N vs K
    if (whiteBishops + whiteKnights == 1 && whiteOthers == 0
        && blackBishops + blackKnights + blackOthers == 0)
        return true;
    if (blackBishops + blackKnights == 1 && blackOthers == 0
        && whiteBishops + whiteKnights + whiteOthers == 0)
        return true;

    // K+B vs K+B same-color bishops
    if (whiteBishops == 1 && whiteKnights == 0 && whiteOthers == 0
        && blackBishops == 1 && blackKnights == 0 && blackOthers == 0
        && whiteBishopSquareColor == blackBishopSquareColor)
        return true;

    return false;
}

bool isLegalMove(const Board& board, const Move& m)
{
    auto legal = generateLegalMoves(board);
    for (const auto& lm : legal) {
        if (lm.from == m.from && lm.to == m.to && lm.flags == m.flags && lm.promotion == m.promotion)
            return true;
    }
    return false;
}

uint64_t perft(Board& board, int depth)
{
    if (depth == 0)
        return 1;

    auto moves = generateLegalMoves(board);
    uint64_t nodes = 0;

    for (const auto& m : moves) {
        board.makeMove(m);
        nodes += perft(board, depth - 1);
        board.undoMove(m);
    }

    return nodes;
}

} // namespace chess
