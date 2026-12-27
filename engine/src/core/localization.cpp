#include "leisure/core/localization.h"

#include <algorithm>
#include <charconv>
#include <fstream>
#include <iterator>
#include <system_error>
#include <utility>

#include <json.hpp>

namespace leisure {
namespace {

using Json = nlohmann::json;

bool Fail(std::string message, std::string* error) {
    if (error) {
        *error = std::move(message);
    }
    return false;
}

bool MergeCatalogLanguage(
    const Json& language, std::vector<std::string>& catalog_language_ids,
    std::unordered_map<std::string,
                       std::unordered_map<std::string, std::string>>&
        merged_translations,
    std::vector<LocalizationLanguage>& merged_languages,
    std::string* error) {
    if (!language.is_object()) {
        return Fail("Localization language entry must be an object", error);
    }
    const auto id_value = language.find("id");
    const auto display_name_value = language.find("display_name");
    const auto table = language.find("translations");
    if (id_value == language.end() || !id_value->is_string() ||
        display_name_value == language.end() ||
        !display_name_value->is_string() || table == language.end() ||
        !table->is_object()) {
        return Fail(
            "Localization language requires id, display_name, and translations",
            error);
    }
    const std::string id = id_value->get<std::string>();
    const std::string display_name =
        display_name_value->get<std::string>();
    if (id.empty() || display_name.empty()) {
        return Fail(
            "Localization language requires non-empty id and display_name",
            error);
    }
    if (std::find(catalog_language_ids.begin(), catalog_language_ids.end(),
                  id) != catalog_language_ids.end()) {
        return Fail("Duplicate localization language id: " + id, error);
    }
    catalog_language_ids.push_back(id);

    std::unordered_map<std::string, std::string> parsed_table;
    parsed_table.reserve(table->size());
    for (auto text = table->begin(); text != table->end(); ++text) {
        if (!text.value().is_string()) {
            return Fail("Localization translation must be a string: " +
                            id + "." + text.key(),
                        error);
        }
        parsed_table.emplace(text.key(), text.value().get<std::string>());
    }
    auto& destination = merged_translations[id];
    for (auto& [key, text] : parsed_table) {
        destination.insert_or_assign(std::move(key), std::move(text));
    }

    const auto existing = std::find_if(
        merged_languages.begin(), merged_languages.end(),
        [&id](const LocalizationLanguage& item) { return item.id == id; });
    if (existing == merged_languages.end()) {
        merged_languages.push_back({id, display_name});
    } else {
        existing->display_name = display_name;
    }
    return true;
}

}  // namespace

bool Localization::LoadCatalog(
    const std::filesystem::path& path, std::string* error) {
    std::ifstream stream(path, std::ios::binary);
    if (!stream) {
        return Fail("Failed to open localization catalog: " + path.string(),
                    error);
    }

    Json catalog = Json::parse(stream, nullptr, false);
    if (catalog.is_discarded()) {
        return Fail("Failed to parse localization catalog: " + path.string(),
                    error);
    }
    if (!catalog.is_object()) {
        return Fail("Localization catalog root must be an object", error);
    }
    const auto format_version = catalog.find("format_version");
    if (format_version == catalog.end() ||
        !format_version->is_number_integer() ||
        format_version->get<int64_t>() != 1) {
        return Fail("Unsupported localization catalog format_version", error);
    }
    const auto languages = catalog.find("languages");
    if (languages == catalog.end() || !languages->is_array() ||
        languages->empty()) {
        return Fail("Localization catalog languages must be a non-empty array",
                    error);
    }

    auto merged_translations = translations_;
    auto merged_languages = languages_;
    std::vector<std::string> catalog_language_ids;
    catalog_language_ids.reserve(languages->size());
    for (const Json& language : *languages) {
        if (!MergeCatalogLanguage(language, catalog_language_ids,
                                  merged_translations, merged_languages,
                                  error)) {
            return false;
        }
    }

    std::string default_language = language_;
    if (const auto value = catalog.find("default_language");
        value != catalog.end()) {
        if (!value->is_string()) {
            return Fail("Localization default_language must be a string", error);
        }
        default_language = value->get<std::string>();
    }
    std::string fallback_language = fallback_language_;
    if (const auto value = catalog.find("fallback_language");
        value != catalog.end()) {
        if (!value->is_string()) {
            return Fail("Localization fallback_language must be a string", error);
        }
        fallback_language = value->get<std::string>();
    }
    if (default_language.empty() ||
        merged_translations.find(default_language) ==
            merged_translations.end()) {
        return Fail("Localization default_language is not declared", error);
    }
    if (fallback_language.empty() ||
        merged_translations.find(fallback_language) ==
            merged_translations.end()) {
        return Fail("Localization fallback_language is not declared", error);
    }

    translations_ = std::move(merged_translations);
    languages_ = std::move(merged_languages);
    language_ = default_language;
    fallback_language_ = fallback_language;
    if (error) {
        error->clear();
    }
    return true;
}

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

bool Localization::HasLanguage(std::string_view language) const {
    const TranslationTable* table = FindTable(language);
    return table && !table->empty();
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

std::string Localization::Format(
    std::string_view key,
    std::span<const std::string_view> arguments) const {
    const std::string_view format = Translate(key);
    std::string result;
    result.reserve(format.size());
    for (std::size_t index = 0; index < format.size();) {
        if (format[index] == '{' && index + 1 < format.size() &&
            format[index + 1] == '{') {
            result.push_back('{');
            index += 2;
            continue;
        }
        if (format[index] == '}' && index + 1 < format.size() &&
            format[index + 1] == '}') {
            result.push_back('}');
            index += 2;
            continue;
        }
        if (format[index] != '{') {
            result.push_back(format[index++]);
            continue;
        }
        const std::size_t closing = format.find('}', index + 1);
        if (closing == std::string_view::npos) {
            result.append(format.substr(index));
            break;
        }
        const std::string_view number =
            format.substr(index + 1, closing - index - 1);
        std::size_t argument_index = 0;
        const auto parsed = std::from_chars(
            number.data(), number.data() + number.size(), argument_index);
        if (!number.empty() && parsed.ec == std::errc{} &&
            parsed.ptr == number.data() + number.size() &&
            argument_index < arguments.size()) {
            result.append(arguments[argument_index]);
        } else {
            result.append(format.substr(index, closing - index + 1));
        }
        index = closing + 1;
    }
    return result;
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
