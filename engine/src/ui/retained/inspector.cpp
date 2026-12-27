#include <algorithm>
#include <sstream>
#include <utility>

#include "geometry.h"
#include "tree.h"

namespace leisure {

using retained::MakeRect;
using retained::RectSizeRetained;
using retained::RectWidth;
using retained::WidgetTypeName;

namespace {

std::string NodeIdToString(NodeId id) {
    if (!id.IsValid()) {
        return "-";
    }
    return std::to_string(id.index) + ":" + std::to_string(id.generation);
}

std::string_view NavigationDirectionName(NavigationDirection direction) {
    switch (direction) {
        case NavigationDirection::Up:
            return "Up";
        case NavigationDirection::Down:
            return "Down";
        case NavigationDirection::Left:
            return "Left";
        case NavigationDirection::Right:
            return "Right";
        case NavigationDirection::Next:
            return "Next";
        case NavigationDirection::Previous:
            return "Prev";
        case NavigationDirection::Submit:
            return "Submit";
        case NavigationDirection::Cancel:
            return "Cancel";
        default:
            return "?";
    }
}

std::string DirtyFlagsToString(DirtyFlags flags) {
    if (flags == DirtyFlags::None) {
        return "None";
    }
    std::string result;
    auto append = [&](DirtyFlags flag, std::string_view label) {
        if (!HasFlag(flags, flag)) {
            return;
        }
        if (!result.empty()) {
            result += "|";
        }
        result += label;
    };
    append(DirtyFlags::Style, "Style");
    append(DirtyFlags::Layout, "Layout");
    append(DirtyFlags::Paint, "Paint");
    append(DirtyFlags::Text, "Text");
    append(DirtyFlags::Transform, "Transform");
    append(DirtyFlags::HitTest, "HitTest");
    return result.empty() ? "None" : result;
}

std::string StateFlagsToString(UiStateFlags flags) {
    if (flags == UiStateFlags::None) {
        return "None";
    }
    std::string result;
    auto append = [&](UiStateFlags flag, std::string_view label) {
        if (!HasFlag(flags, flag)) {
            return;
        }
        if (!result.empty()) {
            result += "|";
        }
        result += label;
    };
    append(UiStateFlags::Hover, "Hover");
    append(UiStateFlags::Pressed, "Pressed");
    append(UiStateFlags::Focused, "Focused");
    append(UiStateFlags::Disabled, "Disabled");
    append(UiStateFlags::Checked, "Checked");
    return result.empty() ? "None" : result;
}

}  // namespace

UiInspectorNode UiContext::MakeInspectorNode(
    NodeId id, const UiNode& node, uint32_t depth,
    const std::vector<NodeId>& focusables) const {
    UiInspectorNode inspector_node{
        .id = id,
        .parent = node.parent,
        .depth = depth,
        .type = node.type,
        .name = node.name,
        .visible = node.visible,
        .enabled = node.enabled,
        .focusable = node.focusable,
        .state = node.state,
        .dirty = node.dirty,
        .border_box = node.layout.border_box,
        .content_box = node.layout.content_box,
        .resolved_style = node.resolved_style,
        .child_count = static_cast<uint32_t>(node.children.size()),
    };
    FillInspectorListInfo(node, &inspector_node);
    FillInspectorNavigationLinks(id, node, focusables, &inspector_node);
    return inspector_node;
}

void UiContext::FillInspectorListInfo(
    const UiNode& node, UiInspectorNode* inspector_node) const {
    if (const auto* list = std::get_if<ListViewData>(&node.data)) {
        inspector_node->list_item_count = list->item_count;
        inspector_node->list_first_visible_index =
            list->first_visible_index;
        inspector_node->list_visible_count = list->visible_count;
        inspector_node->list_pooled_count =
            static_cast<uint32_t>(list->pooled_items.size());
        inspector_node->list_variable_item_heights =
            !list->item_heights.empty();
        inspector_node->list_items.reserve(list->pooled_items.size());
        for (size_t i = 0; i < list->pooled_items.size(); ++i) {
            NodeId item = list->pooled_items[i];
            const UiNode* item_node = tree_.Get(item);
            const uint32_t item_index =
                i < list->pooled_indices.size() ?
                    list->pooled_indices[i] : UINT32_MAX;
            inspector_node->list_items.push_back(UiInspectorListItem{
                .node = item,
                .item_index = item_index,
                .rect = item_node ? item_node->layout.border_box :
                    UIRect{},
                .visible = item_node ? item_node->visible : false,
            });
        }
    }
}

void UiContext::FillInspectorNavigationLinks(
    NodeId id, const UiNode& node, const std::vector<NodeId>& focusables,
    UiInspectorNode* inspector_node) const {
    constexpr NavigationDirection kDebugDirections[] = {
        NavigationDirection::Up,
        NavigationDirection::Down,
        NavigationDirection::Left,
        NavigationDirection::Right,
        NavigationDirection::Next,
        NavigationDirection::Previous,
    };
    if (node.focusable &&
        node.navigation.mode != NavigationMode::None) {
        inspector_node->navigation_links.reserve(
            sizeof(kDebugDirections) / sizeof(kDebugDirections[0]));
        for (NavigationDirection direction : kDebugDirections) {
            const NodeId explicit_target =
                ResolveExplicitNavigation(id, direction);
            const NodeId target = explicit_target.IsValid() ?
                explicit_target :
                ResolveAutomaticNavigation(id, direction, focusables);
            if (target.IsValid() && target != id) {
                inspector_node->navigation_links.push_back(
                    UiInspectorNavigationLink{
                        .direction = direction,
                        .target = target,
                        .explicit_link = explicit_target.IsValid(),
                    });
            }
        }
    }
}

UiInspectorSnapshot UiContext::BuildInspectorSnapshot() const {
    UiInspectorSnapshot snapshot;
    snapshot.root = tree_.GetRoot();
    snapshot.hovered = hovered_;
    snapshot.pressed = pressed_;
    snapshot.captured = captured_;
    snapshot.focused = focused_;
    snapshot.top_modal = GetTopModalRoot();
    snapshot.last_hit_test = last_hit_test_;
    snapshot.stats = stats_;
    snapshot.stats.node_count = static_cast<uint32_t>(tree_.AliveCount());
    std::vector<NodeId> focusables;
    CollectFocusable(tree_.GetRoot(), focusables);

    std::function<void(NodeId, uint32_t)> visit =
        [&](NodeId id, uint32_t depth) {
            if (!tree_.IsAlive(id)) {
                return;
            }
            const UiNode& node = tree_.GetChecked(id);
            snapshot.nodes.push_back(
                MakeInspectorNode(id, node, depth, focusables));
            for (NodeId child : node.children) {
                visit(child, depth + 1);
            }
        };
    visit(tree_.GetRoot(), 0);
    return snapshot;
}


namespace {

void DrawInspectorSelectionOverlay(UiDrawList& out,
                                   const UiInspectorSnapshot& snapshot,
                                   const UiInspectorNode* selected_node) {
    const auto find_node = [&](NodeId id) -> const UiInspectorNode* {
        const auto it = std::find_if(
            snapshot.nodes.begin(), snapshot.nodes.end(),
            [id](const UiInspectorNode& node) { return node.id == id; });
        return it == snapshot.nodes.end() ? nullptr : &*it;
    };
    out.AddRect(
        selected_node->border_box,
        UIColor{0.25f, 0.85f, 1.0f, 0.95f}, 0.0f,
        selected_node->id, 1.5f);
    out.AddRect(
        selected_node->content_box,
        UIColor{1.0f, 0.90f, 0.28f, 0.75f}, 0.0f,
        selected_node->id, 1.0f);
    const Vec2 selected_center =
        (selected_node->border_box.min + selected_node->border_box.max) *
        0.5f;
    OverlayTextStyle navigation_style;
    navigation_style.size = 12.0f;
    navigation_style.color = UIColor{0.92f, 0.97f, 1.0f, 0.95f};
    for (const UiInspectorNavigationLink& link :
         selected_node->navigation_links) {
        const UiInspectorNode* target = find_node(link.target);
        if (!target || !target->visible) {
            continue;
        }
        const Vec2 target_center =
            (target->border_box.min + target->border_box.max) * 0.5f;
        const UIColor color = link.explicit_link ?
            UIColor{1.0f, 0.62f, 0.18f, 0.95f} :
            UIColor{0.30f, 0.65f, 1.0f, 0.70f};
        out.AddLine(
            selected_center, target_center, color,
            link.explicit_link ? 2.0f : 1.0f, selected_node->id);
        out.AddRect(
            target->border_box, color, 0.0f, target->id,
            link.explicit_link ? 1.25f : 0.75f);
        const Vec2 midpoint = (selected_center + target_center) * 0.5f;
        out.AddText(
            MakeRect(midpoint + Vec2(3.0f, -14.0f), Vec2(90.0f, 14.0f)),
            std::string(NavigationDirectionName(link.direction)),
            navigation_style, UIAnchor::TopLeft, selected_node->id);
    }
    if (selected_node->type == WidgetType::ListView) {
        OverlayTextStyle row_style;
        row_style.size = 12.0f;
        row_style.color = UIColor{0.90f, 0.98f, 1.0f, 0.95f};
        for (const UiInspectorListItem& item :
             selected_node->list_items) {
            if (!item.visible || item.item_index == UINT32_MAX) {
                continue;
            }
            out.AddRect(
                item.rect, UIColor{0.96f, 0.46f, 0.12f, 0.85f},
                0.0f, item.node, 1.0f);
            out.AddText(
                MakeRect(item.rect.min + Vec2(3.0f, 2.0f),
                         Vec2(84.0f, 14.0f)),
                "#" + std::to_string(item.item_index), row_style,
                UIAnchor::TopLeft, item.node);
        }
    }
}

void DrawInspectorTextPanel(UiDrawList& out,
                            const UiInspectorOverlayOptions& options,
                            const UiInspectorSnapshot& snapshot,
                            const UiInspectorNode* selected_node,
                            bool show_dirty) {
    const UIRect panel = MakeRect(options.position, options.size);
    out.AddRect(panel, UIColor{0.02f, 0.025f, 0.032f, 0.86f}, 4.0f);
    out.AddRect(panel, UIColor{0.38f, 0.72f, 0.86f, 0.55f}, 4.0f, {}, 1.0f);

    OverlayTextStyle text_style;
    text_style.size = 14.0f;
    text_style.color = UIColor{0.88f, 0.94f, 0.98f, 1.0f};
    const float line_height = 18.0f;
    float y = panel.min.y + 12.0f;
    const float x = panel.min.x + 12.0f;
    const float text_width = RectWidth(panel) - 24.0f;
    auto line = [&](std::string text) {
        if (y + line_height > panel.max.y - 8.0f) {
            return;
        }
        out.AddText(
            MakeRect(Vec2(x, y), Vec2(text_width, line_height)),
            text, text_style, UIAnchor::TopLeft);
        y += line_height;
    };
    auto ms = [](float value) {
        std::ostringstream stream;
        stream.setf(std::ios::fixed);
        stream.precision(2);
        stream << value;
        return stream.str();
    };

    line("Runtime UI Inspector");
    line("Nodes: " + std::to_string(snapshot.stats.node_count) +
         "  Visible: " +
         std::to_string(snapshot.stats.visible_node_count) +
         "  Draw: " + std::to_string(snapshot.stats.draw_command_count) +
         "  Batches: " + std::to_string(snapshot.stats.draw_batch_count));
    line("Rebuild S/L/A/P/T: " +
         std::to_string(snapshot.stats.style_resolved_count) + "/" +
         std::to_string(snapshot.stats.layout_measured_count) + "/" +
         std::to_string(snapshot.stats.layout_arranged_count) + "/" +
         std::to_string(snapshot.stats.painted_node_count) + "/" +
         std::to_string(snapshot.stats.text_layout_count) +
         "  HitTests: " + std::to_string(snapshot.stats.hit_test_count));
    line("ms E/S/L/P/T: " + ms(snapshot.stats.event_ms) + "/" +
         ms(snapshot.stats.style_ms) + "/" + ms(snapshot.stats.layout_ms) +
         "/" + ms(snapshot.stats.paint_ms) + "/" +
         ms(snapshot.stats.total_ms));
    line("Focus " + NodeIdToString(snapshot.focused) +
         "  Hover " + NodeIdToString(snapshot.hovered) +
         "  Pressed " + NodeIdToString(snapshot.pressed));
    line("Captured " + NodeIdToString(snapshot.captured) +
         "  LastHit " + NodeIdToString(snapshot.last_hit_test));
    line("TopModal " + NodeIdToString(snapshot.top_modal));

    if (selected_node) {
        line("Selected " + NodeIdToString(selected_node->id) + " " +
             std::string(WidgetTypeName(selected_node->type)) +
             (selected_node->name.empty() ? "" : " #" + selected_node->name));
        line("State " + StateFlagsToString(selected_node->state));
        if (show_dirty) {
            line("Dirty " + DirtyFlagsToString(selected_node->dirty));
        }
        const Vec2 size = RectSizeRetained(selected_node->border_box);
        line("Rect " + std::to_string(static_cast<int>(
                 selected_node->border_box.min.x)) + "," +
             std::to_string(static_cast<int>(
                 selected_node->border_box.min.y)) + " " +
             std::to_string(static_cast<int>(size.x)) + "x" +
             std::to_string(static_cast<int>(size.y)));
        line("Opacity " +
             std::to_string(selected_node->resolved_style.opacity) +
             "  Children " + std::to_string(selected_node->child_count));
        if (!selected_node->navigation_links.empty()) {
            line("Navigation links " +
                 std::to_string(selected_node->navigation_links.size()));
        }
        if (selected_node->type == WidgetType::ListView) {
            line("ListView first " +
                 std::to_string(selected_node->list_first_visible_index) +
                 " visible " +
                 std::to_string(selected_node->list_visible_count) +
                 " pooled " +
                 std::to_string(selected_node->list_pooled_count));
            line("ListView items " +
                 std::to_string(selected_node->list_item_count) +
                 (selected_node->list_variable_item_heights ?
                      " variable" : " fixed"));
        }
    }

    if (options.show_tree) {
        line("Tree:");
        uint32_t shown = 0;
        for (const UiInspectorNode& node : snapshot.nodes) {
            if (shown++ >= 8) {
                line("  ...");
                break;
            }
            std::string prefix(node.depth * 2u, ' ');
            line(prefix + NodeIdToString(node.id) + " " +
                 std::string(WidgetTypeName(node.type)) +
                 (node.name.empty() ? "" : " " + node.name));
        }
    }
}

}  // namespace

void UiInspector::DrawOverlay(
    UiContext& ui, UiDrawList& out,
    const UiInspectorOverlayOptions& options) const {
    ui.LayoutIfNeeded();
    const UiInspectorSnapshot snapshot = ui.BuildInspectorSnapshot();
    const auto find_node = [&](NodeId id) -> const UiInspectorNode* {
        const auto it = std::find_if(
            snapshot.nodes.begin(), snapshot.nodes.end(),
            [id](const UiInspectorNode& node) { return node.id == id; });
        return it == snapshot.nodes.end() ? nullptr : &*it;
    };
    NodeId selected = selected_;
    if (!find_node(selected)) {
        selected = snapshot.focused.IsValid() ? snapshot.focused :
            (snapshot.hovered.IsValid() ? snapshot.hovered : snapshot.root);
    }
    const UiInspectorNode* selected_node = find_node(selected);
    const bool show_layout_rects =
        show_layout_rects_ && options.show_layout_rects;
    const bool show_dirty = show_dirty_ && options.show_dirty;
    if (show_layout_rects && selected_node) {
        DrawInspectorSelectionOverlay(out, snapshot, selected_node);
    }
    DrawInspectorTextPanel(out, options, snapshot, selected_node, show_dirty);
}

}  // namespace leisure
