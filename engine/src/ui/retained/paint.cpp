#include <algorithm>

#include "geometry.h"
#include "input_field.h"
#include "paint.h"
#include "stats.h"

namespace leisure {

using retained::CountVisibleNodes;
using retained::MakeRect;
using retained::RectHeight;
using retained::RectSizeRetained;
using retained::RectWidth;
using retained::ScopedStatsTimer;
using retained::TextAnchorFromAlign;
using retained::TextStyleFromResolved;

uint32_t retained::CountVisibleNodes(const UiTree& tree, NodeId id) {
    if (!tree.IsAlive(id)) {
        return 0;
    }
    const UiNode& node = tree.GetChecked(id);
    if (!node.visible) {
        return 0;
    }
    uint32_t count = 1;
    for (NodeId child : node.children) {
        count += CountVisibleNodes(tree, child);
    }
    return count;
}

struct DrawBatchKey {
    UiDrawCommandType type = UiDrawCommandType::Rect;
    TextureHandle texture = INVALID_TEXTURE;
    OverlayFontHandle font = INVALID_OVERLAY_FONT;
};

static bool SameDrawBatchKey(const DrawBatchKey& lhs, const DrawBatchKey& rhs) {
    return lhs.type == rhs.type && lhs.texture == rhs.texture &&
        lhs.font == rhs.font;
}

static DrawBatchKey MakeDrawBatchKey(const UiDrawCommand& command) {
    DrawBatchKey key;
    key.type = command.type;
    switch (command.type) {
        case UiDrawCommandType::Image:
            key.texture = command.texture;
            break;
        case UiDrawCommandType::Text:
            key.font = command.text_style.font;
            break;
        case UiDrawCommandType::Rect:
        case UiDrawCommandType::Line:
        default:
            break;
    }
    return key;
}

static uint32_t CountDrawBatches(std::span<const UiDrawCommand> commands) {
    uint32_t batches = 0;
    std::optional<DrawBatchKey> current;
    for (const UiDrawCommand& command : commands) {
        if (command.type == UiDrawCommandType::PushClip ||
            command.type == UiDrawCommandType::PopClip) {
            current.reset();
            continue;
        }
        const DrawBatchKey next = MakeDrawBatchKey(command);
        if (!current || !SameDrawBatchKey(*current, next)) {
            ++batches;
            current = next;
        }
    }
    return batches;
}

static bool IsDrawableCommand(UiDrawCommandType type) {
    return type == UiDrawCommandType::Rect ||
        type == UiDrawCommandType::Image ||
        type == UiDrawCommandType::Text ||
        type == UiDrawCommandType::Line;
}

static uint32_t CountDrawableCommands(std::span<const UiDrawCommand> commands) {
    return static_cast<uint32_t>(std::count_if(
        commands.begin(), commands.end(),
        [](const UiDrawCommand& command) {
            return IsDrawableCommand(command.type);
        }));
}

struct ImagePaintGeometry {
    UIRect rect = {};
    UIRect uv = {Vec2(0.0f), Vec2(1.0f)};
};

static ImagePaintGeometry ResolveImagePaintGeometry(
    const UIRect& content, const ImageData& image) {
    ImagePaintGeometry geometry{
        .rect = content,
        .uv = image.uv,
    };
    const Vec2 content_size = RectSizeRetained(content);
    const Vec2 uv_size = RectSizeRetained(image.uv);
    if (image.scale_mode == ImageScaleMode::Stretch ||
        content_size.x <= 0.0f || content_size.y <= 0.0f ||
        image.source_size.x <= 0.0f || image.source_size.y <= 0.0f ||
        uv_size.x <= 0.0f || uv_size.y <= 0.0f) {
        return geometry;
    }

    const float source_aspect =
        (image.source_size.x * uv_size.x) /
        std::max(0.0001f, image.source_size.y * uv_size.y);
    const float target_aspect =
        content_size.x / std::max(0.0001f, content_size.y);
    if (image.scale_mode == ImageScaleMode::Contain) {
        Vec2 fitted = content_size;
        if (source_aspect > target_aspect) {
            fitted.y = fitted.x / source_aspect;
        } else {
            fitted.x = fitted.y * source_aspect;
        }
        geometry.rect = MakeRect(
            content.min + (content_size - fitted) * 0.5f, fitted);
        return geometry;
    }

    if (image.scale_mode == ImageScaleMode::Cover) {
        if (source_aspect > target_aspect) {
            const float visible_fraction =
                std::clamp(target_aspect / source_aspect, 0.0f, 1.0f);
            const float trim = uv_size.x * (1.0f - visible_fraction) * 0.5f;
            geometry.uv.min.x += trim;
            geometry.uv.max.x -= trim;
        } else if (source_aspect < target_aspect) {
            const float visible_fraction =
                std::clamp(source_aspect / target_aspect, 0.0f, 1.0f);
            const float trim = uv_size.y * (1.0f - visible_fraction) * 0.5f;
            geometry.uv.min.y += trim;
            geometry.uv.max.y -= trim;
        }
    }
    return geometry;
}

UIAnchor retained::TextAnchorFromAlign(TextAlign align) {
    switch (align) {
        case TextAlign::Center:
            return UIAnchor::Center;
        case TextAlign::Right:
            return UIAnchor::CenterRight;
        case TextAlign::Left:
        default:
            return UIAnchor::CenterLeft;
    }
}

void UiDrawList::Clear() {
    commands_.clear();
    drawable_command_count_ = 0;
}

void UiDrawList::PushClip(const UIRect& rect, NodeId source) {
    commands_.push_back(UiDrawCommand{
        .type = UiDrawCommandType::PushClip,
        .source = source,
        .rect = rect,
    });
}

void UiDrawList::PopClip(NodeId source) {
    commands_.push_back(UiDrawCommand{
        .type = UiDrawCommandType::PopClip,
        .source = source,
    });
}

void UiDrawList::AddRect(
    const UIRect& rect, const UIColor& color, float radius,
    NodeId source, float thickness) {
    if (!CanAddDrawableCommand()) {
        return;
    }
    commands_.push_back(UiDrawCommand{
        .type = UiDrawCommandType::Rect,
        .source = source,
        .rect = rect,
        .color = color,
        .radius = radius,
        .thickness = thickness,
    });
}

void UiDrawList::AddImage(
    const UIRect& rect, TextureHandle texture, const UIRect& uv,
    const UIColor& tint, NodeId source) {
    if (!CanAddDrawableCommand()) {
        return;
    }
    commands_.push_back(UiDrawCommand{
        .type = UiDrawCommandType::Image,
        .source = source,
        .rect = rect,
        .uv = uv,
        .texture = texture,
        .color = tint,
    });
}

void UiDrawList::AddText(
    const UIRect& rect, std::string_view text,
    const OverlayTextStyle& style, UIAnchor anchor, NodeId source) {
    if (!CanAddDrawableCommand()) {
        return;
    }
    commands_.push_back(UiDrawCommand{
        .type = UiDrawCommandType::Text,
        .source = source,
        .rect = rect,
        .color = style.color,
        .text = std::string(text),
        .text_style = style,
        .text_anchor = anchor,
    });
}

void UiDrawList::AddLine(
    Vec2 from, Vec2 to, const UIColor& color, float thickness,
    NodeId source) {
    if (!CanAddDrawableCommand()) {
        return;
    }
    commands_.push_back(UiDrawCommand{
        .type = UiDrawCommandType::Line,
        .source = source,
        .rect = {from, to},
        .color = color,
        .thickness = std::max(1.0f, thickness),
    });
}

void UiDrawList::SetCommandLimit(uint32_t max_draw_commands) {
    command_limit_ = std::max(1u, max_draw_commands);
}

bool UiDrawList::CanAddDrawableCommand() {
    if (drawable_command_count_ >= command_limit_) {
        return false;
    }
    ++drawable_command_count_;
    return true;
}

std::span<const UiDrawCommand> UiDrawList::Commands() const {
    return commands_;
}

void UiContext::PaintImageNode(NodeId id, const UiNode& node, UiDrawList& out) {
    const ResolvedStyle& style = node.resolved_style;
    const float opacity = std::clamp(style.opacity, 0.0f, 1.0f);
    auto with_opacity = [opacity](UIColor color) {
        color.a *= opacity;
        return color;
    };
    if (const auto* image = std::get_if<ImageData>(&node.data)) {
        if (image->texture != INVALID_TEXTURE) {
            const ImagePaintGeometry geometry =
                ResolveImagePaintGeometry(node.layout.content_box, *image);
            out.AddImage(
                geometry.rect, image->texture, geometry.uv,
                with_opacity(style.tint_color), id);
        }
    }
}

void UiContext::PaintToggleNode(NodeId id, const UiNode& node, UiDrawList& out) {
    const ResolvedStyle& style = node.resolved_style;
    const float opacity = std::clamp(style.opacity, 0.0f, 1.0f);
    auto with_opacity = [opacity](UIColor color) {
        color.a *= opacity;
        return color;
    };
    if (const auto* toggle = std::get_if<ToggleData>(&node.data)) {
        const UIRect box = node.layout.content_box;
        const float side =
            std::min(RectWidth(box), RectHeight(box));
        const UIRect check_rect = {
            box.min,
            box.min + Vec2(side, side),
        };
        out.AddRect(
            check_rect,
            with_opacity(UIColor{0.04f, 0.07f, 0.08f, 0.92f}),
            std::min(4.0f, side * 0.2f), id);
        out.AddRect(
            check_rect,
            with_opacity(UIColor{0.55f, 0.90f, 1.0f, 0.55f}),
            std::min(4.0f, side * 0.2f), id, 1.0f);
        if (toggle->checked && side > 8.0f) {
            const UIRect fill = {
                check_rect.min + Vec2(side * 0.24f),
                check_rect.max - Vec2(side * 0.24f),
            };
            out.AddRect(
                fill,
                with_opacity(UIColor{0.30f, 0.82f, 0.95f, 1.0f}),
                std::min(3.0f, side * 0.16f), id);
        }
    }
}

void UiContext::PaintSliderNode(NodeId id, const UiNode& node, UiDrawList& out) {
    const ResolvedStyle& style = node.resolved_style;
    const float opacity = std::clamp(style.opacity, 0.0f, 1.0f);
    auto with_opacity = [opacity](UIColor color) {
        color.a *= opacity;
        return color;
    };
    if (const auto* slider = std::get_if<SliderData>(&node.data)) {
        const UIRect rect = node.layout.content_box;
        const float height = std::max(4.0f, RectHeight(rect) * 0.22f);
        const float center_y = (rect.min.y + rect.max.y) * 0.5f;
        const UIRect track = {
            Vec2(rect.min.x, center_y - height * 0.5f),
            Vec2(rect.max.x, center_y + height * 0.5f),
        };
        out.AddRect(
            track,
            with_opacity(UIColor{0.04f, 0.07f, 0.08f, 0.88f}),
            height * 0.5f, id);
        const float range = std::max(0.0001f, slider->max - slider->min);
        const float t =
            std::clamp((slider->value - slider->min) / range, 0.0f, 1.0f);
        const float x = rect.min.x + RectWidth(rect) * t;
        if (x > rect.min.x) {
            out.AddRect(
                {track.min, Vec2(x, track.max.y)},
                with_opacity(UIColor{0.25f, 0.72f, 0.92f, 1.0f}),
                height * 0.5f, id);
        }
        const float thumb = std::max(10.0f, RectHeight(rect) * 0.55f);
        out.AddRect(
            {Vec2(x - thumb * 0.5f, center_y - thumb * 0.5f),
             Vec2(x + thumb * 0.5f, center_y + thumb * 0.5f)},
            with_opacity(UIColor{0.86f, 0.97f, 1.0f, 1.0f}),
            thumb * 0.5f, id);
    }
}

void UiContext::PaintProgressBarNode(NodeId id, const UiNode& node, UiDrawList& out) {
    const ResolvedStyle& style = node.resolved_style;
    const float opacity = std::clamp(style.opacity, 0.0f, 1.0f);
    auto with_opacity = [opacity](UIColor color) {
        color.a *= opacity;
        return color;
    };
    if (const auto* progress = std::get_if<ProgressBarData>(&node.data)) {
        const UIRect rect = node.layout.content_box;
        const float radius =
            style.border_radius > 0.0f ? style.border_radius : 3.0f;
        if (style.background_color.a <= 0.0f) {
            out.AddRect(
                rect,
                with_opacity(UIColor{0.035f, 0.045f, 0.055f, 0.90f}),
                radius, id);
        }
        const float range =
            std::max(0.0001f, progress->max - progress->min);
        const float t = std::clamp(
            (progress->value - progress->min) / range, 0.0f, 1.0f);
        if (t > 0.0f && RectWidth(rect) > 0.0f && RectHeight(rect) > 0.0f) {
            UIRect fill = rect;
            fill.max.x = rect.min.x + RectWidth(rect) * t;
            out.AddRect(fill, with_opacity(style.tint_color), radius, id);
        }
    }
}

void UiContext::PaintTextNode(NodeId id, const UiNode& node, UiDrawList& out) {
    const ResolvedStyle& style = node.resolved_style;
    const float opacity = std::clamp(style.opacity, 0.0f, 1.0f);
    auto with_opacity = [opacity](UIColor color) {
        color.a *= opacity;
        return color;
    };
    if (const auto* text = std::get_if<TextData>(&node.data)) {
        if (!text->text.empty()) {
            OverlayTextStyle text_style = TextStyleFromResolved(style);
            text_style.color = with_opacity(text_style.color);
            const std::string_view displayed = style.wrap
                ? std::string_view(ResolveWrappedText(
                      node, text->text, RectWidth(node.layout.content_box)).text)
                : std::string_view(text->text);
            if (!displayed.empty()) {
                out.AddText(
                    node.layout.content_box, displayed, text_style,
                    TextAnchorFromAlign(style.text_align), id);
            }
        }
    }
}

void UiContext::PaintNode(NodeId id, UiDrawList& out) {
    UiNode& node = tree_.GetChecked(id);
    if (!node.visible) {
        return;
    }
    ++stats_.painted_node_count;
    const ResolvedStyle& style = node.resolved_style;
    const float opacity = std::clamp(style.opacity, 0.0f, 1.0f);
    auto with_opacity = [opacity](UIColor color) {
        color.a *= opacity;
        return color;
    };

    if (style.background_color.a * opacity > 0.0f) {
        out.AddRect(
            node.layout.border_box, with_opacity(style.background_color),
            style.border_radius, id);
    }
    if (style.border_width > 0.0f &&
        style.border_color.a * opacity > 0.0f) {
        out.AddRect(
            node.layout.border_box, with_opacity(style.border_color),
            style.border_radius, id, style.border_width);
    }

    const bool should_clip = node.clipping ||
        node.type == WidgetType::ScrollView ||
        node.type == WidgetType::ListView;
    if (should_clip) {
        out.PushClip(node.layout.content_box, id);
    }

    PaintImageNode(id, node, out);
    PaintToggleNode(id, node, out);
    PaintSliderNode(id, node, out);
    PaintProgressBarNode(id, node, out);
    PaintTextNode(id, node, out);
    PaintInputFieldNode(id, node, out);

    std::vector<NodeId> children = node.children;
    std::stable_sort(
        children.begin(), children.end(),
        [this](NodeId lhs, NodeId rhs) {
            return tree_.GetChecked(lhs).z_index <
                tree_.GetChecked(rhs).z_index;
        });
    for (NodeId child : children) {
        PaintNode(child, out);
    }

    if (should_clip) {
        out.PopClip(id);
    }
    PaintScrollbars(node, out);
}

void UiContext::BuildDrawList(UiDrawList& out) {
    LayoutIfNeeded();
    ScopedStatsTimer timer(stats_.paint_ms);
    if (paint_dirty_) {
        cached_draw_list_.SetCommandLimit(limits_.max_draw_commands);
        cached_draw_list_.Clear();
        PaintNode(tree_.GetRoot(), cached_draw_list_);
        tree_.MarkSubtreeDirty(tree_.GetRoot(), DirtyFlags::None);
        paint_dirty_ = false;
    }
    stats_.draw_command_count = CountDrawableCommands(
        cached_draw_list_.Commands());
    stats_.draw_batch_count = CountDrawBatches(cached_draw_list_.Commands());
    out.Clear();
    for (const UiDrawCommand& command : cached_draw_list_.Commands()) {
        switch (command.type) {
            case UiDrawCommandType::PushClip:
                out.PushClip(command.rect, command.source);
                break;
            case UiDrawCommandType::PopClip:
                out.PopClip(command.source);
                break;
            case UiDrawCommandType::Image:
                out.AddImage(
                    command.rect, command.texture, command.uv,
                    command.color, command.source);
                break;
            case UiDrawCommandType::Text:
                out.AddText(
                    command.rect, command.text, command.text_style,
                    command.text_anchor, command.source);
                break;
            case UiDrawCommandType::Line:
                out.AddLine(
                    command.rect.min, command.rect.max, command.color,
                    command.thickness, command.source);
                break;
            case UiDrawCommandType::Rect:
            default:
                out.AddRect(
                    command.rect, command.color, command.radius,
                    command.source, command.thickness);
                break;
        }
    }
    stats_.node_count = static_cast<uint32_t>(tree_.AliveCount());
    stats_.visible_node_count = CountVisibleNodes(tree_, tree_.GetRoot());
}

}  // namespace leisure
