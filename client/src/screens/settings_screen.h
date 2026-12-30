#pragma once

#include "app.h"
#include "widgets/button.h"
#include "widgets/checkbox.h"
#include "widgets/label.h"
#include "widgets/panel.h"
#include "widgets/text_field.h"

namespace chess::client {

class SettingsScreen : public Screen {
public:
    explicit SettingsScreen(App& app, std::string initialStatus = {});

    void handleEvent(const sf::Event& event) override;
    void update(float dtSec) override;
    void draw(sf::RenderWindow& window) override;
    void relayout() override { layoutRows(); }

private:
    enum FocusId {
        FocusAutoQueen,
        FocusCoords,
        FocusAnimToggle,
        FocusHighContrast,
        FocusReducedMotion,
        FocusAnimDurPrev,
        FocusAnimDurNext,
        FocusLanguagePrev,
        FocusLanguageNext,
        FocusSoundToggle,
        FocusSoundVolPrev,
        FocusSoundVolNext,
        FocusThemePrev,
        FocusThemeNext,
        FocusCoordStylePrev,
        FocusCoordStyleNext,
        FocusPieceSetPrev,
        FocusPieceSetNext,
        FocusUiScalePrev,
        FocusUiScaleNext,
        FocusPiecesField,
        FocusApply,
        FocusReset,
        FocusBack,
        FocusCount
    };

    void layoutRows();
    void focusNext(bool down);
    void applyFocus();
    void updateThemeLabel();
    void updateCoordStyleLabel();
    void cycleCoordStyle(int dir);
    void updatePieceSetLabel();
    void cyclePieceSet(int dir);
    void updateAnimDurLabel();
    void cycleAnimDur(int dir);
    void updateLanguageLabel();
    void cycleLanguage(int dir);
    void updateSoundVolLabel();
    void cycleSoundVol(int dir);
    void updateUiScaleLabel();
    void cycleUiScale(int dir);
    void applyPiecesPath();
    void resetDefaults();
    void setStatus(const std::string& text);

    App& app_;
    Label title_;
    Label hint_;

    // 14.5: sectioned panels (larger touch rows, grouped chrome).
    Panel gameplayPanel_;
    Label gameplayLabel_;
    Panel soundPanel_;
    Label soundLabel_;
    Panel boardPanel_;
    Label boardLabel_;

    // 23.3 accessibility panel under Board & pieces on the right.
    Panel accessibilityPanel_;
    Label accessibilityLabel_;
    Checkbox highContrastCheck_;
    Checkbox reducedMotionCheck_;
    Button uiScalePrev_;
    Button uiScaleNext_;
    Label uiScaleName_;

    Checkbox autoQueenCheck_;
    Checkbox coordsCheck_;

    Checkbox animCheck_;
    Button animDurPrev_;
    Button animDurNext_;
    Label animDurName_;

    Button languagePrev_;
    Button languageNext_;
    Label languageName_;

    Checkbox soundCheck_;
    Button soundVolPrev_;
    Button soundVolNext_;
    Label soundVolName_;

    Button themePrev_;
    Button themeNext_;
    Label themeName_;

    // 14.4: where the coordinates sit (corner / inside), cycled like the
    // theme; the show_coordinates checkbox stays the on/off master.
    Button coordStylePrev_;
    Button coordStyleNext_;
    Label coordStyleName_;

    Button pieceSetPrev_;
    Button pieceSetNext_;
    Label pieceSetName_;

    Label piecesCaption_;
    TextField piecesField_;
    Button applyBtn_;
    Label status_;

    Button resetBtn_;
    Button backBtn_;

    int focusIdx_ = 0;
};

} // namespace chess::client