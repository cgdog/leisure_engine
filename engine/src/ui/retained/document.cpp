#include <algorithm>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <utility>

#include "document_json.h"

namespace leisure {

using retained::AddLoadError;
using retained::Json;
using retained::LimitedJsonString;
using retained::LoadJsonNode;
using retained::ParseStyleRuleJson;
using retained::ParseThemeTokens;
using retained::UiDocumentLoadState;

namespace {

std::string ResolveReferencedPath(
    std::string_view source_name, std::string_view reference) {
    namespace fs = std::filesystem;
    fs::path ref_path{std::string(reference)};
    if (ref_path.is_absolute() || source_name.empty()) {
        return ref_path.lexically_normal().generic_string();
    }

    const fs::path source_path{std::string(source_name)};
    if (!source_path.has_parent_path()) {
        return ref_path.lexically_normal().generic_string();
    }
    return (source_path.parent_path() / ref_path)
        .lexically_normal().generic_string();
}

std::string ReadTextFileFallback(std::string_view path) {
    std::ifstream input{std::filesystem::path(std::string(path))};
    if (!input) {
        return {};
    }
    std::ostringstream stream;
    stream << input.rdbuf();
    return stream.str();
}

}  // namespace

UiDocumentLoadResult UiContext::LoadDocument(
    std::string_view path, NodeId parent) {
    std::string text;
    if (resources_) {
        text = resources_->LoadTextFile(path);
    }
    if (text.empty()) {
        text = ReadTextFileFallback(path);
    }
    if (text.empty()) {
        UiDocumentLoadResult result;
        AddLoadError(result, path, "failed to read UI document",
                     UiLoadSeverity::Error);
        return result;
    }
    return LoadDocumentFromJson(text, parent, path);
}

UiStyleSheetLoadResult UiContext::LoadStyleSheet(std::string_view path) {
    std::string text;
    if (resources_) {
        text = resources_->LoadTextFile(path);
    }
    if (text.empty()) {
        text = ReadTextFileFallback(path);
    }
    if (text.empty()) {
        UiStyleSheetLoadResult result;
        AddLoadError(result, path, "failed to read UI stylesheet",
                     UiLoadSeverity::Error);
        return result;
    }
    return LoadStyleSheetFromJson(text, path);
}

UiStyleSheetLoadResult UiContext::LoadStyleSheetFromJson(
    std::string_view json_text, std::string_view source_name) {
    UiStyleSheetLoadResult result;
    Json json = Json::parse(
        json_text.begin(), json_text.end(), nullptr, false);
    if (json.is_discarded()) {
        AddLoadError(result, source_name, "invalid stylesheet JSON",
                     UiLoadSeverity::Error);
        return result;
    }
    if (!json.is_object()) {
        AddLoadError(result, source_name, "stylesheet root must be an object",
                     UiLoadSeverity::Error);
        return result;
    }
    if (auto tokens = json.find("tokens"); tokens != json.end()) {
        ParseThemeTokens(*this, result, *tokens, source_name);
    }

    auto rules = json.find("rules");
    if (rules == json.end()) {
        AddLoadError(result, source_name, "stylesheet is missing rules",
                     UiLoadSeverity::Warning);
    } else if (!rules->is_array()) {
        AddLoadError(result, source_name, "stylesheet rules must be an array",
                     UiLoadSeverity::Error);
    } else {
        for (const Json& rule_json : *rules) {
            UiStyleRule rule;
            if (ParseStyleRuleJson(rule, result, rule_json, source_name)) {
                AddStyleRule(std::move(rule));
                ++result.rule_count;
            }
        }
    }

    result.ok = std::none_of(
        result.errors.begin(), result.errors.end(),
        [](const UiLoadError& error) {
            return error.severity == UiLoadSeverity::Error;
        });
    return result;
}

UiDocumentLoadResult UiContext::LoadDocumentFromJson(
    std::string_view json_text, NodeId parent, std::string_view source_name) {
    UiDocumentLoadResult result;
    Json json = Json::parse(
        json_text.begin(), json_text.end(), nullptr, false);
    if (json.is_discarded()) {
        AddLoadError(result, source_name, "invalid UI document JSON",
                     UiLoadSeverity::Error);
        return result;
    }
    const Json* root_json = &json;
    if (json.is_object()) {
        if (auto tokens = json.find("tokens"); tokens != json.end()) {
            ParseThemeTokens(*this, result, *tokens, source_name);
        }
        if (auto stylesheets = json.find("stylesheets");
            stylesheets != json.end()) {
            if (!stylesheets->is_array()) {
                AddLoadError(
                    result, source_name,
                    "stylesheets must be an array",
                    UiLoadSeverity::Warning);
            } else {
                for (const Json& stylesheet : *stylesheets) {
                    if (!stylesheet.is_string()) {
                        AddLoadError(
                            result, source_name,
                            "stylesheet reference must be a string",
                            UiLoadSeverity::Warning);
                        continue;
                    }
                    const std::string stylesheet_reference =
                        LimitedJsonString(
                            *this, result, stylesheet, source_name,
                            "stylesheet reference");
                    if (stylesheet_reference.empty()) {
                        continue;
                    }
                    const std::string stylesheet_path =
                        ResolveReferencedPath(
                            source_name, stylesheet_reference);
                    UiStyleSheetLoadResult sheet_result =
                        LoadStyleSheet(stylesheet_path);
                    result.errors.insert(
                        result.errors.end(),
                        sheet_result.errors.begin(),
                        sheet_result.errors.end());
                }
            }
        }
        if (auto root_it = json.find("root"); root_it != json.end()) {
            root_json = &*root_it;
        }
    }
    if (!parent.IsValid()) {
        parent = tree_.GetRoot();
    }
    UiDocumentLoadState state;
    result.root = LoadJsonNode(
        *this, result, state, *root_json, parent, source_name, 0);
    result.ok = result.root.IsValid() &&
        std::none_of(
            result.errors.begin(), result.errors.end(),
            [](const UiLoadError& error) {
                return error.severity == UiLoadSeverity::Error;
            });
    return result;
}

}  // namespace leisure
