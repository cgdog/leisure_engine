#include <algorithm>
#include <cctype>
#include <utility>

#include "document_json.h"

namespace leisure::retained {

std::optional<WidgetType> ParseWidgetType(std::string_view type) {
    if (type == "Panel") return WidgetType::Panel;
    if (type == "Text") return WidgetType::Text;
    if (type == "Image") return WidgetType::Image;
    if (type == "Button") return WidgetType::Button;
    if (type == "Toggle") return WidgetType::Toggle;
    if (type == "Slider") return WidgetType::Slider;
    if (type == "ProgressBar") return WidgetType::ProgressBar;
    if (type == "ScrollView") return WidgetType::ScrollView;
    if (type == "ListView") return WidgetType::ListView;
    if (type == "InputField") return WidgetType::InputField;
    if (type == "Custom") return WidgetType::Custom;
    return std::nullopt;
}

void AddLoadError(
    UiDocumentLoadResult& result, std::string_view file,
    std::string message, UiLoadSeverity severity) {
    result.errors.push_back(UiLoadError{
        .file = std::string(file),
        .message = std::move(message),
        .severity = severity,
    });
}

void AddLoadError(
    UiStyleSheetLoadResult& result, std::string_view file,
    std::string message, UiLoadSeverity severity) {
    result.errors.push_back(UiLoadError{
        .file = std::string(file),
        .message = std::move(message),
        .severity = severity,
    });
}

void WarnUnknownProperties(
    UiDocumentLoadResult& result, const Json& json,
    std::string_view source, std::string_view scope,
    bool (*is_known)(std::string_view)) {
    if (!json.is_object()) {
        return;
    }
    for (const auto& entry : json.items()) {
        if (!is_known(entry.key())) {
            AddLoadError(
                result, source,
                "unknown " + std::string(scope) + " property '" +
                    entry.key() + "'",
                UiLoadSeverity::Warning);
        }
    }
}

std::string TrimString(std::string text) {
    auto is_space = [](unsigned char value) {
        return std::isspace(value) != 0;
    };
    text.erase(
        text.begin(),
        std::find_if_not(text.begin(), text.end(), is_space));
    text.erase(
        std::find_if_not(text.rbegin(), text.rend(), is_space).base(),
        text.end());
    return text;
}

}  // namespace leisure::retained
