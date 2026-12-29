#pragma once

#include <SFML/Graphics/Font.hpp>

namespace chess::client::ui {

// 24.1: the bundled Inter-Bold weight rides beside Inter-Regular so text
// hierarchy can use real bold glyphs without threading a second font through
// every widget draw signature. App owns both fonts and registers the bold
// one here at startup; headless callers that never register it degrade to
// the font they pass in.
inline const sf::Font*& boldFontSlot()
{
    static const sf::Font* font = nullptr;
    return font;
}

inline void setBoldFont(const sf::Font* font) { boldFontSlot() = font; }

inline const sf::Font& selectFont(const sf::Font& regular, bool bold)
{
    if (bold) {
        if (const sf::Font* weight = boldFontSlot()) return *weight;
    }
    return regular;
}

} // namespace chess::client::ui
