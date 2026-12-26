#include <algorithm>
#include <charconv>
#include <cmath>
#include <limits>
#include <utility>

#include "document_json.h"
#include "style.h"

namespace leisure::retained {

std::optional<LayoutMode> ParseLayoutMode(std::string_view mode) {
    if (mode == "Absolute") return LayoutMode::Absolute;
    if (mode == "Anchor") return LayoutMode::Anchor;
    if (mode == "Horizontal") return LayoutMode::Horizontal;
    if (mode == "Vertical") return LayoutMode::Vertical;
    if (mode == "Flex") return LayoutMode::Flex;
    if (mode == "Grid") return LayoutMode::Grid;
    return std::nullopt;
}

std::optional<AlignItems> ParseAlignItems(std::string_view align) {
    if (align == "Start") return AlignItems::Start;
    if (align == "Center") return AlignItems::Center;
    if (align == "End") return AlignItems::End;
    if (align == "Stretch") return AlignItems::Stretch;
    return std::nullopt;
}

std::optional<JustifyContent> ParseJustifyContent(std::string_view justify) {
    if (justify == "Start") return JustifyContent::Start;
    if (justify == "Center") return JustifyContent::Center;
    if (justify == "End") return JustifyContent::End;
    if (justify == "SpaceBetween") return JustifyContent::SpaceBetween;
    return std::nullopt;
}

std::optional<TextAlign> ParseTextAlign(std::string_view align) {
    if (align == "Left") return TextAlign::Left;
    if (align == "Center") return TextAlign::Center;
    if (align == "Right") return TextAlign::Right;
    return std::nullopt;
}

std::optional<TextOverflow> ParseTextOverflow(std::string_view overflow) {
    if (overflow == "Clip") return TextOverflow::Clip;
    if (overflow == "Ellipsis") return TextOverflow::Ellipsis;
    if (overflow == "Visible") return TextOverflow::Visible;
    return std::nullopt;
}

std::optional<UiPointerEvents> ParsePointerEvents(
    std::string_view pointer_events) {
    if (pointer_events == "Auto" || pointer_events == "auto") {
        return UiPointerEvents::Auto;
    }
    if (pointer_events == "None" || pointer_events == "none") {
        return UiPointerEvents::None;
    }
    return std::nullopt;
}

std::optional<ImageScaleMode> ParseImageScaleMode(std::string_view mode) {
    if (mode == "Stretch") return ImageScaleMode::Stretch;
    if (mode == "Contain") return ImageScaleMode::Contain;
    if (mode == "Cover") return ImageScaleMode::Cover;
    return std::nullopt;
}

std::optional<EaseType> ParseEaseType(std::string_view ease) {
    if (ease == "Linear") return EaseType::Linear;
    if (ease == "OutQuad") return EaseType::OutQuad;
    if (ease == "OutCubic") return EaseType::OutCubic;
    return std::nullopt;
}

std::optional<UiTransitionProperty> ParseTransitionProperty(
    std::string_view property) {
    if (property == "backgroundColor" || property == "BackgroundColor") {
        return UiTransitionProperty::BackgroundColor;
    }
    if (property == "textColor" || property == "TextColor") {
        return UiTransitionProperty::TextColor;
    }
    if (property == "opacity" || property == "Opacity") {
        return UiTransitionProperty::Opacity;
    }
    return std::nullopt;
}

std::optional<float> ParseFiniteFloat(const Json& json) {
    if (!json.is_number()) {
        return std::nullopt;
    }
    const double value = json.get<double>();
    if (!std::isfinite(value) ||
        std::abs(value) > static_cast<double>(std::numeric_limits<float>::max())) {
        return std::nullopt;
    }
    return static_cast<float>(value);
}

std::optional<UIColor> ParseColor(const Json& json) {
    if (json.is_string()) {
        return ParseColorString(json.get<std::string>());
    }
    if (!json.is_array() || (json.size() != 3 && json.size() != 4)) {
        return std::nullopt;
    }
    const auto r = ParseFiniteFloat(json[0]);
    const auto g = ParseFiniteFloat(json[1]);
    const auto b = ParseFiniteFloat(json[2]);
    const auto a = json.size() == 4 ?
        ParseFiniteFloat(json[3]) : std::optional<float>(1.0f);
    if (!r || !g || !b || !a) {
        return std::nullopt;
    }
    UIColor color{
        std::clamp(*r, 0.0f, 1.0f),
        std::clamp(*g, 0.0f, 1.0f),
        std::clamp(*b, 0.0f, 1.0f),
        std::clamp(*a, 0.0f, 1.0f),
    };
    return color;
}

std::optional<std::string> ParseThemeToken(const Json& json) {
    if (!json.is_string()) {
        return std::nullopt;
    }
    const std::string value = json.get<std::string>();
    if (!IsThemeTokenString(value)) {
        return std::nullopt;
    }
    return NormalizeThemeToken(value);
}

std::optional<Vec2> ParseVec2(const Json& json) {
    if (!json.is_array() || json.size() != 2) {
        return std::nullopt;
    }
    const auto x = ParseFiniteFloat(json[0]);
    const auto y = ParseFiniteFloat(json[1]);
    if (!x || !y) {
        return std::nullopt;
    }
    return Vec2(*x, *y);
}

std::optional<UiEdges> ParseEdges(const Json& json) {
    if (const auto value = ParseFiniteFloat(json)) {
        return UiEdges{*value, *value, *value, *value};
    }
    if (!json.is_array()) {
        return std::nullopt;
    }
    if (json.size() == 2) {
        const auto x = ParseFiniteFloat(json[0]);
        const auto y = ParseFiniteFloat(json[1]);
        if (!x || !y) {
            return std::nullopt;
        }
        return UiEdges{*x, *y, *x, *y};
    }
    if (json.size() == 4) {
        const auto left = ParseFiniteFloat(json[0]);
        const auto top = ParseFiniteFloat(json[1]);
        const auto right = ParseFiniteFloat(json[2]);
        const auto bottom = ParseFiniteFloat(json[3]);
        if (!left || !top || !right || !bottom) {
            return std::nullopt;
        }
        return UiEdges{
            *left,
            *top,
            *right,
            *bottom,
        };
    }
    return std::nullopt;
}

std::optional<UiLength> ParseLength(const Json& json) {
    if (const auto value = ParseFiniteFloat(json)) {
        return UiLength::Px(*value);
    }
    if (!json.is_string()) {
        return std::nullopt;
    }
    const std::string text = json.get<std::string>();
    if (text == "auto" || text == "Auto") {
        return UiLength::Auto();
    }
    if (text == "stretch" || text == "Stretch") {
        return UiLength::Stretch();
    }
    if (!text.empty() && text.back() == '%') {
        float value = 0.0f;
        const std::string number = text.substr(0, text.size() - 1);
        auto [ptr, ec] =
            std::from_chars(number.data(), number.data() + number.size(), value);
        if (ec == std::errc{} && std::isfinite(value)) {
            return UiLength::Percent(value / 100.0f);
        }
    }
    return std::nullopt;
}

std::optional<std::vector<UiLength>> ParseLengthList(const Json& json) {
    std::vector<UiLength> result;
    if (auto single = ParseLength(json)) {
        result.push_back(*single);
        return result;
    }
    if (!json.is_array()) {
        return std::nullopt;
    }
    result.reserve(json.size());
    for (const Json& entry : json) {
        auto length = ParseLength(entry);
        if (!length) {
            return std::nullopt;
        }
        result.push_back(*length);
    }
    return result;
}

std::optional<uint32_t> ParseNonNegativeUint(const Json& json) {
    if (json.is_number_unsigned()) {
        const uint64_t value = json.get<uint64_t>();
        if (value <= std::numeric_limits<uint32_t>::max()) {
            return static_cast<uint32_t>(value);
        }
        return std::nullopt;
    }
    if (json.is_number_integer()) {
        const int64_t value = json.get<int64_t>();
        if (value >= 0 &&
            value <= static_cast<int64_t>(
                         std::numeric_limits<uint32_t>::max())) {
            return static_cast<uint32_t>(value);
        }
    }
    return std::nullopt;
}

std::optional<uint32_t> ParsePositiveUint(const Json& json) {
    std::optional<uint32_t> value = ParseNonNegativeUint(json);
    if (value && *value > 0) {
        return value;
    }
    return std::nullopt;
}

}  // namespace leisure::retained
