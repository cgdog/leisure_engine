#include <algorithm>

#include "../text_wrap_layout.h"
#include "geometry.h"
#include "input_field.h"
#include "paint.h"
#include "utf8.h"

namespace leisure {

using retained::BuildInputDisplayText;
using retained::ClampInputBoundary;
using retained::ClampUtf8Boundary;
using retained::ClusterAt;
using retained::GetInputSelection;
using retained::InputSelectionRange;
using retained::MeasureInputLine;
using retained::NextUtf8Boundary;
using retained::RectHeight;
using retained::RectWidth;
using retained::TextAnchorFromAlign;
using retained::TextStyleFromResolved;

OverlayTextStyle retained::TextStyleFromResolved(const ResolvedStyle& style) {
    return OverlayTextStyle{
        .font = INVALID_OVERLAY_FONT,
        .size = style.font_size,
        .color = style.text_color,
        .outline_color = {0.0f, 0.0f, 0.0f, 1.0f},
        .outline_width = 0.0f,
    };
}

namespace {

struct InputTextGeometry {
    OverlayTextStyle text_style;
    std::string display_text;
    std::optional<OverlayShapedLine> display_line;
    size_t composition_anchor = 0;
    float text_start_x = 0.0f;
    float text_y = 0.0f;
    float line_height = 1.0f;
    float caret_x = 0.0f;
    float composition_start_x = 0.0f;
    float composition_end_x = 0.0f;
    float selection_start_x = 0.0f;
    float selection_end_x = 0.0f;
    bool composition_active = false;
};

float MeasureInputPrefixWidth(
    std::string_view text, size_t byte_index,
    const OverlayTextStyle& text_style,
    const std::function<Vec2(
        std::string_view, const OverlayTextStyle&)>& measure_text) {
    byte_index = ClampUtf8Boundary(text, byte_index);
    return byte_index == 0 ?
        0.0f :
        measure_text(text.substr(0, byte_index), text_style).x;
}

float InputClusterX(
    const OverlayShapedLine& line, size_t byte_index, bool trailing) {
    if (const auto* cluster = ClusterAt(line, byte_index)) {
        return trailing && byte_index != cluster->utf8_begin
            ? cluster->x_end : cluster->x_begin;
    }
    return line.advance;
}

InputTextGeometry ResolveInputTextGeometry(
    const UiNode& node, const InputFieldData& input,
    const std::function<Vec2(
        std::string_view, const OverlayTextStyle&)>& measure_text,
    const std::function<float(const OverlayTextStyle&)>& measure_line_height,
    const OverlayShapedLineMeasure& measure_shaped_line) {
    InputTextGeometry geometry;
    geometry.text_style = TextStyleFromResolved(node.resolved_style);
    auto committed = MeasureInputLine(input.text, geometry.text_style, measure_shaped_line);
    geometry.composition_active =
        input.composing && !input.composition_text.empty();
    geometry.composition_anchor = ClampInputBoundary(
        input.text, input.composition_anchor_byte_index, committed);
    const size_t caret = ClampInputBoundary(input.text, input.caret_byte_index, committed);
    geometry.display_text = BuildInputDisplayText(input, geometry.composition_anchor);
    geometry.display_line = geometry.composition_active
        ? MeasureInputLine(geometry.display_text, geometry.text_style, measure_shaped_line)
        : std::move(committed);

    const float text_width = geometry.display_line ? geometry.display_line->advance :
        geometry.display_text.empty() ?
        0.0f : measure_text(geometry.display_text, geometry.text_style).x;
    const float content_width = RectWidth(node.layout.content_box);
    const float spare_width = geometry.display_line ? content_width - text_width :
        std::max(0.0f, content_width - text_width);
    geometry.text_start_x = node.layout.content_box.min.x;
    if (node.resolved_style.text_align == TextAlign::Center) {
        geometry.text_start_x += spare_width * 0.5f;
    } else if (node.resolved_style.text_align == TextAlign::Right) {
        geometry.text_start_x += spare_width;
    }

    geometry.line_height = std::min(
        std::max(2.0f, RectHeight(node.layout.content_box)),
        std::max(2.0f, measure_line_height(geometry.text_style)));
    geometry.text_y =
        node.layout.content_box.min.y +
        std::max(
            0.0f,
            (RectHeight(node.layout.content_box) - geometry.line_height) *
                0.5f);

    const auto text_x = [&](size_t index, bool trailing = false) {
        if (geometry.display_line) {
            if (geometry.composition_active && index > geometry.composition_anchor) {
                index += input.composition_text.size();
            }
            return geometry.text_start_x + InputClusterX(*geometry.display_line, index, trailing);
        }
        return geometry.text_start_x + MeasureInputPrefixWidth(
            input.text, index, geometry.text_style, measure_text);
    };
    geometry.caret_x = text_x(caret);
    const InputSelectionRange selection = GetInputSelection(input);
    if (selection.active) {
        geometry.selection_start_x = text_x(selection.start);
        geometry.selection_end_x = text_x(selection.end, true);
    }
    if (geometry.composition_active) {
        geometry.composition_start_x = text_x(geometry.composition_anchor);
        geometry.composition_end_x = geometry.display_line
            ? geometry.text_start_x + InputClusterX(
                *geometry.display_line,
                geometry.composition_anchor + input.composition_text.size(), true)
            : geometry.composition_start_x +
                measure_text(input.composition_text, geometry.text_style).x;
        geometry.caret_x = geometry.composition_end_x;
    }
    geometry.caret_x = std::clamp(
        geometry.caret_x, node.layout.content_box.min.x,
        node.layout.content_box.max.x);
    return geometry;
}

}  // namespace

std::optional<UiTextInputArea> UiContext::GetTextInputArea() {
    if (!tree_.IsAlive(focused_) || !IsAllowedByModal(focused_)) {
        return std::nullopt;
    }

    NodeId current = focused_;
    while (tree_.IsAlive(current)) {
        const UiNode& current_node = tree_.GetChecked(current);
        if (!current_node.visible || !current_node.enabled) {
            return std::nullopt;
        }
        current = current_node.parent;
    }

    LayoutIfNeeded();
    const UiNode& node = tree_.GetChecked(focused_);
    const auto* input = std::get_if<InputFieldData>(&node.data);
    if (!input || RectWidth(node.layout.content_box) <= 0.0f ||
        RectHeight(node.layout.content_box) <= 0.0f) {
        return std::nullopt;
    }

    const InputTextGeometry geometry = ResolveInputTextGeometry(
        node, *input, measure_text_, measure_line_height_, measure_shaped_line_);
    return UiTextInputArea{
        .rect = node.layout.content_box,
        .cursor_offset = geometry.caret_x - node.layout.content_box.min.x,
    };
}

const UiContext::WrappedTextLayout& UiContext::ResolveWrappedText(
    const UiNode& node, std::string_view text, float max_width) {
    const OverlayTextStyle style = TextStyleFromResolved(node.resolved_style);
    auto& cached = wrapped_text_layouts_[node.id.index];
    max_width = std::max(0.0f, max_width);
    if (cached.node == node.id && cached.source == text &&
        cached.font == style.font && cached.font_size == style.size &&
        cached.width == max_width) {
        return cached;
    }
    cached = {};
    cached.node = node.id;
    cached.source = text;
    cached.font = style.font;
    cached.font_size = style.size;
    cached.width = max_width;
    ++stats_.text_layout_count;
    // Unlike the immediate helper's unconstrained width, a retained box with
    // no content width cannot display text. Keep it empty, without a loop.
    if (text.empty() || max_width <= 0.0f) return cached;
    const auto measure_width = [&](std::string_view line) {
        return measure_text_(line, style).x;
    };
    const auto lines = measure_shaped_line_
        ? detail::WrapTextLines(text, max_width, measure_width, [&](std::string_view line) {
            return measure_shaped_line_(line, style);
        })
        : detail::WrapTextLines(text, max_width, measure_width);
    for (size_t i = 0; i < lines.size(); ++i) {
        if (i != 0) cached.text += '\n';
        cached.text.append(lines[i]);
        cached.measured.x = std::max(
            cached.measured.x, measure_text_(lines[i], style).x);
    }
    cached.measured.y = static_cast<float>(lines.size()) *
        std::max(1.0f, measure_line_height_(style));
    return cached;
}

Vec2 UiContext::MeasureTextNode(const UiNode& node, float max_width) {
    if (const auto* data = std::get_if<TextData>(&node.data)) {
        if (data->text.empty()) return Vec2(0.0f);
        if (node.resolved_style.wrap) {
            return ResolveWrappedText(node, data->text, max_width).measured;
        }
        ++stats_.text_layout_count;
        return measure_text_(data->text, TextStyleFromResolved(node.resolved_style));
    }
    // InputField retains its horizontal caret/IME scrolling contract.
    if (const auto* input = std::get_if<InputFieldData>(&node.data)) {
        const auto style = TextStyleFromResolved(node.resolved_style);
        const auto committed = input->composing
            ? MeasureInputLine(input->text, style, measure_shaped_line_)
            : std::nullopt;
        const std::string text = BuildInputDisplayText(*input, ClampInputBoundary(
            input->text, input->composition_anchor_byte_index, committed));
        if (text.empty()) return Vec2(0.0f);
        ++stats_.text_layout_count;
        return measure_text_(text, style);
    }
    return Vec2(0.0f);
}

size_t UiContext::InputCaretFromPosition(
    const UiNode& node, const InputFieldData& input, Vec2 position) const {
    if (input.text.empty()) {
        return 0;
    }
    OverlayTextStyle text_style = TextStyleFromResolved(node.resolved_style);
    if (measure_shaped_line_) {
        const auto geometry = ResolveInputTextGeometry(
            node, input, measure_text_, measure_line_height_, measure_shaped_line_);
        if (geometry.display_line) {
            size_t display_byte = geometry.display_text.size();
            const float x = position.x - geometry.text_start_x;
            for (const auto& cluster : geometry.display_line->clusters) {
                if (x < cluster.x_begin + (cluster.x_end - cluster.x_begin) * 0.5f) {
                    display_byte = cluster.utf8_begin;
                    break;
                }
            }
            if (!geometry.composition_active || display_byte <= geometry.composition_anchor) {
                return display_byte;
            }
            const size_t composition_end =
                geometry.composition_anchor + input.composition_text.size();
            return display_byte <= composition_end
                ? geometry.composition_anchor
                : display_byte - input.composition_text.size();
        }
    }
    const float text_width = measure_text_(input.text, text_style).x;
    const float content_width = RectWidth(node.layout.content_box);
    float text_start_x = node.layout.content_box.min.x;
    if (node.resolved_style.text_align == TextAlign::Center) {
        text_start_x += std::max(0.0f, (content_width - text_width) * 0.5f);
    } else if (node.resolved_style.text_align == TextAlign::Right) {
        text_start_x += std::max(0.0f, content_width - text_width);
    }

    size_t caret = 0;
    float previous_width = 0.0f;
    while (caret < input.text.size()) {
        const size_t next = NextUtf8Boundary(input.text, caret);
        const float next_width =
            measure_text_(std::string_view(input.text).substr(0, next),
                          text_style)
                .x;
        const float midpoint =
            text_start_x + (previous_width + next_width) * 0.5f;
        if (position.x < midpoint) {
            return caret;
        }
        caret = next;
        previous_width = next_width;
    }
    return input.text.size();
}

static void PaintInputSelection(const UiNode& node,
                                const InputTextGeometry& geometry,
                                const InputFieldData& input, NodeId id,
                                UiDrawList& out) {
    const float opacity = std::clamp(node.resolved_style.opacity, 0.0f, 1.0f);
    auto with_opacity = [opacity](UIColor color) {
        color.a *= opacity;
        return color;
    };
    const InputSelectionRange selection = GetInputSelection(input);
    if (selection.active) {
        const float selection_min_x = std::clamp(
            geometry.selection_start_x,
            node.layout.content_box.min.x,
            node.layout.content_box.max.x);
        const float selection_max_x = std::clamp(
            geometry.selection_end_x,
            node.layout.content_box.min.x,
            node.layout.content_box.max.x);
        if (selection_max_x > selection_min_x) {
            out.AddRect(
                {Vec2(selection_min_x, geometry.text_y),
                 Vec2(
                     selection_max_x,
                     geometry.text_y + geometry.line_height)},
                with_opacity(UIColor{0.24f, 0.58f, 0.86f, 0.58f}),
                1.5f, id);
            }
        }
}

static void PaintInputCaretAndComposition(const UiNode& node,
                                          const InputTextGeometry& geometry,
                                          NodeId id, UiDrawList& out) {
    const float opacity = std::clamp(node.resolved_style.opacity, 0.0f, 1.0f);
    auto with_opacity = [opacity](UIColor color) {
        color.a *= opacity;
        return color;
    };
    if (geometry.composition_active) {
        const float underline_y =
            std::min(
                node.layout.content_box.max.y - 1.0f,
                geometry.text_y + geometry.line_height - 2.0f);
        out.AddLine(
            Vec2(
                std::clamp(
                    geometry.composition_start_x,
                    node.layout.content_box.min.x,
                    node.layout.content_box.max.x),
                underline_y),
            Vec2(
                std::clamp(
                    geometry.composition_end_x,
                    node.layout.content_box.min.x,
                    node.layout.content_box.max.x),
                underline_y),
            with_opacity(UIColor{0.80f, 0.95f, 1.0f, 0.95f}),
            1.5f, id);
        }
        out.AddRect(
            {Vec2(geometry.caret_x, geometry.text_y),
             Vec2(
                 geometry.caret_x + 1.5f,
                 geometry.text_y + geometry.line_height)},
            with_opacity(UIColor{0.88f, 0.98f, 1.0f, 0.95f}),
            0.0f, id);
}

void UiContext::PaintInputFieldNode(NodeId id, const UiNode& node, UiDrawList& out) {
    const ResolvedStyle& style = node.resolved_style;
    const float opacity = std::clamp(style.opacity, 0.0f, 1.0f);
    auto with_opacity = [opacity](UIColor color) {
        color.a *= opacity;
        return color;
    };
    if (const auto* input = std::get_if<InputFieldData>(&node.data)) {
        out.AddRect(
            node.layout.content_box,
            with_opacity(UIColor{0.04f, 0.055f, 0.065f, 0.80f}),
            style.border_radius, id);
        if (HasFlag(node.state, UiStateFlags::Focused)) {
            out.AddRect(
                node.layout.content_box,
                with_opacity(UIColor{0.48f, 0.86f, 1.0f, 0.70f}),
                style.border_radius, id, 1.0f);
        }
        const InputTextGeometry geometry = ResolveInputTextGeometry(
            node, *input, measure_text_, measure_line_height_, measure_shaped_line_);
        if (HasFlag(node.state, UiStateFlags::Focused)) {
            PaintInputSelection(node, geometry, *input, id, out);
        }
        if (!geometry.display_text.empty()) {
            OverlayTextStyle text_style = geometry.text_style;
            text_style.color = with_opacity(text_style.color);
            out.AddText(
                node.layout.content_box, geometry.display_text, text_style,
                TextAnchorFromAlign(style.text_align), id);
        }
        if (HasFlag(node.state, UiStateFlags::Focused)) {
            PaintInputCaretAndComposition(node, geometry, id, out);
        }
    }
}

}  // namespace leisure
