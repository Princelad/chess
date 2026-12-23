#pragma once

#include <initializer_list>
#include <string>
#include <string_view>
#include <vector>

namespace chess::client::ui::strings {

struct Entry {
    const char* key;
    const char* en;
    const char* es;
};

const std::vector<Entry>& catalog();
std::string normalizeLanguage(const std::string& tag);
std::string languageName(const std::string& tag);
const std::string& currentLanguage();
void setLanguage(const std::string& tag);
std::string tr(std::string_view key);
std::string format(std::string_view key, std::initializer_list<std::string> args);
std::vector<std::string> languages();

} // namespace chess::client::ui::strings
