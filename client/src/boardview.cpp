#include "boardview.h"
#include "app.h"
#include "move_animator.h"
#include "ui/text.h"
#include "ui/theme.h"

#include <algorithm>
#include <cmath>

namespace chess::client {

BoardView::BoardView(float windowWidth, float windowHeight, Color playerColor,
                     BoardTheme theme, bool showCoordinates,
                     CoordinateStyle coordsStyle)
    : margin_(20.f)
    , flipped_(playerColor == Color::Black)
    , colors_(boardColorsFor(theme))
    , showCoordinates_(showCoordinates)
    , coordsStyle_(coordsStyle)
{
    float availW = windowWidth * 0.65f - margin_;
    float availH = windowHeight - 2.f * margin_;
    boardSize_ = std::min(availW, availH);
    squareSize_ = boardSize_ / 8.f;
    boardOrigin_ = { margin_, margin_ + (availH - boardSize_) / 2.f };
    panelX_ = boardOrigin_.x + boardSize_ + margin_;
}

sf::Vector2f BoardView::squareToPixel(int file, int rank) const
{
    int col = flipped_ ? (7 - file) : file;
    int row = flipped_ ? rank : (7 - rank);
    return {
        boardOrigin_.x + static_cast<float>(col) * squareSize_,
        boardOrigin_.y + static_cast<float>(row) * squareSize_
    };
}

std::pair<int, int> BoardView::toFileRank(int col, int row) const
{
    int file = flipped_ ? (7 - col) : col;
    int rank = flipped_ ? row : (7 - row);
    return { file, rank };
}

std::optional<std::pair<int, int>> BoardView::pixelToSquare(sf::Vector2f pixel) const
{
    float col = (pixel.x - boardOrigin_.x) / squareSize_;
    float row = (pixel.y - boardOrigin_.y) / squareSize_;

    if (col < 0.f || col >= 8.f || row < 0.f || row >= 8.f)
        return std::nullopt;

    int ic = static_cast<int>(col);
    int ir = static_cast<int>(row);
    return toFileRank(ic, ir);
}

sf::Vector2f BoardView::squareCenter(int file, int rank) const
{
    auto pos = squareToPixel(file, rank);
    return { pos.x + squareSize_ / 2.f, pos.y + squareSize_ / 2.f };
}

void BoardView::drawAnnotations(sf::RenderWindow& window,
                                const std::vector<AnnotatedArrow>& arrows,
                                const std::vector<std::pair<int, int>>& circles) const
{
    // 15.5: geometry + color from ui::board tokens (was one local AnnColor
    // and inline fractions — identical values, now single-sourced).
    const sf::Color AnnColor = ui::board::annotation;

    for (const auto& a : arrows) {
        sf::Vector2f from = squareCenter(a.from.first, a.from.second);
        sf::Vector2f to = squareCenter(a.to.first, a.to.second);
        sf::Vector2f dir = to - from;
        float len = std::hypot(dir.x, dir.y);
        if (len < 1.f) continue;
        sf::Vector2f unit = dir / len;

        float shaftLen = len - squareSize_ * ui::board::arrowHeadLen;
        sf::Vector2f shaftEnd = from + unit * shaftLen;
        float shaftW = squareSize_ * ui::board::arrowShaftW;
        sf::Vector2f perp(-unit.y, unit.x);

        sf::ConvexShape shaft(4);
        shaft.setPoint(0, from + perp * shaftW);
        shaft.setPoint(1, shaftEnd + perp * shaftW);
        shaft.setPoint(2, shaftEnd - perp * shaftW);
        shaft.setPoint(3, from - perp * shaftW);
        shaft.setFillColor(AnnColor);
        window.draw(shaft);

        float headW = squareSize_ * ui::board::arrowHeadW;
        sf::ConvexShape head(3);
        head.setPoint(0, to);
        head.setPoint(1, shaftEnd + perp * headW);
        head.setPoint(2, shaftEnd - perp * headW);
        head.setFillColor(AnnColor);
        window.draw(head);
    }

    for (const auto& c : circles) {
        sf::Vector2f center = squareCenter(c.first, c.second);
        float radius = squareSize_ * ui::board::circleRadius;
        sf::CircleShape ring(radius);
        ring.setFillColor(sf::Color::Transparent);
        ring.setOutlineColor(AnnColor);
        ring.setOutlineThickness(squareSize_ * ui::board::circleStroke);
        ring.setOrigin({ radius, radius });
        ring.setPosition(center);
        window.draw(ring);
    }
}

void BoardView::drawDraggedPiece(sf::RenderWindow& window, const sf::Font& font,
                                 chess::Piece piece, sf::Vector2f cursor,
                                 const App& app) const
{
    // 15.5 drag shadow fidelity: a squashed elliptical blob under the
    // piece (scaled circle) instead of a flat circle, and the piece
    // itself lifts slightly above the board plane while held.
    const float rx = squareSize_ * ui::board::dragShadowRadiusX;
    const float ry = squareSize_ * ui::board::dragShadowRadiusY;
    sf::CircleShape shadow(rx);
    shadow.setScale({ 1.f, rx > 0.f ? ry / rx : 1.f });
    shadow.setFillColor(sf::Color(0, 0, 0, ui::board::dragShadowAlpha));
    shadow.setOrigin({ shadow.getRadius(), shadow.getRadius() });
    shadow.setPosition(cursor + sf::Vector2f(0.f,
        squareSize_ * ui::board::dragShadowDrop));
    window.draw(shadow);

    drawPieceAtCenter(window, font, piece, cursor, app,
                      ui::board::dragLiftScale);
}

void BoardView::drawGhostPiece(sf::RenderWindow& window, const sf::Font& font,
                               chess::Piece piece, int toFile, int toRank,
                               const App& app) const
{
    float pieceSize = squareSize_ * 0.8f;
    sf::Vector2f topLeft = squareToPixel(toFile, toRank)
        + (sf::Vector2f(squareSize_, squareSize_) - sf::Vector2f(pieceSize, pieceSize)) / 2.f;

    if (app.piecesLoaded()) {
        const auto& tex = app.pieceTexture(piece.color, piece.type);
        sf::Sprite sprite(tex);
        float scale = pieceSize / static_cast<float>(tex.getSize().x);
        sprite.setScale({ scale, scale });
        sprite.setPosition(topLeft);
        sprite.setColor(sf::Color(255, 255, 255, 110));
        window.draw(sprite);
        return;
    }
    // Letter fallback, same 110-alpha translucency.
    static const char pieceLetters[] = { 'P', 'N', 'B', 'R', 'Q', 'K' };
    unsigned int letterSize = static_cast<unsigned int>(squareSize_ * 0.5f);
    if (letterSize < 12) letterSize = 12;
    ui::ScaledText letter(font,
                    std::string(1, pieceLetters[static_cast<int>(piece.type)]),
                    letterSize);
    letter.setFillColor(piece.color == Color::White
        ? sf::Color(240, 240, 240, 110) : sf::Color(40, 40, 40, 110));
    auto lb = letter.getLocalBounds();
    letter.setPosition({
        topLeft.x + (pieceSize - lb.size.x) / 2.f - lb.position.x,
        topLeft.y + (pieceSize - lb.size.y) / 2.f - lb.position.y
    });
    letter.draw(window);
}

void BoardView::drawPieceAtCenter(sf::RenderWindow& window, const sf::Font& font,
                                  chess::Piece piece, sf::Vector2f center,
                                  const App& app, float liftScale,
                                  float opacity) const
{
    const float scaledSize = squareSize_ * 0.8f * liftScale;
    sf::Vector2f topLeft = center - sf::Vector2f(scaledSize / 2.f, scaledSize / 2.f);

    if (app.piecesLoaded()) {
        const auto& tex = app.pieceTexture(piece.color, piece.type);
        sf::Sprite sprite(tex);
        float scale = scaledSize / static_cast<float>(tex.getSize().x);
        sprite.setScale({ scale, scale });
        sprite.setPosition(topLeft);
        // 15.5: lift scale rides geometry; entrance fade rides alpha, so a
        // dragged piece stays full while the rest fades in.
        sprite.setColor(sf::Color(255, 255, 255,
            static_cast<std::uint8_t>(255.f * opacity)));
        window.draw(sprite);
    } else {
        static const char pieceLetters[] = { 'P', 'N', 'B', 'R', 'Q', 'K' };
        unsigned int letterSize = static_cast<unsigned int>(squareSize_ * 0.5f);
        if (letterSize < 12) letterSize = 12;
        ui::ScaledText letter(font,
                        std::string(1, pieceLetters[static_cast<int>(piece.type)]),
                        letterSize);
        sf::Color letterColor = piece.color == Color::White
            ? sf::Color(240, 240, 240) : sf::Color(40, 40, 40);
        letterColor.a = static_cast<std::uint8_t>(letterColor.a * opacity);
        letter.setFillColor(letterColor);
        auto lb = letter.getLocalBounds();
        letter.setPosition({
            topLeft.x + (scaledSize - lb.size.x) / 2.f - lb.position.x,
            topLeft.y + (scaledSize - lb.size.y) / 2.f - lb.position.y
        });
        letter.draw(window);
    }
}

void BoardView::drawSquares(sf::RenderWindow& window) const
{
    sf::RectangleShape sq({ squareSize_, squareSize_ });

    for (int file = 0; file < 8; ++file) {
        for (int rank = 0; rank < 8; ++rank) {
            bool light = (file + rank) % 2 != 0;
            sq.setPosition(squareToPixel(file, rank));
            sq.setFillColor(light ? colors_.light : colors_.dark);
            window.draw(sq);
        }
    }
}

void BoardView::drawSquareTint(sf::RenderWindow& window, int file, int rank,
                                sf::Color color) const
{
    sf::RectangleShape sq({ squareSize_, squareSize_ });
    sq.setPosition(squareToPixel(file, rank));
    sq.setFillColor(color);
    window.draw(sq);
}

void BoardView::drawHighlights(sf::RenderWindow& window, const HighlightState& hl,
                                const Board& board) const
{
    // 15.5 hover wash first, so every other highlight paints over it.
    if (hl.hoverSquare)
        drawSquareTint(window, hl.hoverSquare->first, hl.hoverSquare->second,
                       ui::board::hoverSquare);

    if (hl.lastMoveFrom)
        drawSquareTint(window, hl.lastMoveFrom->first, hl.lastMoveFrom->second,
                       sf::Color(255, 255, 0, 80));
    if (hl.lastMoveTo)
        drawSquareTint(window, hl.lastMoveTo->first, hl.lastMoveTo->second,
                       sf::Color(255, 255, 0, 80));

    if (hl.selectedSquare)
        drawSquareTint(window, hl.selectedSquare->first, hl.selectedSquare->second,
                       sf::Color(0, 120, 215, 100));

    if (hl.cursorSquare)
        drawSquareTint(window, hl.cursorSquare->first, hl.cursorSquare->second,
                       sf::Color(255, 255, 255, 40));

    if (hl.checkSquare)
        drawSquareTint(window, hl.checkSquare->first, hl.checkSquare->second,
                       sf::Color(255, 0, 0, 100));

    if (hl.premoveFrom)
        drawSquareTint(window, hl.premoveFrom->first, hl.premoveFrom->second,
                       sf::Color(0, 170, 200, 70));
    if (hl.premoveTo)
        drawSquareTint(window, hl.premoveTo->first, hl.premoveTo->second,
                       sf::Color(0, 170, 200, 70));

    float dotRadius = squareSize_ * 0.15f;
    float ringRadius = squareSize_ * 0.40f;
    float ringThickness = squareSize_ * 0.08f;

    for (auto& [file, rank] : hl.legalMoveTargets) {
        auto pos = squareToPixel(file, rank);
        float cx = pos.x + squareSize_ / 2.f;
        float cy = pos.y + squareSize_ / 2.f;

        Piece target = board.pieceAt(squareOf(file, rank));
        bool isCapture = !target.isNone()
            || (board.enPassantSquare() == squareOf(file, rank));

        if (isCapture) {
            sf::CircleShape ring(ringRadius);
            ring.setFillColor(sf::Color::Transparent);
            ring.setOutlineColor(sf::Color(0, 0, 0, 60));
            ring.setOutlineThickness(ringThickness);
            ring.setOrigin({ ringRadius, ringRadius });
            ring.setPosition({ cx, cy });
            window.draw(ring);
        } else {
            sf::CircleShape dot(dotRadius);
            dot.setFillColor(sf::Color(0, 0, 0, 60));
            dot.setOrigin({ dotRadius, dotRadius });
            dot.setPosition({ cx, cy });
            window.draw(dot);
        }
    }
}

void BoardView::drawLabels(sf::RenderWindow& window, const sf::Font& font) const
{
    if (!showCoordinates_) return;

    const char files[] = "abcdefgh";
    const char ranks[] = "12345678";

    if (coordsStyle_ == CoordinateStyle::Inside) {
        // 14.4 chess.com-like prominence: bigger glyphs sitting inside
        // the squares — file letters bottom-center of the bottom rank,
        // rank numbers center-left of the a-file column.
        unsigned int fontSize = static_cast<unsigned int>(squareSize_ * 0.28f);
        if (fontSize < 11) fontSize = 11;

        for (int i = 0; i < 8; ++i) {
            int file = flipped_ ? (7 - i) : i;
            int rank = flipped_ ? (7 - i) : i;

            {
                int rank0 = flipped_ ? 7 : 0;
                bool light = (file + rank0) % 2 != 0;
                auto pos = squareToPixel(file, rank0);
                ui::ScaledText text(font, std::string(1, files[file]), fontSize);
                text.setFillColor(labelColorFor(light ? colors_.light : colors_.dark));
                const auto b = text.getLocalBounds();
                text.setPosition({
                    pos.x + (squareSize_ - b.size.x) * 0.5f - b.position.x,
                    pos.y + squareSize_ - b.size.y - squareSize_ * 0.06f
                        - b.position.y,
                });
                text.draw(window);
            }

            {
                int file0 = flipped_ ? 7 : 0;
                bool light = (file0 + rank) % 2 != 0;
                auto pos = squareToPixel(file0, rank);
                ui::ScaledText text(font, std::string(1, ranks[rank]), fontSize);
                text.setFillColor(labelColorFor(light ? colors_.light : colors_.dark));
                const auto b = text.getLocalBounds();
                text.setPosition({
                    pos.x + squareSize_ * 0.09f - b.position.x,
                    pos.y + (squareSize_ - b.size.y) * 0.5f - b.position.y,
                });
                text.draw(window);
            }
        }
        return;
    }

    // Corner style (pre-14.4 rendering): tiny labels at the square edges.
    unsigned int fontSize = static_cast<unsigned int>(squareSize_ * 0.2f);
    if (fontSize < 10) fontSize = 10;

    for (int i = 0; i < 8; ++i) {
        int file = flipped_ ? (7 - i) : i;
        int rank = flipped_ ? (7 - i) : i;

        {
            int rank0 = flipped_ ? 7 : 0;
            bool light = (file + rank0) % 2 != 0;
            auto pos = squareToPixel(file, rank0);
            ui::ScaledText text(font, std::string(1, files[file]), fontSize);
            text.setFillColor(labelColorFor(light ? colors_.light : colors_.dark));
            text.setPosition({
                pos.x + squareSize_ - text.getGlobalBounds().size.x - 2.f,
                pos.y + squareSize_ - text.getGlobalBounds().size.y - 1.f
            });
            text.draw(window);
        }

        {
            int file0 = flipped_ ? 7 : 0;
            bool light = (file0 + rank) % 2 != 0;
            auto pos = squareToPixel(file0, rank);
            ui::ScaledText text(font, std::string(1, ranks[rank]), fontSize);
            text.setFillColor(labelColorFor(light ? colors_.light : colors_.dark));
            text.setPosition({ pos.x + 2.f, pos.y + 1.f });
            text.draw(window);
        }
    }
}

void BoardView::drawPieces(sf::RenderWindow& window, const sf::Font& font,
                           const Board& board, const App& app,
                           const MoveAnimator* anim,
                           float pieceOpacity) const
{
    if (pieceOpacity <= 0.f) return; // 15.5 entrance not started

    float pieceSize = squareSize_ * 0.8f;
    float offset = (squareSize_ - pieceSize) / 2.f;

    unsigned int letterSize = static_cast<unsigned int>(squareSize_ * 0.5f);
    if (letterSize < 12) letterSize = 12;

    const char pieceLetters[] = { 'P', 'N', 'B', 'R', 'Q', 'K' };

    const bool animating = anim && anim->active() && !anim->empty();

    auto animDestinationHolds = [&](int file, int rank) {
        if (!animating) return false;
        for (const auto& step : anim->steps()) {
            if (static_cast<int>(chess::fileOf(step.to)) == file &&
                static_cast<int>(chess::rankOf(step.to)) == rank)
                return true;
        }
        return false;
    };

    for (int file = 0; file < 8; ++file) {
        for (int rank = 0; rank < 8; ++rank) {
            if (animDestinationHolds(file, rank)) continue;

            Piece piece = board.pieceAt(squareOf(file, rank));
            if (piece.isNone()) continue;

            auto pos = squareToPixel(file, rank);

            if (app.piecesLoaded()) {
                const auto& tex = app.pieceTexture(piece.color, piece.type);
                sf::Sprite sprite(tex);
                float pieceScale = pieceSize / static_cast<float>(tex.getSize().x);
                sprite.setScale({ pieceScale, pieceScale });
                sprite.setPosition({ pos.x + offset, pos.y + offset });
                sprite.setColor(sf::Color(255, 255, 255,
                    static_cast<std::uint8_t>(255.f * pieceOpacity)));
                window.draw(sprite);
            } else {
                bool lightSquare = (file + rank) % 2 != 0;
                ui::ScaledText letter(font, std::string(1, pieceLetters[static_cast<int>(piece.type)]), letterSize);
                sf::Color letterColor = piece.color == Color::White
                    ? (lightSquare ? sf::Color(80, 80, 80) : sf::Color(240, 240, 240))
                    : (lightSquare ? sf::Color(40, 40, 40) : sf::Color(200, 200, 200));
                letterColor.a = static_cast<std::uint8_t>(letterColor.a * pieceOpacity);
                letter.setFillColor(letterColor);
                auto lb = letter.getGlobalBounds();
                letter.setPosition({
                    pos.x + (squareSize_ - lb.size.x) / 2.f - lb.position.x,
                    pos.y + (squareSize_ - lb.size.y) / 2.f - lb.position.y
                });
                letter.draw(window);
            }
        }
    }

    if (!animating) return;

    const float p = anim->progress();
    for (const auto& step : anim->steps()) {
        const sf::Vector2f fromCenter =
            squareCenter(static_cast<int>(chess::fileOf(step.from)),
                         static_cast<int>(chess::rankOf(step.from)));
        const sf::Vector2f toCenter =
            squareCenter(static_cast<int>(chess::fileOf(step.to)),
                         static_cast<int>(chess::rankOf(step.to)));
        const sf::Vector2f pos =
            fromCenter + p * (toCenter - fromCenter);
        drawPieceAtCenter(window, font, step.piece, pos, app, 1.f, pieceOpacity);
    }
}

} // namespace chess::client
