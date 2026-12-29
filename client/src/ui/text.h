#pragma once

#include <SFML/Graphics/Color.hpp>
#include <SFML/Graphics/Font.hpp>
#include <SFML/Graphics/RenderTarget.hpp>
#include <SFML/Graphics/Text.hpp>
#include <SFML/System/Vector2.hpp>

#include <cmath>
#include <cstdint>
#include <string>

namespace chess::client::ui {

// Approach A: rasterize glyphs at the physical device scale and draw with a
// matching inverse transform so glyphs stay sharp while layout math stays in
// logical units (height always 640).
inline float& renderScaleSlot()
{
    static float scale = 1.f;
    return scale;
}

inline void setRenderScale(float scale)
{
    renderScaleSlot() = (scale > 0.f && std::isfinite(scale)) ? scale : 1.f;
}

inline float renderScale() { return renderScaleSlot(); }

inline unsigned rasterSize(unsigned logical, float scale)
{
    if (scale <= 0.f || !std::isfinite(scale)) scale = 1.f;
    const long px = std::lround(static_cast<double>(logical) * scale);
    return static_cast<unsigned>(px < 1 ? 1 : px);
}

inline sf::FloatRect logicalBounds(sf::FloatRect pixelBounds, float scale)
{
    if (scale <= 0.f || !std::isfinite(scale)) scale = 1.f;
    return sf::FloatRect(
        sf::Vector2f(pixelBounds.position.x / scale,
                     pixelBounds.position.y / scale),
        sf::Vector2f(pixelBounds.size.x / scale,
                     pixelBounds.size.y / scale));
}

// Drop-in logical-unit replacement for a raw sf::Text. The inner text is
// kept in raster pixels; every bound getter converts back to logical units.
class ScaledText {
public:
    ScaledText(const sf::Font& font, const std::string& text,
               unsigned int characterSize)
        : inner_(font, text, characterSize)
        , text_(text)
        , size_(characterSize)
    {
    }

    void setString(const std::string& text)
    {
        if (text_ == text) return;
        text_ = text;
        inner_.setString(text_);
    }

    void setCharacterSize(unsigned int size)
    {
        if (size_ == size) return;
        size_ = size;
        resync();
    }

    void setFillColor(sf::Color color) { inner_.setFillColor(color); }
    void setStyle(std::uint32_t style) { inner_.setStyle(style); }

    void setPosition(sf::Vector2f position)
    {
        position_ = position;
        inner_.setPosition(position);
    }

    void setOrigin(sf::Vector2f origin)
    {
        origin_ = origin;
        inner_.setOrigin(origin * renderScale());
    }

    sf::FloatRect getLocalBounds() const
    {
        resync();
        return logicalBounds(inner_.getLocalBounds(), renderScale());
    }

    sf::FloatRect getGlobalBounds() const
    {
        resync();
        return inner_.getGlobalBounds();
    }

    void draw(sf::RenderTarget& target) const
    {
        resync();
        target.draw(inner_);
    }

private:
    void resync() const
    {
        const float scale = renderScale();
        if (syncedScale_ == scale && syncedSize_ == size_) return;
        syncedScale_ = scale;
        syncedSize_ = size_;
        inner_.setCharacterSize(rasterSize(size_, scale));
        inner_.setOrigin(origin_ * scale);
        const float inv = 1.f / scale;
        inner_.setScale({ inv, inv });
    }

    mutable sf::Text inner_;
    std::string text_;
    unsigned int size_;
    sf::Vector2f position_{ 0.f, 0.f };
    mutable sf::Vector2f origin_{ 0.f, 0.f };
    mutable float syncedScale_ = -1.f;
    mutable unsigned int syncedSize_ = 0;
};

} // namespace chess::client::ui
