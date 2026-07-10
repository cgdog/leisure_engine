#pragma once

#include <span>
#include <string>
#include <string_view>
#include <unordered_map>

namespace leisure {

/** One translation key/value pair used by bulk registration. */
struct LocalizedText {
    /** Stable lookup key. */
    std::string_view key;
    /** Text for the language passed to AddTranslations. */
    std::string_view text;
};

/** In-memory language table with configurable fallback lookup. */
class Localization {
public:
    /** Selects the language used by Translate. */
    void SetLanguage(std::string_view language);
    /** Returns the active language identifier. */
    const std::string& GetLanguage() const { return language_; }

    /** Selects the language queried when the active table misses a key. */
    void SetFallbackLanguage(std::string_view language);
    /** Returns the fallback language identifier. */
    const std::string& GetFallbackLanguage() const {
        return fallback_language_;
    }

    /** Adds or replaces one translation. */
    void AddTranslation(
        std::string_view language, std::string_view key,
        std::string_view text);
    /** Adds or replaces a batch of translations for one language. */
    void AddTranslations(
        std::string_view language,
        std::span<const LocalizedText> translations);

    /** Returns whether a language table directly contains a key. */
    bool HasTranslation(std::string_view language, std::string_view key) const;
    /** Resolves active, fallback, then key text in that order. */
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
