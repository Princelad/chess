#include "history_screen.h"

#include "canvas_layout.h"
#include "ui/strings.h"
#include "ui/theme.h"
#include "ui_helpers.h"

#include "analysis_screen.h"
#include "connection_pump.h"
#include "game_screen.h"

#include <SFML/Window/Clipboard.hpp>

#include <chess/fen.h>
#include <chess/time_compat.h>

#include <algorithm>
#include <iomanip>
#include <sstream>

namespace chess::client {

using ui::strings::tr;
using ui::strings::format;

namespace {

constexpr float PanelY = 40.f;
constexpr float PanelW = 620.f;
constexpr float PanelH = 560.f;
constexpr float RowH = 30.f;

std::string formatDate(std::int64_t playedAt)
{
    const std::time_t t = static_cast<std::time_t>(playedAt);
    std::tm tm{};
    chess::time_compat::gmTime(t, tm);
    std::ostringstream out;
    out << std::setfill('0') << std::setw(4) << tm.tm_year + 1900 << '.'
        << std::setw(2) << tm.tm_mon + 1 << '.' << std::setw(2) << tm.tm_mday;
    return out.str();
}

} // namespace

HistoryScreen::HistoryScreen(App& app, bool mineOnlyDefault,
                             bool browseConnection, std::int64_t initialGameId)
    : app_(app)
    , mineOnly_(mineOnlyDefault)
    , browseConnection_(browseConnection)
    , initialGameId_(initialGameId)
    , panelX_(canvas::centeredX(app.canvasWidth(), PanelW))
    , bg_(sf::FloatRect(sf::Vector2f(panelX_, PanelY),
                        sf::Vector2f(PanelW, PanelH)),
          ui::pal::bgPanel, ui::overlay::panelStroke, 1.f)
    , detailPanel_(sf::FloatRect(sf::Vector2f(panelX_ + 20.f, 170.f),
                                 sf::Vector2f(PanelW - 40.f, 330.f)),
                   ui::pal::bgDetail, ui::pal::bgElevated, 1.f)
{
    title_.setText(tr("Match archive"));
    title_.setFontSize(ui::type::Result);
    title_.setColor(ui::pal::textPrimary);

    status_.setFontSize(15);
    status_.setColor(ui::pal::textSoft);

    detailTitle_.setFontSize(18);
    detailTitle_.setColor(ui::pal::textHeader);
    detailMeta_.setFontSize(14);
    detailMeta_.setColor(ui::pal::textMuted);
    detailSans_.setFontSize(13);
    detailSans_.setColor(ui::pal::textLow);
    detailSans_.setText("");

    mineToggleable_ = app_.profile().has_value() && !app_.profile()->isGuest;
    mineCheck_.setLabel(tr("Only my games"));
    mineCheck_.setFontSize(15);
    mineCheck_.setChecked(mineOnly_);
    mineCheck_.setOnToggle([this](bool checked) {
        if (mineToggleable_ && checked != mineOnly_) {
            mineOnly_ = checked;
            request();
        }
    });

    backBtn_.setLabel(tr("OK"));
    // Audit 9.3: in the detail view "back" is the list, exactly like Esc —
    // the button used to exit the whole archive instead.
    backBtn_.setOnClick([this] {
        if (phase_ == Phase::Detail)
            backToList();
        else
            leaveScreen();
    });

    watchBtn_.setLabel(tr("Watch"));
    watchBtn_.setOnClick([this] { watchGame(); });

    copyBtn_.setLabel(tr("Copy PGN"));
    copyBtn_.setOnClick([this] { copyPgn(); });

    layoutWidgets();
    request();
}

void HistoryScreen::request()
{
    phase_ = Phase::Busy;
    entries_.clear();
    record_.reset();
    status_.setText("");
    app_.connection().send(
        chess::net::ArchiveRequestMsg{50 + PageRows, mineOnly_});
}

void HistoryScreen::openDetail(std::int64_t id)
{
    status_.setText("");
    phase_ = Phase::Busy;
    app_.connection().send(chess::net::ArchiveGetMsg{id});
}

void HistoryScreen::backToList()
{
    record_.reset();
    phase_ = Phase::List;
    layoutWidgets();
}

void HistoryScreen::leaveScreen()
{
    // Audit 9.4: the browse-only link belongs to this screen (the connect
    // screen that opened it was destroyed by the switch) — close it, or
    // the socket outlives its poller. A screen pushed over the game-over
    // screen keeps the match link alive for the rematch conversation.
    if (browseConnection_)
        app_.connection().disconnect();
    app_.goBack();
}

void HistoryScreen::copyPgn()
{
    if (!record_.has_value())
        return;
    sf::Clipboard::setString(gameToPgn(*record_));
    status_.setText(tr("PGN copied to the clipboard."));
}

HistoryScreen::Replay HistoryScreen::buildReplay(
    const chess::net::ArchiveGameMsg& record)
{
    Replay replay;
    if (record.startFen.empty()) {
        replay.initialBoard = Board::fromStartPos();
    } else {
        auto board = Board::fromFen(record.startFen);
        replay.initialBoard = board.has_value() ? *board : Board::fromStartPos();
    }
    // The archive row carries the rules variant (20); replay under them.
    replay.initialBoard.setVariant(chess::variantFromTag(record.variant)
        .value_or(chess::Variant::Standard));

    auto parts = archivePgnParts(record);
    Board running = replay.initialBoard;
    for (const auto& san : parts.sans) {
        replay.sans.push_back(san);
        auto move = chess::san::fromSan(running, san);
        if (!move.has_value())
            break; // corrupt record: keep what we parsed
        replay.moves.push_back(*move);
        running.makeMove(*move);
    }

    replay.resultText = format("{0} ({1})",
        {tr(archiveResultText(record.result)),
         archiveResultToken(record.result)});
    return replay;
}

void HistoryScreen::watchGame()
{
    if (!record_.has_value())
        return;
    const Replay replay = buildReplay(*record_);
    // Pushed (not switched) so "Esc" returns into the archive detail.
    app_.pushScreen(std::make_unique<AnalysisScreen>(
        app_, replay.initialBoard, replay.moves, replay.sans,
        replay.resultText));
}

void HistoryScreen::relayout()
{
    panelX_ = canvas::centeredX(app_.canvasWidth(), PanelW);
    layoutWidgets();
}

void HistoryScreen::layoutWidgets()
{
    bg_.setRect(sf::FloatRect(sf::Vector2f(panelX_, PanelY),
                              sf::Vector2f(PanelW, PanelH)));
    title_.setPosition({panelX_ + 20.f, PanelY + 16.f});

    mineCheck_.setRect(sf::FloatRect(
        sf::Vector2f(panelX_ + PanelW - 200.f, PanelY + 24.f),
        sf::Vector2f(180.f, 24.f)));

    status_.setPosition({panelX_ + 20.f, PanelY + PanelH - 34.f});
    backBtn_.setRect(sf::FloatRect(
        sf::Vector2f(panelX_ + PanelW - 90.f, PanelY + PanelH - 42.f),
        sf::Vector2f(70.f, 30.f)));

    rowButtons_.clear();
    if (phase_ == Phase::List) {
        const std::size_t visible = std::min<std::size_t>(
            PageRows, entries_.size() - topRow_);
        rowButtons_.reserve(visible);
        float y = PanelY + 64.f;
        for (std::size_t i = topRow_; i < topRow_ + visible
                && i < entries_.size(); ++i) {
            const auto& entry = entries_[i];
            const std::string label = entry.rated
                ? format("{0}  vs  {1}    {2}",
                      {entry.whiteName, entry.blackName,
                       archiveResultToken(entry.result)})
                : format("{0}  vs  {1}    {2}   casual",
                      {entry.whiteName, entry.blackName,
                       archiveResultToken(entry.result)});
            rowButtons_.emplace_back(
                sf::FloatRect(sf::Vector2f(panelX_ + 20.f, y),
                              sf::Vector2f(PanelW - 40.f, RowH)),
                label);
            Button& row = rowButtons_.back();
            const std::int64_t id = entry.id;
            row.setOnClick([this, id] { openDetail(id); });
            row.setStyle(ui::buttonRow());
            y += RowH + 2.f;
        }
    }

    watchBtn_.setRect(sf::FloatRect(
        sf::Vector2f(panelX_ + 30.f, PanelY + PanelH - 90.f),
        sf::Vector2f(130.f, 34.f)));
    copyBtn_.setRect(sf::FloatRect(
        sf::Vector2f(panelX_ + 180.f, PanelY + PanelH - 90.f),
        sf::Vector2f(130.f, 34.f)));
    detailTitle_.setPosition({panelX_ + 30.f, 190.f});
    detailMeta_.setPosition({panelX_ + 30.f, 230.f});
    detailSans_.setPosition({panelX_ + 30.f, 260.f});
    detailPanel_.setRect(sf::FloatRect(
        sf::Vector2f(panelX_ + 20.f, 170.f),
        sf::Vector2f(PanelW - 40.f, 330.f)));
}

void HistoryScreen::handleEvent(const sf::Event& event)
{
    if (const auto* kp = event.getIf<sf::Event::KeyPressed>()) {
        if (kp->code == sf::Keyboard::Key::Escape) {
            if (phase_ == Phase::Detail)
                backToList();
            else
                leaveScreen();
            return;
        }
        if (phase_ == Phase::List) {
            if (kp->code == sf::Keyboard::Key::Up && topRow_ > 0)
                --topRow_;
            if (kp->code == sf::Keyboard::Key::Down
                && entries_.size() > PageRows
                && topRow_ + PageRows < entries_.size())
                ++topRow_;
            if (kp->code == sf::Keyboard::Key::Up
                || kp->code == sf::Keyboard::Key::Down) {
                layoutWidgets();
                return;
            }
        }
    }

    if (const auto* wheel = event.getIf<sf::Event::MouseWheelScrolled>();
        wheel && phase_ == Phase::List) {
        const float delta = wheel->delta;
        int steps = static_cast<int>(delta > 0.f ? delta : -delta);
        while (steps-- > 0) {
            if (delta > 0.f && topRow_ > 0)
                --topRow_;
            else if (delta < 0.f && entries_.size() > PageRows
                     && topRow_ + PageRows < entries_.size())
                ++topRow_;
        }
        layoutWidgets();
        return;
    }

    sf::Vector2f local(0.f, 0.f);
    if (const auto* mb = event.getIf<sf::Event::MouseButtonPressed>())
        local = app_.toLocal(mb->position);
    else if (const auto* rb = event.getIf<sf::Event::MouseButtonReleased>())
        local = app_.toLocal(rb->position);
    else if (const auto* mm = event.getIf<sf::Event::MouseMoved>())
        local = app_.toLocal(mm->position);

    if (phase_ == Phase::List) {
        for (auto& row : rowButtons_)
            if (row.handleEvent(event, local)) return;
        if (mineToggleable_ && mineCheck_.handleEvent(event, local)) {
            layoutWidgets();
            return;
        }
        backBtn_.handleEvent(event, local);
    } else if (phase_ == Phase::Detail) {
        watchBtn_.handleEvent(event, local);
        copyBtn_.handleEvent(event, local);
        backBtn_.handleEvent(event, local);
    } else {
        backBtn_.handleEvent(event, local);
    }
}

void HistoryScreen::update(float)
{
    app_.connection().poll();

    while (app_.connection().hasMessages()) {
        auto msg = app_.connection().nextMessage();
        if (isRematchConversation(msg)) {
            // Audit 10.2: the rematch conversation belongs to the game-over
            // screen underneath (this screen was pushed over the live match
            // link). Give it back untouched - ordering preserved - so the
            // offer/decline state survives the archive visit.
            app_.connection().unreadMessage(std::move(msg));
            break;
        }
        if (auto* list = std::get_if<chess::net::ArchiveListMsg>(&msg)) {
            entries_ = std::move(list->games);
            topRow_ = 0;
            phase_ = Phase::List;
            if (mineToggleable_ && entries_.empty() && mineOnly_) {
                status_.setText(tr("No games of yours yet. Uncheck below to see "
                    "the server archive."));
                mineCheck_.setChecked(false);
                mineOnly_ = false;
                request(); // fall back to showing something
            }
            layoutWidgets();
            if (initialGameId_ != 0) {
                const std::int64_t id = initialGameId_;
                initialGameId_ = 0;
                openDetail(id);
            }
        }
        else if (auto* record = std::get_if<chess::net::ArchiveGameMsg>(&msg)) {
            record_ = std::move(*record);
            phase_ = Phase::Detail;
            const Replay replay = buildReplay(*record_);
            // The Watch/analyze view runs an engine, which cannot judge the
            // rule-changing variants (20) — hide it for those records.
            watchBtn_.setEnabled(chess::variantEnginePlayable(
                chess::variantFromTag(record_->variant)
                    .value_or(chess::Variant::Standard)));
            detailTitle_.setText(format("Game #{0}: {1} vs {2}",
                {std::to_string(record_->id), record_->whiteName,
                 record_->blackName}));
            detailMeta_.setText(record_->rated
                ? format("{0}  {1}  rated  {2} halfmoves",
                      {tr(archiveResultText(record_->result)),
                       formatDate(record_->playedAt),
                       std::to_string(replay.sans.size())})
                : format("{0}  {1}  casual  {2} halfmoves",
                      {tr(archiveResultText(record_->result)),
                       formatDate(record_->playedAt),
                       std::to_string(replay.sans.size())}));
            detailSans_.setText(record_->sanMoves.empty()
                ? tr("(no moves recorded)")
                : wrapSanChain(record_->sanMoves, 76, 12));
            layoutWidgets();
        }
        else if (auto* err = std::get_if<chess::net::ErrorMsg>(&msg)) {
            status_.setText(err->message);
            if (phase_ == Phase::Busy)
                phase_ = Phase::List; // stay on the list with a status note
            layoutWidgets();
        }
        else if (auto* welcome = std::get_if<chess::net::WelcomeMsg>(&msg)) {
            // An opponent matched us while browsing: fall back into play.
            std::optional<std::pair<double, double>> opponentRating;
            if (welcome->rated)
                opponentRating =
                    std::make_pair(welcome->rating, welcome->deviation);
            app_.switchScreen(std::make_unique<GameScreen>(
                app_, welcome->color, welcome->opponent, opponentRating,
                welcome->rated, welcome->timeControl, welcome->resumeToken,
                welcome->startFen, welcome->arena, false, welcome->rounds,
                welcome->variant));
            return;
        }
    }

    // The server dropped us while browsing.
    if (app_.connection().state() != ConnectionState::Connected
        && app_.connection().state() != ConnectionState::Connecting) {
        status_.setText(tr("Not connected. Leave and connect again."));
        if (phase_ == Phase::Busy)
            phase_ = Phase::List;
        layoutWidgets();
    }
}

void HistoryScreen::draw(sf::RenderWindow& window)
{
    auto& font = app_.font();

    bg_.draw(window);
    title_.draw(window, font);
    status_.draw(window, font);

    if (phase_ == Phase::List || phase_ == Phase::Busy) {
        for (auto& row : rowButtons_)
            row.draw(window, font);
        if (mineToggleable_)
            mineCheck_.draw(window, font);
        backBtn_.draw(window, font);

        if (phase_ == Phase::Busy) {
            status_.setPosition({panelX_ + 20.f, PanelY + 100.f});
            status_.draw(window, font);
            status_.setPosition({panelX_ + 20.f, PanelY + PanelH - 34.f});
        }
        return;
    }

    // Detail view
    detailPanel_.draw(window);
    detailTitle_.draw(window, font);
    detailMeta_.draw(window, font);
    detailSans_.draw(window, font);
    watchBtn_.draw(window, font);
    copyBtn_.draw(window, font);
    backBtn_.draw(window, font);
}

} // namespace chess::client
