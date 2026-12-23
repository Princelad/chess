#pragma once

#include "config.h"
#include "ui/strings.h"

#include <chess/time_compat.h>

#include <SFML/Graphics/Color.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <ctime>
#include <optional>
#include <string>
#include <vector>

namespace chess::client {

// One chat line as rendered (11.8). `name` empty = a system line ("Draw
// offer received", mute feedback, ...); the sender's own echo uses the
// fixed `YouName` below so it colors distinctly from opponents.
struct ChatEntry {
    std::string name;
    std::string text;
    std::int64_t epochSec = 0;
};

inline std::string YouName() { return ui::strings::tr("You"); }

// 15.4: the chat renderer's width estimation, hoisted into the pure chat
// module. Chat text renders at exactly one size (type::Small, 13 px), so
// the truncation math is a fixed ~6 px per glyph; chatMaxChars turns a
// remaining pixel width into the glyph budget the line renderer truncates
// each part into.
constexpr float chatGlyphWidth = 6.f;

inline std::size_t chatMaxChars(float widthPx)
{
    return static_cast<std::size_t>(std::max(0.f, widthPx) / chatGlyphWidth);
}

// Local-time "HH:MM" from an epoch second (the wall clock at arrival).
inline std::string chatTimestamp(std::int64_t epochSec)
{
    const std::time_t t = static_cast<std::time_t>(epochSec);
    std::tm local{};
    chess::time_compat::localTime(t, local);
    char buf[8];
    std::strftime(buf, sizeof buf, "%H:%M", &local);
    return buf;
}

// Deterministic per-name color: FNV-1a over the bytes picks one of a small
// palette of light hues readable on the dark chat panel. Same name always
// lands on the same color across the session (and across OS runs).
inline sf::Color chatNameColor(const std::string& name)
{
    static const sf::Color palette[] = {
        sf::Color(255, 200, 110), sf::Color(140, 220, 140),
        sf::Color(140, 190, 255), sf::Color(255, 150, 150),
        sf::Color(220, 160, 255), sf::Color(130, 230, 220),
        sf::Color(255, 190, 220), sf::Color(200, 200, 140),
        sf::Color(170, 170, 255), sf::Color(230, 230, 230),
    };
    std::uint64_t hash = 1469598103934665603ull; // FNV-1a offset basis
    for (unsigned char c : name) {
        hash ^= c;
        hash *= 1099511628211ull; // FNV-1a prime
    }
    return palette[hash % (sizeof palette / sizeof palette[0])];
}

// Per-player mute list (11.8), persisted as config `chat.muted` (CSV of
// names, blank-ignored). Client-local only: the server never learns who is
// muted; a muted line simply never enters this client's log.
using ChatMuteList = std::vector<std::string>;

// A mute name survives the INI store only when load()'s trim and comment
// rules keep it byte-identical on reload: '#' or ';' start a comment,
// '=' splits key/value, '[' opens a section header, control characters
// and edge blanks are trimmed away. The mute command refuses the rest —
// a silently persisted-but-different name would mute nothing after a
// restart (audit hardening).
inline bool chatMuteNamePersistable(const std::string& name)
{
    if (name.empty())
        return false;
    if (name.front() == '[' || name.front() == '#' || name.front() == ';')
        return false;
    for (unsigned char c : name) {
        if (c == '#' || c == ';' || c == '=' || c == ',' || c < ' ')
            return false; // covers '\n', '\r', tabs-as-controls; ',' is the
                          // CSV separator a mute list round-trips through
    }
    const char front = name.front(), back = name.back();
    if (front == ' ' || front == '\t' || back == ' ' || back == '\t')
        return false;
    return true;
}

inline ChatMuteList chatMutedFromConfig(const Config& config)
{
    ChatMuteList names;
    std::string csv = config.get("chat.muted", "");
    std::string current;
    auto flush = [&]() {
        if (!current.empty()) names.push_back(current);
        current.clear();
    };
    for (char c : csv) {
        if (c == ',')
            flush();
        else
            current += c;
    }
    flush();
    return names;
}

inline std::string chatSaveMuted(const ChatMuteList& names)
{
    std::string csv;
    for (const auto& name : names) {
        if (!csv.empty()) csv += ',';
        csv += name;
    }
    return csv;
}

inline bool chatIsMuted(const ChatMuteList& names, const std::string& name)
{
    for (const auto& muted : names)
        if (muted == name)
            return true;
    return false;
}

// Toggles one name in the config-persisted list; returns the new muted
// state. Does not save — the caller persists (it may batch other keys).
inline bool chatToggleMute(Config& config, const std::string& name)
{
    ChatMuteList names = chatMutedFromConfig(config);
    bool nowMuted = !chatIsMuted(names, name);
    if (nowMuted)
        names.push_back(name);
    else
        names.erase(std::remove(names.begin(), names.end(), name), names.end());
    config.set("chat.muted", chatSaveMuted(names));
    return nowMuted;
}

// Runs a client-local slash command. Returns the system line to log when
// `text` was a command, or nullopt when it must go to the server as an
// ordinary message. The name is the rest of the line (names may contain
// spaces); the config re-persists on every mute toggle.
inline std::optional<std::string> chatRunCommand(Config& config,
                                                const std::string& text)
{
    if (text.empty() || text.front() != '/')
        return std::nullopt;
    const std::size_t space = text.find(' ');
    const std::string cmd = space == std::string::npos
        ? text : text.substr(0, space);
    std::string name = space == std::string::npos
        ? "" : text.substr(space + 1);
    while (!name.empty() && (name.front() == ' ' || name.front() == '\t'))
        name.erase(name.begin());
    while (!name.empty() && (name.back() == ' ' || name.back() == '\t'))
        name.pop_back();
    if ((cmd == "/mute" || cmd == "/unmute") && !name.empty()) {
        if (!chatMuteNamePersistable(name))
            return ui::strings::tr("That name can't be muted safely");
        const bool muted = chatToggleMute(config, name);
        config.save();
        return ui::strings::format(
            muted ? "{0} muted" : "{0} unmuted", {name});
    }
    return ui::strings::tr("Commands: /mute <name>, /unmute <name>");
}

} // namespace chess::client
