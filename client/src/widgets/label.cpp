#include "label.h"

#include "ui/fonts.h"
#include "ui/text.h"

namespace chess::client {

Label::Label(std::string text, unsigned int fontSize, sf::Color color)
    : text_(std::move(text))
    , fontSize_(fontSize)
    , color_(color)
{
}

namespace {
const sf::Font& labelFont(const sf::Font& regular, unsigned size)
{
    // 24.1 hierarchy: titles and section/field headers take the bold weight.
    return ui::selectFont(regular, size >= ui::type::Status);
}
} // namespace

sf::FloatRect Label::bounds(const sf::Font& font) const
{
    return ui::ScaledText(labelFont(font, fontSize_), text_, fontSize_).getLocalBounds();
}

sf::Vector2f Label::size(const sf::Font& font) const
{
    const auto b = bounds(font);
    return { b.size.x, b.size.y };
}

void Label::draw(sf::RenderWindow& window, const sf::Font& font) const
{
    ui::ScaledText drawable(labelFont(font, fontSize_), text_, fontSize_);
    drawable.setFillColor(color_);
    drawable.setPosition(position_);
    drawable.draw(window);
}

} // namespace chess::client