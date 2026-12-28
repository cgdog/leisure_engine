#include <algorithm>

#include "geometry.h"
#include "layout.h"
#include "scroll_view.h"

namespace leisure {

using retained::ApplyExplicitSize;
using retained::GetListContentHeight;
using retained::MakeRect;
using retained::RectHeight;
using retained::RectSizeRetained;
using retained::RectWidth;
using retained::SameVec2;
using retained::SanitizeListItemHeight;

float retained::SanitizeListItemHeight(float height) {
    return std::max(1.0f, height);
}

static float GetListItemHeight(const ListViewData& list, uint32_t index) {
    if (index < list.item_heights.size()) {
        return SanitizeListItemHeight(list.item_heights[index]);
    }
    return SanitizeListItemHeight(list.item_height);
}

static float GetListItemTop(const ListViewData& list, uint32_t index) {
    float top = 0.0f;
    const uint32_t count = std::min(index, list.item_count);
    for (uint32_t i = 0; i < count; ++i) {
        top += GetListItemHeight(list, i);
    }
    return top;
}

float retained::GetListContentHeight(const ListViewData& list) {
    if (list.item_heights.empty()) {
        return static_cast<float>(list.item_count) *
            SanitizeListItemHeight(list.item_height);
    }
    return GetListItemTop(list, list.item_count);
}

static uint32_t FindFirstVisibleListIndex(
    const ListViewData& list, float scroll_y, float* out_top) {
    float top = 0.0f;
    scroll_y = std::max(0.0f, scroll_y);
    for (uint32_t i = 0; i < list.item_count; ++i) {
        const float height = GetListItemHeight(list, i);
        if (top + height > scroll_y) {
            if (out_top) {
                *out_top = top;
            }
            return i;
        }
        top += height;
    }
    if (out_top) {
        *out_top = top;
    }
    return list.item_count;
}

NodeId UiContext::FindScrollAncestor(NodeId id) const {
    NodeId current = id;
    while (tree_.IsAlive(current)) {
        const UiNode& node = tree_.GetChecked(current);
        if (std::holds_alternative<ScrollViewData>(node.data)) {
            return current;
        }
        current = node.parent;
    }
    return {};
}

Vec2 UiContext::ClampScrollOffset(const UiNode& node, Vec2 offset) const {
    const auto* scroll = std::get_if<ScrollViewData>(&node.data);
    if (!scroll) {
        return Vec2(0.0f);
    }
    const Vec2 viewport = RectSizeRetained(node.layout.content_box);
    const Vec2 max_offset = Max(scroll->content_size - viewport, Vec2(0.0f));
    if (!scroll->allow_horizontal) {
        offset.x = 0.0f;
    } else {
        offset.x = std::clamp(offset.x, 0.0f, max_offset.x);
    }
    if (!scroll->allow_vertical) {
        offset.y = 0.0f;
    } else {
        offset.y = std::clamp(offset.y, 0.0f, max_offset.y);
    }
    return offset;
}

bool UiContext::ScrollNode(NodeId id, Vec2 delta) {
    UiNode* node = tree_.Get(id);
    if (!node) {
        return false;
    }
    auto* scroll = std::get_if<ScrollViewData>(&node->data);
    if (!scroll) {
        return false;
    }
    const Vec2 old = scroll->scroll_offset;
    scroll->scroll_offset = ClampScrollOffset(*node, old + delta);
    if (SameVec2(old, scroll->scroll_offset)) {
        return false;
    }
    tree_.MarkDirty(id, DirtyFlags::Transform | DirtyFlags::Paint |
                            DirtyFlags::HitTest);
    layout_dirty_ = true;
    paint_dirty_ = true;
    return true;
}

Vec2 UiContext::ResolveScrollContentExtent(const UiNode& node,
                                           const Vec2& viewport_size) const {
    Vec2 content_extent = viewport_size;
    for (NodeId child : node.children) {
        const UiNode& child_node = tree_.GetChecked(child);
        if (!child_node.visible) {
            continue;
        }
        const LayoutStyle& child_layout = child_node.resolved_style.layout;
        content_extent = Max(
            content_extent,
            child_layout.absolute_position + child_node.layout.measured_size);
    }
    return content_extent;
}

void UiContext::ArrangeScrollChildren(const UiNode& node,
                                      ScrollViewData* scroll,
                                      const UIRect& content,
                                      const Vec2& viewport_size) {
    for (NodeId child : node.children) {
        UiNode& child_node = tree_.GetChecked(child);
        if (!child_node.visible) {
            continue;
        }
        const LayoutStyle& child_layout = child_node.resolved_style.layout;
        Vec2 child_size = child_node.layout.measured_size;
        Vec2 child_min =
            content.min + child_layout.absolute_position -
            scroll->scroll_offset;
        if (child_layout.mode == LayoutMode::Anchor) {
            const Vec2 anchor_min =
                content.min + viewport_size * child_layout.anchor.min;
            const Vec2 anchor_max =
                content.min + viewport_size * child_layout.anchor.max;
            if (!SameVec2(child_layout.anchor.min,
                          child_layout.anchor.max)) {
                child_min = anchor_min + child_layout.anchor.offset_min -
                    scroll->scroll_offset;
                child_size =
                    Max(anchor_max + child_layout.anchor.offset_max -
                            scroll->scroll_offset - child_min,
                        Vec2(0.0f));
            } else {
                child_size = ApplyExplicitSize(
                    child_layout, child_size, viewport_size);
                child_min = anchor_min +
                    child_layout.absolute_position -
                    child_size * child_layout.anchor.pivot -
                    scroll->scroll_offset;
            }
        }
        ArrangeNode(child, MakeRect(child_min, child_size));
    }
}

void UiContext::ArrangeScrollView(NodeId id) {
    UiNode& node = tree_.GetChecked(id);
    auto* scroll = std::get_if<ScrollViewData>(&node.data);
    if (!scroll) {
        return;
    }

    const UIRect content = node.layout.content_box;
    const Vec2 viewport_size = RectSizeRetained(content);
    scroll->content_size = Max(
        ResolveScrollContentExtent(node, viewport_size), viewport_size);
    const Vec2 clamped = ClampScrollOffset(node, scroll->scroll_offset);
    if (!SameVec2(clamped, scroll->scroll_offset)) {
        scroll->scroll_offset = clamped;
    }

    ArrangeScrollChildren(node, scroll, content, viewport_size);
}

float UiContext::UpdateListViewVisibleRange(ListViewData* list, float scroll_y,
                                            float viewport_height) {
    float first_top = 0.0f;
    const uint32_t first =
        FindFirstVisibleListIndex(*list, scroll_y, &first_top);
    const float visible_bottom = scroll_y + std::max(0.0f, viewport_height);
    uint32_t visible = 0;
    uint32_t buffer_remaining = list->buffer_items;
    float cursor = first_top;
    for (uint32_t index = first; index < list->item_count; ++index) {
        const bool inside_viewport = cursor < visible_bottom;
        if (!inside_viewport) {
            if (buffer_remaining == 0) {
                break;
            }
            --buffer_remaining;
        }
        ++visible;
        cursor += GetListItemHeight(*list, index);
    }

    list->first_visible_index = first;
    list->visible_count = visible;
    return first_top;
}

void UiContext::EnsureListViewPool(NodeId id, uint32_t visible,
                                   float default_item_height) {
    ListViewData* list = std::get_if<ListViewData>(&tree_.GetChecked(id).data);
    while (std::get_if<ListViewData>(&tree_.GetChecked(id).data)
               ->pooled_items.size() < visible) {
        NodeId item = tree_.CreateNode(WidgetType::Text, "ListItem");
        UiNode& item_node = tree_.GetChecked(item);
        item_node.data = TextData{};
        // CreateNode can grow UiTree's slot vector and invalidate `list`.
        // Keep the scalar value captured before allocating pooled rows.
        item_node.style.layout.height = UiLength::Px(default_item_height);
        item_node.style.layout.width = UiLength::Stretch();
        item_node.resolved_style = item_node.style;
        tree_.AddChild(id, item);
        list = std::get_if<ListViewData>(&tree_.GetChecked(id).data);
        list->pooled_items.push_back(item);
        list->pooled_indices.push_back(UINT32_MAX);
    }
    list = std::get_if<ListViewData>(&tree_.GetChecked(id).data);
    if (list->pooled_indices.size() < list->pooled_items.size()) {
        list->pooled_indices.resize(list->pooled_items.size(), UINT32_MAX);
    }

}

void UiContext::ArrangeListViewItems(NodeId id, uint32_t first,
                                     uint32_t visible, float first_top) {
    ListViewData* list = std::get_if<ListViewData>(&tree_.GetChecked(id).data);
    const UiNode& node = tree_.GetChecked(id);
    const UIRect content = node.layout.content_box;
    const float width = RectWidth(content);
    float item_top = first_top;
    for (size_t i = 0; i < list->pooled_items.size(); ++i) {
        NodeId item = list->pooled_items[i];
        UiNode* item_node = tree_.Get(item);
        if (!item_node) {
            continue;
        }
        const bool visible_item = i < visible;
        item_node->visible = visible_item;
        if (!visible_item) {
            continue;
        }

        const uint32_t item_index = first + static_cast<uint32_t>(i);
        const float row_height = GetListItemHeight(*list, item_index);
        item_node->style.layout.height = UiLength::Px(row_height);
        if (list->pooled_indices[i] != item_index) {
            list->pooled_indices[i] = item_index;
            if (list->bind_item) {
                list->bind_item(item, item_index);
                list = std::get_if<ListViewData>(&tree_.GetChecked(id).data);
            } else if (auto* text = std::get_if<TextData>(&item_node->data)) {
                text->text = std::to_string(item_index);
            }
            ResolveNodeStyle(item, &tree_.GetChecked(id).resolved_style);
        }

        const float y = content.min.y + item_top;
        ArrangeNode(
            item, MakeRect(Vec2(content.min.x, y), Vec2(width, row_height)));
        item_top += row_height;
    }
}

void UiContext::ArrangeListView(NodeId id) {
    if (!std::holds_alternative<ListViewData>(tree_.GetChecked(id).data)) {
        return;
    }

    const NodeId scroll_id = FindScrollAncestor(tree_.GetChecked(id).parent);
    float scroll_y = 0.0f;
    float viewport_height = RectHeight(tree_.GetChecked(id).layout.content_box);
    if (const UiNode* scroll_node = tree_.Get(scroll_id)) {
        if (const auto* scroll =
                std::get_if<ScrollViewData>(&scroll_node->data)) {
            scroll_y = scroll->scroll_offset.y;
            viewport_height = RectHeight(scroll_node->layout.content_box);
        }
    }

    ListViewData* list = std::get_if<ListViewData>(&tree_.GetChecked(id).data);
    const float first_top =
        UpdateListViewVisibleRange(list, scroll_y, viewport_height);
    const uint32_t first = list->first_visible_index;
    const uint32_t visible = list->visible_count;
    const float default_item_height =
        SanitizeListItemHeight(list->item_height);
    EnsureListViewPool(id, visible, default_item_height);
    ArrangeListViewItems(id, first, visible, first_top);
}


}  // namespace leisure
