#pragma once

#include <array>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <chess/board.h>
#include <chess/net/messages.h>
#include <chess/types.h>
#include "accessibility.h"
#include "canvas_layout.h"
#include "config.h"
#include "ui/strings.h"
#include "ui/theme.h"
#include "connection.h"
#include "eval_harness.h"
#include "piece_sets.h"
#include "sfx.h"
#include "themes.h"
#include "avatars.h"

#include <SFML/Graphics.hpp>

namespace chess::client {

class App;

class Screen {
public:
    virtual ~Screen() = default;
    virtual void handleEvent(const sf::Event& event) = 0;
    virtual void update(float dtSec) = 0;
    virtual void draw(sf::RenderWindow& window) = 0;
    // Adaptive canvas: reposition widgets after the logical width changes.
    // Only geometry may change here — never game/network/engine state.
    virtual void relayout() {}
};

// Audit 7.4 (planned round 7, shipped round 9): screens call
// switchScreen/pushScreen/goBack from their own handlers — before the
// graveyard, the reassignment destroyed the caller mid-method, and every
// call site survived only through the "return immediately after the
// switch" discipline (11.2's applyResume rule, the 12.3 drawer rule, the
// 12.4 openBrowseTarget returns). Transitions now PARK dying screens
// here; App::run() reaps once per frame after draw, so a handler that
// keeps touching `this` after the call stays valid and the discipline
// becomes style, not memory safety.
class ScreenGraveyard {
public:
    void retire(std::unique_ptr<Screen> screen)
    {
        if (screen) pending_.push_back(std::move(screen));
    }

    // Destroys everything parked since the last reap. Swaps into a local
    // first: a destructor that calls back into retire() (defensive) then
    // parks into the member instead of invalidating this destruction.
    void reap()
    {
        if (pending_.empty()) return;
        std::vector<std::unique_ptr<Screen>> dying;
        dying.swap(pending_);
    }

    bool empty() const { return pending_.empty(); }

private:
    std::vector<std::unique_ptr<Screen>> pending_;
};

class App {
public:
    App();
    void run();
    void switchScreen(std::unique_ptr<Screen> screen);
    // Replaces the current screen without touching the back stack; used
    // when a Settings toggle restyles the open Settings screen in place.
    void replaceScreen(std::unique_ptr<Screen> screen);
    void pushScreen(std::unique_ptr<Screen> screen);
    void goBack();
    // Audit 9.3: the app's home screen — the play hub, or the legacy menu
    // when `general.entry` opts out. Clears the back stack.
    void goHome();

    sf::Font& font() { return *font_; }
    Connection& connection() { return connection_; }
    SoundManager& sounds() { return sounds_; }

    // Map a window-space mouse pixel to logical (view-space) coordinates.
    sf::Vector2f toLocal(sf::Vector2i pixel) const;

    sf::Vector2u viewportSize() const { return viewport_; }

    void setLastConnection(const std::string& host, const std::string& port, const std::string& name) {
        lastHost_ = host;
        lastPort_ = port;
        lastName_ = name;
        // Persisted (never the password — it is never stored client-side).
        config_.set("general.last_host", host);
        config_.set("general.last_port", port);
        config_.set("general.last_name", name);
        config_.save();
    }
    const std::string& lastHost() const { return lastHost_; }
    const std::string& lastPort() const { return lastPort_; }
    const std::string& lastName() const { return lastName_; }

    // Own account profile (10.2). Kept when present so the HUD and settings
    // can display the live rating; guests simply never have one.
    const std::optional<chess::net::ProfileMsg>& profile() const { return profile_; }
    void setProfile(chess::net::ProfileMsg profile) { profile_ = std::move(profile); }
    void clearProfile() { profile_.reset(); }

    bool autoQueen() const { return config_.getBool("general.auto_queen", true); }
    void setAutoQueen(bool on)
    {
        config_.setBool("general.auto_queen", on);
        config_.save();
    }

    std::string language() const
    {
        return ui::strings::normalizeLanguage(config_.get("general.language", "en"));
    }
    void setLanguage(const std::string& tag)
    {
        const std::string normalized = ui::strings::normalizeLanguage(tag);
        config_.set("general.language", normalized);
        config_.save();
        ui::strings::setLanguage(normalized);
    }

    // 23.3 accessibility settings. Reduced motion lives in config directly
    // (motion.h reads it); contrast swaps the active UI palette and UI scale
    // resizes the window while keeping the logical 960x640 layout.
    bool highContrast() const
    {
        return config_.getBool("accessibility.high_contrast", false);
    }
    void setHighContrast(bool on)
    {
        config_.setBool("accessibility.high_contrast", on);
        config_.save();
        ui::applyHighContrast(on);
    }
    int uiScale() const
    {
        return accessibility::normalizeUiScale(
            config_.getInt("accessibility.ui_scale", 100));
    }
    void setUiScale(int percent)
    {
        const int scale = accessibility::normalizeUiScale(percent);
        config_.setInt("accessibility.ui_scale", scale);
        config_.save();
        applyUiScale();
    }

    // 16.1 eval harness: report cache + background engine worker. The engine
    // spawns only via ensureEngine() (lazily, on report use) — hasEngine()
    // never spawns, so tests and engine-less machines keep all 16.* UI hidden.
    EvalHarness& evalHarness() { return evalHarness_; }

    BoardTheme boardTheme() const
    {
        return boardThemeFromName(config_.get("board.colors", "classic"));
    }
    void setBoardTheme(BoardTheme theme)
    {
        config_.set("board.colors", boardThemeName(theme));
        config_.save();
    }

    // Named piece set (11.6): directory under assets/pieces/. The explicit
    // custom path (`pieces.path`) keeps priority over the named set.
    PieceSet pieceSet() const
    {
        return pieceSetFromName(config_.get("pieces.set", "cburnett"));
    }
    void setPieceSet(PieceSet set)
    {
        config_.set("pieces.set", pieceSetDirName(set));
        config_.save();
    }

    bool showCoordinates() const
    {
        return config_.getBool("board.show_coordinates", true);
    }
    void setShowCoordinates(bool on)
    {
        config_.setBool("board.show_coordinates", on);
        config_.save();
    }

    // 14.4 coordinates style — where the labels sit when they show.
    CoordinateStyle coordinateStyle() const
    {
        return coordinateStyleFromName(config_.get("board.coordinates", "corner"));
    }
    void setCoordinateStyle(CoordinateStyle style)
    {
        config_.set("board.coordinates", coordinateStyleName(style));
        config_.save();
    }

    const Config& config() const { return config_; }
    Config& config() { return config_; }

    static constexpr int PieceIndex(Color c, PieceType t) {
        return static_cast<int>(c) * 6 + static_cast<int>(t);
    }
    const sf::Texture& pieceTexture(Color color, PieceType type) const {
        return pieceTextures_[PieceIndex(color, type)];
    }
    bool piecesLoaded() const { return piecesLoaded_; }

    // Reload piece textures from the configured piece-set path; falls back to
    // the previous textures if loading fails. Returns true on full success.
    bool reloadPieces();

    // 14.3 avatar pack (loaded once at startup; missing dir = empty pack,
    // every draw site degrades to the procedural emblem).
    const avatars::AvatarPack& avatarPack() const { return avatarPack_; }
    void setAvatarPack(avatars::AvatarPack pack) { avatarPack_ = std::move(pack); }

    static constexpr unsigned int WindowWidth = 960;
    static constexpr unsigned int WindowHeight = 640;

    float canvasWidth() const { return metrics_.width; }
    float canvasHeight() const { return metrics_.height; }
    float renderScale() const { return metrics_.scale; }

private:
    void loadAssets();
    bool loadPieceTextures();
    void buildView(unsigned int width, unsigned int height);
    void updateCanvas(unsigned int width, unsigned int height);
    void applyUiScale();
    std::unique_ptr<Screen> createHomeScreen();

    sf::RenderWindow window_;
    Connection connection_;
    Config config_;
    SoundManager sounds_;
    // 16.1: lazily spawns its engine; declared BEFORE the screens so the
    // screens (destroyed in reverse order) outlive the report cache and its
    // worker — no screen dtor can touch a dead harness.
    EvalHarness evalHarness_;
    std::unique_ptr<Screen> screen_;
    std::vector<std::unique_ptr<Screen>> stack_;
    // Audit 7.4: screens killed by this frame's transitions, reaped after
    // draw (ScreenGraveyard above).
    ScreenGraveyard graveyard_;
    std::optional<sf::Font> font_;
    std::optional<sf::Font> boldFont_;
    std::array<sf::Texture, 12> pieceTextures_;
    bool piecesLoaded_ = false;
    avatars::AvatarPack avatarPack_;
    std::string lastHost_ = "localhost";
    std::string lastPort_ = "5555";
    std::string lastName_;
    std::optional<chess::net::ProfileMsg> profile_;
    sf::View view_;
    sf::Vector2u viewport_;
    canvas::Metrics metrics_{ static_cast<float>(WindowWidth),
                              static_cast<float>(WindowHeight), 1.f };
};

} // namespace chess::client
