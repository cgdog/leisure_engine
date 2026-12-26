#include <algorithm>

#include "geometry.h"
#include "layout.h"

namespace leisure {

using retained::MakeRect;
using retained::ResolveLength;

namespace {

const UiLength& MainLength(const LayoutStyle& layout, bool horizontal) {
    return horizontal ? layout.width : layout.height;
}

const UiLength& MinMainLength(const LayoutStyle& layout, bool horizontal) {
    return horizontal ? layout.min_width : layout.min_height;
}

const UiLength& MaxMainLength(const LayoutStyle& layout, bool horizontal) {
    return horizontal ? layout.max_width : layout.max_height;
}

float ResolveFlexWeight(const LayoutStyle& layout, bool horizontal) {
    const UiLength& length = MainLength(layout, horizontal);
    if (length.unit != LengthUnit::Stretch) {
        return 0.0f;
    }
    return std::max(0.0f, length.value);
}

float ResolveFlexBasis(
    const LayoutStyle& layout, Vec2 measured, float available_main,
    bool horizontal) {
    const float measured_main = horizontal ? measured.x : measured.y;
    if (layout.flex_basis.unit != LengthUnit::Auto) {
        return ResolveLength(layout.flex_basis, available_main, measured_main);
    }

    const UiLength& main_length = MainLength(layout, horizontal);
    if (main_length.unit == LengthUnit::Px ||
        main_length.unit == LengthUnit::Percent) {
        return ResolveLength(main_length, available_main, measured_main);
    }
    if (main_length.unit == LengthUnit::Stretch) {
        return 0.0f;
    }
    return measured_main;
}

float ClampMainLength(
    const LayoutStyle& layout, float value, float available_main,
    bool horizontal) {
    if (MinMainLength(layout, horizontal).unit != LengthUnit::Auto) {
        value = std::max(
            value,
            ResolveLength(
                MinMainLength(layout, horizontal), available_main, 0.0f));
    }
    if (MaxMainLength(layout, horizontal).unit != LengthUnit::Auto) {
        value = std::min(
            value,
            ResolveLength(
                MaxMainLength(layout, horizontal), available_main, value));
    }
    return std::max(0.0f, value);
}

}  // namespace

Vec2 UiContext::MeasureFlexContent(const UiNode& node,
                                   const LayoutStyle& layout,
                                   Vec2 content_available) {
    Vec2 content_size = Vec2(0.0f);
    const bool horizontal = layout.mode != LayoutMode::Vertical;
    const bool flex = layout.mode == LayoutMode::Flex;
    const bool wrap = flex && layout.flex_wrap && horizontal;
    float main = 0.0f;
    float cross = 0.0f;
    size_t visible_count = 0;
    if (wrap) {
        float line_main = 0.0f;
        float line_cross = 0.0f;
        size_t line_count = 0;
        const float available_main = std::max(0.0f, content_available.x);
        for (NodeId child : node.children) {
            UiNode& child_node = tree_.GetChecked(child);
            if (!child_node.visible) {
                continue;
            }
            const Vec2 child_size =
                MeasureNode(child, {content_available});
            const float child_main = ResolveFlexBasis(
                child_node.resolved_style.layout, child_size,
                available_main, true);
            const float child_cross = child_size.y;
            const float gap = line_count > 0 ?
                std::max(0.0f, layout.gap) : 0.0f;
            if (line_count > 0 &&
                line_main + gap + child_main > available_main) {
                main = std::max(main, line_main);
                cross += line_cross;
                if (visible_count > 0) {
                    cross += std::max(0.0f, layout.gap);
                }
                line_main = child_main;
                line_cross = child_cross;
                line_count = 1;
            } else {
                line_main += gap + child_main;
                line_cross = std::max(line_cross, child_cross);
                ++line_count;
            }
            ++visible_count;
        }
        if (line_count > 0) {
            main = std::max(main, line_main);
            cross += line_cross;
        }
        content_size = Vec2(main, cross);
    } else {
        for (NodeId child : node.children) {
            UiNode& child_node = tree_.GetChecked(child);
            if (!child_node.visible) {
                continue;
            }
            Vec2 child_size = MeasureNode(child, {content_available});
            if (visible_count > 0) {
                main += std::max(0.0f, layout.gap);
            }
            main += flex ?
                ResolveFlexBasis(
                    child_node.resolved_style.layout, child_size,
                    horizontal ? content_available.x : content_available.y,
                    horizontal) :
                (horizontal ? child_size.x : child_size.y);
            cross = std::max(
                cross, horizontal ? child_size.y : child_size.x);
            ++visible_count;
        }
        content_size = horizontal ? Vec2(main, cross) : Vec2(cross, main);
    }

    return content_size;
}

namespace {

struct FlexWrapItem {
  NodeId node = {};
  Vec2 measured = Vec2(0.0f);
  float base_main = 0.0f;
  float final_main = 0.0f;
  float cross = 0.0f;
  float weight = 0.0f;
};

struct FlexWrapLine {
  size_t begin = 0;
  size_t end = 0;
  float base_main = 0.0f;
  float cross = 0.0f;
  float weight = 0.0f;
};

void CollectHorizontalWrapItems(
    const UiTree& tree_, const std::vector<NodeId>& children,
    const LayoutStyle& layout, float available_main, float gap_value,
    std::vector<FlexWrapItem>& items, std::vector<FlexWrapLine>& lines) {
    items.clear();
    lines.clear();
    FlexWrapLine current_line;
    size_t line_count = 0;
    auto finish_line = [&]() {
        if (line_count == 0) {
            return;
        }
        current_line.end = items.size();
        lines.push_back(current_line);
        current_line = FlexWrapLine{.begin = items.size()};
        line_count = 0;
    };

    for (NodeId child : children) {
        const UiNode& child_node = tree_.GetChecked(child);
        if (!child_node.visible) {
            continue;
        }
        const LayoutStyle& child_layout =
            child_node.resolved_style.layout;
        const Vec2 measured = child_node.layout.measured_size;
        const float base = ClampMainLength(
            child_layout,
            ResolveFlexBasis(
                child_layout, measured, available_main, true),
            available_main, true);
        const float gap = line_count > 0 ? gap_value : 0.0f;
        if (line_count > 0 &&
            current_line.base_main + gap + base > available_main) {
            finish_line();
        }

        const float line_gap = line_count > 0 ? gap_value : 0.0f;
        items.push_back(FlexWrapItem{
            .node = child,
            .measured = measured,
            .base_main = base,
            .final_main = base,
            .cross = measured.y,
            .weight = ResolveFlexWeight(child_layout, true),
        });
        current_line.base_main += line_gap + base;
        current_line.cross =
            std::max(current_line.cross, measured.y);
        current_line.weight += items.back().weight;
        ++line_count;
    }
    finish_line();
}

void ResolveHorizontalWrapLineMain(
    const UiTree& tree_, std::vector<FlexWrapItem>& items,
    const FlexWrapLine& line, const LayoutStyle& layout,
    float available_main, float gap_total) {
    float total_base = 0.0f;
    for (size_t i = line.begin; i < line.end; ++i) {
        total_base += items[i].base_main;
    }
    const float remaining =
        available_main - gap_total - total_base;
    if (remaining > 0.0f && line.weight > 0.0f) {
        for (size_t i = line.begin; i < line.end; ++i) {
            const UiNode& child_node =
                tree_.GetChecked(items[i].node);
            items[i].final_main = ClampMainLength(
                child_node.resolved_style.layout,
                items[i].base_main +
                    remaining * (items[i].weight / line.weight),
                available_main, true);
        }
    } else if (remaining < 0.0f && total_base > 0.0f) {
        const float deficit = -remaining;
        for (size_t i = line.begin; i < line.end; ++i) {
            const UiNode& child_node =
                tree_.GetChecked(items[i].node);
            items[i].final_main = ClampMainLength(
                child_node.resolved_style.layout,
                items[i].base_main -
                    deficit * (items[i].base_main / total_base),
                available_main, true);
        }
    }
}

}  // namespace

void UiContext::ArrangeWrappedFlexChildren(
    NodeId id, const UIRect& content, Vec2 content_size,
    const LayoutStyle& layout) {
    UiNode& node = tree_.GetChecked(id);
    const float gap_value = std::max(0.0f, layout.gap);
    const float available_main = content_size.x;
    std::vector<FlexWrapItem> items;
    std::vector<FlexWrapLine> lines;
    CollectHorizontalWrapItems(tree_, node.children, layout, available_main,
                               gap_value, items, lines);

    float row_y = content.min.y;
    for (const FlexWrapLine& line : lines) {
        const size_t item_count = line.end - line.begin;
        const float gap_total = item_count > 1 ?
            gap_value * static_cast<float>(item_count - 1) : 0.0f;
        ResolveHorizontalWrapLineMain(tree_, items, line, layout,
                                      available_main, gap_total);

        float total_main = gap_total;
        for (size_t i = line.begin; i < line.end; ++i) {
            total_main += items[i].final_main;
        }
        float cursor = content.min.x;
        if (layout.justify_content == JustifyContent::Center) {
            cursor +=
                std::max(0.0f, (available_main - total_main) * 0.5f);
        } else if (layout.justify_content == JustifyContent::End) {
            cursor += std::max(0.0f, available_main - total_main);
        }

        float item_gap = gap_value;
        if (layout.justify_content == JustifyContent::SpaceBetween &&
            item_count > 1 && total_main < available_main) {
            const float child_main = total_main - gap_total;
            item_gap = (available_main - child_main) /
                static_cast<float>(item_count - 1);
        }

        for (size_t i = line.begin; i < line.end; ++i) {
            Vec2 size = items[i].measured;
            size.x = items[i].final_main;
            float cross_offset = 0.0f;
            if (layout.align_items == AlignItems::Stretch) {
                size.y = line.cross;
            } else if (layout.align_items == AlignItems::Center) {
                cross_offset =
                    std::max(0.0f, (line.cross - size.y) * 0.5f);
            } else if (layout.align_items == AlignItems::End) {
                cross_offset = std::max(0.0f, line.cross - size.y);
            }
            ArrangeNode(
                items[i].node,
                MakeRect(Vec2(cursor, row_y + cross_offset), size));
            cursor += size.x + item_gap;
        }
        row_y += line.cross + gap_value;
    }
}

namespace {

struct StackLayoutItems {
  std::vector<NodeId> visible_children;
  std::vector<float> flex_base_main;
  std::vector<float> flex_weight;
  float total_main = 0.0f;
  float total_base_main = 0.0f;
  float total_flex_weight = 0.0f;
};

void CollectStackLayoutItems(
    const UiTree& tree_, const std::vector<NodeId>& children,
    const LayoutStyle& layout, Vec2 content_size, bool horizontal,
    bool flex, StackLayoutItems& state) {
    state = StackLayoutItems{};
    auto& visible_children = state.visible_children;
    auto& flex_base_main = state.flex_base_main;
    auto& flex_weight = state.flex_weight;
    auto& total_main = state.total_main;
    auto& total_base_main = state.total_base_main;
    auto& total_flex_weight = state.total_flex_weight;
    for (NodeId child : children) {
        const UiNode& child_node = tree_.GetChecked(child);
        if (!child_node.visible) {
            continue;
        }
        visible_children.push_back(child);
        const Vec2 measured = child_node.layout.measured_size;
        float child_main = horizontal ? measured.x : measured.y;
        float child_weight = 0.0f;
        if (flex) {
            const LayoutStyle& child_layout =
                child_node.resolved_style.layout;
            child_main = ResolveFlexBasis(
                child_layout, measured,
                horizontal ? content_size.x : content_size.y,
                horizontal);
            child_main = ClampMainLength(
                child_layout, child_main,
                horizontal ? content_size.x : content_size.y,
                horizontal);
            child_weight = ResolveFlexWeight(child_layout, horizontal);
            flex_base_main.push_back(child_main);
            flex_weight.push_back(child_weight);
            total_base_main += child_main;
            total_flex_weight += child_weight;
        }
        if (visible_children.size() > 1) {
            total_main += std::max(0.0f, layout.gap);
        }
        total_main += child_main;
    }
}

void ResolveStackFlexMain(const UiTree& tree_, StackLayoutItems& state,
                          const LayoutStyle& layout, float available_main,
                          bool horizontal) {
    auto& visible_children = state.visible_children;
    auto& flex_base_main = state.flex_base_main;
    auto& flex_weight = state.flex_weight;
    auto& total_main = state.total_main;
    auto& total_base_main = state.total_base_main;
    auto& total_flex_weight = state.total_flex_weight;
    const float gap_total = std::max(0.0f, layout.gap) *
        static_cast<float>(visible_children.size() - 1);
    const float remaining = available_main - gap_total -
        total_base_main;
    total_main = gap_total;
    if (remaining > 0.0f && total_flex_weight > 0.0f) {
        for (size_t i = 0; i < flex_base_main.size(); ++i) {
            const UiNode& child_node =
                tree_.GetChecked(visible_children[i]);
            flex_base_main[i] = ClampMainLength(
                child_node.resolved_style.layout,
                flex_base_main[i] +
                    remaining * (flex_weight[i] / total_flex_weight),
                available_main, horizontal);
        }
    } else if (remaining < 0.0f && total_base_main > 0.0f) {
        const float deficit = -remaining;
        for (size_t i = 0; i < flex_base_main.size(); ++i) {
            const UiNode& child_node =
                tree_.GetChecked(visible_children[i]);
            flex_base_main[i] = ClampMainLength(
                child_node.resolved_style.layout,
                flex_base_main[i] -
                    deficit * (flex_base_main[i] / total_base_main),
                available_main, horizontal);
        }
    }
    for (float main : flex_base_main) {
        total_main += main;
    }

}

}  // namespace

void UiContext::ArrangeStackChildren(NodeId id, const UIRect& content,
                                     Vec2 content_size,
                                     const LayoutStyle& layout) {
    UiNode& node = tree_.GetChecked(id);
    const bool horizontal = layout.mode != LayoutMode::Vertical;
    const bool flex = layout.mode == LayoutMode::Flex;
    if (flex && layout.flex_wrap && horizontal) {
        ArrangeWrappedFlexChildren(id, content, content_size, layout);
        return;
    }

    StackLayoutItems state;
    CollectStackLayoutItems(tree_, node.children, layout, content_size,
                            horizontal, flex, state);
    auto& visible_children = state.visible_children;
    auto& flex_base_main = state.flex_base_main;
    auto& total_main = state.total_main;

    float cursor = horizontal ? content.min.x : content.min.y;
    const float available_main =
        horizontal ? content_size.x : content_size.y;
    if (flex && !visible_children.empty()) {
        ResolveStackFlexMain(tree_, state, layout, available_main, horizontal);
    }
    if (layout.justify_content == JustifyContent::Center) {
        cursor += std::max(0.0f, (available_main - total_main) * 0.5f);
    } else if (layout.justify_content == JustifyContent::End) {
        cursor += std::max(0.0f, available_main - total_main);
    }
    float gap = std::max(0.0f, layout.gap);
    if (layout.justify_content == JustifyContent::SpaceBetween &&
        visible_children.size() > 1 && total_main < available_main) {
        float child_main = total_main -
            gap * static_cast<float>(visible_children.size() - 1);
        gap = (available_main - child_main) /
            static_cast<float>(visible_children.size() - 1);
    }

    for (size_t i = 0; i < visible_children.size(); ++i) {
        NodeId child = visible_children[i];
        UiNode& child_node = tree_.GetChecked(child);
        Vec2 size = child_node.layout.measured_size;
        if (flex) {
            if (horizontal) {
                size.x = flex_base_main[i];
            } else {
                size.y = flex_base_main[i];
            }
        }
        const float cross_available =
            horizontal ? content_size.y : content_size.x;
        float cross_offset = 0.0f;
        if (layout.align_items == AlignItems::Stretch) {
            if (horizontal) {
                size.y = cross_available;
            } else {
                size.x = cross_available;
            }
        } else {
            const float child_cross = horizontal ? size.y : size.x;
            if (layout.align_items == AlignItems::Center) {
                cross_offset =
                    std::max(0.0f, (cross_available - child_cross) * 0.5f);
            } else if (layout.align_items == AlignItems::End) {
                cross_offset =
                    std::max(0.0f, cross_available - child_cross);
            }
        }

        Vec2 child_min = horizontal ?
            Vec2(cursor, content.min.y + cross_offset) :
            Vec2(content.min.x + cross_offset, cursor);
        ArrangeNode(child, MakeRect(child_min, size));
        cursor += (horizontal ? size.x : size.y) + gap;
    }
}

}  // namespace leisure
