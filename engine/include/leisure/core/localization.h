#pragma once

#include <filesystem>
#include <initializer_list>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace leisure {

/** One translation key/value pair used by bulk registration. */
struct LocalizedText {
    /** Stable lookup key. */
    std::string_view key;
    /** Text for the language passed to AddTranslations. */
    std::string_view text;
};

/** One language exposed by a loaded localization catalog. */
struct LocalizationLanguage {
    /** Stable locale identifier, such as `en` or `zh-Hans`. */
    std::string id;
    /** User-facing native language name shown by language selectors. */
    std::string display_name;
};

/** In-memory language table with configurable fallback lookup. */
class Localization {
public:
    /**
     * Loads and merges a UTF-8 JSON localization catalog atomically.
     *
     * The catalog contains `languages` as an ordered array. Each entry has
     * `id`, `display_name`, and a string-valued `translations` object. Optional
     * `default_language` and `fallback_language` members update the active and
     * fallback languages after a successful load.
     */
    bool LoadCatalog(
        const std::filesystem::path& path, std::string* error = nullptr);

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
    /** Returns whether any translations are registered for a language. */
    bool HasLanguage(std::string_view language) const;
    /** Returns ordered languages declared by loaded catalogs. */
    const std::vector<LocalizationLanguage>& GetLanguages() const {
        return languages_;
    }
    /** Resolves active, fallback, then key text in that order. */
    std::string_view Translate(std::string_view key) const;
    /**
     * Resolves a key and replaces `{0}`, `{1}`, ... placeholders.
     *
     * Double braces (`{{` and `}}`) emit literal braces. Missing or malformed
     * placeholders are preserved so catalog mistakes remain visible.
     */
    std::string Format(
        std::string_view key,
        std::span<const std::string_view> arguments = {}) const;
    /** Convenience overload for inline formatting arguments. */
    std::string Format(
        std::string_view key,
        std::initializer_list<std::string_view> arguments) const {
        return Format(key, std::span<const std::string_view>(arguments));
    }

private:
    using TranslationTable = std::unordered_map<std::string, std::string>;

    const TranslationTable* FindTable(std::string_view language) const;
    const std::string* FindText(
        const TranslationTable* table, std::string_view key) const;

    std::string language_ = "en";
    std::string fallback_language_ = "en";
    std::unordered_map<std::string, TranslationTable> translations_;
    std::vector<LocalizationLanguage> languages_;
};

}  // namespace leisure
