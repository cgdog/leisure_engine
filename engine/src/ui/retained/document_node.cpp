#include <algorithm>
#include <utility>

#include "document_json.h"
#include "tree.h"

namespace leisure::retained {

static bool IsKnownNodeProperty(std::string_view key) {
    static constexpr std::string_view kKnown[] = {
        "type",
        "name",
        "visible",
        "enabled",
        "focusable",
        "zIndex",
        "classes",
        "layout",
        "style",
        "text",
        "texture",
        "scaleMode",
        "sourceSize",
        "command",
        "bindings",
        "children",
        "allowHorizontal",
        "allowVertical",
        "scrollOffset",
        "itemCount",
        "itemHeight",
        "itemHeights",
        "bufferItems",
        "min",
        "max",
        "value",
    };
    return IsOneOf(key, kKnown);
}

static bool IsKnownBindingObjectProperty(std::string_view key) {
    static constexpr std::string_view kKnown[] = {
        "path",
        "format",
        "mode",
        "updateSourceTrigger",
    };
    return IsOneOf(key, kKnown);
}

static std::optional<UiProperty> ParseUiProperty(std::string_view property) {
    if (property == "visible" || property == "Visible") {
        return UiProperty::Visible;
    }
    if (property == "enabled" || property == "Enabled") {
        return UiProperty::Enabled;
    }
    if (property == "text" || property == "Text") {
        return UiProperty::Text;
    }
    if (property == "texture" || property == "Texture") {
        return UiProperty::Texture;
    }
    if (property == "opacity" || property == "Opacity") {
        return UiProperty::Opacity;
    }
    if (property == "backgroundColor" || property == "BackgroundColor") {
        return UiProperty::BackgroundColor;
    }
    if (property == "textColor" || property == "TextColor") {
        return UiProperty::TextColor;
    }
    if (property == "width" || property == "Width") {
        return UiProperty::Width;
    }
    if (property == "height" || property == "Height") {
        return UiProperty::Height;
    }
    if (property == "position" || property == "Position") {
        return UiProperty::Position;
    }
    if (property == "value" || property == "Value") {
        return UiProperty::Value;
    }
    if (property == "checked" || property == "Checked") {
        return UiProperty::Checked;
    }
    return std::nullopt;
}

static std::optional<BindingMode> ParseBindingMode(std::string_view mode) {
    if (mode == "OneWay" || mode == "oneWay" || mode == "oneway") {
        return BindingMode::OneWay;
    }
    if (mode == "TwoWay" || mode == "twoWay" || mode == "twoway") {
        return BindingMode::TwoWay;
    }
    return std::nullopt;
}

static std::optional<BindingUpdateSourceTrigger> ParseBindingUpdateSourceTrigger(
    std::string_view trigger) {
    if (trigger == "OnChange" || trigger == "onChange" ||
        trigger == "change") {
        return BindingUpdateSourceTrigger::OnChange;
    }
    if (trigger == "OnCommit" || trigger == "onCommit" ||
        trigger == "commit") {
        return BindingUpdateSourceTrigger::OnCommit;
    }
    if (trigger == "Explicit" || trigger == "explicit") {
        return BindingUpdateSourceTrigger::Explicit;
    }
    return std::nullopt;
}

static std::string StripQuotes(std::string text) {
    text = TrimString(std::move(text));
    if (text.size() >= 2 &&
        ((text.front() == '\'' && text.back() == '\'') ||
         (text.front() == '"' && text.back() == '"'))) {
        return text.substr(1, text.size() - 2);
    }
    return text;
}

static bool ParseBindingExpression(
    std::string expression, BindingDesc& desc) {
    const size_t pipe = expression.find('|');
    if (pipe == std::string::npos) {
        desc.path = TrimString(std::move(expression));
        return !desc.path.empty();
    }

    desc.path = TrimString(expression.substr(0, pipe));
    const std::string tail = TrimString(expression.substr(pipe + 1));
    const size_t format = tail.find("format");
    if (format != std::string::npos) {
        const size_t colon = tail.find(':', format);
        if (colon != std::string::npos) {
            desc.format = StripQuotes(tail.substr(colon + 1));
        }
    }
    return !desc.path.empty();
}

static void ParseNodeBindings(
    UiContext& context, UiDocumentLoadResult& result, NodeId id,
    const Json& json, std::string_view source) {
    auto bindings = json.find("bindings");
    if (bindings == json.end()) {
        return;
    }
    if (!bindings->is_object()) {
        AddLoadError(result, source, "bindings must be an object",
                     UiLoadSeverity::Warning);
        return;
    }

    for (const auto& entry : bindings->items()) {
        const std::string& property_name = entry.key();
        const std::optional<UiProperty> property =
            ParseUiProperty(property_name);
        if (!property) {
            AddLoadError(
                result, source,
                "unknown binding property '" + property_name + "'",
                UiLoadSeverity::Warning);
            continue;
        }

        BindingDesc desc;
        desc.node = id;
        desc.property = *property;
        if (entry.value().is_string()) {
            if (!ParseBindingExpression(
                    LimitedJsonString(
                        context, result, entry.value(), source,
                        "binding expression"),
                    desc)) {
                AddLoadError(
                    result, source,
                    "binding for '" + property_name + "' has an empty path",
                    UiLoadSeverity::Warning);
                continue;
            }
        } else if (entry.value().is_object()) {
            const Json& binding_json = entry.value();
            WarnUnknownProperties(
                result, binding_json, source, "binding",
                IsKnownBindingObjectProperty);
            if (auto path = binding_json.find("path");
                path != binding_json.end() && path->is_string()) {
                desc.path = LimitedJsonString(
                    context, result, *path, source, "binding path");
            }
            if (auto format = binding_json.find("format");
                format != binding_json.end() && format->is_string()) {
                desc.format = LimitedJsonString(
                    context, result, *format, source, "binding format");
            }
            if (auto mode = binding_json.find("mode");
                mode != binding_json.end() && mode->is_string()) {
                if (auto parsed = ParseBindingMode(mode->get<std::string>())) {
                    desc.mode = *parsed;
                }
            }
            if (auto trigger = binding_json.find("updateSourceTrigger");
                trigger != binding_json.end() && trigger->is_string()) {
                if (auto parsed = ParseBindingUpdateSourceTrigger(
                        trigger->get<std::string>())) {
                    desc.update_source_trigger = *parsed;
                }
            }
        } else {
            AddLoadError(
                result, source,
                "binding for '" + property_name +
                    "' must be a string or object",
                UiLoadSeverity::Warning);
            continue;
        }

        desc.path = TrimString(std::move(desc.path));
        if (desc.path.empty()) {
            AddLoadError(
                result, source,
                "binding for '" + property_name + "' has an empty path",
                UiLoadSeverity::Warning);
            continue;
        }
        if (context.AddBinding(desc) == INVALID_BINDING) {
            AddLoadError(
                result, source,
                "binding for '" + property_name + "' could not be registered",
                UiLoadSeverity::Warning);
        }
    }
}

NodeId LoadJsonNode(
    UiContext& context, UiDocumentLoadResult& result,
    UiDocumentLoadState& state, const Json& json, NodeId parent,
    std::string_view source, uint32_t depth) {
    if (!json.is_object()) {
        AddLoadError(result, source, "node must be an object",
                     UiLoadSeverity::Error);
        return {};
    }
    const UiLimits& limits = context.GetLimits();
    if (state.node_count >= limits.max_nodes_per_document) {
        if (!state.node_limit_reported) {
            AddLoadError(
                result, source,
                "UI document exceeds max node count (" +
                    std::to_string(limits.max_nodes_per_document) + ")",
                UiLoadSeverity::Error);
            state.node_limit_reported = true;
        }
        return {};
    }
    if (depth >= limits.max_tree_depth) {
        if (!state.depth_limit_reported) {
            AddLoadError(
                result, source,
                "UI document exceeds max tree depth (" +
                    std::to_string(limits.max_tree_depth) + ")",
                UiLoadSeverity::Error);
            state.depth_limit_reported = true;
        }
        return {};
    }
    ++state.node_count;

    WarnUnknownProperties(result, json, source, "node", IsKnownNodeProperty);

    WidgetType type = WidgetType::Panel;
    if (auto it = json.find("type"); it != json.end()) {
        if (it->is_string()) {
            if (auto parsed = ParseWidgetType(it->get<std::string>())) {
                type = *parsed;
            } else {
                AddLoadError(
                    result, source,
                    "unknown widget type '" + it->get<std::string>() + "'",
                    UiLoadSeverity::Error);
            }
        }
    }

    std::string name;
    if (auto it = json.find("name"); it != json.end() && it->is_string()) {
        name = LimitedJsonString(context, result, *it, source, "node name");
    } else {
        name = std::string(WidgetTypeName(type));
    }

    NodeId id = context.Create(type, name);
    if (parent.IsValid()) {
        context.Tree().AddChild(parent, id);
    }

    if (auto it = json.find("visible"); it != json.end() &&
        it->is_boolean()) {
        context.SetVisible(id, it->get<bool>());
    }
    if (auto it = json.find("enabled"); it != json.end() &&
        it->is_boolean()) {
        context.SetEnabled(id, it->get<bool>());
    }
    if (auto it = json.find("focusable"); it != json.end() &&
        it->is_boolean()) {
        context.SetFocusable(id, it->get<bool>());
    }
    if (auto it = json.find("zIndex"); it != json.end() &&
        it->is_number_integer()) {
        context.SetZIndex(id, it->get<int32_t>());
    }
    if (auto it = json.find("classes"); it != json.end() && it->is_array()) {
        for (const Json& class_value : *it) {
            if (class_value.is_string()) {
                context.AddClass(
                    id,
                    LimitedJsonString(
                        context, result, class_value, source,
                        "class name"));
            }
        }
    }
    if (auto it = json.find("layout"); it != json.end()) {
        WarnUnknownProperties(
            result, *it, source, "layout", IsKnownLayoutProperty);
        WarnInvalidStyleValues(result, *it, source, "layout");
        UiStyle style = context.Tree().GetChecked(id).style;
        ParseLayoutJson(style.layout, *it);
        context.SetStyle(id, style);
    }
    if (auto it = json.find("style"); it != json.end()) {
        WarnUnknownProperties(
            result, *it, source, "style", IsKnownStyleProperty);
        WarnInvalidStyleValues(result, *it, source, "style");
        UiStyle style = context.Tree().GetChecked(id).style;
        ParseStyleJson(style, *it);
        context.SetStyle(id, style);
        if (it->is_object()) {
            if (auto transitions = it->find("transitions");
                transitions != it->end()) {
                context.SetTransitions(id, ParseTransitionsJson(*transitions));
            }
        }
    }
    if (auto it = json.find("text"); it != json.end() && it->is_string()) {
        context.SetText(
            id, LimitedJsonString(context, result, *it, source, "text"));
    }
    if (auto it = json.find("command"); it != json.end() &&
        it->is_string()) {
        context.SetCommand(
            id, LimitedJsonString(context, result, *it, source, "command"));
    }
    if (auto it = json.find("texture"); it != json.end() &&
        it->is_string()) {
        const std::string texture_path =
            LimitedJsonString(context, result, *it, source, "texture path");
        const TextureHandle texture = context.LoadTexture(texture_path);
        if (texture != INVALID_TEXTURE) {
            context.SetTexture(id, texture);
        } else {
            AddLoadError(
                result, source,
                "texture path could not be resolved: " + texture_path,
                UiLoadSeverity::Warning);
        }
    }
    if (UiNode* node = context.Tree().Get(id)) {
        if (auto* image = std::get_if<ImageData>(&node->data)) {
            if (auto it = json.find("scaleMode");
                it != json.end() && it->is_string()) {
                if (auto scale_mode =
                        ParseImageScaleMode(it->get<std::string>())) {
                    image->scale_mode = *scale_mode;
                }
            }
            if (auto it = json.find("sourceSize"); it != json.end()) {
                if (auto source_size = ParseVec2(*it)) {
                    image->source_size = Max(*source_size, Vec2(0.0f));
                }
            }
        }
        if (auto* scroll = std::get_if<ScrollViewData>(&node->data)) {
            if (auto it = json.find("allowHorizontal");
                it != json.end() && it->is_boolean()) {
                scroll->allow_horizontal = it->get<bool>();
            }
            if (auto it = json.find("allowVertical");
                it != json.end() && it->is_boolean()) {
                scroll->allow_vertical = it->get<bool>();
            }
            if (auto it = json.find("scrollOffset"); it != json.end()) {
                if (auto value = ParseVec2(*it)) {
                    scroll->scroll_offset = *value;
                }
            }
            node->clipping = true;
        }
        if (auto* list = std::get_if<ListViewData>(&node->data)) {
            if (auto it = json.find("itemCount");
                it != json.end() && it->is_number_unsigned()) {
                list->item_count = it->get<uint32_t>();
            }
            if (auto it = json.find("itemHeight");
                it != json.end()) {
                if (const auto value = ParseFiniteFloat(*it)) {
                    list->item_height = std::max(1.0f, *value);
                }
            }
            if (auto it = json.find("itemHeights");
                it != json.end() && it->is_array()) {
                std::vector<float> item_heights;
                item_heights.reserve(it->size());
                for (const Json& height : *it) {
                    if (const auto value = ParseFiniteFloat(height)) {
                        item_heights.push_back(*value);
                    }
                }
                context.SetListViewItemHeights(id, std::move(item_heights));
            }
            if (auto it = json.find("bufferItems");
                it != json.end() && it->is_number_unsigned()) {
                list->buffer_items = it->get<uint32_t>();
            }
        }
        if (auto* progress = std::get_if<ProgressBarData>(&node->data)) {
            if (auto it = json.find("min");
                it != json.end()) {
                if (const auto value = ParseFiniteFloat(*it)) {
                    progress->min = *value;
                }
            }
            if (auto it = json.find("max");
                it != json.end()) {
                if (const auto value = ParseFiniteFloat(*it)) {
                    progress->max = *value;
                }
            }
            if (progress->max < progress->min) {
                std::swap(progress->min, progress->max);
            }
            if (auto it = json.find("value");
                it != json.end()) {
                if (const auto value = ParseFiniteFloat(*it)) {
                    progress->value = *value;
                }
            }
            progress->value =
                std::clamp(progress->value, progress->min, progress->max);
        }
    }
    ParseNodeBindings(context, result, id, json, source);

    if (auto it = json.find("children"); it != json.end()) {
        if (!it->is_array()) {
            AddLoadError(result, source, "children must be an array",
                         UiLoadSeverity::Warning);
        } else {
            for (const Json& child : *it) {
                LoadJsonNode(
                    context, result, state, child, id, source, depth + 1);
            }
        }
    }

    return id;
}

}  // namespace leisure::retained
