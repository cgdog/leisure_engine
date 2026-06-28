#include "leisure/core/localization.h"

namespace leisure {

void Localization::SetLanguage(std::string_view language) {
    if (!language.empty()) {
        language_ = std::string(language);
    }
}

void Localization::SetFallbackLanguage(std::string_view language) {
    if (!language.empty()) {
        fallback_language_ = std::string(language);
    }
}

void Localization::AddTranslation(
    std::string_view language, std::string_view key,
    std::string_view text) {
    if (language.empty() || key.empty()) {
        return;
    }
    translations_[std::string(language)][std::string(key)] =
        std::string(text);
}

void Localization::AddTranslations(
    std::string_view language,
    std::span<const LocalizedText> translations) {
    for (const LocalizedText& translation : translations) {
        AddTranslation(language, translation.key, translation.text);
    }
}

bool Localization::HasTranslation(
    std::string_view language, std::string_view key) const {
    return FindText(FindTable(language), key) != nullptr;
}

std::string_view Localization::Translate(std::string_view key) const {
    if (key.empty()) {
        return key;
    }

    if (const std::string* text = FindText(FindTable(language_), key)) {
        return *text;
    }
    if (fallback_language_ != language_) {
        if (const std::string* text =
                FindText(FindTable(fallback_language_), key)) {
            return *text;
        }
    }
    return key;
}

const Localization::TranslationTable* Localization::FindTable(
    std::string_view language) const {
    const auto table = translations_.find(std::string(language));
    return table != translations_.end() ? &table->second : nullptr;
}

const std::string* Localization::FindText(
    const TranslationTable* table, std::string_view key) const {
    if (!table || key.empty()) {
        return nullptr;
    }
    const auto text = table->find(std::string(key));
    return text != table->end() ? &text->second : nullptr;
}

}  // namespace leisure
