#include "lesson_screen.h"

#include "asset_paths.h"
#include "keyboard.h"
#include "ui/strings.h"
#include "ui/text.h"
#include "ui/theme.h"
#include "ui_helpers.h"

#include <algorithm>

namespace chess::client {

using ui::strings::format;
using ui::strings::tr;

LessonScreen::LessonScreen(App& app)
    : app_(app)
    , boardView_(static_cast<float>(App::WindowWidth),
                 static_cast<float>(App::WindowHeight),
                 Color::White,
                 app.boardTheme(),
                 app.showCoordinates(),
                 app.coordinateStyle())
    , panelLayout_(layout::composeBoardLayout(
          app.canvasWidth(), static_cast<float>(App::WindowHeight), boardView_,
          layout::BoardLayoutOptions{false, false, false, false, false, false,
                                     true}))
{
    lessons_ = loadLessonsFromDirs(assetRoots());

    prevBtn_.setLabel(tr("Previous move"));
    prevBtn_.setStyle(ui::buttonSecondary());
    prevBtn_.setOnClick([this] { stepBy(-1); });

    nextBtn_.setLabel(tr("Next move"));
    nextBtn_.setStyle(ui::buttonSecondary());
    nextBtn_.setOnClick([this] { stepBy(1); });

    prevLessonBtn_.setLabel(tr("Previous lesson"));
    prevLessonBtn_.setStyle(ui::buttonSubtle());
    prevLessonBtn_.setOnClick([this] { lessonBy(-1); });

    nextLessonBtn_.setLabel(tr("Next lesson"));
    nextLessonBtn_.setStyle(ui::buttonSubtle());
    nextLessonBtn_.setOnClick([this] { lessonBy(1); });

    backBtn_.setLabel(tr("Back"));
    backBtn_.setIcon(ui::icons::IconKind::ArrowBack);
    backBtn_.setStyle(ui::buttonDanger());
    backBtn_.setOnClick([this] { app_.goBack(); });
    layoutPanel();

    if (!lessons_.empty())
        loadLesson(0);
    else
        refreshBoard();
}

void LessonScreen::relayout()
{
    panelLayout_ = layout::composeBoardLayout(
        app_.canvasWidth(), static_cast<float>(App::WindowHeight), boardView_,
        layout::BoardLayoutOptions{false, false, false, false, false, false,
                                   true});
    layoutPanel();
}

void LessonScreen::layoutPanel()
{
    auto placePair = [&](Button& first, Button& second, float y) {
        first.setRect(panelLayout_.actionRectAt(y, 0, 150.f, 6.f));
        second.setRect(panelLayout_.actionRectAt(y, 1, 150.f, 6.f));
    };
    placePair(prevBtn_, nextBtn_, panelLayout_.lessonNavY);
    placePair(prevLessonBtn_, nextLessonBtn_, panelLayout_.lessonLessonNavY);
    backBtn_.setRect(panelLayout_.actionRectAt(panelLayout_.lessonBackY, 0,
                                               150.f, 6.f));
}

const Lesson* LessonScreen::currentLesson() const
{
    if (lessonIndex_ < 0
        || lessonIndex_ >= static_cast<int>(lessons_.size()))
        return nullptr;
    return &lessons_[static_cast<std::size_t>(lessonIndex_)];
}

const LessonStep* LessonScreen::currentStep() const
{
    const Lesson* lesson = currentLesson();
    if (!lesson || stepIndex_ < 0
        || stepIndex_ >= static_cast<int>(lesson->steps.size()))
        return nullptr;
    return &lesson->steps[static_cast<std::size_t>(stepIndex_)];
}

void LessonScreen::loadLesson(int index)
{
    if (lessons_.empty()) {
        lessonIndex_ = 0;
        stepIndex_ = 0;
        refreshBoard();
        return;
    }
    lessonIndex_ = std::clamp(index, 0,
                             static_cast<int>(lessons_.size()) - 1);
    stepIndex_ = 0;
    refreshBoard();
}

void LessonScreen::stepBy(int delta)
{
    const Lesson* lesson = currentLesson();
    if (!lesson)
        return;
    const int count = static_cast<int>(lesson->moves.size());
    const int next = std::clamp(stepIndex_ + delta, 0, count);
    if (next == stepIndex_)
        return;
    stepIndex_ = next;
    refreshBoard();
}

void LessonScreen::lessonBy(int delta)
{
    if (lessons_.empty())
        return;
    const int next = std::clamp(lessonIndex_ + delta, 0,
                                static_cast<int>(lessons_.size()) - 1);
    if (next == lessonIndex_)
        return;
    loadLesson(next);
}

void LessonScreen::refreshBoard()
{
    hl_ = HighlightState{};
    const Lesson* lesson = currentLesson();
    if (!lesson) {
        board_ = Board::fromStartPos();
        return;
    }
    board_ = boardAtStep(*lesson, stepIndex_);
    if (stepIndex_ > 0) {
        const chess::Move& m =
            lesson->moves[static_cast<std::size_t>(stepIndex_ - 1)];
        if (!m.isDrop()) {
            hl_.lastMoveFrom = {
                static_cast<int>(chess::fileOf(m.from)),
                static_cast<int>(chess::rankOf(m.from))};
        }
        hl_.lastMoveTo = {
            static_cast<int>(chess::fileOf(m.to)),
            static_cast<int>(chess::rankOf(m.to))};
    }
}

void LessonScreen::handleEvent(const sf::Event& event)
{
    if (const auto* kp = event.getIf<sf::Event::KeyPressed>()) {
        if (kp->code == sf::Keyboard::Key::Escape) {
            if (showingHelp_) {
                showingHelp_ = false;
                return;
            }
            app_.goBack();
            return;
        }

        // Tier 4: the help overlay gates every other input — Escape above
        // and the Help toggle here are the only exits.
        if (showingHelp_) {
            if (keyToAction(kp->code, kp->shift) == KeyboardAction::Help)
                showingHelp_ = false;
            return;
        }

        if (keyToAction(kp->code, kp->shift) == KeyboardAction::Help) {
            showingHelp_ = true;
            return;
        }
        switch (kp->code) {
            case sf::Keyboard::Key::F:
                boardView_.toggleFlipped();
                return;
            case sf::Keyboard::Key::Left:
            case sf::Keyboard::Key::LBracket:
                stepBy(-1);
                return;
            case sf::Keyboard::Key::Right:
            case sf::Keyboard::Key::RBracket:
                stepBy(1);
                return;
            case sf::Keyboard::Key::PageUp:
                lessonBy(-1);
                return;
            case sf::Keyboard::Key::PageDown:
                lessonBy(1);
                return;
            default:
                return;
        }
    }

    if (showingHelp_)
        return;

    sf::Vector2f local(0.f, 0.f);
    if (const auto* mm = event.getIf<sf::Event::MouseMoved>())
        local = app_.toLocal(mm->position);
    else if (const auto* mb = event.getIf<sf::Event::MouseButtonPressed>())
        local = app_.toLocal(mb->position);
    else if (const auto* rb = event.getIf<sf::Event::MouseButtonReleased>())
        local = app_.toLocal(rb->position);
    else
        return;

    if (prevBtn_.handleEvent(event, local))
        return;
    if (nextBtn_.handleEvent(event, local))
        return;
    if (prevLessonBtn_.handleEvent(event, local))
        return;
    if (nextLessonBtn_.handleEvent(event, local))
        return;
    if (backBtn_.handleEvent(event, local))
        return;
}

void LessonScreen::update(float /*dtSec*/) {}

void LessonScreen::draw(sf::RenderWindow& window)
{
    auto& font = app_.font();

    boardView_.drawSquares(window);
    boardView_.drawHighlights(window, hl_, board_);
    boardView_.drawLabels(window, font);
    boardView_.drawPieces(window, font, board_, app_);
    if (const LessonStep* step = currentStep())
        boardView_.drawAnnotations(window, step->arrows, step->circles);

    const float px = panelLayout_.panelX;
    sf::RectangleShape panel(
        {panelLayout_.panelEdgeWidth, static_cast<float>(App::WindowHeight)});
    panel.setPosition({px, 0.f});
    panel.setFillColor(ui::pal::puzzlePanel);
    window.draw(panel);

    const float inset = panelLayout_.panelX + 8.f;
    const Lesson* lesson = currentLesson();
    const LessonStep* step = currentStep();

    const std::string title = lesson ? lesson->title : tr("Lessons");
    ui::ScaledText titleText(font, safeTruncate(title, 36), ui::type::Status);
    titleText.setFillColor(ui::pal::textPrimary);
    titleText.setPosition({inset, panelLayout_.lessonTitleY});
    titleText.draw(window);

    if (lesson && step) {
        std::string progress = format(
            "Lesson {0} of {1}",
            {std::to_string(lessonIndex_ + 1),
             std::to_string(lessons_.size())});
        progress += "  -  ";
        if (stepIndex_ == 0)
            progress += tr("Start position");
        else
            progress += format(
                "Move {0} of {1}",
                {std::to_string(stepIndex_),
                 std::to_string(lesson->moves.size())});
        ui::ScaledText progressText(font, progress, ui::type::Body);
        progressText.setFillColor(ui::pal::textSecondary);
        progressText.setPosition({inset, panelLayout_.lessonProgressY});
        progressText.draw(window);

        if (!lesson->description.empty()) {
            ui::ScaledText descText(font, safeTruncate(lesson->description, 46), ui::type::Small);
            descText.setFillColor(ui::pal::textGhost);
            descText.setPosition({inset, panelLayout_.lessonDescriptionY});
            descText.draw(window);
        }

        float y = panelLayout_.lessonCommentY;
        const float limit = panelLayout_.lessonCommentBottom;
        for (const auto& line : wrapLessonText(step->comment, 36)) {
            if (y + 18.f > limit)
                break;
            ui::ScaledText lineText(font, line, ui::type::Body);
            lineText.setFillColor(ui::pal::textBody);
            lineText.setPosition({inset, y});
            lineText.draw(window);
            y += 20.f;
        }
    } else {
        ui::ScaledText emptyText(font, tr("No lessons found (missing lessons.pgn)"),
                           14);
        emptyText.setFillColor(ui::pal::warnBanner);
        emptyText.setPosition({inset, panelLayout_.lessonCommentY});
        emptyText.draw(window);
    }

    const bool hasLesson = lesson && step;
    prevBtn_.setEnabled(hasLesson && stepIndex_ > 0);
    nextBtn_.setEnabled(hasLesson
                        && stepIndex_ < static_cast<int>(lesson->moves.size()));
    prevLessonBtn_.setEnabled(hasLesson && lessonIndex_ > 0);
    nextLessonBtn_.setEnabled(
        hasLesson
        && lessonIndex_ + 1 < static_cast<int>(lessons_.size()));
    backBtn_.setEnabled(true);

    prevBtn_.draw(window, font);
    nextBtn_.draw(window, font);
    prevLessonBtn_.draw(window, font);
    nextLessonBtn_.draw(window, font);
    backBtn_.draw(window, font);

    ui::ScaledText hintText(font, tr("Esc: back"), ui::type::Caption);
    hintText.setFillColor(ui::pal::textFaded);
    hintText.setPosition({inset, panelLayout_.hintY});
    hintText.draw(window);

    if (showingHelp_)
        drawHelpOverlay(window);
}

void LessonScreen::drawHelpOverlay(sf::RenderWindow& window)
{
    auto& font = app_.font();

    sf::RectangleShape dim(
        {static_cast<float>(App::WindowWidth),
         static_cast<float>(App::WindowHeight)});
    dim.setFillColor(ui::overlay::dim);
    window.draw(dim);

    const std::string lines[] = {
        tr("Lesson shortcuts"),
        tr("Left/Right or [ ] - previous/next move"),
        tr("PageUp/PageDown - previous/next lesson"),
        tr("F - flip board"),
        tr("? - toggle this help"),
        tr("Esc - back"),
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
    const float px = (static_cast<float>(App::WindowWidth) - panelW) / 2.f;
    const float py = (static_cast<float>(App::WindowHeight) - panelH) / 2.f;

    sf::RectangleShape bg({panelW, panelH});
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
            y - lb.position.y});
        t.draw(window);
        y += RowH;
    }
}

} // namespace chess::client
