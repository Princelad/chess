#include "app.h"

#include "asset_paths.h"
#include "screens/menu_screen.h"
#include "screens/play_hub_screen.h"
#include "ui/fonts.h"
#include "ui/strings.h"
#include "ui/text.h"
#include "ui/theme.h"
#include "version.h"

#include <algorithm>
#include <iostream>

namespace chess::client {

App::App()
    : window_(sf::VideoMode({WindowWidth, WindowHeight}),
              std::string("chess v") + kAppVersion,
              sf::Style::Titlebar | sf::Style::Close | sf::Style::Resize)
    , config_(Config::defaultPath())
    , viewport_(WindowWidth, WindowHeight)
{
    window_.setFramerateLimit(120);
    loadAssets();
    // Audit 7.1: read the sound settings AFTER loadAssets() — the Config
    // ctor does not auto-load, so the pre-load reads always saw the
    // defaults and every start played unmuted at volume 100 until the
    // Settings screen happened to re-apply the saved values.
    sounds_.setEnabled(!config_.getBool("sound.muted", false));
    sounds_.setVolume(std::clamp(config_.getInt("sound.volume", 100), 0, 100));
    // 23.3 accessibility: apply saved palette and window scale before any
    // screen is constructed (widgets capture colors at construction).
    ui::applyHighContrast(highContrast());
    applyUiScale();
    ui::strings::setLanguage(language());
    // 17.4: the play hub is the app's home; see createHomeScreen().
    screen_ = createHomeScreen();
}

std::unique_ptr<Screen> App::createHomeScreen()
{
    // Audit 9.3: one source for the app's home screen — the ctor and
    // goHome()/goBack()'s empty-stack fallback must agree, or a back
    // button lands somewhere the app never considers "home".
    // 17.4: config `general.entry` (any value other than the default
    // "hub") opts back to the old menu for one version.
    if (config_.get("general.entry", "hub") == "hub")
        return std::make_unique<PlayHubScreen>(*this);
    return std::make_unique<MenuScreen>(*this);
}

sf::Vector2f App::toLocal(sf::Vector2i pixel) const
{
    return window_.mapPixelToCoords(pixel, view_);
}

void App::buildView(unsigned int width, unsigned int height)
{
    if (width == 0 || height == 0) return;
    const float logicalW = metrics_.width;
    const float logicalH = metrics_.height;
    const float scale = metrics_.scale;

    view_ = sf::View({logicalW / 2.f, logicalH / 2.f}, {logicalW, logicalH});
    const float left = (static_cast<float>(width) - logicalW * scale)
                       / (2.f * static_cast<float>(width));
    const float top = (static_cast<float>(height) - logicalH * scale)
                      / (2.f * static_cast<float>(height));
    view_.setViewport(sf::FloatRect(
        sf::Vector2f(left, top),
        sf::Vector2f(logicalW * scale / static_cast<float>(width),
                     logicalH * scale / static_cast<float>(height))));
}

void App::updateCanvas(unsigned int width, unsigned int height)
{
    const float previousWidth = metrics_.width;
    metrics_ = canvas::forWindow(static_cast<float>(width),
                                 static_cast<float>(height));
    ui::setRenderScale(metrics_.scale);
    buildView(width, height);
    if (metrics_.width != previousWidth) {
        if (screen_) screen_->relayout();
        for (auto& parked : stack_)
            if (parked) parked->relayout();
    }
}

void App::applyUiScale()
{
    const int percent = uiScale();
    const unsigned width = accessibility::scaledExtent(WindowWidth, percent);
    const unsigned height = accessibility::scaledExtent(WindowHeight, percent);
    window_.setSize({ width, height });
    viewport_ = { width, height };
    updateCanvas(width, height);
}

void App::loadAssets()
{
    config_.load();
    if (!config_.has("general.auto_queen")) config_.setBool("general.auto_queen", true);
    if (!config_.has("board.colors")) config_.set("board.colors", "classic");
    if (!config_.has("board.show_coordinates")) config_.setBool("board.show_coordinates", true);
    if (!config_.has("pieces.path")) config_.set("pieces.path", "");
    if (!config_.has("pieces.set")) config_.set("pieces.set", "cburnett");
    if (!config_.has("sound.volume")) config_.setInt("sound.volume", 100);
    if (!config_.has("sound.muted")) config_.setBool("sound.muted", false);
    if (!config_.has("animation.enabled")) config_.setBool("animation.enabled", true);
    if (!config_.has("general.last_host")) config_.set("general.last_host", "localhost");
    if (!config_.has("general.last_port")) config_.set("general.last_port", "5555");
    if (!config_.has("general.last_name")) config_.set("general.last_name", "");
    if (!config_.has("general.language")) config_.set("general.language", "en");
    config_.set("general.language",
        ui::strings::normalizeLanguage(config_.get("general.language", "en")));
    if (!config_.has("animation.duration")) config_.set("animation.duration", "0.3");
    if (!config_.has("accessibility.high_contrast"))
        config_.setBool("accessibility.high_contrast", false);
    if (!config_.has("accessibility.reduced_motion"))
        config_.setBool("accessibility.reduced_motion", false);
    if (!config_.has("accessibility.ui_scale"))
        config_.setInt("accessibility.ui_scale", 100);
    config_.setInt("accessibility.ui_scale",
        accessibility::normalizeUiScale(
            config_.getInt("accessibility.ui_scale", 100)));
    config_.save();

    lastHost_ = config_.get("general.last_host", "localhost");
    lastPort_ = config_.get("general.last_port", "5555");
    lastName_ = config_.get("general.last_name", "");

    font_.emplace();
    // Asset roots (CHESS_ASSETS env override + the three relative roots)
    // first, then the common system font locations as a fallback.
    bool fontOk = false;
    for (const std::string& root : assetRoots()) {
        if (font_->openFromFile(root + "fonts/Inter-Regular.ttf")) {
            fontOk = true;
            break;
        }
    }
    if (!fontOk) {
        // Asset roots missed and no bundled candidate — fall back through
        // likely system fonts on each platform (openFromFile fails silently,
        // ordered Linux → Windows → macOS).
        const char* paths[] = {
            "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
            "/usr/share/fonts/TTF/DejaVuSans.ttf",
            "C:/Windows/Fonts/arial.ttf",
            "C:/Windows/Fonts/consola.ttf",
            "/System/Library/Fonts/Helvetica.ttc",
            "/System/Library/Fonts/HelveticaNeue.ttc",
        };
        for (const char* p : paths)
            if (font_->openFromFile(p)) { fontOk = true; break; }
    }
    if (!fontOk)
        std::cerr << "Warning: no font loaded, text may be invisible\n";

    boldFont_.emplace();
    bool boldOk = false;
    for (const std::string& root : assetRoots()) {
        if (boldFont_->openFromFile(root + "fonts/Inter-Bold.ttf")) {
            boldOk = true;
            break;
        }
    }
    if (!boldOk) {
        const char* boldPaths[] = {
            "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf",
            "/usr/share/fonts/TTF/DejaVuSans-Bold.ttf",
            "C:/Windows/Fonts/arialbd.ttf",
            "/System/Library/Fonts/Helvetica.ttc",
        };
        for (const char* p : boldPaths)
            if (boldFont_->openFromFile(p)) { boldOk = true; break; }
    }
    ui::setBoldFont(boldOk ? &*boldFont_ : &*font_);
    loadPieceTextures();
    avatarPack_ = avatars::loadAvatarPack(); // 14.3 (missing = empty, silent)
}

bool App::loadPieceTextures()
{
    const std::string customDir = config_.get("pieces.path", "");
    std::vector<std::string> dirs;
    if (!customDir.empty()) dirs.push_back(customDir);
    // Named set dirs (11.6), then the legacy flat root that predates the
    // per-set subdirectories (keeps hand-assembled trees loadable), each
    // under every asset root the runtime knows about.
    for (const std::string& root : assetRoots())
        dirs.push_back(root + "pieces/" + pieceSetDirName(pieceSet()) + "/");
    for (const std::string& root : assetRoots())
        dirs.push_back(root + "pieces/");

    const char names[2][6] = {
        { 'w','w','w','w','w','w' },
        { 'b','b','b','b','b','b' },
    };
    const char types[6] = { 'p', 'n', 'b', 'r', 'q', 'k' };

    bool allLoaded = true;
    for (int c = 0; c < 2; ++c) {
        for (int t = 0; t < 6; ++t) {
            std::string filename(1, names[c][t]);
            filename += types[t];
            filename += ".png";

            bool loaded = false;
            for (const auto& dir : dirs) {
                if (pieceTextures_[PieceIndex(
                        static_cast<Color>(c),
                        static_cast<PieceType>(t))].loadFromFile(dir + filename)) {
                    loaded = true;
                    break;
                }
            }
            if (!loaded) allLoaded = false;
        }
    }
    for (auto& tex : pieceTextures_)
        tex.setSmooth(true);
    piecesLoaded_ = allLoaded;
    if (!allLoaded)
        std::cerr << "Warning: some piece textures failed to load\n";
    return allLoaded;
}

bool App::reloadPieces()
{
    std::array<sf::Texture, 12> backup = pieceTextures_;
    const bool wasLoaded = piecesLoaded_;
    if (loadPieceTextures()) return true;

    pieceTextures_ = std::move(backup);
    piecesLoaded_ = wasLoaded;
    return false;
}

void App::switchScreen(std::unique_ptr<Screen> screen)
{
    // Audit 7.4: the old current AND the whole back stack die here — park
    // them instead of destroying mid-method (the caller may be one of
    // them).
    for (auto& parked : stack_)
        graveyard_.retire(std::move(parked));
    stack_.clear();
    graveyard_.retire(std::move(screen_));
    screen_ = std::move(screen);
}

void App::replaceScreen(std::unique_ptr<Screen> screen)
{
    graveyard_.retire(std::move(screen_));
    screen_ = std::move(screen);
}

void App::pushScreen(std::unique_ptr<Screen> screen)
{
    // Nothing dies in a push — the previous top moves UNDER the new one.
    stack_.push_back(std::move(screen_));
    screen_ = std::move(screen);
}

void App::goHome()
{
    switchScreen(createHomeScreen());
}

void App::goBack()
{
    if (stack_.empty()) {
        // Audit 9.3: every back button routes somewhere. Screens entered
        // with switchScreen (hub cards, the connect screen's browse
        // targets, the post-game and dropped-link egress) deliberately
        // leave no stack entry, so "back" from one of them is the app
        // home — the very screen the app starts on. The old `return`
        // left those buttons dead: Settings from the hub, the leaderboard
        // and archive browsers, and the connect screen after a game all
        // ignored Back/Esc.
        goHome();
        return;
    }
    // Audit 7.4: the replaced current dies here — park it.
    graveyard_.retire(std::move(screen_));
    screen_ = std::move(stack_.back());
    stack_.pop_back();
}

void App::run()
{
    constexpr float FixedDt = 1.f / 60.f;
    float accumulator = 0.f;
    sf::Clock clock;

    while (window_.isOpen()) {
        float frameTime = clock.restart().asSeconds();
        if (frameTime > 0.25f) frameTime = 0.25f;
        accumulator += frameTime;

        while (const auto event = window_.pollEvent()) {
            if (event->is<sf::Event::Closed>()) {
                window_.close();
                return;
            }
            if (const auto* resized = event->getIf<sf::Event::Resized>()) {
                viewport_ = resized->size;
                updateCanvas(viewport_.x, viewport_.y);
            }
            if (screen_) screen_->handleEvent(*event);
        }

        while (accumulator >= FixedDt) {
            if (screen_) screen_->update(FixedDt);
            accumulator -= FixedDt;
        }

        window_.clear(ui::pal::bgApp);
        window_.setView(view_);
        if (screen_) screen_->draw(window_);
        window_.display();

        // Audit 7.4: end of frame — nothing is mid-method, so the screens
        // parked by this frame's transitions can finally be destroyed.
        graveyard_.reap();
    }
}

} // namespace chess::client
