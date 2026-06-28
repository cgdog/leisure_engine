#pragma once

#include <span>
#include <string>
#include <string_view>
#include <unordered_map>

namespace leisure {

struct LocalizedText {
    std::string_view key;
    std::string_view text;
};

class Localization {
public:
    void SetLanguage(std::string_view language);
    const std::string& GetLanguage() const { return language_; }

    void SetFallbackLanguage(std::string_view language);
    const std::string& GetFallbackLanguage() const {
        return fallback_language_;
    }

    void AddTranslation(
        std::string_view language, std::string_view key,
        std::string_view text);
    void AddTranslations(
        std::string_view language,
        std::span<const LocalizedText> translations);

    bool HasTranslation(std::string_view language, std::string_view key) const;
    std::string_view Translate(std::string_view key) const;

private:
    using TranslationTable = std::unordered_map<std::string, std::string>;

    const TranslationTable* FindTable(std::string_view language) const;
    const std::string* FindText(
        const TranslationTable* table, std::string_view key) const;

    std::string language_ = "en";
    std::string fallback_language_ = "en";
    std::unordered_map<std::string, TranslationTable> translations_;
};

}  // namespace leisure
