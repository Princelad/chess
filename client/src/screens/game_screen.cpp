#include "game_screen.h"

#include "entrance.h"
#include "eval_harness.h"
#include "motion.h"
#include "move_quality.h"
#include "ui/rounded_rect.h"
#include "ui/strings.h"
#include "ui/text.h"
#include "ui/theme.h"
#include "ui/rounded_rect.h"
#include "game_over_screen.h"
#include "keyboard.h"
#include "profile_screen.h"
#include "ui_helpers.h"
#include "widgets/layout.h"

#include <chess/movegen.h>
#include <chess/san.h>
#include <chess/net/messages.h>

#include <algorithm>
#include <ctime>

namespace chess::client {

using ui::strings::tr;
using ui::strings::format;

namespace {
// Reconnect loop timings (11.2): one retry per second, at most ~30 s of
// trying — the server side grace is as long, so an unresponsive server
// window naturally outlives the token's validity.
constexpr float ReconnectRetrySeconds = 1.f;
constexpr float ReconnectGiveUpSeconds = 30.f;
constexpr std::size_t MaxChatLog = 50;
constexpr std::size_t MaxChatInput = 200;

// 18.4 TV: the final result a watcher sees, worded like the game-over
// screen but compressed to one HUD status line.
std::string spectatorResultText(chess::net::GameResult result,
                                chess::net::GameOverReason reason)
{
    std::string resultStr = tr("Unknown");
    switch (result) {
        case chess::net::GameResult::WhiteWins: resultStr = tr("White wins"); break;
        case chess::net::GameResult::BlackWins: resultStr = tr("Black wins"); break;
        case chess::net::GameResult::Draw: resultStr = tr("Draw"); break;
        case chess::net::GameResult::Resignation: resultStr = tr("Resignation"); break;
        case chess::net::GameResult::Abort: return tr("Game aborted");
        default: break;
    }
    std::string reasonStr = tr("Unknown");
    switch (reason) {
        case chess::net::GameOverReason::Checkmate: reasonStr = tr("Checkmate"); break;
        case chess::net::GameOverReason::Stalemate: reasonStr = tr("Stalemate"); break;
        case chess::net::GameOverReason::FiftyMove: reasonStr = tr("Fifty-move rule"); break;
        case chess::net::GameOverReason::Repetition: reasonStr = tr("Threefold repetition"); break;
        case chess::net::GameOverReason::InsufficientMaterial: reasonStr = tr("Insufficient material"); break;
        case chess::net::GameOverReason::Resignation: reasonStr = tr("Resignation"); break;
        case chess::net::GameOverReason::Disconnection: reasonStr = tr("Disconnection"); break;
        case chess::net::GameOverReason::Abort: reasonStr = tr("Aborted"); break;
        case chess::net::GameOverReason::AgreedDraw: reasonStr = tr("Draw by agreement"); break;
        case chess::net::GameOverReason::Timeout: reasonStr = tr("Won on time"); break;
        case chess::net::GameOverReason::KingToCenter: reasonStr = tr("King reached the centre"); break;
        case chess::net::GameOverReason::ThreeChecks: reasonStr = tr("Three checks"); break;
        case chess::net::GameOverReason::AntichessWin: reasonStr = tr("No material left"); break;
        case chess::net::GameOverReason::VariantDraw: reasonStr = tr("Variant draw"); break;
        default: break;
    }
    if (result == chess::net::GameResult::Draw) return reasonStr;
    return format("{0} - {1}", {reasonStr, resultStr});
}
}

GameScreen::GameScreen(App& app, Color myColor, const std::string& opponentName,
                       std::optional<std::pair<double, double>> opponentRating,
                       bool rated, const std::string& timeControl,
                       const std::string& resumeToken,
                       const std::string& startFen,
                       bool arena, bool spectator, int arenaRounds,
                       const std::string& variant)
    : app_(app)
    , myColor_(myColor)
    , boardView_(static_cast<float>(App::WindowWidth),
                 static_cast<float>(App::WindowHeight),
                 myColor,
                 app.boardTheme(),
                 app.showCoordinates(),
                 app.coordinateStyle())
    , panelLayout_(layout::composeBoardLayout(
          app.canvasWidth(), static_cast<float>(App::WindowHeight), boardView_,
          layout::BoardLayoutOptions{true, false, true}))
    , hud_(app_, panelLayout_)
    , myTurn_(myColor == Color::White)
    , opponentName_(opponentName)
    , opponentRating_(std::move(opponentRating))
    , rated_(rated)
    , spectator_(spectator)
    , resumeToken_(resumeToken)
    , startFen_(startFen)
    , variant_(chess::variantFromTag(variant).value_or(chess::Variant::Standard))
    , arena_(arena)
    , arenaRounds_(arenaRounds)
{
    // 15.5 board entrance: opt-in config key (default off). Armed only
    // here — resume/takeback rebuilds never replay the fade.
    if (motion::entranceEnabled(app_.config()))
        entranceSec_ = 0.f;

    // 12.1: a Chess960 welcome carries the Start Position the server rolled
    // at pairing; empty = standard start, junk = fall back (never crash).
    hud_.setGame(startBoard(), {}, {});
    hud_.setInfo(opponentName_, myColor_, myTurn_, gameOver_);
    hud_.setPocketMode(variant_ == chess::Variant::Crazyhouse);
    refreshRatingsHud();

    // Prime the clocks from the agreed time control (11.1): the server
    // starts White's clock at match creation, so both displays begin at
    // base time; each ServerMoveMsg re-syncs real authority afterwards.
    // Audit 2.5: prime BOTH sides — priming only White left the other
    // card reading 0:00.0 until the first move's sync.
    timeControl_ = timeControl;
    const auto tc = chess::net::parseTimeControl(timeControl_);
    if (!tc.unlimited)
        hud_.syncClocks(tc.baseSeconds * 60000, tc.baseSeconds * 60000,
                        Color::White);

    chatInput_.setMaxLength(MaxChatInput);
    // Chat accepts full Unicode (audit); names/hosts stay ASCII server-side.
    chatInput_.setInputMode(InputMode::Utf8);
    chatInput_.setPlaceholder(tr("Type a message..."));
    chatInput_.setOnCommit([this] {
        sendChat();
        chatInput_.setFocused(false);
    });

    autoQueenCheck_.setOnToggle([this](bool checked) {
        app_.setAutoQueen(checked);
    });

    chatLabel_.setText(tr("Chat:"));
    chatLabel_.setFontSize(14);
    chatLabel_.setColor(ui::pal::textMuted);

    // 15.4 quick-message chips: canned greetings above the input. Zero
    // protocol surface — each is an ordinary ChatMsg ride (sendQuickChat).
    const std::string chips[] = {
        tr("Good luck"), tr("Good game"), tr("Thanx for the game") };
    for (int i = 0; i < 3; ++i) {
        chatChips_[i].setLabel(chips[i]);
        ui::ButtonStyle chip = ui::buttonSubtle();
        chip.textSize = ui::type::Small;
        chatChips_[i].setStyle(chip);
        const std::string phrase = chips[i];
        chatChips_[i].setOnClick([this, phrase] { sendQuickChat(phrase); });
    }

    promptLabel_.setFontSize(14);
    promptLabel_.setColor(ui::pal::warn);

    resignBtn_.setLabel(tr("Resign"));
    resignBtn_.setIcon(ui::icons::IconKind::Flag);
    resignBtn_.setStyle(ui::buttonDanger());
    resignBtn_.setOnClick([this] {
        if (gameOver_) return;
        if (!app_.connection().send(chess::net::ResignMsg{}))
            hud_.setStatus(tr("Connection lost - resign not sent"), 3.f);
    });

    offerDrawBtn_.setLabel(tr("Draw"));
    offerDrawBtn_.setIcon(ui::icons::IconKind::HandDraw);
    offerDrawBtn_.setStyle(ui::buttonSecondary());
    offerDrawBtn_.setOnClick([this] {
        if (gameOver_) return;
        if (!app_.connection().send(chess::net::DrawOfferMsg{})) {
            hud_.setStatus(tr("Connection lost - offer not sent"), 3.f);
            return;
        }
        addSystemChat(tr("Draw offer sent"));
    });

    declineBtn_.setLabel(tr("Decline"));
    declineBtn_.setStyle(ui::buttonDanger());
    declineBtn_.setOnClick([this] {
        if (offer::showsDraw(offerPrompt_)) {
            if (!app_.connection().send(chess::net::DrawDeclineMsg{})) {
                hud_.setStatus(tr("Connection lost - not sent"), 3.f);
                return;
            }
            settleOfferPrompt(offer::Event::DrawDeclined);
            addSystemChat(tr("Draw declined"));
        } else if (offer::showsTakeback(offerPrompt_)) {
            if (!app_.connection().send(chess::net::TakebackDeclineMsg{})) {
                hud_.setStatus(tr("Connection lost - not sent"), 3.f);
                return;
            }
            settleOfferPrompt(offer::Event::TakebackDeclined);
            addSystemChat(tr("Takeback declined"));
        }
    });

    acceptBtn_.setLabel(tr("Accept"));
    acceptBtn_.setStyle(ui::buttonPrimary());
    acceptBtn_.setOnClick([this] {
        if (offer::showsDraw(offerPrompt_)) {
            if (!app_.connection().send(chess::net::DrawAcceptMsg{})) {
                hud_.setStatus(tr("Connection lost - not sent"), 3.f);
                return;
            }
            settleOfferPrompt(offer::Event::DrawDeclined);
        } else if (offer::showsTakeback(offerPrompt_)) {
            if (!app_.connection().send(chess::net::TakebackAcceptMsg{})) {
                hud_.setStatus(tr("Connection lost - not sent"), 3.f);
                return;
            }
            settleOfferPrompt(offer::Event::TakebackDeclined);
        }
    });

    takebackBtn_.setLabel(tr("Takeback"));
    takebackBtn_.setStyle(ui::buttonSecondary());    takebackBtn_.setOnClick([this] {
        if (gameOver_) return;
        if (!app_.connection().send(chess::net::TakebackRequestMsg{})) {
            hud_.setStatus(tr("Connection lost - request not sent"), 3.f);
            return;
        }
        addSystemChat(tr("Takeback requested"));
    });

    // Spectator mode (12.4): the action buttons give way to one Leave
    // button; the chat input is disabled (watchers may not talk). 18.4 TV
    // adds a Next-game hop once the watched game ends.
    leaveBtn_.setLabel(tr("Leave"));
    leaveBtn_.setIcon(ui::icons::IconKind::ArrowBack);
    leaveBtn_.setStyle(ui::buttonSecondary());
    leaveBtn_.setOnClick([this] { leaveWatch(); });

    nextGameBtn_.setLabel(tr("Next game"));
    nextGameBtn_.setStyle(ui::buttonPrimary());
    nextGameBtn_.setOnClick([this] { watchNextGame(); });

    if (spectator_) {
        chatInput_.setEnabled(false);
        chatInput_.setPlaceholder(tr("Spectators can't chat"));
    }

    layoutPanel();
}

// The spectator view (12.4): a White-oriented read-only window on the live
// game. Delegation wires all the widgets; the snapshot then paints names,
// clocks and the SAN chain.
GameScreen::GameScreen(App& app, const chess::net::SpectateStateMsg& snapshot)
    : GameScreen(app, Color::White, snapshot.blackName,
                 std::make_pair(snapshot.blackRating, snapshot.blackDeviation),
                 false, snapshot.timeControl, {}, snapshot.startFen, false,
                 true, 0, snapshot.variant)
{
    applySpectateState(snapshot);
}

void GameScreen::applySpectateState(const chess::net::SpectateStateMsg& msg)
{
    spectator_ = true;
    whiteName_ = msg.whiteName;
    spectatorCount_ = msg.spectators;
    opponentName_ = msg.blackName;
    opponentRating_ = std::make_pair(msg.blackRating, msg.blackDeviation);
    rated_ = false;
    timeControl_ = msg.timeControl;
    // Chess960 watchers must chain from the game's rolled Start Position —
    // the connect-flow spectator ctor passes an empty FEN, so the snapshot
    // is the only place the SP can come from.
    startFen_ = msg.startFen;
    variant_ = chess::variantFromTag(msg.variant)
        .value_or(chess::Variant::Standard);
    // TV "Next game" can switch variants on this same screen, so the pocket
    // strip has to follow the variant here too (the ctor only set it once).
    hud_.setPocketMode(variant_ == chess::Variant::Crazyhouse);
    hud_.setVariantLabel(variant_ == chess::Variant::Standard
            ? std::string()
            : tr(std::string(chess::variantDisplayName(variant_))));

    hud_.setSpectatorMode(true);
    hud_.setSpectatorNames(msg.whiteName, msg.blackName);
    hud_.setWatcherCount(msg.spectators);
    hud_.setWatcherNames(msg.spectatorNames);
    // localRating_ renders the WHITE card's suffix and opponentRating_ the
    // BLACK one — with the White orientation both land on the right seat,
    // so the player-flow refreshRatingsHud is deliberately NOT called.
    hud_.setRatings(std::make_pair(msg.whiteRating, msg.whiteDeviation),
                    std::make_pair(msg.blackRating, msg.blackDeviation));

    // The live chain: identical SAN replay to applyResume (12.4), from the
    // game's own Start Position rather than the snapshot FEN.
    Board board = startBoard();
    std::vector<chess::Move> moves;
    moves.reserve(msg.sans.size());
    for (const auto& san : msg.sans) {
        auto mv = chess::san::fromSan(board, san);
        if (!mv.has_value())
            break;
        moves.push_back(*mv);
        board.makeMove(*mv);
    }
    hud_.setGame(startBoard(), moves, msg.sans);
    hud_.navigator().goEnd(); // the live position, not ply zero

    // 16.4 chip layer: cached-only — the spectate view colors its move list
    // when a report for this game identity was already computed elsewhere
    // (never spawns an engine from a watch session). Audit 3.8: the key's
    // FEN half must be the concrete start board's FEN — a standard-start
    // game's startFen_ is EMPTY and the empty-vs-FEN keys never matched
    // the Report/Analysis screens' keys, so chips silently never showed.
    const EvalKey key = evalKeyFor(0, startBoard().toFen(), msg.sans);
    EvalHarness& harness = app_.evalHarness();
    if (harness.progress(key).state == EvalState::Done) {
        if (auto report = harness.report(key)) {
            hud_.navigator().setClassLayer(quality::classLayerFor(
                *report, startBoard(), moves, msg.sans,
                quality::bookPlies(msg.sans)));
        }
    }

    // Any staged interaction state from construction is stale by definition.
    anim_.cancel();
    hl_.selectedSquare.reset();
    hl_.legalMoveTargets.clear();
    selectedPocket_.reset();
    dragFrom_.reset();
    dragPocket_.reset();
    rightPress_.reset();
    promo_.reset();
    premove_.reset();
    keyCursor_ = {4, 4};
    annotations_.clear();
    gameOver_ = false;
    spectatorFinished_ = false;
    nextGameBtn_.setRect(panelLayout_.actionRect(1, 96.f));
    leaveBtn_.setRect(panelLayout_.actionRect(0, 96.f));
    myTurn_ = false; // a watcher never has the move
    hud_.setInfo(opponentName_, myColor_, myTurn_, gameOver_);
    hud_.setGameOver(false);
    hud_.syncClocks(msg.whiteRemainingMs, msg.blackRemainingMs,
                    board.sideToMove());
    hud_.setStatus(format("Watching {0} vs {1}", {whiteName_, opponentName_}), 4.f);
}

void GameScreen::leaveWatch()
{
    // Release the watch (its count relays on the next move), drop the
    // browse-only link and go home (audit 9.3: egress is goHome(), never
    // a hard-wired screen).
    if (app_.connection().state() == ConnectionState::Connected)
        app_.connection().spectateStop();
    app_.connection().disconnect();
    app_.goHome();
}

void GameScreen::watchNextGame()
{
    // 18.4: hop the stands to the next highest-rated live game. The
    // incoming snapshot rebuilds this screen in place; "No games in
    // progress" just lands in the status line over the final board.
    if (app_.connection().state() != ConnectionState::Connected) {
        hud_.setStatus(tr("Connection lost"), 2.f);
        return;
    }
    app_.connection().spectate("");
    hud_.setStatus(tr("Looking for a game..."), 3.f);
}

void GameScreen::relayout()
{
    panelLayout_ = layout::composeBoardLayout(
        app_.canvasWidth(), static_cast<float>(App::WindowHeight), boardView_,
        layout::BoardLayoutOptions{true, false, true});
    hud_.relayout(panelLayout_);
    layoutPanel();
}

void GameScreen::layoutPanel()
{
    // 15.1: the composer owns the geometry — the screen only places its
    // widgets into the shared rows. The three action buttons keep the
    // roomier 96/6 pitch; the accept/decline prompt pair keeps 90/8.
    resignBtn_.setRect(panelLayout_.actionRect(0, 96.f));

    offerDrawBtn_.setRect(panelLayout_.actionRect(1, 96.f));

    takebackBtn_.setRect(panelLayout_.actionRect(2, 96.f));

    // The spectator leave button takes the first slot (12.4); Next game
    // sits beside it in TV mode.
    leaveBtn_.setRect(panelLayout_.actionRect(0, 96.f));
    nextGameBtn_.setRect(panelLayout_.actionRect(1, 96.f));

    declineBtn_.setRect(panelLayout_.actionRect(0, 90.f, 8.f));
    acceptBtn_.setRect(panelLayout_.actionRect(1, 90.f, 8.f));

    chatLabel_.setPosition({panelLayout_.panelX, panelLayout_.chatLabelY});
    chatLogBg_.setRect(panelLayout_.chatPanel);
    chatLogBg_.setFill(ui::pal::bgDeep);
    chatLogBg_.setOutline(ui::pal::bgElevated);

    // 15.4 chips: fixed-width split of the composed chip row — the wide
    // phrase ("Thanx for the game") takes the third slot.
    constexpr std::array<float, 3> chipW = { 84.f, 88.f, 132.f };
    constexpr float chipGap = 4.f;
    float chipX = panelLayout_.chipRow.position.x;
    for (int i = 0; i < 3; ++i) {
        chatChips_[i].setRect(sf::FloatRect(
            sf::Vector2f(chipX, panelLayout_.chipRow.position.y),
            sf::Vector2f(chipW[i], panelLayout_.chipRow.size.y)));
        chipX += chipW[i] + chipGap;
        chatChips_[i].setEnabled(!spectator_);
    }

    chatInput_.setRect(panelLayout_.chatInput);
}

void GameScreen::selectPiece(int file, int rank)
{
    hl_.selectedSquare = { file, rank };
    hl_.legalMoveTargets.clear();
    Square from = squareOf(file, rank);
    auto moves = chess::generateLegalMoves(hud_.navigator().finalBoard());
    for (const auto& m : moves) {
        if (m.from == from) {
            hl_.legalMoveTargets.push_back({
                static_cast<int>(chess::fileOf(m.to)),
                static_cast<int>(chess::rankOf(m.to))
            });
        }
    }
}

void GameScreen::selectPocket(chess::PieceType type)
{
    hl_.selectedSquare.reset();
    hl_.legalMoveTargets.clear();
    selectedPocket_ = type;
    const Board& live = hud_.navigator().finalBoard();
    for (const auto& m : chess::generateLegalMoves(live)) {
        if (m.isDrop() && m.promotion == type)
            hl_.legalMoveTargets.push_back({
                static_cast<int>(chess::fileOf(m.to)),
                static_cast<int>(chess::rankOf(m.to)) });
    }
}

std::optional<chess::PieceType> GameScreen::pocketAt(sf::Vector2f local)
{
    if (spectator_) return std::nullopt;
    const Board& shown = hud_.navigator().board();
    for (int i = 0; i < kPocketKinds; ++i) {
        if (!pocketSlot(panelLayout_.localCard, i).contains(local)) continue;
        const auto type = static_cast<chess::PieceType>(i);
        if (shown.pocketCount(myColor_, type) <= 0) return std::nullopt;
        return type;
    }
    return std::nullopt;
}

void GameScreen::drawPockets(sf::RenderWindow& window)
{
    if (variant_ != chess::Variant::Crazyhouse) return;
    const Board& shown = hud_.navigator().board();
    auto& font = app_.font();

    const std::array<std::pair<Color, const sf::FloatRect*>, 2> seats = {{
        { chess::opposite(myColor_), &panelLayout_.opponentCard },
        { myColor_, &panelLayout_.localCard },
    } };
    for (const auto& seat : seats) {
        // The strip sits on the card's captured row; a card-coloured plate
        // behind it keeps captured glyphs from bleeding in from the left.
        bool any = false;
        for (int i = 0; i < kPocketKinds && !any; ++i)
            any = shown.pocketCount(seat.first,
                    static_cast<chess::PieceType>(i)) > 0;
        if (any) {
            const sf::FloatRect first = pocketSlot(*seat.second, 0);
            const sf::FloatRect last = pocketSlot(*seat.second, kPocketKinds - 1);
            sf::RectangleShape plate({ last.position.x + last.size.x
                                           - first.position.x + 4.f,
                                       first.size.y + 2.f });
            plate.setPosition({ first.position.x - 2.f, first.position.y - 1.f });
            plate.setFillColor(ui::pal::bgCard);
            window.draw(plate);
        }
        for (int i = 0; i < kPocketKinds; ++i) {
            const auto type = static_cast<chess::PieceType>(i);
            const int count = shown.pocketCount(seat.first, type);
            if (count <= 0) continue;
            const sf::FloatRect slot = pocketSlot(*seat.second, i);
            if (seat.first == myColor_ && selectedPocket_
                && *selectedPocket_ == type) {
                sf::RectangleShape tint(slot.size);
                tint.setPosition(slot.position);
                tint.setFillColor(ui::pal::selectionBlue);
                window.draw(tint);
            }
            const sf::Texture& tex = app_.pieceTexture(seat.first, type);
            const auto texSize = tex.getSize();
            if (texSize.x > 0 && texSize.y > 0) {
                sf::Sprite sprite(tex);
                const float scale = slot.size.x / static_cast<float>(texSize.x);
                sprite.setScale({ scale, scale });
                sprite.setPosition(slot.position);
                window.draw(sprite);
            }
            if (count > 1) {
                ui::ScaledText label(font, std::to_string(count), 11);
                label.setFillColor(ui::pal::textBright);
                label.setPosition({ slot.position.x + slot.size.x - 8.f,
                                    slot.position.y + slot.size.y - 13.f });
                label.draw(window);
            }
        }
    }
}

void GameScreen::trySendMove(int targetFile, int targetRank)
{
    if (gameOver_) return;
    // Crazyhouse drop: the selected pocket piece lands on an empty square.
    if (selectedPocket_) {
        if (!myTurn_) {
            hud_.setStatus(tr("Pockets wait for your turn"), 2.f);
            return;
        }
        const Board& live = hud_.navigator().finalBoard();
        if (auto drop = findDropMove(live, *selectedPocket_, targetFile,
                                     targetRank)) {
            commitMove(*drop);
            return;
        }
        hud_.setStatus(tr("Illegal drop"), 2.f);
        deselect();
        return;
    }
    // Not our turn yet: the move is queued as a premove and auto-sends the
    // moment the echoed response makes it legal (11.4).
    if (!myTurn_) {
        queuePremove(hl_.selectedSquare->first, hl_.selectedSquare->second,
                     targetFile, targetRank);
        return;
    }

    const Board& live = hud_.navigator().finalBoard();
    Square from = squareOf(hl_.selectedSquare->first, hl_.selectedSquare->second);
    Square to = squareOf(targetFile, targetRank);

    auto moves = chess::generateLegalMoves(live);
    const chess::Move* found = nullptr;
    std::vector<chess::Move> promos;
    for (const auto& m : moves) {
        if (m.from == from && m.to == to) {
            found = &m;
            if (m.isPromotion()) promos.push_back(m);
        }
    }

    if (!found) {
        hud_.setStatus(tr("Illegal move"), 2.0f);
        deselect();
        return;
    }

    if (found->isPromotion()) {
        // Auto-queen ON commits the queen directly; OFF opens the picker.
        if (app_.autoQueen()) {
            if (auto qm = autoQueenMove(promos)) {
                commitMove(*qm);
                return;
            }
        }
        buildPromotion(hl_.selectedSquare->first, hl_.selectedSquare->second,
                       targetFile, targetRank);
        return;
    }

    commitMove(*found);
}

void GameScreen::buildPromotion(int fromFile, int fromRank, int toFile, int toRank)
{
    PromotionState ps;
    ps.fromFile = fromFile;
    ps.fromRank = fromRank;
    ps.toFile = toFile;
    ps.toRank = toRank;

    const Board& live = hud_.navigator().finalBoard();
    Square from = squareOf(ps.fromFile, ps.fromRank);
    Square to = squareOf(ps.toFile, ps.toRank);
    auto moves = chess::generateLegalMoves(live);
    for (const auto& m : moves) {
        if (m.from == from && m.to == to && m.isPromotion())
            ps.candidates.push_back(m);
    }
    promo_ = std::move(ps);
    promoHover_ = -1;
}

void GameScreen::deselect()
{
    hl_.selectedSquare.reset();
    hl_.legalMoveTargets.clear();
    selectedPocket_.reset();
}

// Queues the opponent-waiting move (11.4). The latest attempt replaces any
// earlier premove — a single slot; right-click/Esc cancel it (see below).
void GameScreen::queuePremove(int fromFile, int fromRank, int toFile, int toRank)
{
    premove_ = Premove{fromFile, fromRank, toFile, toRank};
    deselect();
}

// Flushes the queued premove after the opponent's move has been applied.
// Resolution is pure legality: whatever legal move matches the queued
// from/to goes out as a plain MoveMsg (captured, castled, en passant),
// a promotion frame sends the queen pre-move. Anything else — an empty
// "capture" square, a blocked/pinned path, a landing on an own piece —
// is dropped with a status line. Both states lose the queue.
void GameScreen::flushPremove()
{
    if (!premove_)
        return;
    const Premove queued = *premove_;
    premove_.reset();
    if (!myTurn_ || gameOver_)
        return;

    auto resolved = resolvePremove(hud_.navigator().finalBoard(), queued);
    if (resolved.has_value()) {
        hud_.setStatus(tr("Premove played"), 1.5f);
        commitMove(*resolved);
    } else {
        hud_.setStatus(tr("Premove illegal"), 2.f);
        deselect();
    }
}

void GameScreen::syncViewHighlights()
{
    const Board& shown = hud_.navigator().board();
    hl_.hoverSquare = boardView_.pixelToSquare(cursor_);
    hl_.lastMoveFrom = hud_.navigator().lastMoveFrom();
    hl_.lastMoveTo = hud_.navigator().lastMoveTo();
    hl_.cursorSquare = keyCursor_;
    Color stm = shown.sideToMove();
    hl_.checkSquare = chess::inCheck(shown, stm)
        ? findKingSquare(shown, stm)
        : std::optional<std::pair<int, int>>{};
    hl_.premoveFrom = premove_.has_value()
        ? std::optional<std::pair<int, int>>{ {
              premove_->fromFile, premove_->fromRank } }
        : std::nullopt;
    hl_.premoveTo = premove_.has_value()
        ? std::optional<std::pair<int, int>>{ {
              premove_->toFile, premove_->toRank } }
        : std::nullopt;
}

void GameScreen::commitMove(const chess::Move& m)
{
    std::string san = chess::san::toSan(hud_.navigator().finalBoard(), m);
    // Audit 2.11: a move committed during a drop is silently lost (the
    // server never got it) while the UI claimed "opponent thinking".
    // Surface it; the reconnect flow restores the truth.
    if (!app_.connection().send(chess::net::MoveMsg{san})) {
        hud_.setStatus(tr("Connection lost - move not sent"), 3.f);
        return;
    }
    myTurn_ = false;
    hud_.setInfo(opponentName_, myColor_, myTurn_, gameOver_);
    deselect();
}

void GameScreen::sendPromotionMove(chess::PieceType type)
{
    if (!promo_ || gameOver_) return;
    for (const auto& m : promo_->candidates) {
        if (m.promotion == type) {
            promo_.reset();
            promoHover_ = -1;
            commitMove(m);
            return;
        }
    }
    promo_.reset();
    promoHover_ = -1;
    deselect();
}

void GameScreen::cancelPromotion()
{
    promo_.reset();
    promoHover_ = -1;
    deselect();
}

void GameScreen::clearBoardInput()
{
    drag_.cancel();
    dragFrom_.reset();
    dragPocket_.reset();
    rightPress_.reset();
    selectedPocket_.reset();
}

bool GameScreen::ownPieceAt(int file, int rank)
{
    Piece piece = hud_.navigator().finalBoard().pieceAt(squareOf(file, rank));
    return !piece.isNone() && piece.color == myColor_;
}

sf::FloatRect GameScreen::autoQueenRect() const
{
    // Audit 8.1: the stack may grow upward (bottom-anchored promotion) —
    // the checkbox hangs below the LOWEST cell, never below the last-index
    // one (which would cover the stack).
    const auto& cell0 = promoCell(0);
    auto last = promoCell(static_cast<int>(promo_->candidates.size()) - 1);
    float sq = boardView_.squareSize();
    const float base = std::max(cell0.pos.y, last.pos.y) + cell0.size;
    return { { cell0.pos.x, base + 3.f },
             { sq * 1.6f, 22.f } };
}

std::optional<chess::PieceType> GameScreen::promoTypeForKey(sf::Keyboard::Key key) const
{
    switch (key) {
        case sf::Keyboard::Key::Q:
        case sf::Keyboard::Key::Num1: return chess::PieceType::Queen;
        case sf::Keyboard::Key::R:
        case sf::Keyboard::Key::Num2: return chess::PieceType::Rook;
        case sf::Keyboard::Key::B:
        case sf::Keyboard::Key::Num3: return chess::PieceType::Bishop;
        case sf::Keyboard::Key::N:
        case sf::Keyboard::Key::Num4: return chess::PieceType::Knight;
        default: return std::nullopt;
    }
}

PromoCell GameScreen::promoCell(int index) const
{
    return promoStackCell(boardView_.squareSize(), boardView_.boardOrigin(),
                          boardView_.isFlipped(), promo_->toFile,
                          promo_->toRank, index);
}

void GameScreen::addChatLine(const std::string& name, const std::string& text)
{
    chatLog_.push_back(ChatEntry{name, text, std::time(nullptr)});
    if (chatLog_.size() > MaxChatLog)
        chatLog_.erase(chatLog_.begin());
}

void GameScreen::addSystemChat(const std::string& text)
{
    addChatLine("", text);
}

void GameScreen::sendChat()
{
    if (spectator_) return; // watchers may not talk (12.4)
    if (chatInput_.text().empty()) return;
    const std::string text = chatInput_.text();
    chatInput_.setText("");

    // Slash commands (11.8) stay client-local: mute bookkeeping never
    // travels to the server.
    if (auto feedback = chatRunCommand(app_.config(), text)) {
        addSystemChat(*feedback);
        return;
    }

    if (!app_.connection().send(chess::net::ChatMsg{text})) {
        hud_.setStatus(tr("Connection lost - chat not sent"), 3.f);
        return;
    }
    addChatLine(YouName(), text);
}

// 15.4: a chip is a canned line of the same kind the input sends — an
// ordinary ChatMsg plus the server-echo append. Watchers can't talk and
// the input's own guard is mirrored here.
void GameScreen::sendQuickChat(const std::string& phrase)
{
    if (spectator_ || phrase.empty()) return;
    if (!app_.connection().send(chess::net::ChatMsg{phrase})) {
        hud_.setStatus(tr("Connection lost - chat not sent"), 3.f);
        return;
    }
    addChatLine(YouName(), phrase);
}

void GameScreen::handleEvent(const sf::Event& event)
{
    if (const auto* kp = event.getIf<sf::Event::KeyPressed>()) {
        if (chatInput_.isFocused()) {
            if (kp->code == sf::Keyboard::Key::Escape) {
                chatInput_.setFocused(false);
                return;
            }
            if (chatInput_.handleEvent(*kp, {0.f, 0.f})) return;
            return;
        }

        if (kp->code == sf::Keyboard::Key::Escape) {
            if (showingHelp_) { showingHelp_ = false; return; }
            if (promo_) { cancelPromotion(); return; }
            if (spectator_) { leaveWatch(); return; } // leave the stands
            clearBoardInput();
            premove_.reset();
            deselect();
            return;
        }

        // Tier 4: the help overlay gates every other input — keys beneath
        // it must not drive the board (Enter used to select/commit an
        // invisible move while the overlay covered the screen). Escape
        // above and the Help toggle here are the only exits.
        if (showingHelp_) {
            if (keyToAction(kp->code, kp->shift) == KeyboardAction::Help)
                showingHelp_ = false;
            return;
        }

        if (promo_) {
            if (kp->code == sf::Keyboard::Key::Space) { cancelPromotion(); return; }
            if (auto t = promoTypeForKey(kp->code)) {
                sendPromotionMove(*t);
                return;
            }
            return;
        }

        switch (keyToAction(kp->code, kp->shift)) {
            case KeyboardAction::Deselect:
                if (spectator_) return; // nothing selected to clear
                clearBoardInput();
                premove_.reset();
                deselect();
                return;
            case KeyboardAction::Flip:
                boardView_.toggleFlipped();
                return;
            case KeyboardAction::Help:
                // The overlay swallows the mouse release that would end an
                // in-flight drag, so cancel it on open.
                if (!showingHelp_) clearBoardInput();
                showingHelp_ = !showingHelp_;
                return;
            case KeyboardAction::PrevMove:
                hud_.navigator().goBack();
                clearBoardInput();
                return;
            case KeyboardAction::NextMove:
                hud_.navigator().goForward();
                clearBoardInput();
                return;
            case KeyboardAction::MoveCursor: {
                // Keyboard play is seat-only (9.6): a watcher's arrows do
                // nothing — there is no cursor commit to give a move to.
                if (spectator_) return;
                auto [df, dr] = cursorDelta(kp->code, boardView_.isFlipped());
                keyCursor_ = moveCursorStep(keyCursor_.first, keyCursor_.second, df, dr);
                return;
            }
            case KeyboardAction::Enter: {
                if (spectator_) {
                    // Reaching the live position is a watcher's only use
                    // for Enter (the navigator stepper above is shared).
                    if (!hud_.navigator().atEnd())
                        hud_.navigator().goEnd();
                    return;
                }
                if (!hud_.navigator().atEnd()) {
                    hud_.navigator().goEnd();
                    deselect();
                }
                if (gameOver_) return;
                if (hl_.selectedSquare) {
                    if (*hl_.selectedSquare == keyCursor_) {
                        const auto from = chess::squareOf(
                            keyCursor_.first, keyCursor_.second);
                        if (selfCastleMove(hud_.navigator().finalBoard(),
                                           from))
                            trySendMove(keyCursor_.first, keyCursor_.second);
                        else
                            deselect();
                    } else if (ownPieceAt(keyCursor_.first, keyCursor_.second)) {
                        selectPiece(keyCursor_.first, keyCursor_.second);
                    } else {
                        trySendMove(keyCursor_.first, keyCursor_.second);
                    }
                } else {
                    if (!myTurn_) return;
                    if (ownPieceAt(keyCursor_.first, keyCursor_.second))
                        selectPiece(keyCursor_.first, keyCursor_.second);
                }
                return;
            }
            case KeyboardAction::None:
            default:
                break;
        }

        if (hud_.navigator().handleEvent(event, {0.f, 0.f})) {
            clearBoardInput();
            return;
        }
        return;
    }

    if (const auto* te = event.getIf<sf::Event::TextEntered>()) {
        if (chatInput_.handleEvent(*te, {0.f, 0.f})) return;
    }

    // Tier 4: clicks beneath the help overlay do nothing (the overlay
    // covers the board; a click there is a mis-aim, not a move).
    if (showingHelp_) return;

    sf::Vector2f local(0.f, 0.f);
    if (const auto* mm = event.getIf<sf::Event::MouseMoved>())
        local = app_.toLocal(mm->position);
    else if (const auto* mb = event.getIf<sf::Event::MouseButtonPressed>())
        local = app_.toLocal(mb->position);
    else if (const auto* rb = event.getIf<sf::Event::MouseButtonReleased>())
        local = app_.toLocal(rb->position);

    if (const auto* mm = event.getIf<sf::Event::MouseMoved>()) {
        (void)mm;
        cursor_ = local;
        if (promo_) {
            promoHover_ = -1;
            for (int i = 0; i < static_cast<int>(promo_->candidates.size()); ++i) {
                auto cell = promoCell(i);
                if (sf::FloatRect(cell.pos, {cell.size, cell.size}).contains(local)) {
                    promoHover_ = i;
                    break;
                }
            }
            autoQueenCheck_.setRect(autoQueenRect());
            autoQueenCheck_.handleEvent(event, local);
            return;
        }
        if (drag_.isActive()) {
            drag_.move(local.x, local.y);
            if (dragPocket_ && drag_.isDragging()
                && (!selectedPocket_ || *selectedPocket_ != *dragPocket_))
                selectPocket(*dragPocket_);
        }
    }

    if (const auto* mb = event.getIf<sf::Event::MouseButtonPressed>()) {
        if (mb->button == sf::Mouse::Button::Left) {
            if (chatInput_.handleEvent(*mb, local)) return;
        }
    }

    if (const auto* we = event.getIf<sf::Event::MouseWheelScrolled>()) {
        if (app_.toLocal(we->position).x >= panelLayout_.panelX) {
            hud_.handleScroll(we->delta);
            return;
        }
    }

    if (hud_.navigator().handleEvent(event, local)) {
        clearBoardInput();
        return;
    }

    if (spectator_) {
        if (spectatorFinished_ && nextGameBtn_.handleEvent(event, local))
            return;
        if (leaveBtn_.handleEvent(event, local)) return;
    } else if (!gameOver_) {
        if (offer::visible(offerPrompt_)) {
            if (declineBtn_.handleEvent(event, local)) return;
            if (acceptBtn_.handleEvent(event, local)) return;
        } else {
            if (resignBtn_.handleEvent(event, local)) return;
            if (offerDrawBtn_.handleEvent(event, local)) return;
            if (takebackBtn_.handleEvent(event, local)) return;
        }
    }

    // 15.4: the chip row sits below the action buttons; disabled chips
    // (spectators) answer hover only and fall through.
    for (auto& chip : chatChips_)
        if (chip.handleEvent(event, local)) return;

    // 19.3: a right-click on a chat sender's name opens their profile over
    // the live match link (the game keeps running server-side; whatever
    // arrives meanwhile is handed back untouched).
    if (const auto* mb = event.getIf<sf::Event::MouseButtonPressed>()) {
        if (mb->button == sf::Mouse::Button::Right) {
            for (const auto& hit : chatNameHits_) {
                if (hit.rect.contains(local)) {
                    app_.pushScreen(std::make_unique<ProfileScreen>(
                        app_, hit.name));
                    return;
                }
            }
        }
    }

    if (spectator_) return; // the board is read-only from here on
    if (const auto* mb = event.getIf<sf::Event::MouseButtonPressed>()) {
        if (mb->button == sf::Mouse::Button::Left) {
            if (promo_) {
                autoQueenCheck_.setRect(autoQueenRect());
                if (autoQueenCheck_.handleEvent(*mb, local)) return;
                for (int i = 0; i < static_cast<int>(promo_->candidates.size()); ++i) {
                    auto cell = promoCell(i);
                    if (sf::FloatRect(cell.pos, {cell.size, cell.size}).contains(local)) {
                        sendPromotionMove(promo_->candidates[i].promotion);
                        return;
                    }
                }
                cancelPromotion();
                return;
            }

            annotations_.clear();
            if (gameOver_) return;

            // Crazyhouse (20.3): pressing the own pocket strip picks (or
            // unpicks) that piece on release; moving past the threshold drags
            // the piece onto the board for a direct drop.
            if (auto type = pocketAt(local)) {
                if (!hud_.navigator().atEnd()) {
                    hud_.navigator().goEnd();
                    deselect();
                    return;
                }
                if (!myTurn_) {
                    hud_.setStatus(tr("Pockets wait for your turn"), 2.f);
                    return;
                }
                dragFrom_.reset();
                dragPocket_ = *type;
                drag_.press(local.x, local.y);
                cursor_ = local;
                if (selectedPocket_ && *selectedPocket_ == *type)
                    deselect();
                else
                    selectPocket(*type);
                return;
            }

            if (!hud_.navigator().atEnd()) {
                hud_.navigator().goEnd();
                deselect();
            }

            auto square = boardView_.pixelToSquare(local);
            if (!square) return;

            keyCursor_ = *square;
            drag_.press(local.x, local.y);
            cursor_ = local;
            dragFrom_ = *square;

            if (ownPieceAt(square->first, square->second))
                selectPiece(square->first, square->second);
        } else if (mb->button == sf::Mouse::Button::Right) {
            if (promo_) cancelPromotion();
            clearBoardInput();
            premove_.reset();
            deselect();
            rightPress_ = boardView_.pixelToSquare(local);
        }
        return;
    }

    if (const auto* rb = event.getIf<sf::Event::MouseButtonReleased>()) {
        if (rb->button == sf::Mouse::Button::Left) {
            bool wasDragging = drag_.release();
            auto square = boardView_.pixelToSquare(local);
            cursor_ = local;

            if (dragPocket_) {
                if (wasDragging) {
                    if (square) {
                        selectPocket(*dragPocket_);
                        trySendMove(square->first, square->second);
                    } else {
                        deselect();
                    }
                }
                dragPocket_.reset();
                return;
            }
            if (dragFrom_ && selectedPocket_) {
                if (square)
                    trySendMove(square->first, square->second);
                else
                    deselect();
            } else if (dragFrom_) {
                if (wasDragging) {
                    if (square && *square != *dragFrom_
                        && ownPieceAt(dragFrom_->first, dragFrom_->second)) {
                        selectPiece(dragFrom_->first, dragFrom_->second);
                        trySendMove(square->first, square->second);
                    }
                } else if (hl_.selectedSquare) {
                    if (square && *square == *hl_.selectedSquare) {
                        const Board& live = hud_.navigator().finalBoard();
                        const auto from =
                            chess::squareOf(square->first, square->second);
                        if (myTurn_) {
                            if (selfCastleMove(live, from))
                                trySendMove(square->first, square->second);
                            else
                                deselect();
                        } else {
                            Board hypothetical = live;
                            hypothetical.setSideToMove(myColor_);
                            if (selfCastleMove(hypothetical, from))
                                queuePremove(square->first, square->second,
                                             square->first, square->second);
                            else
                                deselect();
                        }
                    } else if (square && ownPieceAt(square->first, square->second)) {
                        selectPiece(square->first, square->second);
                    } else if (square) {
                        trySendMove(square->first, square->second);
                    } else {
                        deselect();
                    }
                }
            }
            dragFrom_.reset();
            return;
        }

        if (rb->button == sf::Mouse::Button::Right) {
            auto square = boardView_.pixelToSquare(local);
            if (rightPress_) {
                if (square && *square == *rightPress_) {
                    annotations_.toggleCircle(square->first, square->second);
                } else if (square) {
                    annotations_.addArrow(rightPress_->first, rightPress_->second,
                                          square->first, square->second);
                }
            }
            rightPress_.reset();
            return;
        }
    }
}

void GameScreen::update(float dtSec)
{
    hud_.update(dtSec);
    // 15.5 board entrance: advance the fade while the timer runs; the
    // optional holds the elapsed seconds (nullopt = feature disabled).
    if (entranceSec_ && *entranceSec_ < kEntranceSec)
        *entranceSec_ += dtSec;
    // 15.2 card affordances, recomputed per frame: the thinking dot marks
    // the seat that holds the move being searched/considered, the link
    // icon dips to "away" only while the 11.2 grace window runs.
    hud_.setOpponentThinking(!spectator_ && !myTurn_ && !gameOver_);
    hud_.setOpponentConnection(spectator_ ? 0 : opponentConnection_);
    chatInput_.update(dtSec);
    anim_.update(dtSec);

    if (gameOverTransition_.armed()) {
        if (gameOverTransition_.tick(dtSec))
            finishGameOver();
        return;
    }

    app_.connection().poll();

    while (app_.connection().hasMessages()) {
        auto msg = app_.connection().nextMessage();

        if (auto* move = std::get_if<chess::net::ServerMoveMsg>(&msg)) {
            auto parsed = chess::san::fromSan(hud_.navigator().finalBoard(), move->san);
            if (parsed) {
                const Board& before = hud_.navigator().finalBoard();
                const auto& cfg = app_.config();
                const float duration = static_cast<float>(
                    cfg.getFloat("animation.duration", 0.3));
                if (motion::movesEnabled(cfg) && duration > 0.f) {
                    // Audit 2.7: no animation while the player is browsing
                    // the history (9.7 contract) — the echo used to
                    // ghost-slide on the historical board and vanish the
                    // piece standing on the live move's destination there.
                    if (hud_.navigator().atEnd())
                        anim_.start(*parsed, before, duration);
                }
                app_.sounds().playMove(before, *parsed);
                hud_.navigator().appendMove(*parsed, move->san);
                // Re-sync the clock authority: remainingMs is the fresh
                // remaining of whoever is on the move after this move.
                hud_.syncClocks(hud_.navigator().finalBoard().sideToMove(),
                                move->remainingMs);
                hl_.selectedSquare.reset();
                hl_.legalMoveTargets.clear();
                selectedPocket_.reset();
                dragPocket_.reset();
                if (spectator_) {
                    // The watcher count hops with the move relay (12.4).
                    if (move->spectators != spectatorCount_) {
                        spectatorCount_ = move->spectators;
                        hud_.setWatcherCount(spectatorCount_);
                        if (spectatorCount_ > 0)
                            hud_.setStatus(
                                format("{0} watching",
                                       {std::to_string(spectatorCount_)}),
                                3.f);
                    }
                } else {
                    myTurn_ = true;
                    hud_.setInfo(opponentName_, myColor_, myTurn_, gameOver_);
                    // A played move dissolves any pending offer server-side
                    // (10.1) — the prompt must not outlive it.
                    settleOfferPrompt(offer::Event::PositionChanged);
                    // Our premove (if any) auto-sends now, or dies trying
                    // (11.4).
                    flushPremove();
                }
            }
        }
        else if (auto* gameOver = std::get_if<chess::net::GameOverMsg>(&msg)) {
            gameOver_ = true;
            settleOfferPrompt(offer::Event::GameEnded);
            // The result may land while a drag or the promotion picker is
            // live; clear both or the picker keeps painting (and sending)
            // moves over the final position during the transition delay.
            premove_.reset();
            cancelPromotion(); // also deselects
            clearBoardInput();
            hud_.setGameOver(true);
            hud_.setInfo(opponentName_, myColor_, myTurn_, gameOver_);
            const auto& cfg = app_.config();
            const float animDur = static_cast<float>(
                cfg.getFloat("animation.duration", 0.3));
            const bool animOn = motion::movesEnabled(cfg);
            gameOverTransition_.arm(gameOver->result, gameOver->reason,
                                    gameOverDelaySec(animOn, animDur));
        }
        else if (auto* drawOffer = std::get_if<chess::net::ServerDrawOfferMsg>(&msg)) {
            (void)drawOffer;
            settleOfferPrompt(offer::Event::DrawOffered);
            hud_.setStatus(tr("Opponent offers a draw"), 3.0f);
            addSystemChat(tr("Draw offer received"));
        }
        else if (std::holds_alternative<chess::net::ServerDrawDeclineMsg>(msg)) {
            settleOfferPrompt(offer::Event::DrawDeclined);
            hud_.setStatus(tr("Draw offer declined"), 2.0f);
            addSystemChat(tr("Draw offer declined"));
        }
        else if (std::holds_alternative<chess::net::ServerTakebackRequestMsg>(msg)) {
            // The opponent asks to retract the last full move; the same
            // accept/decline prompt row answers it (draw prompt takes
            // precedence only while also showing — both stay pending).
            settleOfferPrompt(offer::Event::TakebackRequested);
            hud_.setStatus(tr("Opponent asks for a takeback"), 3.0f);
            addSystemChat(tr("Takeback requested by opponent"));
        }
        else if (auto* takebackOk = std::get_if<chess::net::TakebackAcceptedMsg>(&msg)) {
            // Agreed (or bot-accepted) takeback: roll the board back to the
            // trimmed SAN list. The retracted moves are history, not action —
            // no animation, no move sound, clocks stay as they are. The
            // rebuilt frame also dissolves any offer that was on the table.
            settleOfferPrompt(offer::Event::PositionChanged);
            applyTakeback(takebackOk->sans);
        }
        else if (std::holds_alternative<chess::net::ServerTakebackDeclineMsg>(msg)) {
            settleOfferPrompt(offer::Event::TakebackDeclined);
            hud_.setStatus(tr("Takeback declined"), 2.0f);
            addSystemChat(tr("Takeback declined"));
        }
        else if (auto* profileMsg = std::get_if<chess::net::ProfileMsg>(&msg)) {
            // Rated game just ended: the server re-sends our fresh profile.
            app_.setProfile(*profileMsg);
            refreshRatingsHud();
        }
        else if (auto* resumeState = std::get_if<chess::net::ResumeStateMsg>(&msg)) {
            // Token resume (11.2): the full remote state, replayed in place.
            reconnectPhase_ = ReconnectPhase::None;
            applyResume(*resumeState);
        }
        else if (auto* spectateState = std::get_if<chess::net::SpectateStateMsg>(&msg)) {
            // The live view has landed (12.4): repaint as a watcher.
            applySpectateState(*spectateState);
        }
        else if (auto* watchers = std::get_if<chess::net::SpectateListMsg>(&msg)) {
            // Live watcher roster (12.4): seats and watchers refresh both
            // the count and the names without waiting for a move.
            spectatorCount_ = static_cast<int>(watchers->names.size());
            hud_.setWatcherCount(spectatorCount_);
            hud_.setWatcherNames(watchers->names);
        }
        else if (auto* reconn = std::get_if<chess::net::OpponentReconnectingMsg>(&msg)) {
            // Audit 2.4: write the state member — update() projects it
            // onto the HUD every frame, so a direct HUD write here was
            // overwritten one pass later (the "away" icon flickered and
            // reverted for the whole grace window).
            opponentConnection_ = 2;
            // The server dissolves pending offers when a seat drops; the
            // prompt must go with it (10.1) or the survivor is stuck on a
            // dead accept/decline row for the whole grace window.
            settleOfferPrompt(offer::Event::SeatReset);
            hud_.setStatus(tr("Opponent lost connection"),
                           static_cast<float>(reconn->graceSeconds));
            addSystemChat(tr("Opponent lost connection"));
        }
        else if (std::holds_alternative<chess::net::OpponentResumedMsg>(msg)) {
            opponentConnection_ = 1;
            hud_.setStatus(tr("Opponent reconnected"), 3.f);
            addSystemChat(tr("Opponent reconnected"));
        }
        else if (auto* chat = std::get_if<chess::net::ServerChatMsg>(&msg)) {
            // Mute is client-local (11.8): the opposite seat never learns
            // who is muted; a muted line simply never joins this log.
            if (!chatIsMuted(chatMutedFromConfig(app_.config()), chat->name))
                addChatLine(chat->name, chat->text);
        }
        else if (auto* err = std::get_if<chess::net::ErrorMsg>(&msg)) {
            hud_.setStatus(err->message, 2.0f);
            if (err->message == "Illegal move" || err->message == "Not your turn") {
                myTurn_ = true;
                hud_.setInfo(opponentName_, myColor_, myTurn_, gameOver_);
            }
            if (reconnectPhase_ == ReconnectPhase::AwaitingResume) {
                // The token was rejected: give up at once instead of
                // retrying the same dead resume for the rest of the window.
                checkSelfResumeError_ = true;
            }
        }
    }

    // Reconnect engine (11.2): runs while the flow is active, and picks up
    // a fresh drop whenever the connection died outside the flow.
    if (reconnectPhase_ != ReconnectPhase::None
        || app_.connection().state() == ConnectionState::Disconnected)
        updateReconnect(dtSec);
}

// Token-based reconnect loop (11.2). Left alone, this self-heals within a
// second of the network coming back; rejected tokens exit the loop at once
// (see checkSelfResumeError_) and everything else falls back to the
// game-over screen after the give-up window.
void GameScreen::updateReconnect(float dtSec)
{
    // Audit 2.9: a spectator has no seat token — a dropped link goes home
    // (the hub's drawer can dial again) instead of pushing a bogus Abort
    // result screen. 18.4 keeps the same immediate egress.
    if (spectator_) {
        reconnectPhase_ = ReconnectPhase::None;
        app_.connection().disconnect();
        app_.goHome();
        return;
    }
    // Defense: a game session with no token has nothing to resume — keep
    // the old instant "Connection lost" behavior.
    if (resumeToken_.empty())
        return giveUpReconnect();

    auto& conn = app_.connection();
    switch (reconnectPhase_) {
        case ReconnectPhase::None:
            // Fresh drop detected by the caller: arm the flow.
            reconnectElapsed_ = 0.f;
            reconnectWait_ = 0.f;
            reconnectPhase_ = ReconnectPhase::Backoff;
            hud_.setStatus(tr("Connection lost - reconnecting..."),
                           ReconnectGiveUpSeconds);
            break;

        case ReconnectPhase::Backoff: {
            reconnectWait_ += dtSec;
            reconnectElapsed_ += dtSec;
            if (reconnectElapsed_ >= ReconnectGiveUpSeconds)
                return giveUpReconnect();
            if (reconnectWait_ >= ReconnectRetrySeconds
                && conn.state() == ConnectionState::Disconnected) {
                // Use the credentials remembered at the last successful
                // connect; failed dials loop back to Backoff via state
                // checks below.
                const auto port = parsePort(app_.lastPort());
                if (port) {
                    app_.connection().connect(app_.lastHost(), *port);
                    reconnectPhase_ = ReconnectPhase::Connecting;
                } else {
                    // Unparsable remembered port: no credentials, no resume.
                    return giveUpReconnect();
                }
            }
            break;
        }

        case ReconnectPhase::Connecting: {
            reconnectElapsed_ += dtSec;
            if (reconnectElapsed_ >= ReconnectGiveUpSeconds)
                return giveUpReconnect();
            if (conn.state() == ConnectionState::Connected) {
                conn.resume(resumeToken_);
                reconnectPhase_ = ReconnectPhase::AwaitingResume;
            } else if (conn.state() == ConnectionState::Disconnected) {
                reconnectWait_ = 0.f;
                reconnectPhase_ = ReconnectPhase::Backoff;
            }
            break;
        }

        case ReconnectPhase::AwaitingResume: {
            if (checkSelfResumeError_)
                return giveUpReconnect();
            reconnectElapsed_ += dtSec;
            if (reconnectElapsed_ >= ReconnectGiveUpSeconds)
                return giveUpReconnect();
            // Another drop while awaiting the reply: retry from scratch.
            if (conn.state() == ConnectionState::Disconnected) {
                reconnectWait_ = 0.f;
                reconnectPhase_ = ReconnectPhase::Backoff;
            }
            break;
        }
    }
}

void GameScreen::giveUpReconnect()
{
    reconnectPhase_ = ReconnectPhase::None;
    checkSelfResumeError_ = false;
    gameOver_ = true;
    hud_.setGameOver(true);
    app_.switchScreen(std::make_unique<GameOverScreen>(
        app_, net::GameResult::Abort, net::GameOverReason::Disconnection,
        hud_.navigator().initialBoard(), hud_.navigator().moves(),
        hud_.navigator().sans(), false, std::string(),
        std::string(chess::variantTag(variant_)), 0, opponentName_));
}

// The board every SAN-chain reconstruction starts from (12.1): the welcome's
// Start Position when the match is a Chess960 game, else the standard start.
// Mirrors the server's startBoardFrom fallback — a malformed FEN
// never crashes the screen, it degrades to the standard game.
Board GameScreen::startBoard() const
{
    chess::Board board = Board::fromStartPos();
    if (!startFen_.empty()) {
        auto fromFen = Board::fromFen(startFen_);
        if (fromFen.has_value())
            board = *fromFen;
    }
    // Variant rules ride the origin board: every SAN-chain rebuild chains
    // from here, so stamping once covers resume, takeback and spectating.
    board.setVariant(variant_);
    return board;
}

// Rebuilds this screen from a full ResumeStateMsg (11.2): SAN replay for the
// board, refreshed identity/opponent/ratings, both clock figures. No move
// animation — the missing moves are history, not action.
void GameScreen::applyResume(const chess::net::ResumeStateMsg& msg)
{
    myColor_ = msg.color;
    opponentName_ = msg.opponent;
    rated_ = msg.rated;
    timeControl_ = msg.timeControl;
    opponentRating_ = std::make_pair(msg.rating, msg.deviation);

    // Replay the SAN chain over the game's own start board (12.1: Chess960
    // matches chain from the rolled SP — NOT the standard start, and
    // ResumeStateMsg.fen is the current snapshot, not the chain's origin).
    Board board = startBoard();
    std::vector<chess::Move> moves;
    moves.reserve(msg.sans.size());
    for (const auto& san : msg.sans) {
        auto mv = chess::san::fromSan(board, san);
        if (!mv.has_value())
            break;
        moves.push_back(*mv);
        board.makeMove(*mv);
    }
    hud_.setGame(startBoard(), moves, msg.sans);
    hud_.navigator().goEnd(); // show the live position, not ply zero

    // Drop leftover interaction state from before the drop.
    deselect();
    dragFrom_.reset();
    dragPocket_.reset();
    rightPress_.reset();
    promo_.reset();
    premove_.reset();
    annotations_.clear();
    // Audit 2.6: a resume can land mid-slide (the drop happened right
    // after committing a move — exactly when the reconnect loop arms).
    // drawPieces skips the animation's destination square while a slide
    // is live, so the rebuilt board would hide that piece.
    anim_.cancel();
    chatLog_.clear();
    // The rebuilt frame is a fresh conversation: any offer from before the
    // drop is gone server-side (10.1).
    settleOfferPrompt(offer::Event::SeatReset);
    chatLog_.clear();
    chatInput_.setFocused(false);

    myTurn_ = board.sideToMove() == myColor_ && !gameOver_;
    hud_.setInfo(opponentName_, myColor_, myTurn_, gameOver_);
    hud_.setGameOver(gameOver_);
    refreshRatingsHud();
    hud_.syncClocks(msg.whiteRemainingMs, msg.blackRemainingMs,
                    board.sideToMove());
    hud_.setStatus(tr("Reconnected"), 2.f);
}

// Rebuilds the board from the takeback's trimmed SAN list (11.3): the same
// replay as a token resume, minus the identity/clock refresh — a takeback
// keeps both clocks exactly as they were, the retracted plies' time stays
// spent. The requester ends up on the move; no animation or move sound
// plays, the retracted moves were already aired once.
void GameScreen::applyTakeback(const std::vector<std::string>& sans)
{
    Board board = startBoard();
    std::vector<chess::Move> moves;
    moves.reserve(sans.size());
    for (const auto& san : sans) {
        auto mv = chess::san::fromSan(board, san);
        if (!mv.has_value())
            break;
        moves.push_back(*mv);
        board.makeMove(*mv);
    }
    hud_.setGame(startBoard(), moves, sans);
    hud_.navigator().goEnd();

    // Stale interaction state pointing at the retracted plies.
    anim_.cancel();
    hl_.selectedSquare.reset();
    hl_.legalMoveTargets.clear();
    selectedPocket_.reset();
    dragFrom_.reset();
    dragPocket_.reset();
    rightPress_.reset();
    promo_.reset();
    premove_.reset();
    annotations_.clear();
    myTurn_ = board.sideToMove() == myColor_ && !gameOver_;
    hud_.setInfo(opponentName_, myColor_, myTurn_, gameOver_);
    hud_.setStatus(tr("Takeback accepted"), 2.f);
    addSystemChat(tr("Takeback accepted"));
}

void GameScreen::settleOfferPrompt(offer::Event event)
{
    const offer::Result result = offer::apply(offerPrompt_, event);
    offerPrompt_ = result.state;
    // Only the silent server-side dissolutions explain themselves; a
    // decline/accept has its own message.
    const bool silent = event == offer::Event::PositionChanged
        || event == offer::Event::SeatReset;
    if (!silent)
        return;
    if (result.dissolvedDraw)
        addSystemChat(tr("Draw offer withdrawn"));
    if (result.dissolvedTakeback)
        addSystemChat(tr("Takeback request withdrawn"));
}

void GameScreen::finishGameOver()
{
    if (spectator_) {
        // 18.4 TV: a watcher holds no seat — no result screen or rematch
        // flow. The final board stays up with the result in the status
        // line; Next game hops to the next live game, Leave goes home.
        spectatorFinished_ = true;
        nextGameBtn_.setRect(panelLayout_.actionRect(0, 96.f));
        leaveBtn_.setRect(panelLayout_.actionRect(1, 96.f));
        hud_.setStatus(spectatorResultText(gameOverTransition_.result(),
                                           gameOverTransition_.reason()),
                       999.f);
        return;
    }

    // The arena flag rides along so the result screen can hand us back to
    // the lobby (12.3). The variant tag rides along too (20): the result
    // screen hides Analyze/Report for rule-changing variants and the
    // rematch welcomes re-derive everything from the server's own tag.
    const std::string variant(chess::variantTag(variant_));
    app_.switchScreen(std::make_unique<GameOverScreen>(
        app_, gameOverTransition_.result(), gameOverTransition_.reason(),
        hud_.navigator().initialBoard(), hud_.navigator().moves(),
        hud_.navigator().sans(), arena_, timeControl_, variant,
        arenaRounds_, opponentName_));
}

void GameScreen::refreshRatingsHud()
{
    std::optional<std::pair<double, double>> local;
    if (const auto& own = app_.profile(); own.has_value() && !own->isGuest)
        local = std::make_pair(own->rating, own->deviation);
    hud_.setRatings(local, opponentRating_);
}

void GameScreen::drawButtons(sf::RenderWindow& window)
{
    auto& font = app_.font();

    // 12.4: a watcher holds no seat — Leave is the only live action, and
    // the hit-test already routes this rect to leaveWatch(). 18.4: once the
    // watched game ends, Next game joins it on the row.
    if (spectator_) {
        if (spectatorFinished_) nextGameBtn_.draw(window, font);
        leaveBtn_.draw(window, font);
        return;
    }

    if (offer::showsDraw(offerPrompt_)) {
        drawPromptBanner(window, tr("Draw offered:").c_str());
        declineBtn_.draw(window, font);
        acceptBtn_.draw(window, font);
    } else if (offer::showsTakeback(offerPrompt_)) {
        drawPromptBanner(window, tr("Takeback asked:").c_str());
        declineBtn_.draw(window, font);
        acceptBtn_.draw(window, font);
    } else if (!gameOver_) {
        resignBtn_.draw(window, font);
        offerDrawBtn_.draw(window, font);
        takebackBtn_.draw(window, font);
    }
}

// 15.3: the draw/takeback prompts render as one framed banner (card fill,
// warn stroke) behind the question text and the accept/decline pair,
// instead of a bare floating label row.
void GameScreen::drawPromptBanner(sf::RenderWindow& window, const char* text)
{
    auto& font = app_.font();

    constexpr float LabelRow = 20.f;   // the old label band above the row
    constexpr float BannerRadius = 8.f;
    const sf::FloatRect banRect(
        sf::Vector2f(panelLayout_.panelX, panelLayout_.actionRowY - LabelRow - 4.f),
        sf::Vector2f(panelLayout_.panelWidth, LabelRow + 4.f
            + panelLayout_.actionRowH + 4.f));

    ui::RoundedRectShape ban(banRect.size, BannerRadius);
    ban.setPosition(banRect.position);
    ban.setFillColor(ui::pal::bgCard);
    ban.setOutlineColor(ui::pal::warnSoft);
    ban.setOutlineThickness(1.f);
    window.draw(ban);

    promptLabel_.setText(text);
    promptLabel_.setPosition({banRect.position.x + 12.f,
                              panelLayout_.actionRowY - LabelRow});
    promptLabel_.draw(window, font);
}

void GameScreen::drawChat(sf::RenderWindow& window)
{
    const float px = panelLayout_.panelX;
    const float panelW = panelLayout_.panelWidth;
    auto& font = app_.font();

    // 19.3: name hitboxes are rebuilt every draw; a right-click there
    // opens the sender's profile.
    chatNameHits_.clear();

    sf::RectangleShape sep({panelW, 1.f});
    sep.setPosition({px, panelLayout_.chatSeparatorY});
    sep.setFillColor(ui::pal::stroke);
    window.draw(sep);

    chatLabel_.draw(window, font);

    // 15.4 quick-message chips ride between the log and the input.
    for (auto& chip : chatChips_) chip.draw(window, font);

    const float logTop = panelLayout_.chatPanel.position.y;
    const float logBottom = panelLayout_.chatPanel.position.y
        + panelLayout_.chatPanel.size.y;

    chatLogBg_.draw(window);

    float lineH = 17.f;
    int maxLines = logBottom > logTop
        ? static_cast<int>((logBottom - logTop) / lineH) : 0;

    int start = static_cast<int>(chatLog_.size()) - maxLines;
    if (start < 0) start = 0;

    float y = logTop + 2.f;
    for (int i = start; i < static_cast<int>(chatLog_.size()); ++i) {
        if (y + lineH > logBottom) break;
        const ChatEntry& entry = chatLog_[i];

        // Three-part line (11.8, tokens per 15.4): dim [HH:MM] tag,
        // colored sender, gray text; system lines skip the sender and
        // render soft gray. Each part truncates into the remaining panel
        // width via the chat module's ~6 px/glyph estimator
        // (chatMaxChars — the same math the pre-11.8 renderer used).
        const float left = px + 4.f;
        const float right = px + panelW - 4.f;
        const auto fits = [&](float x, const std::string& text) {
            return safeTruncate(text, chatMaxChars(right - x));
        };

        ui::ScaledText timeTag(font, "[" + chatTimestamp(entry.epochSec) + "] ", 13);
        timeTag.setFillColor(ui::pal::textGhost);
        timeTag.setPosition({left, y});
        timeTag.draw(window);

        float x = left + timeTag.getLocalBounds().size.x;
        if (entry.name.empty()) {
            ui::ScaledText line(font, fits(x, entry.text), 13);
            line.setFillColor(ui::pal::textSoft);
            line.setPosition({x, y});
            line.draw(window);
        } else {
            ui::ScaledText namePart(font, entry.name + ": ", 13);
            namePart.setFillColor(entry.name == YouName()
                ? ui::pal::goldChatSelf : chatNameColor(entry.name));
            namePart.setPosition({x, y});
            namePart.draw(window);

            if (entry.name != YouName()) {
                chatNameHits_.push_back({
                    sf::FloatRect({x, y},
                        {namePart.getLocalBounds().size.x, lineH}),
                    entry.name});
            }

            ui::ScaledText line(font, fits(x + namePart.getLocalBounds().size.x,
                                     entry.text), 13);
            line.setFillColor(ui::pal::textSecondary);
            line.setPosition({x + namePart.getLocalBounds().size.x, y});
            line.draw(window);
        }
        y += lineH;
    }

    chatInput_.draw(window, font);
}

void GameScreen::draw(sf::RenderWindow& window)
{
    auto& font = app_.font();
    const Board& shown = hud_.navigator().board();

    // 15.2: the own card shows the queued-premove badge while one is set.
    hud_.setPremoveVisible(premove_.has_value() && !gameOver_);

    if (!hud_.navigator().atEnd() && !annotations_.empty())
        annotations_.clear();

    boardView_.drawSquares(window);
    syncViewHighlights();
    boardView_.drawHighlights(window, hl_, shown);
    boardView_.drawLabels(window, font);
    // 15.5: the entrance fade rides the piece layer (squares stay put).
    boardView_.drawPieces(window, font, shown, app_, &anim_,
        entranceSec_ ? entranceOpacity(*entranceSec_) : 1.f);

    // Premove ghost (11.4): the queued piece translucent on its putative
    // landing square. Live position only — a stepper is reading history.
    if (premove_ && !myTurn_ && !gameOver_ && hud_.navigator().atEnd()) {
        Piece ghost = hud_.navigator().finalBoard().pieceAt(
            squareOf(premove_->fromFile, premove_->fromRank));
        if (!ghost.isNone() && ghost.color == myColor_)
            boardView_.drawGhostPiece(window, font, ghost,
                                      premove_->toFile, premove_->toRank,
                                      app_);
    }

    boardView_.drawAnnotations(window, annotations_.arrows(), annotations_.circles());

    if (drag_.isDragging() && dragPocket_) {
        boardView_.drawDraggedPiece(window, font,
            Piece(myColor_, *dragPocket_), cursor_, app_);
    } else if (drag_.isDragging() && dragFrom_) {
        Piece dragged = hud_.navigator().finalBoard().pieceAt(
            squareOf(dragFrom_->first, dragFrom_->second));
        if (!dragged.isNone() && dragged.color == myColor_)
            boardView_.drawDraggedPiece(window, font, dragged, cursor_, app_);
    }

    if (promo_) {
        for (int i = 0; i < static_cast<int>(promo_->candidates.size()); ++i) {
            auto c = promoCell(i);
            sf::RectangleShape cell({c.size, c.size});
            cell.setPosition(c.pos);
            cell.setFillColor(ui::overlay::cellFill);
            cell.setOutlineColor(ui::overlay::cellStroke);
            cell.setOutlineThickness(ui::overlay::promoStrokeW);
            window.draw(cell);

            if (i == promoHover_) {
                sf::RectangleShape hover({c.size, c.size});
                hover.setPosition(c.pos);
                hover.setFillColor(ui::overlay::cellHover);
                window.draw(hover);
            }

            PieceType pt = promo_->candidates[i].promotion;
            float pieceSize = c.size * 0.8f;
            float offset = (c.size - pieceSize) / 2.f;

            if (app_.piecesLoaded()) {
                const auto& tex = app_.pieceTexture(myColor_, pt);
                sf::Sprite sprite(tex);
                float scale = pieceSize / static_cast<float>(tex.getSize().x);
                sprite.setScale({scale, scale});
                sprite.setPosition({c.pos.x + offset, c.pos.y + offset});
                window.draw(sprite);
            } else {
                const char letters[] = { 'P', 'N', 'B', 'R', 'Q', 'K' };
                unsigned int letterSize = static_cast<unsigned int>(c.size * 0.5f);
                if (letterSize < 12) letterSize = 12;
                ui::ScaledText letter(font, std::string(1, letters[static_cast<int>(pt)]), letterSize);
                letter.setFillColor(ui::overlay::cellGlyph);
                auto lb = letter.getLocalBounds();
                letter.setPosition({
                    c.pos.x + (c.size - lb.size.x) / 2.f - lb.position.x,
                    c.pos.y + (c.size - lb.size.y) / 2.f - lb.position.y
                });
                letter.draw(window);
            }
        }

        autoQueenCheck_.setLabel(tr("Auto-queen"));
        autoQueenCheck_.setChecked(app_.autoQueen());
        autoQueenCheck_.setRect(autoQueenRect());
        autoQueenCheck_.draw(window, font);
    }

    hud_.draw(window, font);
    drawPockets(window);
    drawButtons(window);
    drawChat(window);

    if (showingHelp_) drawHelpOverlay(window);
}

void GameScreen::drawHelpOverlay(sf::RenderWindow& window)
{
    auto& font = app_.font();

    const float canvasW = app_.canvasWidth();
    sf::RectangleShape dim({canvasW, static_cast<float>(App::WindowHeight)});
    dim.setFillColor(ui::overlay::dim);
    window.draw(dim);

    const std::string lines[] = {
        tr("Shortcuts"),
        tr("Arrows - move cursor"),
        tr("Enter - select / move"),
        tr("Space - cancel / deselect"),
        tr("Esc - close help / deselect"),
        tr("F - flip board"),
        tr("[ / ] - previous / next move"),
        tr("Home / End - go to start / end"),
        tr("Q R B N or 1-4 - pick promotion"),
        tr("Right-click - cancel premove / annotate"),
        tr("? - toggle this help"),
    };
    constexpr int Count = static_cast<int>(sizeof(lines) / sizeof(lines[0]));

    constexpr unsigned int HdrSize = 17;
    constexpr unsigned int RowSize = 14;
    constexpr float RowH = 24.f;
    constexpr float PadX = 22.f;
    constexpr float PadY = 18.f;

    float maxW = 0.f;
    for (int i = 0; i < Count; ++i) {
        ui::ScaledText t(font, lines[i], (i == 0) ? HdrSize : RowSize);
        maxW = std::max(maxW, t.getLocalBounds().size.x);
    }

    const float panelW = maxW + 2.f * PadX;
    const float panelH = RowH * static_cast<float>(Count) + 2.f * PadY;
    const float px = (canvasW - panelW) / 2.f;
    const float py = (static_cast<float>(App::WindowHeight) - panelH) / 2.f;

    ui::RoundedRectShape bg({panelW, panelH}, ui::shape::panelRadius);
    bg.setPosition({px, py});
    bg.setFillColor(ui::overlay::panelFill);
    bg.setOutlineColor(ui::overlay::panelStroke);
    bg.setOutlineThickness(1.f);
    window.draw(bg);

    float y = py + PadY;
    for (int i = 0; i < Count; ++i) {
        ui::ScaledText t(font, lines[i], (i == 0) ? HdrSize : RowSize);
        t.setFillColor(i == 0 ? ui::pal::white : ui::pal::textCell);
        auto lb = t.getLocalBounds();
        t.setPosition({
            px + (panelW - lb.size.x) / 2.f - lb.position.x,
            y - lb.position.y
        });
        t.draw(window);
        y += RowH;
    }
}

} // namespace chess::client