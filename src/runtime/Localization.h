#pragma once

#include <string>
#include <unordered_map>

namespace irrcry::runtime {

/** Lightweight UTF-8 string tables with locale fallback. */
class Localization final {
public:
    void setFallbackLocale(std::string locale);
    bool setLocale(std::string locale);
    [[nodiscard]] const std::string& locale() const noexcept { return m_locale; }
    void add(std::string locale, std::string key, std::string value);
    bool loadKeyValueFile(const std::string& locale, const std::string& path, std::string* error = nullptr);
    [[nodiscard]] std::string text(const std::string& key) const;
    [[nodiscard]] std::string format(const std::string& key, const std::unordered_map<std::string,std::string>& args) const;
    [[nodiscard]] std::size_t entryCount(const std::string& locale) const;

private:
    std::string m_locale{"en"};
    std::string m_fallbackLocale{"en"};
    std::unordered_map<std::string,std::unordered_map<std::string,std::string>> m_tables;
};

} // namespace irrcry::runtime
