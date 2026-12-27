#include <algorithm>
#include <utility>

#include "document_json.h"

namespace leisure::retained {

bool IsKnownLayoutProperty(std::string_view key) {
    static constexpr std::string_view kKnown[] = {
        "mode",
        "width",
        "height",
        "minWidth",
        "minHeight",
        "maxWidth",
        "maxHeight",
        "flexBasis",
        "gridColumns",
        "gridRows",
        "gridColumn",
        "gridRow",
        "gridColumnSpan",
        "gridRowSpan",
        "flexWrap",
        "position",
        "margin",
        "padding",
        "gap",
        "alignItems",
        "justifyContent",
        "anchorMin",
        "anchorMax",
        "pivot",
        "offsetMin",
        "offsetMax",
    };
    return IsOneOf(key, kKnown);
}

bool IsKnownStyleProperty(std::string_view key) {
    static constexpr std::string_view kKnown[] = {
        "backgroundColor",
        "borderColor",
        "borderWidth",
        "borderRadius",
        "tintColor",
        "opacity",
        "fontFamily",
        "fontSize",
        "textColor",
        "textAlign",
        "overflow",
        "wrap",
        "pointerEvents",
        "transitions",
    };
    return IsKnownLayoutProperty(key) || IsOneOf(key, kKnown);
}

static void ParseLayoutDimensionsJson(LayoutStyle& layout, const Json& json) {
    if (auto it = json.find("mode"); it != json.end() && it->is_string()) {
        if (auto mode = ParseLayoutMode(it->get<std::string>())) {
            layout.mode = *mode;
        }
    }
    if (auto it = json.find("width"); it != json.end()) {
        if (auto value = ParseLength(*it)) layout.width = *value;
    }
    if (auto it = json.find("height"); it != json.end()) {
        if (auto value = ParseLength(*it)) layout.height = *value;
    }
    if (auto it = json.find("minWidth"); it != json.end()) {
        if (auto value = ParseLength(*it)) layout.min_width = *value;
    }
    if (auto it = json.find("minHeight"); it != json.end()) {
        if (auto value = ParseLength(*it)) layout.min_height = *value;
    }
    if (auto it = json.find("maxWidth"); it != json.end()) {
        if (auto value = ParseLength(*it)) layout.max_width = *value;
    }
    if (auto it = json.find("maxHeight"); it != json.end()) {
        if (auto value = ParseLength(*it)) layout.max_height = *value;
    }
    if (auto it = json.find("flexBasis"); it != json.end()) {
        if (auto value = ParseLength(*it)) layout.flex_basis = *value;
    }
}

static void ParseLayoutGridJson(LayoutStyle& layout, const Json& json) {
    if (auto it = json.find("gridColumns"); it != json.end()) {
        if (auto value = ParseLengthList(*it)) {
            layout.grid_columns = std::move(*value);
        }
    }
    if (auto it = json.find("gridRows"); it != json.end()) {
        if (auto value = ParseLengthList(*it)) {
            layout.grid_rows = std::move(*value);
        }
    }
    if (auto it = json.find("gridColumn"); it != json.end()) {
        if (auto value = ParseNonNegativeUint(*it)) {
            layout.grid_column = *value;
        }
    }
    if (auto it = json.find("gridRow"); it != json.end()) {
        if (auto value = ParseNonNegativeUint(*it)) {
            layout.grid_row = *value;
        }
    }
    if (auto it = json.find("gridColumnSpan"); it != json.end()) {
        if (auto value = ParsePositiveUint(*it)) {
            layout.grid_column_span = *value;
        }
    }
    if (auto it = json.find("gridRowSpan"); it != json.end()) {
        if (auto value = ParsePositiveUint(*it)) {
            layout.grid_row_span = *value;
        }
    }
    if (auto it = json.find("flexWrap"); it != json.end() &&
        it->is_boolean()) {
        layout.flex_wrap = it->get<bool>();
    }
    if (auto it = json.find("position"); it != json.end()) {
        if (auto value = ParseVec2(*it)) layout.absolute_position = *value;
    }
    if (auto it = json.find("margin"); it != json.end()) {
        if (auto value = ParseEdges(*it)) layout.margin = *value;
    }
    if (auto it = json.find("padding"); it != json.end()) {
        if (auto value = ParseEdges(*it)) layout.padding = *value;
    }
}

static void ParseLayoutSpacingJson(LayoutStyle& layout, const Json& json) {
    if (auto it = json.find("gap"); it != json.end()) {
        if (const auto value = ParseFiniteFloat(*it)) {
            layout.gap = *value;
        }
    }
    if (auto it = json.find("alignItems"); it != json.end() &&
        it->is_string()) {
        if (auto value = ParseAlignItems(it->get<std::string>())) {
            layout.align_items = *value;
        }
    }
    if (auto it = json.find("justifyContent"); it != json.end() &&
        it->is_string()) {
        if (auto value = ParseJustifyContent(it->get<std::string>())) {
            layout.justify_content = *value;
        }
    }
}

static void ParseLayoutAnchorJson(LayoutStyle& layout, const Json& json) {
    if (auto it = json.find("anchorMin"); it != json.end()) {
        if (auto value = ParseVec2(*it)) layout.anchor.min = *value;
    }
    if (auto it = json.find("anchorMax"); it != json.end()) {
        if (auto value = ParseVec2(*it)) layout.anchor.max = *value;
    }
    if (auto it = json.find("pivot"); it != json.end()) {
        if (auto value = ParseVec2(*it)) layout.anchor.pivot = *value;
    }
    if (auto it = json.find("offsetMin"); it != json.end()) {
        if (auto value = ParseVec2(*it)) layout.anchor.offset_min = *value;
    }
    if (auto it = json.find("offsetMax"); it != json.end()) {
        if (auto value = ParseVec2(*it)) layout.anchor.offset_max = *value;
    }
}

void ParseLayoutJson(LayoutStyle& layout, const Json& json) {
    if (!json.is_object()) {
        return;
    }
    ParseLayoutDimensionsJson(layout, json);
    ParseLayoutGridJson(layout, json);
    ParseLayoutSpacingJson(layout, json);
    ParseLayoutAnchorJson(layout, json);
}

static void ParseStyleSurfaceJson(UiStyle& style, const Json& json) {
    if (auto it = json.find("backgroundColor"); it != json.end()) {
        if (auto token = ParseThemeToken(*it)) {
            style.background_color_token = *token;
        } else if (auto color = ParseColor(*it)) {
            style.background_color = *color;
        }
    }
    if (auto it = json.find("borderColor"); it != json.end()) {
        if (auto token = ParseThemeToken(*it)) {
            style.border_color_token = *token;
        } else if (auto color = ParseColor(*it)) {
            style.border_color = *color;
        }
    }
    if (auto it = json.find("borderWidth"); it != json.end()) {
        if (const auto value = ParseFiniteFloat(*it)) {
            style.border_width = *value;
        }
    }
    if (auto it = json.find("borderRadius"); it != json.end()) {
        if (const auto value = ParseFiniteFloat(*it)) {
            style.border_radius = *value;
        }
    }
    if (auto it = json.find("tintColor"); it != json.end()) {
        if (auto token = ParseThemeToken(*it)) {
            style.tint_color_token = *token;
        } else if (auto color = ParseColor(*it)) {
            style.tint_color = *color;
        }
    }
    if (auto it = json.find("opacity"); it != json.end()) {
        if (const auto value = ParseFiniteFloat(*it)) {
            style.opacity = std::clamp(*value, 0.0f, 1.0f);
        }
    }
}

static void ParseStyleTextJson(UiStyle& style, const Json& json) {
    if (auto it = json.find("fontFamily"); it != json.end() &&
        it->is_string()) {
        if (auto token = ParseThemeToken(*it)) {
            style.font_family_token = *token;
        } else {
            style.font_family = it->get<std::string>();
        }
    }
    if (auto it = json.find("fontSize"); it != json.end()) {
        if (const auto value = ParseFiniteFloat(*it)) {
            style.font_size = *value;
        }
    }
    if (auto it = json.find("textColor"); it != json.end()) {
        if (auto token = ParseThemeToken(*it)) {
            style.text_color_token = *token;
        } else if (auto color = ParseColor(*it)) {
            style.text_color = *color;
        }
    }
    if (auto it = json.find("textAlign"); it != json.end() &&
        it->is_string()) {
        if (auto value = ParseTextAlign(it->get<std::string>())) {
            style.text_align = *value;
        }
    }
    if (auto it = json.find("overflow"); it != json.end() &&
        it->is_string()) {
        if (auto value = ParseTextOverflow(it->get<std::string>())) {
            style.overflow = *value;
        }
    }
    if (auto it = json.find("wrap"); it != json.end() && it->is_boolean()) {
        style.wrap = it->get<bool>();
    }
    if (auto it = json.find("pointerEvents"); it != json.end() &&
        it->is_string()) {
        if (auto value = ParsePointerEvents(it->get<std::string>())) {
            style.pointer_events = *value;
        }
    }
}

void ParseStyleJson(UiStyle& style, const Json& json) {
    if (!json.is_object()) {
        return;
    }
    ParseLayoutJson(style.layout, json);
    ParseStyleSurfaceJson(style, json);
    ParseStyleTextJson(style, json);
}

static void ParseStyleGridFields(UiStylePatch& patch, const Json& json) {
    if (auto it = json.find("gridColumns"); it != json.end()) {
        if (auto value = ParseLengthList(*it)) {
            patch.grid_columns = std::move(*value);
        }
    }
    if (auto it = json.find("gridRows"); it != json.end()) {
        if (auto value = ParseLengthList(*it)) {
            patch.grid_rows = std::move(*value);
        }
    }
    if (auto it = json.find("gridColumn"); it != json.end()) {
        if (auto value = ParseNonNegativeUint(*it)) {
            patch.grid_column = *value;
        }
    }
    if (auto it = json.find("gridRow"); it != json.end()) {
        if (auto value = ParseNonNegativeUint(*it)) {
            patch.grid_row = *value;
        }
    }
    if (auto it = json.find("gridColumnSpan"); it != json.end()) {
        if (auto value = ParsePositiveUint(*it)) {
            patch.grid_column_span = *value;
        }
    }
    if (auto it = json.find("gridRowSpan"); it != json.end()) {
        if (auto value = ParsePositiveUint(*it)) {
            patch.grid_row_span = *value;
        }
    }
}

static void ParseStyleFlexFields(UiStylePatch& patch, const Json& json) {
    if (auto it = json.find("flexBasis"); it != json.end()) {
        if (auto value = ParseLength(*it)) patch.flex_basis = *value;
    }
    if (auto it = json.find("flexWrap"); it != json.end() &&
        it->is_boolean()) {
        patch.flex_wrap = it->get<bool>();
    }
    if (auto it = json.find("alignItems"); it != json.end() &&
        it->is_string()) {
        if (auto value = ParseAlignItems(it->get<std::string>())) {
            patch.align_items = *value;
        }
    }
    if (auto it = json.find("justifyContent"); it != json.end() &&
        it->is_string()) {
        if (auto value = ParseJustifyContent(it->get<std::string>())) {
            patch.justify_content = *value;
        }
    }
}

static void ParseStyleLayoutFields(UiStylePatch& patch, const Json& json) {
    if (auto it = json.find("mode"); it != json.end() && it->is_string()) {
        if (auto value = ParseLayoutMode(it->get<std::string>())) {
            patch.layout_mode = *value;
        }
    }
    if (auto it = json.find("width"); it != json.end()) {
        if (auto value = ParseLength(*it)) patch.width = *value;
    }
    if (auto it = json.find("height"); it != json.end()) {
        if (auto value = ParseLength(*it)) patch.height = *value;
    }
    ParseStyleGridFields(patch, json);
    ParseStyleFlexFields(patch, json);
    if (auto it = json.find("margin"); it != json.end()) {
        if (auto value = ParseEdges(*it)) patch.margin = *value;
    }
    if (auto it = json.find("padding"); it != json.end()) {
        if (auto value = ParseEdges(*it)) patch.padding = *value;
    }
    if (auto it = json.find("gap"); it != json.end()) {
        if (const auto value = ParseFiniteFloat(*it)) {
            patch.gap = *value;
        }
    }
    if (auto it = json.find("position"); it != json.end()) {
        if (auto value = ParseVec2(*it)) patch.position = *value;
    }
}

static void ParseStyleAnchorFields(UiStylePatch& patch, const Json& json) {
    UiAnchorLayout anchor;
    bool has_anchor = false;
    if (auto it = json.find("anchorMin"); it != json.end()) {
        if (auto value = ParseVec2(*it)) {
            anchor.min = *value;
            has_anchor = true;
        }
    }
    if (auto it = json.find("anchorMax"); it != json.end()) {
        if (auto value = ParseVec2(*it)) {
            anchor.max = *value;
            has_anchor = true;
        }
    }
    if (auto it = json.find("pivot"); it != json.end()) {
        if (auto value = ParseVec2(*it)) {
            anchor.pivot = *value;
            has_anchor = true;
        }
    }
    if (auto it = json.find("offsetMin"); it != json.end()) {
        if (auto value = ParseVec2(*it)) {
            anchor.offset_min = *value;
            has_anchor = true;
        }
    }
    if (auto it = json.find("offsetMax"); it != json.end()) {
        if (auto value = ParseVec2(*it)) {
            anchor.offset_max = *value;
            has_anchor = true;
        }
    }
    if (has_anchor) {
        patch.anchor = anchor;
    }
}

static void ParseStyleAppearanceFields(UiStylePatch& patch, const Json& json) {
    if (auto it = json.find("backgroundColor"); it != json.end()) {
        if (auto token = ParseThemeToken(*it)) {
            patch.background_color_token = *token;
        } else if (auto color = ParseColor(*it)) {
            patch.background_color = *color;
        }
    }
    if (auto it = json.find("borderColor"); it != json.end()) {
        if (auto token = ParseThemeToken(*it)) {
            patch.border_color_token = *token;
        } else if (auto color = ParseColor(*it)) {
            patch.border_color = *color;
        }
    }
    if (auto it = json.find("borderWidth"); it != json.end()) {
        if (const auto value = ParseFiniteFloat(*it)) {
            patch.border_width = *value;
        }
    }
    if (auto it = json.find("borderRadius"); it != json.end()) {
        if (const auto value = ParseFiniteFloat(*it)) {
            patch.border_radius = *value;
        }
    }
    if (auto it = json.find("tintColor"); it != json.end()) {
        if (auto token = ParseThemeToken(*it)) {
            patch.tint_color_token = *token;
        } else if (auto color = ParseColor(*it)) {
            patch.tint_color = *color;
        }
    }
    if (auto it = json.find("opacity"); it != json.end()) {
        if (const auto value = ParseFiniteFloat(*it)) {
            patch.opacity = std::clamp(*value, 0.0f, 1.0f);
        }
    }
}

static void ParseStyleTextFields(UiStylePatch& patch, const Json& json) {
    if (auto it = json.find("fontFamily"); it != json.end() &&
        it->is_string()) {
        if (auto token = ParseThemeToken(*it)) {
            patch.font_family_token = *token;
        } else {
            patch.font_family = it->get<std::string>();
        }
    }
    if (auto it = json.find("fontSize"); it != json.end()) {
        if (const auto value = ParseFiniteFloat(*it)) {
            patch.font_size = *value;
        }
    }
    if (auto it = json.find("textColor"); it != json.end()) {
        if (auto token = ParseThemeToken(*it)) {
            patch.text_color_token = *token;
        } else if (auto color = ParseColor(*it)) {
            patch.text_color = *color;
        }
    }
    if (auto it = json.find("textAlign"); it != json.end() &&
        it->is_string()) {
        if (auto value = ParseTextAlign(it->get<std::string>())) {
            patch.text_align = *value;
        }
    }
    if (auto it = json.find("overflow"); it != json.end() &&
        it->is_string()) {
        if (auto value = ParseTextOverflow(it->get<std::string>())) {
            patch.overflow = *value;
        }
    }
    if (auto it = json.find("wrap"); it != json.end() && it->is_boolean()) {
        patch.wrap = it->get<bool>();
    }
    if (auto it = json.find("pointerEvents"); it != json.end() &&
        it->is_string()) {
        if (auto value = ParsePointerEvents(it->get<std::string>())) {
            patch.pointer_events = *value;
        }
    }
}

static void ParseStylePatchJson(UiStylePatch& patch, const Json& json) {
    if (!json.is_object()) {
        return;
    }
    ParseStyleLayoutFields(patch, json);
    ParseStyleAnchorFields(patch, json);
    ParseStyleAppearanceFields(patch, json);
    ParseStyleTextFields(patch, json);
}

static std::optional<UiStateFlags> ParseStateSelector(std::string_view state) {
    if (state == "hover" || state == "Hover") return UiStateFlags::Hover;
    if (state == "pressed" || state == "Pressed") return UiStateFlags::Pressed;
    if (state == "focused" || state == "Focused") return UiStateFlags::Focused;
    if (state == "disabled" || state == "Disabled") return UiStateFlags::Disabled;
    if (state == "checked" || state == "Checked") return UiStateFlags::Checked;
    if (state == "selected" || state == "Selected") return UiStateFlags::Selected;
    if (state == "active" || state == "Active") return UiStateFlags::Active;
    if (state == "error" || state == "Error") return UiStateFlags::Error;
    return std::nullopt;
}

static std::optional<UiStyleSelector> ParseStyleSelectorString(
    std::string_view selector_text) {
    std::string text = TrimString(std::string(selector_text));
    if (text.empty()) {
        return std::nullopt;
    }

    UiStyleSelector selector;
    const size_t first_state = text.find(':');
    const std::string base = TrimString(
        first_state == std::string::npos ? text : text.substr(0, first_state));
    size_t state_begin = first_state;
    while (state_begin != std::string::npos) {
        const size_t state_end = text.find(':', state_begin + 1);
        const std::string state = TrimString(text.substr(
            state_begin + 1,
            state_end == std::string::npos ?
                std::string::npos : state_end - state_begin - 1));
        const std::optional<UiStateFlags> flag = ParseStateSelector(state);
        if (!flag) {
            return std::nullopt;
        }
        selector.required_states |= *flag;
        state_begin = state_end;
    }

    if (base.empty()) {
        return selector;
    }
    if (base.front() == '.') {
        selector.class_name = base.substr(1);
        if (selector.class_name->empty()) {
            return std::nullopt;
        }
        return selector;
    }
    if (base.front() == '#') {
        selector.name = base.substr(1);
        if (selector.name->empty()) {
            return std::nullopt;
        }
        return selector;
    }

    const size_t class_sep = base.find('.');
    const std::string type_name = class_sep == std::string::npos ?
        base : base.substr(0, class_sep);
    if (!type_name.empty()) {
        const std::optional<WidgetType> type = ParseWidgetType(type_name);
        if (!type) {
            return std::nullopt;
        }
        selector.type = *type;
    }
    if (class_sep != std::string::npos) {
        selector.class_name = base.substr(class_sep + 1);
        if (selector.class_name->empty()) {
            return std::nullopt;
        }
    }
    return selector;
}

std::vector<UiTransitionDesc> ParseTransitionsJson(
    const Json& json) {
    std::vector<UiTransitionDesc> transitions;
    if (!json.is_object()) {
        return transitions;
    }
    for (const auto& entry : json.items()) {
        const std::optional<UiTransitionProperty> property =
            ParseTransitionProperty(entry.key());
        if (!property || !entry.value().is_object()) {
            continue;
        }
        UiTransitionDesc desc;
        desc.property = *property;
        if (auto duration = entry.value().find("duration");
            duration != entry.value().end()) {
            if (const auto value = ParseFiniteFloat(*duration)) {
                desc.duration = std::max(0.0f, *value);
            }
        }
        if (auto ease = entry.value().find("ease");
            ease != entry.value().end() && ease->is_string()) {
            if (auto parsed = ParseEaseType(ease->get<std::string>())) {
                desc.ease = *parsed;
            }
        }
        transitions.push_back(desc);
    }
    return transitions;
}

template <typename LoadResult>
void WarnInvalidStyleValues(
    LoadResult& result, const Json& json, std::string_view source,
    std::string_view scope) {
    if (!json.is_object()) {
        return;
    }
    auto warn = [&](const std::string& message) {
        AddLoadError(result, source, message, UiLoadSeverity::Warning);
    };
    for (std::string_view property :
         {"backgroundColor", "borderColor", "tintColor", "textColor"}) {
        const auto it = json.find(std::string(property));
        if (it == json.end() || ParseThemeToken(*it) || ParseColor(*it)) {
            continue;
        }
        warn("invalid " + std::string(scope) + " color property '" +
             std::string(property) + "'");
    }
    for (std::string_view property :
         {"gap", "borderWidth", "borderRadius", "opacity", "fontSize"}) {
        const auto it = json.find(std::string(property));
        if (it == json.end() || !it->is_number() || ParseFiniteFloat(*it)) {
            continue;
        }
        warn("invalid " + std::string(scope) + " numeric property '" +
             std::string(property) + "'");
    }
    if (const auto it = json.find("pointerEvents");
        it != json.end() &&
        (!it->is_string() ||
         !ParsePointerEvents(it->get<std::string>()))) {
        warn("invalid " + std::string(scope) +
             " pointerEvents property");
    }
}

bool ParseStyleRuleJson(
    UiStyleRule& rule, UiStyleSheetLoadResult& result, const Json& json,
    std::string_view source) {
    if (!json.is_object()) {
        AddLoadError(result, source, "style rule must be an object",
                     UiLoadSeverity::Warning);
        return false;
    }

    auto selector_it = json.find("selector");
    if (selector_it == json.end() || !selector_it->is_string()) {
        AddLoadError(result, source, "style rule selector must be a string",
                     UiLoadSeverity::Warning);
        return false;
    }
    const std::string selector_text = selector_it->get<std::string>();
    const std::optional<UiStyleSelector> selector =
        ParseStyleSelectorString(selector_text);
    if (!selector) {
        AddLoadError(
            result, source,
            "unsupported style selector '" + selector_text + "'",
            UiLoadSeverity::Warning);
        return false;
    }
    rule.selector = *selector;

    auto style_it = json.find("style");
    if (style_it == json.end() || !style_it->is_object()) {
        AddLoadError(result, source, "style rule style must be an object",
                     UiLoadSeverity::Warning);
        return false;
    }
    WarnInvalidStyleValues(result, *style_it, source, "style rule");
    ParseStylePatchJson(rule.patch, *style_it);
    if (auto transitions = style_it->find("transitions");
        transitions != style_it->end()) {
        rule.transitions = ParseTransitionsJson(*transitions);
    }
    if (auto transitions = json.find("transitions");
        transitions != json.end()) {
        std::vector<UiTransitionDesc> extra =
            ParseTransitionsJson(*transitions);
        rule.transitions.insert(
            rule.transitions.end(), extra.begin(), extra.end());
    }
    if (auto priority = json.find("priority");
        priority != json.end() && priority->is_number_integer()) {
        rule.priority = priority->get<int>();
    }
    return true;
}

template void WarnInvalidStyleValues(
    UiDocumentLoadResult&, const Json&, std::string_view, std::string_view);

}  // namespace leisure::retained
