#pragma once

#include <leisure/ui/overlay_ui.h>

#include <json.hpp>

#include "utf8.h"

namespace leisure::retained {

using Json = nlohmann::json;

struct UiDocumentLoadState {
    uint32_t node_count = 0;
    bool node_limit_reported = false;
    bool depth_limit_reported = false;
};

std::optional<WidgetType> ParseWidgetType(std::string_view type);
std::string TrimString(std::string text);
void WarnUnknownProperties(
    UiDocumentLoadResult& result, const Json& json,
    std::string_view source, std::string_view scope,
    bool (*is_known)(std::string_view));
void AddLoadError(
    UiDocumentLoadResult& result, std::string_view file,
    std::string message, UiLoadSeverity severity);
void AddLoadError(
    UiStyleSheetLoadResult& result, std::string_view file,
    std::string message, UiLoadSeverity severity);

std::optional<ImageScaleMode> ParseImageScaleMode(std::string_view mode);
std::optional<float> ParseFiniteFloat(const Json& json);
std::optional<Vec2> ParseVec2(const Json& json);
bool IsKnownLayoutProperty(std::string_view key);
bool IsKnownStyleProperty(std::string_view key);
void ParseLayoutJson(LayoutStyle& layout, const Json& json);
void ParseStyleJson(UiStyle& style, const Json& json);
std::vector<UiTransitionDesc> ParseTransitionsJson(
    const Json& json);
bool ParseStyleRuleJson(
    UiStyleRule& rule, UiStyleSheetLoadResult& result, const Json& json,
    std::string_view source);

NodeId LoadJsonNode(
    UiContext& context, UiDocumentLoadResult& result,
    UiDocumentLoadState& state, const Json& json, NodeId parent,
    std::string_view source, uint32_t depth);

template <size_t Count>
bool IsOneOf(
    std::string_view key, const std::string_view (&known_keys)[Count]) {
    for (std::string_view known_key : known_keys) {
        if (key == known_key) {
            return true;
        }
    }
    return false;
}

template <typename LoadResult>
std::string LimitedJsonString(
    UiContext& context, LoadResult& result, const Json& json,
    std::string_view source, std::string_view field_name,
    UiLoadSeverity severity = UiLoadSeverity::Error) {
    std::string value = json.get<std::string>();
    const uint32_t max_bytes = context.GetLimits().max_text_bytes;
    if (value.size() > max_bytes) {
        AddLoadError(
            result, source,
            std::string(field_name) + " exceeds max text bytes (" +
                std::to_string(value.size()) + " > " +
                std::to_string(max_bytes) + ")",
            severity);
        const size_t clamped = ClampUtf8Boundary(value, max_bytes);
        value.resize(clamped);
    }
    bool repaired = false;
    value = SanitizeUtf8(value, &repaired);
    if (repaired) {
        AddLoadError(
            result, source,
            std::string(field_name) + " contains invalid UTF-8",
            severity);
        if (value.size() > max_bytes) {
            const size_t clamped = ClampUtf8Boundary(value, max_bytes);
            value.resize(clamped);
        }
    }
    return value;
}

template <typename LoadResult>
void ParseThemeTokens(
    UiContext& context, LoadResult& result, const Json& json,
    std::string_view source) {
    if (!json.is_object()) {
        AddLoadError(result, source, "tokens must be an object",
                     UiLoadSeverity::Warning);
        return;
    }
    for (const auto& entry : json.items()) {
        if (entry.value().is_string()) {
            context.SetThemeToken(
                entry.key(),
                LimitedJsonString(
                    context, result, entry.value(), source,
                    "theme token '" + entry.key() + "'",
                    UiLoadSeverity::Warning));
        } else if (entry.value().is_number() || entry.value().is_boolean()) {
            context.SetThemeToken(entry.key(), entry.value().dump());
        } else {
            AddLoadError(
                result, source,
                "theme token '" + entry.key() +
                    "' must be a string, number, or boolean",
                UiLoadSeverity::Warning);
        }
    }
}

template <typename LoadResult>
void WarnInvalidStyleValues(
    LoadResult& result, const Json& json, std::string_view source,
    std::string_view scope);

std::optional<LayoutMode> ParseLayoutMode(std::string_view mode);
std::optional<AlignItems> ParseAlignItems(std::string_view align);
std::optional<JustifyContent> ParseJustifyContent(std::string_view justify);
std::optional<TextAlign> ParseTextAlign(std::string_view align);
std::optional<TextOverflow> ParseTextOverflow(std::string_view overflow);
std::optional<UiPointerEvents> ParsePointerEvents(std::string_view value);
std::optional<EaseType> ParseEaseType(std::string_view ease);
std::optional<UiTransitionProperty> ParseTransitionProperty(std::string_view property);
std::optional<UIColor> ParseColor(const Json& json);
std::optional<std::string> ParseThemeToken(const Json& json);
std::optional<UiEdges> ParseEdges(const Json& json);
std::optional<UiLength> ParseLength(const Json& json);
std::optional<std::vector<UiLength>> ParseLengthList(const Json& json);
std::optional<uint32_t> ParseNonNegativeUint(const Json& json);
std::optional<uint32_t> ParsePositiveUint(const Json& json);

}  // namespace leisure::retained
