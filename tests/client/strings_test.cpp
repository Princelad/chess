#include "ui/strings.h"
#include "config.h"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#include <gtest/gtest.h>

namespace chess::client {
namespace {

std::string readText(const std::filesystem::path& path)
{
    std::ifstream in(path, std::ios::binary);
    std::ostringstream out;
    out << in.rdbuf();
    return out.str();
}

std::string stripComments(const std::string& src)
{
    std::string out;
    out.reserve(src.size());
    for (std::size_t i = 0; i < src.size(); ++i) {
        if (src[i] == '"' || src[i] == '\'') {
            const char quote = src[i];
            out.push_back(src[i]);
            ++i;
            while (i < src.size()) {
                out.push_back(src[i]);
                if (src[i] == '\\' && i + 1 < src.size()) {
                    out.push_back(src[++i]);
                } else if (src[i] == quote) {
                    break;
                }
                ++i;
            }
            continue;
        }
        if (src[i] == '/' && i + 1 < src.size() && src[i + 1] == '/') {
            i += 2;
            while (i < src.size() && src[i] != '\n') ++i;
            if (i < src.size()) out.push_back('\n');
            continue;
        }
        if (src[i] == '/' && i + 1 < src.size() && src[i + 1] == '*') {
            i += 2;
            while (i + 1 < src.size()
                   && !(src[i] == '*' && src[i + 1] == '/')) ++i;
            ++i;
            continue;
        }
        out.push_back(src[i]);
    }
    return out;
}

bool identChar(char c)
{
    return std::isalnum(static_cast<unsigned char>(c)) || c == '_';
}

std::size_t matchingParen(const std::string& s, std::size_t open)
{
    int depth = 0;
    for (std::size_t i = open; i < s.size(); ++i) {
        if (s[i] == '"' || s[i] == '\'') {
            const char quote = s[i++];
            while (i < s.size()) {
                if (s[i] == '\\') ++i;
                else if (s[i] == quote) break;
                ++i;
            }
            continue;
        }
        if (s[i] == '(') ++depth;
        else if (s[i] == ')') {
            --depth;
            if (depth == 0) return i;
        }
    }
    return std::string::npos;
}

// Reads a C++ string literal starting at the opening quote, decoding the
// escapes used by the source. Returns the decoded text and sets end to the
// index just past the closing quote.
std::string readLiteral(const std::string& s, std::size_t start,
                        std::size_t& end)
{
    std::string out;
    std::size_t i = start + 1;
    while (i < s.size() && s[i] != '"') {
        if (s[i] == '\\' && i + 1 < s.size()) {
            const char c = s[++i];
            switch (c) {
                case 'n': out.push_back('\n'); break;
                case 't': out.push_back('\t'); break;
                case 'r': out.push_back('\r'); break;
                case '\\': out.push_back('\\'); break;
                case '"': out.push_back('"'); break;
                case 'u': {
                    if (i + 4 < s.size()) {
                        unsigned cp = 0;
                        bool ok = true;
                        for (int k = 1; k <= 4; ++k) {
                            const char h = s[i + k];
                            if (!std::isxdigit(static_cast<unsigned char>(h)))
                                ok = false;
                            cp = cp * 16
                                + (h >= '0' && h <= '9' ? h - '0'
                                   : h >= 'a' && h <= 'f' ? h - 'a' + 10
                                   : h - 'A' + 10);
                        }
                        if (ok) {
                            if (cp < 0x80) out.push_back(static_cast<char>(cp));
                            else if (cp < 0x800) {
                                out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
                                out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
                            } else {
                                out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
                                out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
                                out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
                            }
                            i += 4;
                        } else {
                            out.push_back('\\');
                            out.push_back('u');
                        }
                    }
                    break;
                }
                default: out.push_back(c); break;
            }
            ++i;
            continue;
        }
        out.push_back(s[i++]);
    }
    end = i < s.size() ? i + 1 : i;
    return out;
}

std::vector<std::filesystem::path> sourceFiles(const std::string& dir)
{
    std::vector<std::filesystem::path> out;
    const std::filesystem::path base
        = std::filesystem::path(CHESS_SOURCE_DIR) / "client" / "src" / dir;
    if (!std::filesystem::exists(base)) return out;
    for (const auto& entry : std::filesystem::directory_iterator(base)) {
        if (entry.is_regular_file()) out.push_back(entry.path());
    }
    return out;
}

std::vector<std::string> placeholderTokens(const std::string& text)
{
    std::vector<std::string> out;
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (text[i] != '{') continue;
        std::size_t j = i + 1;
        while (j < text.size()
               && std::isdigit(static_cast<unsigned char>(text[j]))) ++j;
        if (j > i + 1 && j < text.size() && text[j] == '}') {
            out.push_back(text.substr(i, j - i + 1));
            i = j;
        }
    }
    return out;
}

std::vector<std::string> callNames()
{
    return { "setText", "setLabel", "setPlaceholder", "setStatus",
             "setStatusText", "addSystemChat", "addChatLine",
             "drawPromptBanner" };
}

void checkLiteralLeaks(const std::filesystem::path& path,
                       const std::string& src,
                       std::vector<std::string>& leaks)
{
    const std::string code = stripComments(src);
    const std::string file = path.filename().string();

    auto checkCall = [&](std::size_t open, const std::string& label) {
        const std::size_t close = matchingParen(code, open);
        if (close == std::string::npos) return;
        const std::string args = code.substr(open + 1, close - open - 1);

        std::vector<std::pair<std::size_t, std::size_t>> allowed;
        for (std::size_t i = 0; i < args.size(); ++i) {
            if (args[i] == '"' || args[i] == '\'') {
                const char quote = args[i++];
                while (i < args.size()) {
                    if (args[i] == '\\') ++i;
                    else if (args[i] == quote) break;
                    ++i;
                }
                continue;
            }
            auto isAllowedName = [&](const std::string& name,
                                     std::size_t at) {
                if (args.compare(at, name.size(), name) != 0) return false;
                if (at > 0 && identChar(args[at - 1])) return false;
                const std::size_t after = at + name.size();
                if (after < args.size() && identChar(args[after])) return false;
                std::size_t j = after;
                while (j < args.size() && args[j] == ' ') ++j;
                return j < args.size() && args[j] == '(';
            };
            for (const char* name : { "tr", "format" }) {
                if (!isAllowedName(name, i)) continue;
                std::size_t p = i + std::string(name).size();
                while (p < args.size() && args[p] == ' ') ++p;
                const std::size_t end = matchingParen(args, p);
                if (end != std::string::npos) {
                    allowed.push_back({ i, end });
                    i = end;
                }
            }
        }

        for (std::size_t i = 0; i < args.size(); ++i) {
            if (args[i] != '"') continue;
            const std::size_t start = i;
            std::size_t end = 0;
            const std::string text = readLiteral(args, i, end);
            i = end - 1;
            bool insideAllowed = false;
            for (const auto& range : allowed) {
                if (start >= range.first && start <= range.second) {
                    insideAllowed = true;
                    break;
                }
            }
            if (insideAllowed) continue;
            bool hasLetter = false;
            for (unsigned char c : text) {
                if (std::isalpha(c)) { hasLetter = true; break; }
            }
            if (hasLetter && text.size() > 1) {
                leaks.push_back(file + ": " + label + " raw literal \"" + text + "\"");
            }
        }
    };

    for (const std::string& name : callNames()) {
        std::size_t pos = 0;
        while ((pos = code.find(name, pos)) != std::string::npos) {
            const std::size_t start = pos;
            pos += name.size();
            if (start > 0 && identChar(code[start - 1])) continue;
            if (pos < code.size() && identChar(code[pos])) continue;
            std::size_t open = pos;
            while (open < code.size() && code[open] == ' ') ++open;
            if (open < code.size() && code[open] == '(') {
                checkCall(open, name);
            }
        }
    }

    // sf::Text declarations and temporaries: sf::Text name(font, ...)
    // or sf::Text(font, ...).
    std::size_t pos = 0;
    while ((pos = code.find("sf::Text", pos)) != std::string::npos) {
        std::size_t p = pos + 8;
        pos = p;
        while (p < code.size() && code[p] == ' ') ++p;
        if (p < code.size() && code[p] != '(') {
            if (!identChar(code[p])) continue;
            while (p < code.size() && identChar(code[p])) ++p;
            while (p < code.size() && code[p] == ' ') ++p;
        }
        if (p < code.size() && code[p] == '(') checkCall(p, "sf::Text");
    }
}

void collectLiteralKeys(const std::filesystem::path& path,
                        const std::string& src,
                        std::set<std::string>& keys)
{
    const std::string code = stripComments(src);
    for (const char* name : { "tr", "format" }) {
        const std::string fn(name);
        std::size_t pos = 0;
        while ((pos = code.find(fn, pos)) != std::string::npos) {
            const std::size_t start = pos;
            pos += fn.size();
            if (start > 0 && identChar(code[start - 1])) continue;
            if (pos < code.size() && identChar(code[pos])) continue;
            std::size_t p = pos;
            while (p < code.size() && code[p] == ' ') ++p;
            if (p >= code.size() || code[p] != '(') continue;
            ++p;
            while (p < code.size() && code[p] == ' ') ++p;
            if (p >= code.size() || code[p] != '"') continue;
            std::size_t end = 0;
            std::string key = readLiteral(code, p, end);
            std::size_t next = end;
            while (true) {
                while (next < code.size()
                       && std::isspace(static_cast<unsigned char>(code[next])))
                    ++next;
                if (next >= code.size() || code[next] != '"') break;
                key += readLiteral(code, next, end);
                next = end;
            }
            keys.insert(key);
        }
    }
}

TEST(Strings, LanguageNormalization)
{
    using namespace ui::strings;
    EXPECT_EQ(normalizeLanguage("en"), "en");
    EXPECT_EQ(normalizeLanguage("es"), "es");
    EXPECT_EQ(normalizeLanguage("fr"), "en");
    EXPECT_EQ(normalizeLanguage(""), "en");
    EXPECT_EQ(normalizeLanguage("ES"), "es");
}

TEST(Strings, EnglishIsDefault)
{
    ui::strings::setLanguage("en");
    EXPECT_EQ(ui::strings::currentLanguage(), "en");
    EXPECT_EQ(ui::strings::tr("Settings"), "Settings");
    EXPECT_EQ(ui::strings::tr("Back"), "Back");
}

TEST(Strings, SpanishLocaleSwitches)
{
    ui::strings::setLanguage("es");
    EXPECT_EQ(ui::strings::currentLanguage(), "es");
    EXPECT_EQ(ui::strings::tr("Settings"), "Ajustes");
    EXPECT_EQ(ui::strings::tr("Back"), "Atr\u00e1s");
    EXPECT_EQ(ui::strings::tr("Language"), "Idioma");
    ui::strings::setLanguage("en");
}

TEST(Strings, UnknownKeyFallsBackToKey)
{
    ui::strings::setLanguage("es");
    EXPECT_EQ(ui::strings::tr("missing.key"), "missing.key");
    ui::strings::setLanguage("en");
}

TEST(Strings, FormatSubstitutesPlaceholders)
{
    using namespace ui::strings;
    setLanguage("en");
    EXPECT_EQ(format("Theme preview: {0} / {1}", {"#FFF", "#000"}),
              "Theme preview: #FFF / #000");
    setLanguage("es");
    EXPECT_EQ(format("Theme preview: {0} / {1}", {"#FFF", "#000"}),
              "Vista previa del tema: #FFF / #000");
    setLanguage("en");
}

TEST(Strings, CatalogCompleteness)
{
    using namespace ui::strings;
    std::set<std::string> keys;
    ASSERT_FALSE(catalog().empty());
    for (const auto& entry : catalog()) {
        EXPECT_FALSE(std::string(entry.key).empty());
        EXPECT_FALSE(std::string(entry.en).empty()) << entry.key;
        EXPECT_FALSE(std::string(entry.es).empty()) << entry.key;
        EXPECT_EQ(std::string(entry.key), std::string(entry.en)) << entry.key;
        EXPECT_TRUE(keys.insert(entry.key).second) << "duplicate key: " << entry.key;
        // Every placeholder in English must appear in Spanish, same count.
        auto enTokens = placeholderTokens(entry.en);
        auto esTokens = placeholderTokens(entry.es);
        for (const auto& token : enTokens) {
            const auto enCount = std::count(enTokens.begin(), enTokens.end(), token);
            const auto esCount = std::count(esTokens.begin(), esTokens.end(), token);
            EXPECT_EQ(enCount, esCount)
                << entry.key << " placeholder " << token << " mismatch";
        }
    }
}

TEST(Strings, EverySourceKeyIsInCatalog)
{
    std::set<std::string> catalogKeys;
    for (const auto& entry : ui::strings::catalog())
        catalogKeys.insert(entry.key);

    std::set<std::string> used;
    for (const char* dir : { "screens", "widgets" }) {
        for (const auto& path : sourceFiles(dir)) {
            if (path.extension() != ".cpp" && path.extension() != ".h")
                continue;
            collectLiteralKeys(path, readText(path), used);
        }
    }
    for (const char* header : { "chat_log.h", "lobby_format.h",
                                "explorer_format.h", "daily_games.h" }) {
        const auto path = std::filesystem::path(CHESS_SOURCE_DIR)
            / "client" / "src" / header;
        collectLiteralKeys(path, readText(path), used);
    }

    std::vector<std::string> missing;
    for (const auto& key : used) {
        if (!catalogKeys.count(key)) missing.push_back(key);
    }
    for (const auto& key : missing)
        ADD_FAILURE() << "missing catalog entry for: " << key;
}

TEST(Strings, NoRawLiteralsInUiCalls)
{
    std::vector<std::string> leaks;
    for (const char* dir : { "screens", "widgets" }) {
        for (const auto& path : sourceFiles(dir)) {
            if (path.extension() != ".cpp") continue;
            checkLiteralLeaks(path, readText(path), leaks);
        }
    }
    for (const auto& leak : leaks)
        ADD_FAILURE() << leak;
}

TEST(Strings, SupportedLanguages)
{
    using namespace ui::strings;
    const auto langs = languages();
    EXPECT_EQ(langs.size(), 2u);
    EXPECT_EQ(langs[0], "en");
    EXPECT_EQ(langs[1], "es");
    EXPECT_EQ(languageName("en"), "English");
    EXPECT_FALSE(languageName("es").empty());
    setLanguage("en");
}

TEST(Strings, ConfigLanguageRoundTripsAndNormalizes)
{
    const auto path = std::filesystem::temp_directory_path()
        / "chess_strings_language_test.ini";
    {
        Config c(path.string());
        c.set("general.language", ui::strings::normalizeLanguage("ES"));
        ASSERT_TRUE(c.save());
    }
    {
        Config c(path.string());
        ASSERT_TRUE(c.load());
        EXPECT_EQ(c.get("general.language", "en"), "es");
        EXPECT_EQ(ui::strings::normalizeLanguage(c.get("general.language", "en")),
                  "es");
    }
    std::filesystem::remove(path);
    EXPECT_EQ(ui::strings::normalizeLanguage("bogus"), "en");
}

} // namespace
} // namespace chess::client
