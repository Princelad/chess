#pragma once

#include "app.h"
#include "board_layout.h"
#include "boardview.h"
#include "lessons.h"
#include "widgets/button.h"

#include <chess/board.h>

#include <string>
#include <vector>

namespace chess::client {

// 21.4: read-only annotated lesson browser over the bundled
// assets/lessons.pgn. Steps through each lesson's mainline positions,
// showing the per-step comment, last-move highlight and parsed arrows /
// circles; pure parsing lives in lessons.{h,cpp}.
class LessonScreen : public Screen {
public:
    explicit LessonScreen(App& app);

    void handleEvent(const sf::Event& event) override;
    void update(float dtSec) override;
    void draw(sf::RenderWindow& window) override;
    void relayout() override;

private:
    const Lesson* currentLesson() const;
    const LessonStep* currentStep() const;
    void loadLesson(int index);
    void stepBy(int delta);
    void lessonBy(int delta);
    void refreshBoard();
    void layoutPanel();
    void drawHelpOverlay(sf::RenderWindow& window);

    App& app_;
    std::vector<Lesson> lessons_;
    int lessonIndex_ = 0;
    int stepIndex_ = 0;
    Board board_;
    BoardView boardView_;
    layout::BoardLayout panelLayout_;
    HighlightState hl_;
    bool showingHelp_ = false;

    Button prevBtn_;
    Button nextBtn_;
    Button prevLessonBtn_;
    Button nextLessonBtn_;
    Button backBtn_;
};

} // namespace chess::client
