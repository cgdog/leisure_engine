#include <algorithm>
#include <utility>

#include "geometry.h"
#include "layout.h"

namespace leisure {

using retained::HorizontalEdges;
using retained::MakeRect;
using retained::ResolveLength;
using retained::VerticalEdges;

namespace {

size_t GridColumnCount(const LayoutStyle& layout, size_t visible_count) {
    if (!layout.grid_columns.empty()) {
        return std::max<size_t>(1, layout.grid_columns.size());
    }
    return std::max<size_t>(1, visible_count);
}

size_t GridRowCount(
    const LayoutStyle& layout, size_t visible_count, size_t column_count) {
    const size_t required_rows = column_count == 0 ?
        0 : (visible_count + column_count - 1) / column_count;
    return std::max<size_t>(
        std::max<size_t>(1, layout.grid_rows.size()),
        std::max<size_t>(1, required_rows));
}

struct GridPlacement {
    size_t column = 0;
    size_t row = 0;
    size_t column_span = 1;
    size_t row_span = 1;
};

GridPlacement ResolveGridPlacement(
    const LayoutStyle& child_layout, size_t auto_index,
    size_t column_count) {
    column_count = std::max<size_t>(1, column_count);
    return GridPlacement{
        .column = child_layout.grid_column == UINT32_MAX ?
            auto_index % column_count : child_layout.grid_column,
        .row = child_layout.grid_row == UINT32_MAX ?
            auto_index / column_count : child_layout.grid_row,
        .column_span = std::max<size_t>(1, child_layout.grid_column_span),
        .row_span = std::max<size_t>(1, child_layout.grid_row_span),
    };
}

UiLength GridTrackSpec(
    const std::vector<UiLength>& specs, size_t index) {
    return index < specs.size() ? specs[index] : UiLength::Auto();
}

std::vector<float> ResolveGridTrackSizes(
    const std::vector<UiLength>& specs, size_t count, float available,
    float gap, const std::vector<float>& auto_sizes) {
    std::vector<float> result(count, 0.0f);
    std::vector<float> stretch_weights(count, 0.0f);
    float total_stretch_weight = 0.0f;

    for (size_t i = 0; i < count; ++i) {
        const UiLength spec = GridTrackSpec(specs, i);
        const float auto_size = i < auto_sizes.size() ? auto_sizes[i] : 0.0f;
        if (spec.unit == LengthUnit::Stretch) {
            stretch_weights[i] = std::max(0.0f, spec.value);
            total_stretch_weight += stretch_weights[i];
        } else {
            result[i] = ResolveLength(spec, available, auto_size);
        }
    }

    const float gap_total = count > 1 ?
        std::max(0.0f, gap) * static_cast<float>(count - 1) : 0.0f;
    float used = gap_total;
    for (float size : result) {
        used += size;
    }

    const float remaining = std::max(0.0f, available - used);
    if (total_stretch_weight > 0.0f) {
        for (size_t i = 0; i < count; ++i) {
            if (stretch_weights[i] > 0.0f) {
                result[i] +=
                    remaining * (stretch_weights[i] / total_stretch_weight);
            }
        }
    }
    return result;
}

float TrackSpanSize(
    const std::vector<float>& tracks, size_t start, size_t span, float gap) {
    if (tracks.empty() || start >= tracks.size()) {
        return 0.0f;
    }
    const size_t end = std::min(tracks.size(), start + std::max<size_t>(1, span));
    float result = 0.0f;
    for (size_t i = start; i < end; ++i) {
        result += tracks[i];
    }
    if (end > start + 1) {
        result += std::max(0.0f, gap) *
            static_cast<float>(end - start - 1);
    }
    return result;
}

void AccumulateSpannedAutoTracks(
    std::vector<float>& auto_sizes, size_t start, size_t span,
    float measured_size, float gap) {
    if (auto_sizes.empty() || start >= auto_sizes.size()) {
        return;
    }
    const size_t end =
        std::min(auto_sizes.size(), start + std::max<size_t>(1, span));
    const float gap_total = end > start + 1 ?
        std::max(0.0f, gap) * static_cast<float>(end - start - 1) : 0.0f;
    const float per_track =
        std::max(0.0f, measured_size - gap_total) /
        static_cast<float>(end - start);
    for (size_t i = start; i < end; ++i) {
        auto_sizes[i] = std::max(auto_sizes[i], per_track);
    }
}

float SumTracks(const std::vector<float>& tracks, float gap) {
    float result = 0.0f;
    for (float size : tracks) {
        result += size;
    }
    if (tracks.size() > 1) {
        result += std::max(0.0f, gap) *
            static_cast<float>(tracks.size() - 1);
    }
    return result;
}

}  // namespace

Vec2 UiContext::MeasureGridContent(const UiNode& node,
                                    const LayoutStyle& layout,
                                    Vec2 content_available) {
    Vec2 content_size = Vec2(0.0f);
    std::vector<NodeId> visible_children;
    visible_children.reserve(node.children.size());
    for (NodeId child : node.children) {
        const UiNode& child_node = tree_.GetChecked(child);
        if (child_node.visible) {
            visible_children.push_back(child);
        }
    }

    const size_t columns =
        GridColumnCount(layout, visible_children.size());
    const size_t rows =
        GridRowCount(layout, visible_children.size(), columns);
    std::vector<GridPlacement> placements;
    placements.reserve(visible_children.size());
    size_t resolved_columns = columns;
    size_t resolved_rows = rows;
    for (size_t i = 0; i < visible_children.size(); ++i) {
        const UiNode& child_node = tree_.GetChecked(visible_children[i]);
        GridPlacement placement = ResolveGridPlacement(
            child_node.resolved_style.layout, i, columns);
        resolved_columns = std::max(
            resolved_columns, placement.column + placement.column_span);
        resolved_rows = std::max(
            resolved_rows, placement.row + placement.row_span);
        placements.push_back(placement);
    }

    std::vector<float> auto_columns(resolved_columns, 0.0f);
    std::vector<float> auto_rows(resolved_rows, 0.0f);

    for (size_t i = 0; i < visible_children.size(); ++i) {
        UiNode& child_node = tree_.GetChecked(visible_children[i]);
        const Vec2 child_size =
            MeasureNode(visible_children[i], {content_available});
        const LayoutStyle& child_layout =
            child_node.resolved_style.layout;
        const Vec2 measured_with_margin =
            child_size + Vec2(
                HorizontalEdges(child_layout.margin),
                VerticalEdges(child_layout.margin));
        AccumulateSpannedAutoTracks(
            auto_columns, placements[i].column,
            placements[i].column_span, measured_with_margin.x,
            layout.gap);
        AccumulateSpannedAutoTracks(
            auto_rows, placements[i].row, placements[i].row_span,
            measured_with_margin.y, layout.gap);
    }

    const std::vector<float> column_sizes = ResolveGridTrackSizes(
        layout.grid_columns, resolved_columns, content_available.x,
        layout.gap, auto_columns);
    const std::vector<float> row_sizes = ResolveGridTrackSizes(
        layout.grid_rows, resolved_rows, content_available.y,
        layout.gap, auto_rows);
    content_size = Vec2(
        SumTracks(column_sizes, layout.gap),
        SumTracks(row_sizes, layout.gap));

    return content_size;
}

namespace {

struct GridLayoutState {
    std::vector<NodeId> visible_children;
    std::vector<GridPlacement> placements;
    std::vector<float> column_sizes;
    std::vector<float> row_sizes;
    std::vector<float> column_offsets;
    std::vector<float> row_offsets;
    size_t resolved_columns = 0;
    size_t resolved_rows = 0;
};

GridLayoutState CollectGridLayoutState(
    const UiTree& tree_, const std::vector<NodeId>& children,
    const UIRect& content, Vec2 content_size, const LayoutStyle& layout) {
    GridLayoutState state;
    auto& visible_children = state.visible_children;
    visible_children.reserve(children.size());
    for (NodeId child : children) {
        const UiNode& child_node = tree_.GetChecked(child);
        if (child_node.visible) {
            visible_children.push_back(child);
        }
    }

    const size_t columns = GridColumnCount(layout, visible_children.size());
    const size_t rows = GridRowCount(layout, visible_children.size(), columns);
    auto& placements = state.placements;
    placements.reserve(visible_children.size());
    size_t resolved_columns = columns;
    size_t resolved_rows = rows;
    for (size_t i = 0; i < visible_children.size(); ++i) {
        const UiNode& child_node = tree_.GetChecked(visible_children[i]);
        GridPlacement placement = ResolveGridPlacement(
            child_node.resolved_style.layout, i, columns);
        resolved_columns = std::max(
            resolved_columns, placement.column + placement.column_span);
        resolved_rows = std::max(
            resolved_rows, placement.row + placement.row_span);
        placements.push_back(placement);
    }

    std::vector<float> auto_columns(resolved_columns, 0.0f);
    std::vector<float> auto_rows(resolved_rows, 0.0f);
    for (size_t i = 0; i < visible_children.size(); ++i) {
        const UiNode& child_node = tree_.GetChecked(visible_children[i]);
        const LayoutStyle& child_layout = child_node.resolved_style.layout;
        const Vec2 child_size =
            child_node.layout.measured_size + Vec2(
                HorizontalEdges(child_layout.margin),
                VerticalEdges(child_layout.margin));
        AccumulateSpannedAutoTracks(
            auto_columns, placements[i].column, placements[i].column_span,
            child_size.x, layout.gap);
        AccumulateSpannedAutoTracks(
            auto_rows, placements[i].row, placements[i].row_span,
            child_size.y, layout.gap);
    }

    std::vector<float> column_sizes = ResolveGridTrackSizes(
        layout.grid_columns, resolved_columns, content_size.x, layout.gap,
        auto_columns);
    std::vector<float> row_sizes = ResolveGridTrackSizes(
        layout.grid_rows, resolved_rows, content_size.y, layout.gap,
        auto_rows);

    std::vector<float> column_offsets(resolved_columns, content.min.x);
    for (size_t i = 1; i < resolved_columns; ++i) {
        column_offsets[i] = column_offsets[i - 1] + column_sizes[i - 1] +
                            std::max(0.0f, layout.gap);
    }
    std::vector<float> row_offsets(resolved_rows, content.min.y);
    for (size_t i = 1; i < resolved_rows; ++i) {
        row_offsets[i] = row_offsets[i - 1] + row_sizes[i - 1] +
                         std::max(0.0f, layout.gap);
    }

    state.resolved_columns = resolved_columns;
    state.resolved_rows = resolved_rows;
    state.column_sizes = std::move(column_sizes);
    state.row_sizes = std::move(row_sizes);
    state.column_offsets = std::move(column_offsets);
    state.row_offsets = std::move(row_offsets);
    return state;
}

}  // namespace

void UiContext::ArrangeGridChildren(NodeId id, const UIRect& content,
                                    Vec2 content_size,
                                    const LayoutStyle& layout) {
    UiNode& node = tree_.GetChecked(id);
    GridLayoutState state = CollectGridLayoutState(
        tree_, node.children, content, content_size, layout);
    const auto& visible_children = state.visible_children;
    const auto& placements = state.placements;
    const auto& column_sizes = state.column_sizes;
    const auto& row_sizes = state.row_sizes;
    const auto& column_offsets = state.column_offsets;
    const auto& row_offsets = state.row_offsets;
    const size_t resolved_columns = state.resolved_columns;
    const size_t resolved_rows = state.resolved_rows;
    for (size_t i = 0; i < visible_children.size(); ++i) {
        NodeId child = visible_children[i];
        UiNode& child_node = tree_.GetChecked(child);
        const size_t column = placements[i].column;
        const size_t row = placements[i].row;
        if (column >= resolved_columns || row >= resolved_rows) {
            continue;
        }

        Vec2 child_size = child_node.layout.measured_size;
        const Vec2 cell_size(
            TrackSpanSize(
                column_sizes, column, placements[i].column_span,
                layout.gap),
            TrackSpanSize(
                row_sizes, row, placements[i].row_span, layout.gap));
        if (layout.align_items == AlignItems::Stretch) {
            child_size = cell_size;
        } else {
            child_size = Min(child_size, cell_size);
        }

        float x = column_offsets[column];
        if (layout.align_items != AlignItems::Stretch) {
            if (layout.justify_content == JustifyContent::Center) {
                x += std::max(0.0f, (cell_size.x - child_size.x) * 0.5f);
            } else if (layout.justify_content == JustifyContent::End) {
                x += std::max(0.0f, cell_size.x - child_size.x);
            }
        }
        float y = row_offsets[row];
        if (layout.align_items == AlignItems::Center) {
            y += std::max(0.0f, (cell_size.y - child_size.y) * 0.5f);
        } else if (layout.align_items == AlignItems::End) {
            y += std::max(0.0f, cell_size.y - child_size.y);
        }

        ArrangeNode(child, MakeRect(Vec2(x, y), child_size));
    }
}

}  // namespace leisure
