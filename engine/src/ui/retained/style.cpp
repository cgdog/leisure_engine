#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

#include "animation.h"
#include "binding.h"
#include "geometry.h"
#include "stats.h"
#include "style.h"

namespace leisure {

using retained::EaseValue;
using retained::InterpolateVariant;
using retained::IsThemeTokenString;
using retained::NearlyEqual;
using retained::NormalizeThemeToken;
using retained::ParseColorString;
using retained::SameColor;
using retained::SameVec2;
using retained::ScopedStatsTimer;
using retained::VariantToColor;
using retained::VariantToDouble;

static bool SameLength(const UiLength& lhs, const UiLength& rhs) {
    return lhs.unit == rhs.unit && NearlyEqual(lhs.value, rhs.value);
}

static bool SameEdges(const UiEdges& lhs, const UiEdges& rhs) {
    return NearlyEqual(lhs.left, rhs.left) &&
        NearlyEqual(lhs.top, rhs.top) &&
        NearlyEqual(lhs.right, rhs.right) &&
        NearlyEqual(lhs.bottom, rhs.bottom);
}

static bool SameLengthVector(
    const std::vector<UiLength>& lhs, const std::vector<UiLength>& rhs) {
    if (lhs.size() != rhs.size()) {
        return false;
    }
    for (size_t i = 0; i < lhs.size(); ++i) {
        if (!SameLength(lhs[i], rhs[i])) {
            return false;
        }
    }
    return true;
}

static uint8_t HexValue(char c) {
    if (c >= '0' && c <= '9') {
        return static_cast<uint8_t>(c - '0');
    }
    if (c >= 'a' && c <= 'f') {
        return static_cast<uint8_t>(10 + c - 'a');
    }
    if (c >= 'A' && c <= 'F') {
        return static_cast<uint8_t>(10 + c - 'A');
    }
    return 0;
}

static bool IsHexDigit(char c) {
    return (c >= '0' && c <= '9') ||
        (c >= 'a' && c <= 'f') ||
        (c >= 'A' && c <= 'F');
}

std::optional<UIColor> retained::ParseColorString(std::string_view value) {
    if (value.empty() || value.front() != '#') {
        return std::nullopt;
    }
    value.remove_prefix(1);
    if (value.size() != 6 && value.size() != 8) {
        return std::nullopt;
    }
    if (!std::all_of(value.begin(), value.end(), IsHexDigit)) {
        return std::nullopt;
    }

    auto parse_byte = [](char hi, char lo) {
        return static_cast<float>((HexValue(hi) << 4u) | HexValue(lo)) /
            255.0f;
    };

    UIColor color;
    color.r = parse_byte(value[0], value[1]);
    color.g = parse_byte(value[2], value[3]);
    color.b = parse_byte(value[4], value[5]);
    color.a = value.size() == 8 ? parse_byte(value[6], value[7]) : 1.0f;
    return color;
}

bool retained::IsThemeTokenString(std::string_view value) {
    return value.size() >= 2 && value.front() == '$';
}

std::string retained::NormalizeThemeToken(std::string_view value) {
    if (IsThemeTokenString(value)) {
        value.remove_prefix(1);
    }
    return std::string(value);
}

static VariantValue ReadTransitionProperty(
    const ResolvedStyle& style, UiTransitionProperty property) {
    switch (property) {
        case UiTransitionProperty::BackgroundColor:
            return style.background_color;
        case UiTransitionProperty::TextColor:
            return style.text_color;
        case UiTransitionProperty::Opacity:
            return static_cast<double>(style.opacity);
    }
    return {};
}

static bool SameVariantValue(const VariantValue& lhs, const VariantValue& rhs) {
    if (lhs.index() != rhs.index()) {
        double lhs_number = 0.0;
        double rhs_number = 0.0;
        return VariantToDouble(lhs, &lhs_number) &&
            VariantToDouble(rhs, &rhs_number) &&
            NearlyEqual(static_cast<float>(lhs_number),
                        static_cast<float>(rhs_number));
    }
    if (const auto* lhs_color = std::get_if<UIColor>(&lhs)) {
        const auto* rhs_color = std::get_if<UIColor>(&rhs);
        return rhs_color && SameColor(*lhs_color, *rhs_color);
    }
    if (const auto* lhs_number = std::get_if<double>(&lhs)) {
        const auto* rhs_number = std::get_if<double>(&rhs);
        return rhs_number &&
            NearlyEqual(static_cast<float>(*lhs_number),
                        static_cast<float>(*rhs_number));
    }
    if (const auto* lhs_bool = std::get_if<bool>(&lhs)) {
        const auto* rhs_bool = std::get_if<bool>(&rhs);
        return rhs_bool && *lhs_bool == *rhs_bool;
    }
    if (const auto* lhs_int = std::get_if<int64_t>(&lhs)) {
        const auto* rhs_int = std::get_if<int64_t>(&rhs);
        return rhs_int && *lhs_int == *rhs_int;
    }
    if (const auto* lhs_string = std::get_if<std::string>(&lhs)) {
        const auto* rhs_string = std::get_if<std::string>(&rhs);
        return rhs_string && *lhs_string == *rhs_string;
    }
    if (const auto* lhs_vec = std::get_if<Vec2>(&lhs)) {
        const auto* rhs_vec = std::get_if<Vec2>(&rhs);
        return rhs_vec && SameVec2(*lhs_vec, *rhs_vec);
    }
    return std::holds_alternative<std::monostate>(lhs) &&
        std::holds_alternative<std::monostate>(rhs);
}

static void ApplyTransitionProperty(
    ResolvedStyle& style, UiTransitionProperty property,
    const VariantValue& value) {
    switch (property) {
        case UiTransitionProperty::BackgroundColor: {
            UIColor color;
            if (VariantToColor(value, &color)) {
                style.background_color = color;
            }
            break;
        }
        case UiTransitionProperty::TextColor: {
            UIColor color;
            if (VariantToColor(value, &color)) {
                style.text_color = color;
            }
            break;
        }
        case UiTransitionProperty::Opacity: {
            double opacity = 0.0;
            if (VariantToDouble(value, &opacity)) {
                style.opacity = std::clamp(
                    static_cast<float>(opacity), 0.0f, 1.0f);
            }
            break;
        }
    }
}

static void ApplyInlineLayoutStyle(ResolvedStyle& resolved,
                                   const UiStyle& style,
                                   const UiStyle& defaults) {
    if (style.layout.mode != defaults.layout.mode) {
        resolved.layout.mode = style.layout.mode;
    }
    if (!SameLength(style.layout.width, defaults.layout.width)) {
        resolved.layout.width = style.layout.width;
    }
    if (!SameLength(style.layout.height, defaults.layout.height)) {
        resolved.layout.height = style.layout.height;
    }
    if (!SameLength(style.layout.min_width, defaults.layout.min_width)) {
        resolved.layout.min_width = style.layout.min_width;
    }
    if (!SameLength(style.layout.min_height, defaults.layout.min_height)) {
        resolved.layout.min_height = style.layout.min_height;
    }
    if (!SameLength(style.layout.max_width, defaults.layout.max_width)) {
        resolved.layout.max_width = style.layout.max_width;
    }
    if (!SameLength(style.layout.max_height, defaults.layout.max_height)) {
        resolved.layout.max_height = style.layout.max_height;
    }
    if (!SameLength(style.layout.flex_basis, defaults.layout.flex_basis)) {
        resolved.layout.flex_basis = style.layout.flex_basis;
    }
    if (!SameLengthVector(
            style.layout.grid_columns, defaults.layout.grid_columns)) {
        resolved.layout.grid_columns = style.layout.grid_columns;
    }
    if (!SameLengthVector(style.layout.grid_rows, defaults.layout.grid_rows)) {
        resolved.layout.grid_rows = style.layout.grid_rows;
    }
    if (style.layout.grid_column != defaults.layout.grid_column) {
        resolved.layout.grid_column = style.layout.grid_column;
    }
    if (style.layout.grid_row != defaults.layout.grid_row) {
        resolved.layout.grid_row = style.layout.grid_row;
    }
    if (style.layout.grid_column_span != defaults.layout.grid_column_span) {
        resolved.layout.grid_column_span = style.layout.grid_column_span;
    }
    if (style.layout.grid_row_span != defaults.layout.grid_row_span) {
        resolved.layout.grid_row_span = style.layout.grid_row_span;
    }
    if (style.layout.flex_wrap != defaults.layout.flex_wrap) {
        resolved.layout.flex_wrap = style.layout.flex_wrap;
    }
    if (!SameEdges(style.layout.margin, defaults.layout.margin)) {
        resolved.layout.margin = style.layout.margin;
    }
    if (!SameEdges(style.layout.padding, defaults.layout.padding)) {
        resolved.layout.padding = style.layout.padding;
    }
    if (!NearlyEqual(style.layout.gap, defaults.layout.gap)) {
        resolved.layout.gap = style.layout.gap;
    }
    if (style.layout.align_items != defaults.layout.align_items) {
        resolved.layout.align_items = style.layout.align_items;
    }
    if (style.layout.justify_content != defaults.layout.justify_content) {
        resolved.layout.justify_content = style.layout.justify_content;
    }
    if (!SameVec2(
            style.layout.absolute_position,
            defaults.layout.absolute_position)) {
        resolved.layout.absolute_position = style.layout.absolute_position;
    }
    if (!SameVec2(style.layout.anchor.min, defaults.layout.anchor.min) ||
        !SameVec2(style.layout.anchor.max, defaults.layout.anchor.max) ||
        !SameVec2(style.layout.anchor.pivot, defaults.layout.anchor.pivot) ||
        !SameVec2(
            style.layout.anchor.offset_min,
            defaults.layout.anchor.offset_min) ||
        !SameVec2(
            style.layout.anchor.offset_max,
            defaults.layout.anchor.offset_max)) {
        resolved.layout.anchor = style.layout.anchor;
    }
}

static void ApplyInlineVisualStyle(ResolvedStyle& resolved,
                                 const UiStyle& style,
                                 const UiStyle& defaults) {
    if (!SameColor(style.background_color, defaults.background_color)) {
        resolved.background_color = style.background_color;
    }
    if (!style.background_color_token.empty()) {
        resolved.background_color_token = style.background_color_token;
    }
    if (!SameColor(style.border_color, defaults.border_color)) {
        resolved.border_color = style.border_color;
    }
    if (!style.border_color_token.empty()) {
        resolved.border_color_token = style.border_color_token;
    }
    if (!NearlyEqual(style.border_width, defaults.border_width)) {
        resolved.border_width = style.border_width;
    }
    if (!NearlyEqual(style.border_radius, defaults.border_radius)) {
        resolved.border_radius = style.border_radius;
    }
    if (!SameColor(style.tint_color, defaults.tint_color)) {
        resolved.tint_color = style.tint_color;
    }
    if (!style.tint_color_token.empty()) {
        resolved.tint_color_token = style.tint_color_token;
    }
    if (!NearlyEqual(style.opacity, defaults.opacity)) {
        resolved.opacity = style.opacity;
    }
    if (!style.font_family.empty()) {
        resolved.font_family = style.font_family;
    }
    if (!style.font_family_token.empty()) {
        resolved.font_family_token = style.font_family_token;
    }
    if (!NearlyEqual(style.font_size, defaults.font_size)) {
        resolved.font_size = style.font_size;
    }
    if (!SameColor(style.text_color, defaults.text_color)) {
        resolved.text_color = style.text_color;
    }
    if (!style.text_color_token.empty()) {
        resolved.text_color_token = style.text_color_token;
    }
    if (style.text_align != defaults.text_align) {
        resolved.text_align = style.text_align;
    }
    if (style.overflow != defaults.overflow) {
        resolved.overflow = style.overflow;
    }
    if (style.wrap != defaults.wrap) {
        resolved.wrap = style.wrap;
    }
    if (style.pointer_events != defaults.pointer_events) {
        resolved.pointer_events = style.pointer_events;
    }
}

static void ApplyInlineStyle(ResolvedStyle& resolved, const UiStyle& style) {
    const UiStyle defaults;
    ApplyInlineLayoutStyle(resolved, style, defaults);
    ApplyInlineVisualStyle(resolved, style, defaults);
    resolved.classes = style.classes;
}

void UiContext::AddClass(NodeId id, std::string class_name) {
    if (class_name.empty()) {
        return;
    }
    if (UiNode* node = tree_.Get(id)) {
        if (std::find(
                node->style.classes.begin(), node->style.classes.end(),
                class_name) == node->style.classes.end()) {
            node->style.classes.push_back(std::move(class_name));
            tree_.MarkDirty(id, DirtyFlags::Style | DirtyFlags::Layout |
                                    DirtyFlags::Paint);
            style_dirty_ = true;
            layout_dirty_ = true;
            paint_dirty_ = true;
        }
    }
}

void UiContext::RemoveClass(NodeId id, std::string_view class_name) {
    if (UiNode* node = tree_.Get(id)) {
        const auto old_size = node->style.classes.size();
        std::erase(node->style.classes, std::string(class_name));
        if (node->style.classes.size() != old_size) {
            tree_.MarkDirty(id, DirtyFlags::Style | DirtyFlags::Layout |
                                    DirtyFlags::Paint);
            style_dirty_ = true;
            layout_dirty_ = true;
            paint_dirty_ = true;
        }
    }
}

void UiContext::AddStyleRule(UiStyleRule rule) {
    style_rules_.push_back(std::move(rule));
    std::stable_sort(
        style_rules_.begin(), style_rules_.end(),
        [](const UiStyleRule& lhs, const UiStyleRule& rhs) {
            return lhs.priority < rhs.priority;
        });
    tree_.MarkSubtreeDirty(
        tree_.GetRoot(), DirtyFlags::Style | DirtyFlags::Layout |
                             DirtyFlags::Paint | DirtyFlags::HitTest);
    style_dirty_ = true;
    layout_dirty_ = true;
    paint_dirty_ = true;
}

void UiContext::ClearStyleRules() {
    style_rules_.clear();
    tree_.MarkSubtreeDirty(
        tree_.GetRoot(), DirtyFlags::Style | DirtyFlags::Layout |
                             DirtyFlags::Paint | DirtyFlags::HitTest);
    style_dirty_ = true;
    layout_dirty_ = true;
    paint_dirty_ = true;
}

void UiContext::SetTheme(UiTheme theme) {
    theme_ = std::move(theme);
    tree_.MarkSubtreeDirty(tree_.GetRoot(), DirtyFlags::Style |
                               DirtyFlags::Layout | DirtyFlags::Paint |
                               DirtyFlags::Text);
    style_dirty_ = true;
    layout_dirty_ = true;
    paint_dirty_ = true;
}

void UiContext::SetThemeToken(std::string name, std::string value) {
    if (name.empty()) {
        return;
    }
    theme_.tokens[NormalizeThemeToken(name)] = std::move(value);
    tree_.MarkSubtreeDirty(tree_.GetRoot(), DirtyFlags::Style |
                               DirtyFlags::Layout | DirtyFlags::Paint |
                               DirtyFlags::Text);
    style_dirty_ = true;
    layout_dirty_ = true;
    paint_dirty_ = true;
}

void UiContext::ClearTheme() {
    if (theme_.tokens.empty()) {
        return;
    }
    theme_.tokens.clear();
    tree_.MarkSubtreeDirty(tree_.GetRoot(), DirtyFlags::Style |
                               DirtyFlags::Layout | DirtyFlags::Paint |
                               DirtyFlags::Text);
    style_dirty_ = true;
    layout_dirty_ = true;
    paint_dirty_ = true;
}

void UiContext::ApplyStylePatch(
    ResolvedStyle& style, const UiStylePatch& patch) {
    if (patch.layout_mode) style.layout.mode = *patch.layout_mode;
    if (patch.width) style.layout.width = *patch.width;
    if (patch.height) style.layout.height = *patch.height;
    if (patch.flex_basis) style.layout.flex_basis = *patch.flex_basis;
    if (patch.grid_columns) style.layout.grid_columns = *patch.grid_columns;
    if (patch.grid_rows) style.layout.grid_rows = *patch.grid_rows;
    if (patch.grid_column) style.layout.grid_column = *patch.grid_column;
    if (patch.grid_row) style.layout.grid_row = *patch.grid_row;
    if (patch.grid_column_span) {
        style.layout.grid_column_span = *patch.grid_column_span;
    }
    if (patch.grid_row_span) style.layout.grid_row_span = *patch.grid_row_span;
    if (patch.flex_wrap) style.layout.flex_wrap = *patch.flex_wrap;
    if (patch.margin) style.layout.margin = *patch.margin;
    if (patch.padding) style.layout.padding = *patch.padding;
    if (patch.gap) style.layout.gap = *patch.gap;
    if (patch.align_items) style.layout.align_items = *patch.align_items;
    if (patch.justify_content) {
        style.layout.justify_content = *patch.justify_content;
    }
    if (patch.position) style.layout.absolute_position = *patch.position;
    if (patch.anchor) style.layout.anchor = *patch.anchor;
    if (patch.background_color) {
        style.background_color = *patch.background_color;
    }
    if (patch.background_color_token) {
        style.background_color_token = *patch.background_color_token;
        if (auto color = ResolveThemeColor(*patch.background_color_token)) {
            style.background_color = *color;
        }
    }
    if (patch.border_color) style.border_color = *patch.border_color;
    if (patch.border_color_token) {
        style.border_color_token = *patch.border_color_token;
        if (auto color = ResolveThemeColor(*patch.border_color_token)) {
            style.border_color = *color;
        }
    }
    if (patch.border_width) style.border_width = *patch.border_width;
    if (patch.border_radius) style.border_radius = *patch.border_radius;
    if (patch.tint_color) style.tint_color = *patch.tint_color;
    if (patch.tint_color_token) {
        style.tint_color_token = *patch.tint_color_token;
        if (auto color = ResolveThemeColor(*patch.tint_color_token)) {
            style.tint_color = *color;
        }
    }
    if (patch.opacity) style.opacity = *patch.opacity;
    if (patch.font_family) style.font_family = *patch.font_family;
    if (patch.font_family_token) {
        style.font_family_token = *patch.font_family_token;
        if (auto value = ResolveThemeToken(*patch.font_family_token)) {
            style.font_family = std::string(*value);
        }
    }
    if (patch.font_size) style.font_size = *patch.font_size;
    if (patch.text_color) style.text_color = *patch.text_color;
    if (patch.text_color_token) {
        style.text_color_token = *patch.text_color_token;
        if (auto color = ResolveThemeColor(*patch.text_color_token)) {
            style.text_color = *color;
        }
    }
    if (patch.text_align) style.text_align = *patch.text_align;
    if (patch.overflow) style.overflow = *patch.overflow;
    if (patch.wrap) style.wrap = *patch.wrap;
    if (patch.pointer_events) style.pointer_events = *patch.pointer_events;
}

std::optional<std::string_view> UiContext::ResolveThemeToken(
    std::string_view token) const {
    std::string key = NormalizeThemeToken(token);
    for (uint32_t depth = 0; depth < 8; ++depth) {
        const auto it = theme_.tokens.find(key);
        if (it == theme_.tokens.end()) {
            return std::nullopt;
        }
        if (!IsThemeTokenString(it->second)) {
            return std::string_view(it->second);
        }
        key = NormalizeThemeToken(it->second);
    }
    return std::nullopt;
}

std::optional<UIColor> UiContext::ResolveThemeColor(
    std::string_view token) const {
    const std::optional<std::string_view> value = ResolveThemeToken(token);
    return value ? ParseColorString(*value) : std::nullopt;
}

bool UiContext::MatchesSelector(
    const UiStyleSelector& selector, const UiNode& node) const {
    if (selector.type && *selector.type != node.type) {
        return false;
    }
    if (selector.name && *selector.name != node.name) {
        return false;
    }
    if (selector.class_name &&
        std::find(
            node.style.classes.begin(), node.style.classes.end(),
            *selector.class_name) == node.style.classes.end()) {
        return false;
    }
    if (selector.required_states != UiStateFlags::None &&
        (node.state & selector.required_states) != selector.required_states) {
        return false;
    }
    return true;
}

void UiContext::StartStyleTransitions(
    NodeId id, const ResolvedStyle& previous,
    const ResolvedStyle& target,
    std::span<const UiTransitionDesc> transitions) {
    if (transitions.empty() || !tree_.IsAlive(id)) {
        return;
    }
    const UiNode& node = tree_.GetChecked(id);
    for (const UiTransitionDesc& desc : transitions) {
        const VariantValue from =
            ReadTransitionProperty(node.resolved_style, desc.property);
        const VariantValue previous_target =
            ReadTransitionProperty(previous, desc.property);
        const VariantValue to =
            ReadTransitionProperty(target, desc.property);
        if (SameVariantValue(previous_target, to) || SameVariantValue(from, to)) {
            continue;
        }
        std::erase_if(
            style_transitions_,
            [id, property = desc.property](const RuntimeStyleTransition& item) {
                return item.node == id && item.property == property;
            });
        style_transitions_.push_back(RuntimeStyleTransition{
            .node = id,
            .property = desc.property,
            .from = from,
            .to = to,
            .duration = std::max(0.0f, desc.duration),
            .elapsed = 0.0f,
            .ease = desc.ease,
        });
    }
}

void UiContext::ApplyActiveStyleTransitions(
    NodeId id, ResolvedStyle& style) {
    for (const RuntimeStyleTransition& transition : style_transitions_) {
        if (transition.node != id) {
            continue;
        }
        const float duration = std::max(0.0f, transition.duration);
        const float raw_t =
            duration <= 0.0f ? 1.0f : transition.elapsed / duration;
        const float t = EaseValue(transition.ease, raw_t);
        ApplyTransitionProperty(
            style, transition.property,
            InterpolateVariant(transition.from, transition.to, t));
    }
}

void UiContext::ResolveNodeStyle(
    NodeId id, const ResolvedStyle* parent) {
    if (!tree_.IsAlive(id)) {
        return;
    }
    UiNode& node = tree_.GetChecked(id);
    ResolvedStyle resolved;
    if (parent) {
        resolved.font_family = parent->font_family;
        resolved.font_size = parent->font_size;
        resolved.text_color = parent->text_color;
    }
    std::vector<UiTransitionDesc> transitions = node.transitions;
    for (const UiStyleRule& rule : style_rules_) {
        if (MatchesSelector(rule.selector, node)) {
            ApplyStylePatch(resolved, rule.patch);
            transitions.insert(
                transitions.end(), rule.transitions.begin(),
                rule.transitions.end());
        }
    }
    ApplyInlineStyle(resolved, node.style);
    if (!resolved.background_color_token.empty()) {
        if (auto color = ResolveThemeColor(resolved.background_color_token)) {
            resolved.background_color = *color;
        }
    }
    if (!resolved.border_color_token.empty()) {
        if (auto color = ResolveThemeColor(resolved.border_color_token)) {
            resolved.border_color = *color;
        }
    }
    if (!resolved.tint_color_token.empty()) {
        if (auto color = ResolveThemeColor(resolved.tint_color_token)) {
            resolved.tint_color = *color;
        }
    }
    if (!resolved.font_family_token.empty()) {
        if (auto font = ResolveThemeToken(resolved.font_family_token)) {
            resolved.font_family = std::string(*font);
        }
    }
    if (!resolved.text_color_token.empty()) {
        if (auto color = ResolveThemeColor(resolved.text_color_token)) {
            resolved.text_color = *color;
        }
    }
    if (!node.enabled) {
        resolved.opacity *= 0.55f;
    }
    if (HasFlag(node.state, UiStateFlags::Hover)) {
        resolved.background_color.r =
            std::min(1.0f, resolved.background_color.r + 0.04f);
        resolved.background_color.g =
            std::min(1.0f, resolved.background_color.g + 0.04f);
        resolved.background_color.b =
            std::min(1.0f, resolved.background_color.b + 0.04f);
    }
    if (HasFlag(node.state, UiStateFlags::Pressed)) {
        resolved.background_color.r *= 0.75f;
        resolved.background_color.g *= 0.75f;
        resolved.background_color.b *= 0.75f;
    }
    if (node.has_transition_target_style) {
        StartStyleTransitions(
            id, node.transition_target_style, resolved, transitions);
    }
    node.transition_target_style = resolved;
    node.has_transition_target_style = true;
    node.resolved_style = std::move(resolved);
    ApplyActiveStyleTransitions(id, node.resolved_style);
    node.dirty &= ~DirtyFlags::Style;
    ++stats_.style_resolved_count;
    for (NodeId child : node.children) {
        ResolveNodeStyle(child, &node.resolved_style);
    }
}

void UiContext::ResolveStylesIfNeeded() {
    if (!style_dirty_ &&
        !HasFlag(tree_.GetChecked(tree_.GetRoot()).dirty, DirtyFlags::Style)) {
        return;
    }
    ScopedStatsTimer timer(stats_.style_ms);
    ResolveNodeStyle(tree_.GetRoot(), nullptr);
    style_dirty_ = false;
}

void UiContext::UpdateStyleTransitions(float dt) {
    if (style_transitions_.empty()) {
        return;
    }
    dt = std::max(0.0f, dt);
    for (RuntimeStyleTransition& transition : style_transitions_) {
        if (!tree_.IsAlive(transition.node)) {
            transition.elapsed = std::numeric_limits<float>::infinity();
            continue;
        }
        transition.elapsed += dt;
        UiNode& node = tree_.GetChecked(transition.node);
        const float duration = std::max(0.0f, transition.duration);
        const float raw_t =
            duration <= 0.0f ? 1.0f : transition.elapsed / duration;
        const float t = EaseValue(transition.ease, raw_t);
        ApplyTransitionProperty(
            node.resolved_style, transition.property,
            InterpolateVariant(transition.from, transition.to, t));
        tree_.MarkDirty(transition.node, DirtyFlags::Paint);
        paint_dirty_ = true;
    }
    std::erase_if(style_transitions_, [this](const RuntimeStyleTransition& item) {
        if (!std::isfinite(item.elapsed) || !tree_.IsAlive(item.node)) {
            return true;
        }
        return item.elapsed >= std::max(0.0f, item.duration);
    });
}

void UiContext::SetTransitions(
    NodeId id, std::vector<UiTransitionDesc> transitions) {
    if (UiNode* node = tree_.Get(id)) {
        node->transitions = std::move(transitions);
    }
}

}  // namespace leisure
