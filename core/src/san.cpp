#include <chess/san.h>
#include <chess/movegen.h>

#include <cctype>

namespace chess {
namespace san {

static const char* pieceLetter(PieceType type)
{
    switch (type) {
        case PieceType::Knight: return "N";
        case PieceType::Bishop: return "B";
        case PieceType::Rook:   return "R";
        case PieceType::Queen:  return "Q";
        case PieceType::King:   return "K";
        default: return "";
    }
}

static const char* dropLetter(PieceType type)
{
    switch (type) {
        case PieceType::Pawn:   return "P";
        case PieceType::Knight: return "N";
        case PieceType::Bishop: return "B";
        case PieceType::Rook:   return "R";
        case PieceType::Queen:  return "Q";
        default: return "";
    }
}

static const char* promoLetter(PieceType type)
{
    switch (type) {
        case PieceType::Knight: return "N";
        case PieceType::Bishop: return "B";
        case PieceType::Rook:   return "R";
        case PieceType::Queen:  return "Q";
        default: return "";
    }
}

std::string toSan(const Board& board, const Move& m)
{
    if (m.isDrop()) {
        std::string san = std::string(dropLetter(m.promotion)) + "@" + squareToString(m.to);
        Board b = board;
        b.makeMove(m);
        if (inCheck(b, opposite(board.sideToMove()))) {
            auto legal = generateLegalMoves(b);
            san += legal.empty() ? '#' : '+';
        }
        return san;
    }

    if (m.isCastle()) {
        const int destFile = m.to & 7;
        std::string san = (destFile == 6) ? "O-O" : "O-O-O";
        Board b = board;
        b.makeMove(m);
        if (inCheck(b, opposite(board.sideToMove()))) {
            auto legal = generateLegalMoves(b);
            san += legal.empty() ? '#' : '+';
        }
        return san;
    }

    const Piece piece = board.pieceAt(m.from);
    const bool isCapture = m.isCapture();
    const bool isPromo = m.isPromotion();

    std::string san;

    // Piece letter (pawns omit this)
    if (piece.type != PieceType::Pawn) {
        san += pieceLetter(piece.type);
    }

    // Disambiguation for non-pawn, non-king pieces
    if (piece.type != PieceType::Pawn && piece.type != PieceType::King) {
        auto legal = generateLegalMoves(board);
        // Audit 5.5: the PGN-standard rule. Among the other same-type
        // pieces that can legally reach m.to: the file alone identifies
        // the mover unless one of them shares the mover's file; then the
        // rank alone suffices unless one of them also shares the mover's
        // rank — only that double clash writes file AND rank. The old
        // form set needFile whenever ANY candidate differed in file, so
        // the rank-unique case (knights b1/b5/f5 -> c3) over-emitted
        // "Nb1c3" where standard SAN is "N1c3".
        const int myFile = m.from & 7;
        const int myRank = (m.from >> 4) & 7;
        bool hasOther = false;
        bool sameFileOther = false;
        bool sameRankOther = false;

        for (const auto& lm : legal) {
            // Drops carry no origin square; they never disambiguate a slide.
            if (lm.isDrop()) continue;
            if (lm.to != m.to) continue;
            if (lm.from == m.from) continue;
            const Piece p = board.pieceAt(lm.from);
            if (p.type != piece.type) continue;

            hasOther = true;
            if ((lm.from & 7) == myFile) sameFileOther = true;
            if (((lm.from >> 4) & 7) == myRank) sameRankOther = true;
        }

        if (hasOther) {
            if (sameFileOther && sameRankOther) {
                san += 'a' + myFile;
                san += '1' + myRank;
            } else if (sameFileOther) {
                san += '1' + myRank;
            } else {
                san += 'a' + myFile;
            }
        }
    }

    // Capture marker
    if (isCapture) {
        if (piece.type == PieceType::Pawn) {
            san += 'a' + (m.from & 7);
        }
        san += 'x';
    }

    // Destination square
    san += squareToString(m.to);

    // Promotion
    if (isPromo) {
        san += '=';
        san += promoLetter(m.promotion);
    }

    // Check / checkmate
    Board b = board;
    b.makeMove(m);
    if (inCheck(b, opposite(board.sideToMove()))) {
        auto legal = generateLegalMoves(b);
        san += legal.empty() ? '#' : '+';
    }

    return san;
}

std::optional<Move> fromSan(const Board& board, const std::string& san)
{
    if (san.empty()) return std::nullopt;

    std::string s = san;

    // Strip trailing check/mate marks and NAG-style annotation glyphs
    // (audit 3.5): annotated PGN movetext legitimately carries "!"/"?",
    // and the old strip rejected every such token — annotated games
    // silently failed to import whole.
    while (!s.empty() && (s.back() == '+' || s.back() == '#'
                          || s.back() == '!' || s.back() == '?')) {
        s.pop_back();
    }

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
        const Square dropTo = squareOf(f, r);
        for (const auto& m : generateLegalMoves(board))
            if (m.isDrop() && m.promotion == dropType && m.to == dropTo) return m;
        return std::nullopt;
    }

    // Parse promotion
    PieceType promoType = PieceType::None;
    if (s.size() >= 2 && s[s.size() - 2] == '=') {
        char pc = s.back();
        switch (pc) {
            case 'Q': promoType = PieceType::Queen;  break;
            case 'R': promoType = PieceType::Rook;   break;
            case 'B': promoType = PieceType::Bishop; break;
            case 'N': promoType = PieceType::Knight; break;
            default: return std::nullopt;
        }
        s.pop_back(); // piece letter
        s.pop_back(); // '='
    }

    if (s.size() < 2) return std::nullopt;

    // Castling (check before destination parsing since O-O has no square suffix).
    // Chess960: the king may start on any back-rank square, so match any legal
    // castle move landing on the requested destination file.
    if (s == "O-O" || s == "O-O-O" || s == "0-0" || s == "0-0-0") {
        const int wantFile = (s == "O-O" || s == "0-0") ? 6 : 2;
        auto legal = generateLegalMoves(board);
        for (const auto& m : legal) {
            if (m.isCastle() && (m.to & 7) == wantFile) return m;
        }
        return std::nullopt;
    }

    // Destination square = last 2 chars
    std::string destStr = s.substr(s.size() - 2);
    int destFile = destStr[0] - 'a';
    int destRank = destStr[1] - '1';
    if (destFile < 0 || destFile > 7 || destRank < 0 || destRank > 7)
        return std::nullopt;
    Square dest = squareOf(destFile, destRank);

    std::string prefix = s.substr(0, s.size() - 2);

    // Determine piece type and disambiguation
    PieceType pieceType = PieceType::Pawn;
    int disambigFile = -1;  // -1 = not specified
    int disambigRank = -1;
    bool isCapture = false;

    if (!prefix.empty()) {
        char first = prefix[0];
        if (std::isupper(static_cast<unsigned char>(first))) {
            // Piece letter
            switch (first) {
                case 'K': pieceType = PieceType::King;   break;
                case 'Q': pieceType = PieceType::Queen;  break;
                case 'R': pieceType = PieceType::Rook;   break;
                case 'B': pieceType = PieceType::Bishop; break;
                case 'N': pieceType = PieceType::Knight; break;
                default: return std::nullopt;
            }
            prefix = prefix.substr(1);
        } else if (std::islower(static_cast<unsigned char>(first))) {
            // Pawn capture: file letter + 'x'
            if (prefix.size() >= 2 && prefix[1] == 'x') {
                isCapture = true;
                disambigFile = prefix[0] - 'a';
                prefix = prefix.substr(2);
            } else {
                // Shouldn't happen in valid SAN but handle gracefully
                return std::nullopt;
            }
        } else if (first == 'x') {
            isCapture = true;
            prefix = prefix.substr(1);
        }
    }

    // Parse remaining disambiguation
    for (char c : prefix) {
        if (c == 'x') {
            isCapture = true;
        } else if (c >= 'a' && c <= 'h') {
            disambigFile = c - 'a';
        } else if (c >= '1' && c <= '8') {
            disambigRank = c - '1';
        } else {
            return std::nullopt;
        }
    }

    // Generate legal moves and find matching
    auto legal = generateLegalMoves(board);
    std::optional<Move> result;
    int matchCount = 0;

    for (const auto& m : legal) {
        // Castle moves are named O-O/O-O-O only; a plain token such as "Kg1"
        // refers to a king walk, never to the castling jump landing there.
        // Drops have their own "N@f3" spelling (parsed above).
        if (m.isCastle() || m.isDrop()) continue;

        // Destination
        if (m.to != dest) continue;

        // Piece type
        Piece piece = board.pieceAt(m.from);
        if (piece.type != pieceType) continue;

        // Disambiguation
        int fromFile = m.from & 7;
        int fromRank = (m.from >> 4) & 7;
        if (disambigFile >= 0 && fromFile != disambigFile) continue;
        if (disambigRank >= 0 && fromRank != disambigRank) continue;

        // Capture
        if (isCapture && !m.isCapture()) continue;
        if (!isCapture && m.isCapture()) continue;

        // Promotion
        if (promoType != PieceType::None) {
            if (!m.isPromotion() || m.promotion != promoType) continue;
        } else {
            if (m.isPromotion()) continue;
        }

        result = m;
        ++matchCount;
        if (matchCount > 1) return std::nullopt;  // ambiguous
    }

    return result;
}

} // namespace san
} // namespace chess
