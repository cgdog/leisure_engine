#include <leisure/ui/overlay_ui.h>

#include <algorithm>
#include <charconv>
#include <chrono>
#include <cctype>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <limits>
#include <sstream>

#include <json.hpp>

#include "core/fatal_error.h"
#include "text_wrap_layout.h"

namespace leisure {
namespace {

using Json = nlohmann::json;

constexpr uint32_t kInvalidIndex = UINT32_MAX;
constexpr float kScrollbarThickness = 4.0f;
constexpr float kScrollbarInset = 2.0f;
constexpr float kScrollbarMinThumbLength = 18.0f;

double NowMilliseconds() {
    using Clock = std::chrono::steady_clock;
    return std::chrono::duration<double, std::milli>(
               Clock::now().time_since_epoch())
        .count();
}

void AddElapsedMilliseconds(float& target, double start_ms) {
    target += static_cast<float>(std::max(0.0, NowMilliseconds() - start_ms));
}

class ScopedStatsTimer {
public:
    explicit ScopedStatsTimer(float& target)
        : target_(&target), start_ms_(NowMilliseconds()) {}

    ~ScopedStatsTimer() {
        if (target_) {
            AddElapsedMilliseconds(*target_, start_ms_);
        }
    }

    ScopedStatsTimer(const ScopedStatsTimer&) = delete;
    ScopedStatsTimer& operator=(const ScopedStatsTimer&) = delete;

private:
    float* target_ = nullptr;
    double start_ms_ = 0.0;
};

enum class ScrollbarAxis : uint8_t {
    Horizontal,
    Vertical,
};

struct ScrollbarGeometry {
    bool visible = false;
    UIRect track = {};
    UIRect thumb = {};
    float max_offset = 0.0f;
    float movable_length = 0.0f;
};

float RectWidth(const UIRect& rect) {
    return std::max(0.0f, rect.max.x - rect.min.x);
}

float RectHeight(const UIRect& rect) {
    return std::max(0.0f, rect.max.y - rect.min.y);
}

Vec2 RectSizeRetained(const UIRect& rect) {
    return Vec2(RectWidth(rect), RectHeight(rect));
}

bool RectContains(const UIRect& rect, Vec2 point) {
    return point.x >= rect.min.x && point.y >= rect.min.y &&
        point.x <= rect.max.x && point.y <= rect.max.y;
}

uint32_t CountVisibleNodes(const UiTree& tree, NodeId id) {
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

bool SameDrawBatchKey(const DrawBatchKey& lhs, const DrawBatchKey& rhs) {
    return lhs.type == rhs.type && lhs.texture == rhs.texture &&
        lhs.font == rhs.font;
}

DrawBatchKey MakeDrawBatchKey(const UiDrawCommand& command) {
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

uint32_t CountDrawBatches(std::span<const UiDrawCommand> commands) {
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

bool IsDrawableCommand(UiDrawCommandType type) {
    return type == UiDrawCommandType::Rect ||
        type == UiDrawCommandType::Image ||
        type == UiDrawCommandType::Text ||
        type == UiDrawCommandType::Line;
}

uint32_t CountDrawableCommands(std::span<const UiDrawCommand> commands) {
    return static_cast<uint32_t>(std::count_if(
        commands.begin(), commands.end(),
        [](const UiDrawCommand& command) {
            return IsDrawableCommand(command.type);
        }));
}

UIRect MakeRect(Vec2 min, Vec2 size) {
    size = Max(size, Vec2(0.0f));
    return {min, min + size};
}

Vec2 ClampLayoutSize(Vec2 size, float max_size) {
    const float clamped_max = std::max(1.0f, max_size);
    if (!std::isfinite(size.x)) {
        size.x = clamped_max;
    }
    if (!std::isfinite(size.y)) {
        size.y = clamped_max;
    }
    return Vec2(
        std::clamp(size.x, 0.0f, clamped_max),
        std::clamp(size.y, 0.0f, clamped_max));
}

UIRect ClampLayoutRect(const UIRect& rect, float max_size) {
    const Vec2 size = ClampLayoutSize(RectSizeRetained(rect), max_size);
    return {rect.min, rect.min + size};
}

struct ImagePaintGeometry {
    UIRect rect = {};
    UIRect uv = {Vec2(0.0f), Vec2(1.0f)};
};

ImagePaintGeometry ResolveImagePaintGeometry(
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

UIRect InsetByEdges(const UIRect& rect, const UiEdges& edges) {
    UIRect result = {
        rect.min + Vec2(edges.left, edges.top),
        rect.max - Vec2(edges.right, edges.bottom),
    };
    if (result.max.x < result.min.x) {
        const float x = (result.min.x + result.max.x) * 0.5f;
        result.min.x = x;
        result.max.x = x;
    }
    if (result.max.y < result.min.y) {
        const float y = (result.min.y + result.max.y) * 0.5f;
        result.min.y = y;
        result.max.y = y;
    }
    return result;
}

UiEdges MaxEdges(const UiEdges& edges, float minimum) {
    return {
        std::max(minimum, edges.left),
        std::max(minimum, edges.top),
        std::max(minimum, edges.right),
        std::max(minimum, edges.bottom),
    };
}

float HorizontalEdges(const UiEdges& edges) {
    return edges.left + edges.right;
}

float VerticalEdges(const UiEdges& edges) {
    return edges.top + edges.bottom;
}

bool NearlyEqual(float lhs, float rhs) {
    return std::abs(lhs - rhs) <= 0.0001f;
}

bool SameVec2(Vec2 lhs, Vec2 rhs) {
    return NearlyEqual(lhs.x, rhs.x) && NearlyEqual(lhs.y, rhs.y);
}

bool SameColor(const UIColor& lhs, const UIColor& rhs) {
    return NearlyEqual(lhs.r, rhs.r) && NearlyEqual(lhs.g, rhs.g) &&
        NearlyEqual(lhs.b, rhs.b) && NearlyEqual(lhs.a, rhs.a);
}

ScrollbarGeometry MakeScrollbarGeometry(
    const UiNode& node, const ScrollViewData& scroll, ScrollbarAxis axis) {
    ScrollbarGeometry result;
    const UIRect viewport = node.layout.content_box;
    const Vec2 viewport_size = RectSizeRetained(viewport);
    const Vec2 max_offset = Max(scroll.content_size - viewport_size, Vec2(0.0f));

    if (axis == ScrollbarAxis::Vertical) {
        if (!scroll.allow_vertical || max_offset.y <= 0.0f ||
            viewport_size.y <= kScrollbarThickness * 2.0f) {
            return result;
        }
        result.visible = true;
        result.max_offset = max_offset.y;
        result.track = {
            Vec2(viewport.max.x - kScrollbarThickness - kScrollbarInset,
                 viewport.min.y + kScrollbarInset),
            Vec2(viewport.max.x - kScrollbarInset,
                 viewport.max.y - kScrollbarInset),
        };
        const float track_height = RectHeight(result.track);
        const float thumb_height = std::clamp(
            viewport_size.y / std::max(scroll.content_size.y, 1.0f) *
                track_height,
            kScrollbarMinThumbLength, track_height);
        result.movable_length = std::max(0.0f, track_height - thumb_height);
        const float t = result.max_offset <= 0.0f ?
            0.0f : scroll.scroll_offset.y / result.max_offset;
        const float y = result.track.min.y +
            result.movable_length * std::clamp(t, 0.0f, 1.0f);
        result.thumb = {
            Vec2(result.track.min.x, y),
            Vec2(result.track.max.x, y + thumb_height),
        };
        return result;
    }

    if (!scroll.allow_horizontal || max_offset.x <= 0.0f ||
        viewport_size.x <= kScrollbarThickness * 2.0f) {
        return result;
    }
    result.visible = true;
    result.max_offset = max_offset.x;
    result.track = {
        Vec2(viewport.min.x + kScrollbarInset,
             viewport.max.y - kScrollbarThickness - kScrollbarInset),
        Vec2(viewport.max.x - kScrollbarInset,
             viewport.max.y - kScrollbarInset),
    };
    const float track_width = RectWidth(result.track);
    const float thumb_width = std::clamp(
        viewport_size.x / std::max(scroll.content_size.x, 1.0f) *
            track_width,
        kScrollbarMinThumbLength, track_width);
    result.movable_length = std::max(0.0f, track_width - thumb_width);
    const float t = result.max_offset <= 0.0f ?
        0.0f : scroll.scroll_offset.x / result.max_offset;
    const float x = result.track.min.x +
        result.movable_length * std::clamp(t, 0.0f, 1.0f);
    result.thumb = {
        Vec2(x, result.track.min.y),
        Vec2(x + thumb_width, result.track.max.y),
    };
    return result;
}

bool SameLength(const UiLength& lhs, const UiLength& rhs) {
    return lhs.unit == rhs.unit && NearlyEqual(lhs.value, rhs.value);
}

bool SameEdges(const UiEdges& lhs, const UiEdges& rhs) {
    return NearlyEqual(lhs.left, rhs.left) &&
        NearlyEqual(lhs.top, rhs.top) &&
        NearlyEqual(lhs.right, rhs.right) &&
        NearlyEqual(lhs.bottom, rhs.bottom);
}

bool SameLengthVector(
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

float ResolveLength(const UiLength& length, float available, float auto_value) {
    switch (length.unit) {
        case LengthUnit::Px:
            return std::max(0.0f, length.value);
        case LengthUnit::Percent:
            return std::max(0.0f, available * length.value);
        case LengthUnit::Stretch:
            return std::max(0.0f, available);
        case LengthUnit::Auto:
        default:
            return std::max(0.0f, auto_value);
    }
}

float ResolveLengthOr(
    const UiLength& length, float available, float fallback) {
    if (length.unit == LengthUnit::Auto) {
        return fallback;
    }
    return ResolveLength(length, available, fallback);
}

Vec2 ApplyExplicitSize(
    const LayoutStyle& layout, Vec2 content_size, Vec2 available) {
    Vec2 result = content_size;
    result.x = ResolveLength(layout.width, available.x, result.x);
    result.y = ResolveLength(layout.height, available.y, result.y);
    if (layout.min_width.unit != LengthUnit::Auto) {
        result.x = std::max(
            result.x, ResolveLength(layout.min_width, available.x, 0.0f));
    }
    if (layout.min_height.unit != LengthUnit::Auto) {
        result.y = std::max(
            result.y, ResolveLength(layout.min_height, available.y, 0.0f));
    }
    if (layout.max_width.unit != LengthUnit::Auto) {
        result.x = std::min(
            result.x,
            ResolveLength(layout.max_width, available.x, result.x));
    }
    if (layout.max_height.unit != LengthUnit::Auto) {
        result.y = std::min(
            result.y,
            ResolveLength(layout.max_height, available.y, result.y));
    }
    return Max(result, Vec2(0.0f));
}

bool IsStack(LayoutMode mode) {
    return mode == LayoutMode::Horizontal || mode == LayoutMode::Vertical;
}

bool IsStackOrFlex(LayoutMode mode) {
    return IsStack(mode) || mode == LayoutMode::Flex;
}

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

bool IsFocusableWidget(WidgetType type) {
    return type == WidgetType::Button ||
        type == WidgetType::Toggle ||
        type == WidgetType::Slider ||
        type == WidgetType::InputField;
}

WidgetData DefaultWidgetData(WidgetType type) {
    switch (type) {
        case WidgetType::Text:
            return TextData{};
        case WidgetType::Image:
            return ImageData{};
        case WidgetType::Button:
            return ButtonData{};
        case WidgetType::Toggle:
            return ToggleData{};
        case WidgetType::Slider:
            return SliderData{};
        case WidgetType::ProgressBar:
            return ProgressBarData{};
        case WidgetType::ScrollView:
            return ScrollViewData{};
        case WidgetType::ListView:
            return ListViewData{};
        case WidgetType::InputField:
            return InputFieldData{};
        case WidgetType::Panel:
        case WidgetType::Custom:
        default:
            return PanelData{};
    }
}

std::string_view WidgetTypeName(WidgetType type) {
    switch (type) {
        case WidgetType::Panel:
            return "Panel";
        case WidgetType::Text:
            return "Text";
        case WidgetType::Image:
            return "Image";
        case WidgetType::Button:
            return "Button";
        case WidgetType::Toggle:
            return "Toggle";
        case WidgetType::Slider:
            return "Slider";
        case WidgetType::ProgressBar:
            return "ProgressBar";
        case WidgetType::ScrollView:
            return "ScrollView";
        case WidgetType::ListView:
            return "ListView";
        case WidgetType::InputField:
            return "InputField";
        case WidgetType::Custom:
        default:
            return "Custom";
    }
}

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

std::optional<WidgetType> ParseWidgetType(std::string_view type) {
    if (type == "Panel") return WidgetType::Panel;
    if (type == "Text") return WidgetType::Text;
    if (type == "Image") return WidgetType::Image;
    if (type == "Button") return WidgetType::Button;
    if (type == "Toggle") return WidgetType::Toggle;
    if (type == "Slider") return WidgetType::Slider;
    if (type == "ProgressBar") return WidgetType::ProgressBar;
    if (type == "ScrollView") return WidgetType::ScrollView;
    if (type == "ListView") return WidgetType::ListView;
    if (type == "InputField") return WidgetType::InputField;
    if (type == "Custom") return WidgetType::Custom;
    return std::nullopt;
}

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

uint8_t HexValue(char c) {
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

bool IsHexDigit(char c) {
    return (c >= '0' && c <= '9') ||
        (c >= 'a' && c <= 'f') ||
        (c >= 'A' && c <= 'F');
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

std::optional<UIColor> ParseColorString(std::string_view value) {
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

bool IsThemeTokenString(std::string_view value) {
    return value.size() >= 2 && value.front() == '$';
}

std::string NormalizeThemeToken(std::string_view value) {
    if (IsThemeTokenString(value)) {
        value.remove_prefix(1);
    }
    return std::string(value);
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

void AddLoadError(
    UiDocumentLoadResult& result, std::string_view file,
    std::string message, UiLoadSeverity severity) {
    result.errors.push_back(UiLoadError{
        .file = std::string(file),
        .message = std::move(message),
        .severity = severity,
    });
}

void AddLoadError(
    UiStyleSheetLoadResult& result, std::string_view file,
    std::string message, UiLoadSeverity severity) {
    result.errors.push_back(UiLoadError{
        .file = std::string(file),
        .message = std::move(message),
        .severity = severity,
    });
}

template <size_t Count>
bool IsOneOf(
    std::string_view key, const std::string_view (&known_keys)[Count]) {
    for (std::string_view known_key : known_keys) {
        if (key == known_key) {
            return true;
        }
    }
    return false;
}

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

bool IsKnownNodeProperty(std::string_view key) {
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

bool IsKnownBindingObjectProperty(std::string_view key) {
    static constexpr std::string_view kKnown[] = {
        "path",
        "format",
        "mode",
        "updateSourceTrigger",
    };
    return IsOneOf(key, kKnown);
}

void WarnUnknownProperties(
    UiDocumentLoadResult& result, const Json& json,
    std::string_view source, std::string_view scope,
    bool (*is_known)(std::string_view)) {
    if (!json.is_object()) {
        return;
    }
    for (const auto& entry : json.items()) {
        if (!is_known(entry.key())) {
            AddLoadError(
                result, source,
                "unknown " + std::string(scope) + " property '" +
                    entry.key() + "'",
                UiLoadSeverity::Warning);
        }
    }
}

std::string ResolveReferencedPath(
    std::string_view source_name, std::string_view reference) {
    namespace fs = std::filesystem;
    fs::path ref_path{std::string(reference)};
    if (ref_path.is_absolute() || source_name.empty()) {
        return ref_path.lexically_normal().generic_string();
    }

    const fs::path source_path{std::string(source_name)};
    if (!source_path.has_parent_path()) {
        return ref_path.lexically_normal().generic_string();
    }
    return (source_path.parent_path() / ref_path)
        .lexically_normal().generic_string();
}

bool IsDescendantOrSelf(const UiTree& tree, NodeId node, NodeId ancestor) {
    NodeId current = node;
    while (tree.IsAlive(current)) {
        if (current == ancestor) {
            return true;
        }
        current = tree.GetChecked(current).parent;
    }
    return false;
}

bool IsEffectivelyVisibleAndEnabled(const UiTree& tree, NodeId node) {
    NodeId current = node;
    while (tree.IsAlive(current)) {
        const UiNode& current_node = tree.GetChecked(current);
        if (!current_node.visible || !current_node.enabled) {
            return false;
        }
        if (current == tree.GetRoot()) {
            return true;
        }
        current = current_node.parent;
    }
    return false;
}

std::optional<UiProperty> ParseUiProperty(std::string_view property) {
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

std::optional<BindingMode> ParseBindingMode(std::string_view mode) {
    if (mode == "OneWay" || mode == "oneWay" || mode == "oneway") {
        return BindingMode::OneWay;
    }
    if (mode == "TwoWay" || mode == "twoWay" || mode == "twoway") {
        return BindingMode::TwoWay;
    }
    return std::nullopt;
}

std::optional<BindingUpdateSourceTrigger> ParseBindingUpdateSourceTrigger(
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

std::string TrimString(std::string text) {
    auto is_space = [](unsigned char value) {
        return std::isspace(value) != 0;
    };
    text.erase(
        text.begin(),
        std::find_if_not(text.begin(), text.end(), is_space));
    text.erase(
        std::find_if_not(text.rbegin(), text.rend(), is_space).base(),
        text.end());
    return text;
}

std::string StripQuotes(std::string text) {
    text = TrimString(std::move(text));
    if (text.size() >= 2 &&
        ((text.front() == '\'' && text.back() == '\'') ||
         (text.front() == '"' && text.back() == '"'))) {
        return text.substr(1, text.size() - 2);
    }
    return text;
}

bool VariantToBool(const VariantValue& value, bool* out) {
    if (const auto* typed = std::get_if<bool>(&value)) {
        *out = *typed;
        return true;
    }
    if (const auto* typed = std::get_if<int64_t>(&value)) {
        *out = *typed != 0;
        return true;
    }
    if (const auto* typed = std::get_if<double>(&value)) {
        *out = std::abs(*typed) > 0.000001;
        return true;
    }
    if (const auto* typed = std::get_if<std::string>(&value)) {
        *out = *typed == "true" || *typed == "1" || *typed == "yes";
        return true;
    }
    return false;
}

bool VariantToDouble(const VariantValue& value, double* out) {
    if (const auto* typed = std::get_if<double>(&value)) {
        *out = *typed;
        return true;
    }
    if (const auto* typed = std::get_if<int64_t>(&value)) {
        *out = static_cast<double>(*typed);
        return true;
    }
    if (const auto* typed = std::get_if<bool>(&value)) {
        *out = *typed ? 1.0 : 0.0;
        return true;
    }
    if (const auto* typed = std::get_if<std::string>(&value)) {
        double parsed = 0.0;
        const auto [ptr, ec] =
            std::from_chars(typed->data(), typed->data() + typed->size(), parsed);
        if (ec == std::errc{} && ptr == typed->data() + typed->size()) {
            *out = parsed;
            return true;
        }
    }
    return false;
}

bool VariantToVec2(const VariantValue& value, Vec2* out) {
    if (const auto* typed = std::get_if<Vec2>(&value)) {
        *out = *typed;
        return true;
    }
    return false;
}

bool VariantToColor(const VariantValue& value, UIColor* out) {
    if (const auto* typed = std::get_if<UIColor>(&value)) {
        *out = *typed;
        return true;
    }
    return false;
}

std::string VariantToDisplayString(const VariantValue& value) {
    if (std::holds_alternative<std::monostate>(value)) {
        return {};
    }
    if (const auto* typed = std::get_if<bool>(&value)) {
        return *typed ? "true" : "false";
    }
    if (const auto* typed = std::get_if<int64_t>(&value)) {
        return std::to_string(*typed);
    }
    if (const auto* typed = std::get_if<double>(&value)) {
        std::ostringstream stream;
        stream << *typed;
        return stream.str();
    }
    if (const auto* typed = std::get_if<std::string>(&value)) {
        return *typed;
    }
    if (const auto* typed = std::get_if<Vec2>(&value)) {
        std::ostringstream stream;
        stream << typed->x << ", " << typed->y;
        return stream.str();
    }
    if (const auto* typed = std::get_if<UIColor>(&value)) {
        std::ostringstream stream;
        stream << typed->r << ", " << typed->g << ", " << typed->b << ", " <<
            typed->a;
        return stream.str();
    }
    return {};
}

std::string FormatBindingValue(
    std::string_view format, const VariantValue& value) {
    const std::string display = VariantToDisplayString(value);
    if (format.empty()) {
        return display;
    }
    std::string result(format);
    const size_t placeholder = result.find("{}");
    if (placeholder != std::string::npos) {
        result.replace(placeholder, 2, display);
        return result;
    }
    result += display;
    return result;
}

bool IsUtf8ContinuationByte(char value) {
    return (static_cast<unsigned char>(value) & 0xC0u) == 0x80u;
}

void AppendUtf8Replacement(std::string& out) {
    out.push_back(static_cast<char>(0xEFu));
    out.push_back(static_cast<char>(0xBFu));
    out.push_back(static_cast<char>(0xBDu));
}

bool IsValidUtf8TailByte(std::string_view text, size_t index) {
    return index < text.size() && IsUtf8ContinuationByte(text[index]);
}

bool DecodeValidUtf8Codepoint(std::string_view text, size_t index,
                              size_t* next_index) {
    if (index >= text.size()) {
        return false;
    }
    const auto byte0 = static_cast<unsigned char>(text[index]);
    if (byte0 <= 0x7Fu) {
        *next_index = index + 1;
        return true;
    }
    if (byte0 >= 0xC2u && byte0 <= 0xDFu) {
        if (!IsValidUtf8TailByte(text, index + 1)) {
            return false;
        }
        *next_index = index + 2;
        return true;
    }
    if (byte0 == 0xE0u) {
        if (index + 2 >= text.size()) {
            return false;
        }
        const auto byte1 = static_cast<unsigned char>(text[index + 1]);
        if (byte1 < 0xA0u || byte1 > 0xBFu ||
            !IsUtf8ContinuationByte(text[index + 2])) {
            return false;
        }
        *next_index = index + 3;
        return true;
    }
    if ((byte0 >= 0xE1u && byte0 <= 0xECu) ||
        (byte0 >= 0xEEu && byte0 <= 0xEFu)) {
        if (!IsValidUtf8TailByte(text, index + 1) ||
            !IsValidUtf8TailByte(text, index + 2)) {
            return false;
        }
        *next_index = index + 3;
        return true;
    }
    if (byte0 == 0xEDu) {
        if (index + 2 >= text.size()) {
            return false;
        }
        const auto byte1 = static_cast<unsigned char>(text[index + 1]);
        if (byte1 < 0x80u || byte1 > 0x9Fu ||
            !IsUtf8ContinuationByte(text[index + 2])) {
            return false;
        }
        *next_index = index + 3;
        return true;
    }
    if (byte0 == 0xF0u) {
        if (index + 3 >= text.size()) {
            return false;
        }
        const auto byte1 = static_cast<unsigned char>(text[index + 1]);
        if (byte1 < 0x90u || byte1 > 0xBFu ||
            !IsUtf8ContinuationByte(text[index + 2]) ||
            !IsUtf8ContinuationByte(text[index + 3])) {
            return false;
        }
        *next_index = index + 4;
        return true;
    }
    if (byte0 >= 0xF1u && byte0 <= 0xF3u) {
        if (!IsValidUtf8TailByte(text, index + 1) ||
            !IsValidUtf8TailByte(text, index + 2) ||
            !IsValidUtf8TailByte(text, index + 3)) {
            return false;
        }
        *next_index = index + 4;
        return true;
    }
    if (byte0 == 0xF4u) {
        if (index + 3 >= text.size()) {
            return false;
        }
        const auto byte1 = static_cast<unsigned char>(text[index + 1]);
        if (byte1 < 0x80u || byte1 > 0x8Fu ||
            !IsUtf8ContinuationByte(text[index + 2]) ||
            !IsUtf8ContinuationByte(text[index + 3])) {
            return false;
        }
        *next_index = index + 4;
        return true;
    }
    return false;
}

std::string SanitizeUtf8(std::string_view text, bool* repaired = nullptr) {
    std::string out;
    out.reserve(text.size());
    bool changed = false;
    size_t index = 0;
    while (index < text.size()) {
        size_t next = index;
        if (DecodeValidUtf8Codepoint(text, index, &next)) {
            out.append(text.substr(index, next - index));
            index = next;
            continue;
        }
        AppendUtf8Replacement(out);
        changed = true;
        ++index;
    }
    if (repaired) {
        *repaired = changed;
    }
    return changed ? out : std::string(text);
}

size_t ClampUtf8Boundary(std::string_view text, size_t index) {
    index = std::min(index, text.size());
    while (index > 0 && index < text.size() &&
           IsUtf8ContinuationByte(text[index])) {
        --index;
    }
    return index;
}

size_t PreviousUtf8Boundary(std::string_view text, size_t index) {
    index = ClampUtf8Boundary(text, index);
    if (index == 0) {
        return 0;
    }
    --index;
    while (index > 0 && IsUtf8ContinuationByte(text[index])) {
        --index;
    }
    return index;
}

size_t NextUtf8Boundary(std::string_view text, size_t index) {
    index = ClampUtf8Boundary(text, index);
    if (index >= text.size()) {
        return text.size();
    }
    ++index;
    while (index < text.size() && IsUtf8ContinuationByte(text[index])) {
        ++index;
    }
    return index;
}

std::optional<OverlayShapedLine> MeasureInputLine(
    std::string_view text, const OverlayTextStyle& style,
    const OverlayShapedLineMeasure& measure) {
    if (!measure || text.empty() || text.find('\n') != text.npos) {
        return std::nullopt;
    }
    auto shaped = measure(text, style);
    if (shaped && !detail::IsUsableShapedLine(text, *shaped)) shaped.reset();
    return shaped;
}

const OverlayTextCluster* ClusterAt(
    const OverlayShapedLine& shaped, size_t byte_index) {
    const auto cluster = std::ranges::upper_bound(
        shaped.clusters, byte_index, {}, &OverlayTextCluster::utf8_end);
    return cluster == shaped.clusters.end() ? nullptr : &*cluster;
}

size_t ClampInputBoundary(
    std::string_view text, size_t index,
    const std::optional<OverlayShapedLine>& shaped, bool trailing = false) {
    if (shaped) {
        if (const auto* cluster = ClusterAt(*shaped, index)) {
            if (index != cluster->utf8_begin) {
                return trailing ? cluster->utf8_end : cluster->utf8_begin;
            }
        }
    }
    return ClampUtf8Boundary(text, index);
}

size_t AdjacentInputBoundary(
    std::string_view text, size_t index,
    const std::optional<OverlayShapedLine>& shaped, bool forward) {
    if (!shaped) {
        return forward ? NextUtf8Boundary(text, index)
                       : PreviousUtf8Boundary(text, index);
    }
    if (!forward && index == 0) return 0;
    if (const auto* cluster = ClusterAt(*shaped, forward ? index : index - 1)) {
        return forward ? cluster->utf8_end : cluster->utf8_begin;
    }
    return text.size();
}

void NormalizeInputBoundaries(
    InputFieldData& input, const std::optional<OverlayShapedLine>& shaped,
    bool after_edit = false) {
    const size_t caret = input.caret_byte_index;
    const size_t anchor = input.selection_anchor_byte_index;
    const bool selected = input.has_selection && caret != anchor;
    input.caret_byte_index = ClampInputBoundary(
        input.text, caret, shaped, selected ? caret > anchor : after_edit);
    input.selection_anchor_byte_index = ClampInputBoundary(
        input.text, anchor, shaped, selected ? anchor > caret : after_edit);
}

bool DeleteAdjacentInputCluster(
    InputFieldData& input, const std::optional<OverlayShapedLine>& shaped,
    bool forward) {
    const size_t caret = input.caret_byte_index;
    const size_t adjacent = AdjacentInputBoundary(input.text, caret, shaped, forward);
    const size_t start = std::min(caret, adjacent);
    const size_t end = std::max(caret, adjacent);
    if (start == end) return false;
    input.text.erase(start, end - start);
    input.caret_byte_index = start;
    return true;
}

struct InputSelectionRange {
    size_t start = 0;
    size_t end = 0;
    bool active = false;
};

InputSelectionRange GetInputSelection(const InputFieldData& input) {
    const size_t caret =
        ClampUtf8Boundary(input.text, input.caret_byte_index);
    const size_t anchor =
        ClampUtf8Boundary(input.text, input.selection_anchor_byte_index);
    InputSelectionRange range;
    range.start = std::min(caret, anchor);
    range.end = std::max(caret, anchor);
    range.active = input.has_selection && range.start < range.end;
    return range;
}

void ClearInputSelection(InputFieldData& input) {
    input.has_selection = false;
    input.selection_anchor_byte_index = input.caret_byte_index;
}

void ClearInputComposition(InputFieldData& input) {
    input.composing = false;
    input.composition_text.clear();
    input.composition_anchor_byte_index =
        ClampUtf8Boundary(input.text, input.caret_byte_index);
}

void SetInputCaret(InputFieldData& input, size_t caret, bool extend_selection) {
    const size_t old_caret =
        ClampUtf8Boundary(input.text, input.caret_byte_index);
    caret = ClampUtf8Boundary(input.text, caret);
    if (extend_selection) {
        if (!input.has_selection) {
            input.selection_anchor_byte_index = old_caret;
        }
        input.has_selection = input.selection_anchor_byte_index != caret;
    } else {
        input.has_selection = false;
        input.selection_anchor_byte_index = caret;
    }
    input.caret_byte_index = caret;
}

bool DeleteInputSelection(InputFieldData& input) {
    const InputSelectionRange range = GetInputSelection(input);
    if (!range.active) {
        return false;
    }
    input.text.erase(range.start, range.end - range.start);
    input.caret_byte_index = range.start;
    ClearInputSelection(input);
    return true;
}

std::string GetInputSelectionText(const InputFieldData& input) {
    const InputSelectionRange range = GetInputSelection(input);
    if (!range.active) {
        return {};
    }
    return input.text.substr(range.start, range.end - range.start);
}

void SelectAllInputText(InputFieldData& input) {
    input.caret_byte_index = input.text.size();
    input.selection_anchor_byte_index = 0;
    input.has_selection = !input.text.empty();
}

bool InsertInputText(InputFieldData& input, std::string_view text) {
    const std::string sanitized = SanitizeUtf8(text);
    // Empty/unavailable clipboard contents do not replace a selection with
    // nothing. Keep both the text and selection ready for a later valid paste.
    if (sanitized.empty()) return false;
    DeleteInputSelection(input);
    input.text.insert(input.caret_byte_index, sanitized);
    input.caret_byte_index += sanitized.size();
    ClearInputSelection(input);
    return true;
}

std::string BuildInputDisplayText(const InputFieldData& input, size_t anchor) {
    if (!input.composing || input.composition_text.empty()) {
        return input.text;
    }
    std::string display;
    display.reserve(input.text.size() + input.composition_text.size());
    display.append(input.text.data(), anchor);
    display.append(input.composition_text);
    display.append(input.text.data() + anchor, input.text.size() - anchor);
    return display;
}

bool IsPrimaryShortcut(InputModifierMask modifiers) {
    return (modifiers & (ToMask(InputModifier::Control) |
                         ToMask(InputModifier::Super))) != 0;
}

float SanitizeListItemHeight(float height) {
    return std::max(1.0f, height);
}

float GetListItemHeight(const ListViewData& list, uint32_t index) {
    if (index < list.item_heights.size()) {
        return SanitizeListItemHeight(list.item_heights[index]);
    }
    return SanitizeListItemHeight(list.item_height);
}

float GetListItemTop(const ListViewData& list, uint32_t index) {
    float top = 0.0f;
    const uint32_t count = std::min(index, list.item_count);
    for (uint32_t i = 0; i < count; ++i) {
        top += GetListItemHeight(list, i);
    }
    return top;
}

float GetListContentHeight(const ListViewData& list) {
    if (list.item_heights.empty()) {
        return static_cast<float>(list.item_count) *
            SanitizeListItemHeight(list.item_height);
    }
    return GetListItemTop(list, list.item_count);
}

uint32_t FindFirstVisibleListIndex(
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

float EaseValue(EaseType ease, float t) {
    t = std::clamp(t, 0.0f, 1.0f);
    switch (ease) {
        case EaseType::OutQuad:
            return 1.0f - (1.0f - t) * (1.0f - t);
        case EaseType::OutCubic:
            return 1.0f - (1.0f - t) * (1.0f - t) * (1.0f - t);
        case EaseType::Linear:
        default:
            return t;
    }
}

UIColor LerpColor(const UIColor& from, const UIColor& to, float t) {
    return {
        from.r + (to.r - from.r) * t,
        from.g + (to.g - from.g) * t,
        from.b + (to.b - from.b) * t,
        from.a + (to.a - from.a) * t,
    };
}

VariantValue InterpolateVariant(
    const VariantValue& from, const VariantValue& to, float t) {
    double from_number = 0.0;
    double to_number = 0.0;
    if (VariantToDouble(from, &from_number) && VariantToDouble(to, &to_number)) {
        return from_number + (to_number - from_number) * t;
    }
    Vec2 from_vec;
    Vec2 to_vec;
    if (VariantToVec2(from, &from_vec) && VariantToVec2(to, &to_vec)) {
        return from_vec + (to_vec - from_vec) * t;
    }
    UIColor from_color;
    UIColor to_color;
    if (VariantToColor(from, &from_color) && VariantToColor(to, &to_color)) {
        return LerpColor(from_color, to_color, t);
    }
    return t >= 1.0f ? to : from;
}

VariantValue ReadTransitionProperty(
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

bool SameVariantValue(const VariantValue& lhs, const VariantValue& rhs) {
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

void ApplyTransitionProperty(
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

OverlayTextStyle TextStyleFromResolved(const ResolvedStyle& style) {
    return OverlayTextStyle{
        .font = INVALID_OVERLAY_FONT,
        .size = style.font_size,
        .color = style.text_color,
        .outline_color = {0.0f, 0.0f, 0.0f, 1.0f},
        .outline_width = 0.0f,
    };
}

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

void ApplyInlineStyle(ResolvedStyle& resolved, const UiStyle& style) {
    const UiStyle defaults;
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
    resolved.classes = style.classes;
}

UIAnchor TextAnchorFromAlign(TextAlign align) {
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

std::string ReadTextFileFallback(std::string_view path) {
    std::ifstream input{std::filesystem::path(std::string(path))};
    if (!input) {
        return {};
    }
    std::ostringstream stream;
    stream << input.rdbuf();
    return stream.str();
}

}  // namespace

UiLength UiLength::Auto() {
    return UiLength{.unit = LengthUnit::Auto, .value = 0.0f};
}

UiLength UiLength::Px(float value) {
    return UiLength{.unit = LengthUnit::Px, .value = value};
}

UiLength UiLength::Percent(float value) {
    return UiLength{.unit = LengthUnit::Percent, .value = value};
}

UiLength UiLength::Stretch(float weight) {
    return UiLength{.unit = LengthUnit::Stretch, .value = weight};
}

DirtyFlags operator|(DirtyFlags lhs, DirtyFlags rhs) {
    return static_cast<DirtyFlags>(
        static_cast<uint32_t>(lhs) | static_cast<uint32_t>(rhs));
}

DirtyFlags operator&(DirtyFlags lhs, DirtyFlags rhs) {
    return static_cast<DirtyFlags>(
        static_cast<uint32_t>(lhs) & static_cast<uint32_t>(rhs));
}

DirtyFlags operator~(DirtyFlags value) {
    return static_cast<DirtyFlags>(~static_cast<uint32_t>(value));
}

DirtyFlags& operator|=(DirtyFlags& lhs, DirtyFlags rhs) {
    lhs = lhs | rhs;
    return lhs;
}

DirtyFlags& operator&=(DirtyFlags& lhs, DirtyFlags rhs) {
    lhs = lhs & rhs;
    return lhs;
}

bool HasFlag(DirtyFlags value, DirtyFlags flag) {
    return (static_cast<uint32_t>(value) & static_cast<uint32_t>(flag)) != 0;
}

UiStateFlags operator|(UiStateFlags lhs, UiStateFlags rhs) {
    return static_cast<UiStateFlags>(
        static_cast<uint32_t>(lhs) | static_cast<uint32_t>(rhs));
}

UiStateFlags operator&(UiStateFlags lhs, UiStateFlags rhs) {
    return static_cast<UiStateFlags>(
        static_cast<uint32_t>(lhs) & static_cast<uint32_t>(rhs));
}

UiStateFlags operator~(UiStateFlags value) {
    return static_cast<UiStateFlags>(~static_cast<uint32_t>(value));
}

UiStateFlags& operator|=(UiStateFlags& lhs, UiStateFlags rhs) {
    lhs = lhs | rhs;
    return lhs;
}

UiStateFlags& operator&=(UiStateFlags& lhs, UiStateFlags rhs) {
    lhs = lhs & rhs;
    return lhs;
}

bool HasFlag(UiStateFlags value, UiStateFlags flag) {
    return (static_cast<uint32_t>(value) & static_cast<uint32_t>(flag)) != 0;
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

UiTree::UiTree() {
    root_ = AllocateSlot(WidgetType::Panel, "Root");
    UiNode& root = GetChecked(root_);
    root.style.layout.mode = LayoutMode::Anchor;
    root.style.layout.anchor.min = Vec2(0.0f);
    root.style.layout.anchor.max = Vec2(1.0f);
    root.style.layout.width = UiLength::Stretch();
    root.style.layout.height = UiLength::Stretch();
}

NodeId UiTree::AllocateSlot(WidgetType type, std::string name) {
    uint32_t index = kInvalidIndex;
    if (free_head_ != kInvalidIndex) {
        index = free_head_;
        free_head_ = slots_[index].next_free;
    } else {
        index = static_cast<uint32_t>(slots_.size());
        slots_.push_back(NodeSlot{});
    }

    NodeSlot& slot = slots_[index];
    slot.alive = true;
    slot.next_free = kInvalidIndex;
    slot.node = UiNode{};
    slot.node.id = NodeId{index, slot.generation};
    slot.node.type = type;
    slot.node.name = std::move(name);
    slot.node.focusable = IsFocusableWidget(type);
    slot.node.data = DefaultWidgetData(type);
    if (type == WidgetType::Button) {
        slot.node.style.background_color = {0.12f, 0.13f, 0.15f, 1.0f};
        slot.node.style.border_color = {1.0f, 1.0f, 1.0f, 0.18f};
        slot.node.style.border_width = 1.0f;
        slot.node.style.border_radius = 4.0f;
        slot.node.style.layout.padding = {12.0f, 8.0f, 12.0f, 8.0f};
        slot.node.style.layout.height = UiLength::Px(40.0f);
        slot.node.style.layout.mode = LayoutMode::Horizontal;
        slot.node.style.layout.align_items = AlignItems::Center;
        slot.node.style.text_align = TextAlign::Center;
    }
    return slot.node.id;
}

NodeId UiTree::CreateNode(WidgetType type, std::string name) {
    return AllocateSlot(type, std::move(name));
}

void UiTree::DestroyNode(NodeId id) {
    if (!IsAlive(id) || id == root_) {
        return;
    }

    UiNode& node = GetChecked(id);
    const std::vector<NodeId> children = node.children;
    for (NodeId child : children) {
        DestroyNode(child);
    }
    RemoveFromParent(id);

    NodeSlot& slot = slots_[id.index];
    slot.alive = false;
    ++slot.generation;
    if (slot.generation == 0) {
        slot.generation = 1;
    }
    slot.node = UiNode{};
    slot.next_free = free_head_;
    free_head_ = id.index;
}

bool UiTree::IsAlive(NodeId id) const {
    return id.index < slots_.size() &&
        slots_[id.index].alive &&
        slots_[id.index].generation == id.generation;
}

UiNode* UiTree::Get(NodeId id) {
    return IsAlive(id) ? &slots_[id.index].node : nullptr;
}

const UiNode* UiTree::Get(NodeId id) const {
    return IsAlive(id) ? &slots_[id.index].node : nullptr;
}

UiNode& UiTree::GetChecked(NodeId id) {
    UiNode* node = Get(id);
    if (!node) {
        detail::FailFast("UiTree::GetChecked received an invalid NodeId");
    }
    return *node;
}

const UiNode& UiTree::GetChecked(NodeId id) const {
    const UiNode* node = Get(id);
    if (!node) {
        detail::FailFast("UiTree::GetChecked received an invalid NodeId");
    }
    return *node;
}

void UiTree::RemoveFromParent(NodeId child) {
    if (!IsAlive(child)) {
        return;
    }
    UiNode& node = GetChecked(child);
    if (!IsAlive(node.parent)) {
        node.parent = {};
        return;
    }

    UiNode& parent = GetChecked(node.parent);
    std::erase(parent.children, child);
    MarkDirty(node.parent, DirtyFlags::Children | DirtyFlags::Layout |
                             DirtyFlags::Paint | DirtyFlags::HitTest);
    node.parent = {};
}

void UiTree::AddChild(NodeId parent, NodeId child) {
    if (!IsAlive(parent) || !IsAlive(child) || parent == child) {
        return;
    }
    if (IsDescendantOrSelf(*this, parent, child)) {
        return;
    }

    RemoveFromParent(child);
    UiNode& parent_node = GetChecked(parent);
    UiNode& child_node = GetChecked(child);
    parent_node.children.push_back(child);
    child_node.parent = parent;
    MarkDirty(parent, DirtyFlags::Children | DirtyFlags::Layout |
                         DirtyFlags::Paint | DirtyFlags::HitTest);
    MarkSubtreeDirty(child, DirtyFlags::Style | DirtyFlags::Layout |
                            DirtyFlags::Paint | DirtyFlags::HitTest);
}

void UiTree::RemoveChild(NodeId child) {
    RemoveFromParent(child);
}

void UiTree::SetSiblingIndex(NodeId child, uint32_t index) {
    if (!IsAlive(child)) {
        return;
    }
    UiNode& node = GetChecked(child);
    if (!IsAlive(node.parent)) {
        return;
    }
    UiNode& parent = GetChecked(node.parent);
    const auto it = std::find(parent.children.begin(), parent.children.end(), child);
    if (it == parent.children.end()) {
        return;
    }
    parent.children.erase(it);
    index = std::min<uint32_t>(index, static_cast<uint32_t>(parent.children.size()));
    parent.children.insert(parent.children.begin() + index, child);
    MarkDirty(node.parent, DirtyFlags::Children | DirtyFlags::Paint |
                             DirtyFlags::HitTest);
}

NodeId UiTree::FindByNameRecursive(NodeId id, std::string_view name) const {
    if (!IsAlive(id)) {
        return {};
    }
    const UiNode& node = GetChecked(id);
    if (node.name == name) {
        return id;
    }
    for (NodeId child : node.children) {
        if (NodeId found = FindByNameRecursive(child, name); found.IsValid()) {
            return found;
        }
    }
    return {};
}

NodeId UiTree::FindByName(std::string_view name) const {
    return FindByNameRecursive(root_, name);
}

NodeId UiTree::FindPathPart(NodeId parent, std::string_view name) const {
    if (!IsAlive(parent)) {
        return {};
    }
    for (NodeId child : GetChecked(parent).children) {
        if (GetChecked(child).name == name) {
            return child;
        }
    }
    return {};
}

NodeId UiTree::FindByPath(std::string_view path) const {
    if (path.empty()) {
        return {};
    }
    NodeId current = root_;
    size_t start = 0;
    while (start < path.size() && path[start] == '/') {
        ++start;
    }
    while (start < path.size()) {
        const size_t slash = path.find('/', start);
        const size_t end = slash == std::string_view::npos ? path.size() : slash;
        const std::string_view part = path.substr(start, end - start);
        if (!part.empty() && part != GetChecked(current).name) {
            current = FindPathPart(current, part);
            if (!current.IsValid()) {
                return {};
            }
        }
        if (slash == std::string_view::npos) {
            break;
        }
        start = slash + 1;
    }
    return current;
}

void UiTree::MarkDirty(NodeId id, DirtyFlags flags) {
    if (!IsAlive(id) || flags == DirtyFlags::None) {
        return;
    }
    UiNode& node = GetChecked(id);
    node.dirty |= flags;
    if (HasFlag(flags, DirtyFlags::Layout) ||
        HasFlag(flags, DirtyFlags::Children) ||
        HasFlag(flags, DirtyFlags::Text)) {
        NodeId ancestor = node.parent;
        while (IsAlive(ancestor)) {
            UiNode& ancestor_node = GetChecked(ancestor);
            ancestor_node.dirty |= DirtyFlags::Layout |
                DirtyFlags::Children | DirtyFlags::Paint;
            ancestor = ancestor_node.parent;
        }
    }
}

void UiTree::MarkSubtreeDirty(NodeId id, DirtyFlags flags) {
    if (!IsAlive(id)) {
        return;
    }
    UiNode& node = GetChecked(id);
    node.dirty |= flags;
    for (NodeId child : node.children) {
        MarkSubtreeDirty(child, flags);
    }
}

void UiTree::SetState(NodeId id, UiStateFlags state, bool enabled) {
    if (!IsAlive(id)) {
        return;
    }
    UiNode& node = GetChecked(id);
    const UiStateFlags old = node.state;
    if (enabled) {
        node.state |= state;
    } else {
        node.state &= ~state;
    }
    if (node.state != old) {
        MarkDirty(id, DirtyFlags::Style | DirtyFlags::Paint);
    }
}

size_t UiTree::AliveCount() const {
    size_t count = 0;
    for (const NodeSlot& slot : slots_) {
        if (slot.alive) {
            ++count;
        }
    }
    return count;
}

void CommandSystem::Register(std::string name, CommandCallback callback) {
    if (name.empty() || !callback) {
        return;
    }
    commands_[std::move(name)] = std::move(callback);
}

bool CommandSystem::Execute(
    std::string_view name, UiContext* ui, NodeId source,
    VariantValue parameter) const {
    const auto it = commands_.find(std::string(name));
    if (it == commands_.end()) {
        return false;
    }
    it->second(CommandContext{
        .ui = ui,
        .source = source,
        .parameter = std::move(parameter),
    });
    return true;
}

bool CommandSystem::HasCommand(std::string_view name) const {
    return commands_.find(std::string(name)) != commands_.end();
}

void CommandSystem::Clear() {
    commands_.clear();
}

UiContext::UiContext()
    : UiContext(nullptr) {
}

UiContext::UiContext(IUiResourceProvider* resources)
    : resources_(resources) {
    measure_text_ = [](std::string_view text, const OverlayTextStyle& style) {
        const float size = std::max(1.0f, style.size);
        float width = 0.0f;
        for (unsigned char c : text) {
            width += (c < 0x80u ? 0.55f : 0.9f) * size;
        }
        return Vec2(width, size);
    };
    measure_line_height_ = [](const OverlayTextStyle& style) {
        return std::max(1.0f, style.size * 1.2f);
    };
}

void UiContext::SetLimits(const UiLimits& limits) {
    limits_ = limits;
    limits_.max_nodes_per_document =
        std::max(1u, limits_.max_nodes_per_document);
    limits_.max_tree_depth = std::max(1u, limits_.max_tree_depth);
    limits_.max_draw_commands = std::max(1u, limits_.max_draw_commands);
    limits_.max_layout_size = std::max(1.0f, limits_.max_layout_size);
    cached_draw_list_.SetCommandLimit(limits_.max_draw_commands);
    layout_dirty_ = true;
    paint_dirty_ = true;
}

void UiContext::BeginFrame(float) {
    in_frame_ = true;
    frame_start_ms_ = NowMilliseconds();
    stats_.node_count = static_cast<uint32_t>(tree_.AliveCount());
    stats_.visible_node_count = CountVisibleNodes(tree_, tree_.GetRoot());
    stats_.style_resolved_count = 0;
    stats_.layout_measured_count = 0;
    stats_.layout_arranged_count = 0;
    stats_.painted_node_count = 0;
    stats_.draw_command_count = 0;
    stats_.draw_batch_count = 0;
    stats_.text_layout_count = 0;
    stats_.hit_test_count = 0;
    stats_.style_ms = 0.0f;
    stats_.layout_ms = 0.0f;
    stats_.event_ms = 0.0f;
    stats_.paint_ms = 0.0f;
    stats_.total_ms = 0.0f;
}

void UiContext::EndFrame() {
    FlushMutations();
    if (in_frame_) {
        stats_.node_count = static_cast<uint32_t>(tree_.AliveCount());
        stats_.visible_node_count = CountVisibleNodes(tree_, tree_.GetRoot());
        AddElapsedMilliseconds(stats_.total_ms, frame_start_ms_);
    }
    in_frame_ = false;
}

void UiContext::BeginMutationDeferral() {
    ++mutation_deferral_depth_;
}

void UiContext::EndMutationDeferral() {
    if (mutation_deferral_depth_ == 0) {
        return;
    }
    --mutation_deferral_depth_;
    if (mutation_deferral_depth_ == 0) {
        FlushMutations();
    }
}

void UiContext::EnqueueMutation(std::function<void()> mutation) {
    if (!mutation) {
        return;
    }
    if (mutation_deferral_depth_ == 0 && !flushing_mutations_) {
        mutation();
        return;
    }
    deferred_mutations_.push_back(std::move(mutation));
}

void UiContext::FlushMutations() {
    if (mutation_deferral_depth_ > 0 || flushing_mutations_) {
        return;
    }
    flushing_mutations_ = true;
    while (!deferred_mutations_.empty()) {
        std::vector<std::function<void()>> pending;
        pending.swap(deferred_mutations_);
        for (auto& mutation : pending) {
            if (mutation) {
                mutation();
            }
        }
    }
    flushing_mutations_ = false;
}

NodeId UiContext::Create(WidgetType type, std::string name) {
    NodeId id = tree_.CreateNode(type, std::move(name));
    tree_.MarkDirty(id, DirtyFlags::All);
    style_dirty_ = true;
    layout_dirty_ = true;
    paint_dirty_ = true;
    return id;
}

NodeId UiContext::CreatePanel(std::string name) {
    return Create(WidgetType::Panel, std::move(name));
}

NodeId UiContext::CreateText(std::string name, std::string text) {
    NodeId id = Create(WidgetType::Text, std::move(name));
    SetText(id, text);
    return id;
}

NodeId UiContext::CreateImage(std::string name, TextureHandle texture) {
    NodeId id = Create(WidgetType::Image, std::move(name));
    SetTexture(id, texture);
    return id;
}

NodeId UiContext::CreateButton(std::string name, std::string label) {
    NodeId id = Create(WidgetType::Button, std::move(name));
    if (auto* node = tree_.Get(id)) {
        node->focusable = true;
    }
    if (!label.empty()) {
        NodeId text = CreateText("Label", std::move(label));
        if (UiNode* text_node = tree_.Get(text)) {
            text_node->style.pointer_events = UiPointerEvents::None;
        }
        tree_.AddChild(id, text);
    }
    return id;
}

NodeId UiContext::CreateToggle(std::string name, bool checked) {
    NodeId id = Create(WidgetType::Toggle, std::move(name));
    if (auto* node = tree_.Get(id)) {
        node->focusable = true;
        if (auto* toggle = std::get_if<ToggleData>(&node->data)) {
            toggle->checked = checked;
        }
        tree_.SetState(id, UiStateFlags::Checked, checked);
    }
    return id;
}

NodeId UiContext::CreateSlider(
    std::string name, float value, float min, float max) {
    NodeId id = Create(WidgetType::Slider, std::move(name));
    if (auto* node = tree_.Get(id)) {
        node->focusable = true;
        if (auto* slider = std::get_if<SliderData>(&node->data)) {
            slider->min = std::min(min, max);
            slider->max = std::max(min, max);
            slider->value =
                std::clamp(value, slider->min, slider->max);
        }
    }
    return id;
}

NodeId UiContext::CreateProgressBar(
    std::string name, float value, float min, float max) {
    NodeId id = Create(WidgetType::ProgressBar, std::move(name));
    if (auto* node = tree_.Get(id)) {
        if (auto* progress = std::get_if<ProgressBarData>(&node->data)) {
            progress->min = std::min(min, max);
            progress->max = std::max(min, max);
            progress->value =
                std::clamp(value, progress->min, progress->max);
        }
    }
    return id;
}

NodeId UiContext::CreateInputField(std::string name, std::string text) {
    NodeId id = Create(WidgetType::InputField, std::move(name));
    if (auto* node = tree_.Get(id)) {
        node->focusable = true;
        if (auto* input = std::get_if<InputFieldData>(&node->data)) {
            input->text = SanitizeUtf8(text);
            input->caret_byte_index = input->text.size();
            input->selection_anchor_byte_index = input->caret_byte_index;
            input->has_selection = false;
        }
    }
    return id;
}

NodeId UiContext::CreateScrollView(std::string name) {
    NodeId id = Create(WidgetType::ScrollView, std::move(name));
    if (auto* node = tree_.Get(id)) {
        node->clipping = true;
    }
    return id;
}

NodeId UiContext::CreateListView(
    std::string name, uint32_t item_count, float item_height) {
    NodeId id = Create(WidgetType::ListView, std::move(name));
    if (auto* node = tree_.Get(id)) {
        if (auto* list = std::get_if<ListViewData>(&node->data)) {
            list->item_count = item_count;
            list->item_height = std::max(1.0f, item_height);
        }
    }
    return id;
}

void UiContext::Destroy(NodeId id) {
    if (mutation_deferral_depth_ > 0) {
        EnqueueMutation([this, id]() { DestroyNow(id); });
        return;
    }
    DestroyNow(id);
}

void UiContext::DestroyNow(NodeId id) {
    if (!tree_.IsAlive(id) || id == tree_.GetRoot()) {
        return;
    }
    RemoveBindings(id);
    StopAnimations(id);
    std::erase_if(style_transitions_, [this, id](const RuntimeStyleTransition& item) {
        return IsDescendantOrSelf(tree_, item.node, id);
    });
    std::erase_if(modal_stack_, [this, id](const RuntimeModal& modal) {
        return IsDescendantOrSelf(tree_, modal.root, id) ||
            IsDescendantOrSelf(tree_, modal.previous_focus, id);
    });
    if (IsDescendantOrSelf(tree_, focused_, id)) ClearFocus();
    if (IsDescendantOrSelf(tree_, hovered_, id)) hovered_ = {};
    ClearPointerStateForNode(id);
    std::erase_if(wrapped_text_layouts_, [this, id](const auto& entry) {
        return IsDescendantOrSelf(tree_, entry.second.node, id);
    });
    tree_.DestroyNode(id);
    layout_dirty_ = true;
    paint_dirty_ = true;
}

NodeId UiContext::Find(std::string_view name) const {
    return tree_.FindByName(name);
}

NodeId UiContext::FindByPath(std::string_view path) const {
    return tree_.FindByPath(path);
}

void UiContext::SetVisible(NodeId id, bool visible) {
    if (UiNode* node = tree_.Get(id); node && node->visible != visible) {
        node->visible = visible;
        tree_.MarkDirty(
            id, DirtyFlags::Layout | DirtyFlags::Paint | DirtyFlags::HitTest);
        layout_dirty_ = true;
        paint_dirty_ = true;
    }
}

void UiContext::SetEnabled(NodeId id, bool enabled) {
    if (UiNode* node = tree_.Get(id); node && node->enabled != enabled) {
        node->enabled = enabled;
        tree_.SetState(id, UiStateFlags::Disabled, !enabled);
        tree_.MarkDirty(id, DirtyFlags::Style | DirtyFlags::Paint |
                                DirtyFlags::HitTest);
        style_dirty_ = true;
        paint_dirty_ = true;
    }
}

void UiContext::SetFocusable(NodeId id, bool focusable) {
    if (UiNode* node = tree_.Get(id)) {
        node->focusable = focusable;
    }
}

void UiContext::SetZIndex(NodeId id, int32_t z_index) {
    if (UiNode* node = tree_.Get(id); node && node->z_index != z_index) {
        node->z_index = z_index;
        tree_.MarkDirty(id, DirtyFlags::Paint | DirtyFlags::HitTest);
        paint_dirty_ = true;
    }
}

void UiContext::SetText(NodeId id, std::string_view text) {
    UiNode* node = tree_.Get(id);
    if (!node) {
        return;
    }
    const std::string sanitized = SanitizeUtf8(text);
    if (auto* data = std::get_if<TextData>(&node->data)) {
        if (data->text == sanitized) {
            return;
        }
        data->text = sanitized;
    } else if (auto* input = std::get_if<InputFieldData>(&node->data)) {
        if (input->text == sanitized) {
            if (input->composing || !input->composition_text.empty()) {
                ClearInputComposition(*input);
                tree_.MarkDirty(
                    id, DirtyFlags::Text | DirtyFlags::Layout |
                            DirtyFlags::Paint);
                layout_dirty_ = true;
                paint_dirty_ = true;
            }
            return;
        }
        input->text = sanitized;
        input->caret_byte_index =
            ClampUtf8Boundary(input->text, input->caret_byte_index);
        input->selection_anchor_byte_index = input->caret_byte_index;
        input->has_selection = false;
        ClearInputComposition(*input);
    } else {
        node->data = TextData{sanitized};
        node->type = WidgetType::Text;
    }
    tree_.MarkDirty(id, DirtyFlags::Text | DirtyFlags::Layout |
                            DirtyFlags::Paint);
    layout_dirty_ = true;
    paint_dirty_ = true;
}

std::string UiContext::GetText(NodeId id) const {
    const UiNode* node = tree_.Get(id);
    if (!node) {
        return {};
    }
    if (const auto* data = std::get_if<TextData>(&node->data)) {
        return data->text;
    }
    if (const auto* input = std::get_if<InputFieldData>(&node->data)) {
        return input->text;
    }
    return {};
}

void UiContext::SetTexture(NodeId id, TextureHandle texture) {
    UiNode* node = tree_.Get(id);
    if (!node) {
        return;
    }
    if (auto* data = std::get_if<ImageData>(&node->data)) {
        if (data->texture == texture) {
            return;
        }
        data->texture = texture;
    } else {
        node->data = ImageData{.texture = texture};
        node->type = WidgetType::Image;
    }
    tree_.MarkDirty(id, DirtyFlags::Paint);
    paint_dirty_ = true;
}

void UiContext::SetImageScaleMode(NodeId id, ImageScaleMode scale_mode) {
    if (UiNode* node = tree_.Get(id)) {
        if (auto* data = std::get_if<ImageData>(&node->data)) {
            if (data->scale_mode == scale_mode) {
                return;
            }
            data->scale_mode = scale_mode;
            tree_.MarkDirty(id, DirtyFlags::Paint);
            paint_dirty_ = true;
        }
    }
}

void UiContext::SetImageSourceSize(NodeId id, Vec2 source_size) {
    if (UiNode* node = tree_.Get(id)) {
        if (auto* data = std::get_if<ImageData>(&node->data)) {
            source_size = Max(source_size, Vec2(0.0f));
            if (SameVec2(data->source_size, source_size)) {
                return;
            }
            data->source_size = source_size;
            tree_.MarkDirty(id, DirtyFlags::Paint);
            paint_dirty_ = true;
        }
    }
}

void UiContext::SetLayout(NodeId id, const LayoutStyle& layout) {
    if (UiNode* node = tree_.Get(id)) {
        node->style.layout = layout;
        tree_.MarkDirty(id, DirtyFlags::Layout | DirtyFlags::Paint |
                                DirtyFlags::HitTest);
        style_dirty_ = true;
        layout_dirty_ = true;
        paint_dirty_ = true;
    }
}

void UiContext::SetStyle(NodeId id, const UiStyle& style) {
    if (UiNode* node = tree_.Get(id)) {
        node->style = style;
        tree_.MarkDirty(id, DirtyFlags::Style | DirtyFlags::Layout |
                                DirtyFlags::Paint | DirtyFlags::Text |
                                DirtyFlags::HitTest);
        style_dirty_ = true;
        layout_dirty_ = true;
        paint_dirty_ = true;
    }
}

void UiContext::SetBackgroundColor(NodeId id, const UIColor& color) {
    if (UiNode* node = tree_.Get(id)) {
        node->style.background_color = color;
        tree_.MarkDirty(id, DirtyFlags::Style | DirtyFlags::Paint);
        style_dirty_ = true;
        paint_dirty_ = true;
    }
}

void UiContext::SetTextColor(NodeId id, const UIColor& color) {
    if (UiNode* node = tree_.Get(id)) {
        node->style.text_color = color;
        tree_.MarkDirty(id, DirtyFlags::Style | DirtyFlags::Paint);
        style_dirty_ = true;
        paint_dirty_ = true;
    }
}

void UiContext::SetCommand(NodeId id, std::string command) {
    if (UiNode* node = tree_.Get(id)) {
        if (auto* button = std::get_if<ButtonData>(&node->data)) {
            button->command = std::move(command);
        } else if (auto* toggle = std::get_if<ToggleData>(&node->data)) {
            toggle->command = std::move(command);
        }
    }
}

void UiContext::SetToggleChecked(NodeId id, bool checked) {
    if (UiNode* node = tree_.Get(id)) {
        if (auto* toggle = std::get_if<ToggleData>(&node->data)) {
            if (toggle->checked == checked) {
                return;
            }
            toggle->checked = checked;
            tree_.SetState(id, UiStateFlags::Checked, checked);
            tree_.MarkDirty(id, DirtyFlags::Style | DirtyFlags::Paint);
            style_dirty_ = true;
            paint_dirty_ = true;
        }
    }
}

bool UiContext::GetToggleChecked(NodeId id) const {
    const UiNode* node = tree_.Get(id);
    if (!node) {
        return false;
    }
    if (const auto* toggle = std::get_if<ToggleData>(&node->data)) {
        return toggle->checked;
    }
    return false;
}

void UiContext::SetSliderValue(NodeId id, float value) {
    if (UiNode* node = tree_.Get(id)) {
        if (auto* slider = std::get_if<SliderData>(&node->data)) {
            value = std::clamp(value, slider->min, slider->max);
            if (NearlyEqual(slider->value, value)) {
                return;
            }
            slider->value = value;
            tree_.MarkDirty(id, DirtyFlags::Paint);
            paint_dirty_ = true;
        }
    }
}

float UiContext::GetSliderValue(NodeId id) const {
    const UiNode* node = tree_.Get(id);
    if (!node) {
        return 0.0f;
    }
    if (const auto* slider = std::get_if<SliderData>(&node->data)) {
        return slider->value;
    }
    return 0.0f;
}

void UiContext::SetProgressBarValue(NodeId id, float value) {
    if (UiNode* node = tree_.Get(id)) {
        if (auto* progress = std::get_if<ProgressBarData>(&node->data)) {
            value = std::clamp(value, progress->min, progress->max);
            if (NearlyEqual(progress->value, value)) {
                return;
            }
            progress->value = value;
            tree_.MarkDirty(id, DirtyFlags::Paint);
            paint_dirty_ = true;
        }
    }
}

float UiContext::GetProgressBarValue(NodeId id) const {
    const UiNode* node = tree_.Get(id);
    if (!node) {
        return 0.0f;
    }
    if (const auto* progress = std::get_if<ProgressBarData>(&node->data)) {
        return progress->value;
    }
    return 0.0f;
}

void UiContext::SetScrollOffset(NodeId id, Vec2 offset) {
    UiNode* node = tree_.Get(id);
    if (!node) {
        return;
    }
    if (auto* scroll = std::get_if<ScrollViewData>(&node->data)) {
        const Vec2 clamped = ClampScrollOffset(*node, offset);
        if (SameVec2(scroll->scroll_offset, clamped)) {
            return;
        }
        scroll->scroll_offset = clamped;
        tree_.MarkDirty(id, DirtyFlags::Transform | DirtyFlags::Paint |
                                DirtyFlags::HitTest);
        layout_dirty_ = true;
        paint_dirty_ = true;
    }
}

Vec2 UiContext::GetScrollOffset(NodeId id) const {
    const UiNode* node = tree_.Get(id);
    if (!node) {
        return Vec2(0.0f);
    }
    if (const auto* scroll = std::get_if<ScrollViewData>(&node->data)) {
        return scroll->scroll_offset;
    }
    return Vec2(0.0f);
}

Vec2 UiContext::GetScrollContentSize(NodeId id) const {
    const UiNode* node = tree_.Get(id);
    if (!node) {
        return Vec2(0.0f);
    }
    if (const auto* scroll = std::get_if<ScrollViewData>(&node->data)) {
        return scroll->content_size;
    }
    return Vec2(0.0f);
}

void UiContext::SetListViewItemCount(NodeId id, uint32_t item_count) {
    if (UiNode* node = tree_.Get(id)) {
        if (auto* list = std::get_if<ListViewData>(&node->data)) {
            if (list->item_count == item_count) {
                return;
            }
            list->item_count = item_count;
            tree_.MarkDirty(id, DirtyFlags::Layout | DirtyFlags::Paint |
                                    DirtyFlags::HitTest);
            layout_dirty_ = true;
            paint_dirty_ = true;
        }
    }
}

void UiContext::SetListViewItemHeight(NodeId id, float item_height) {
    if (UiNode* node = tree_.Get(id)) {
        if (auto* list = std::get_if<ListViewData>(&node->data)) {
            item_height = std::max(1.0f, item_height);
            if (NearlyEqual(list->item_height, item_height)) {
                return;
            }
            list->item_height = item_height;
            tree_.MarkDirty(id, DirtyFlags::Layout | DirtyFlags::Paint |
                                    DirtyFlags::HitTest);
            layout_dirty_ = true;
            paint_dirty_ = true;
        }
    }
}

void UiContext::SetListViewItemHeights(
    NodeId id, std::vector<float> item_heights) {
    for (float& height : item_heights) {
        height = SanitizeListItemHeight(height);
    }
    if (UiNode* node = tree_.Get(id)) {
        if (auto* list = std::get_if<ListViewData>(&node->data)) {
            if (list->item_heights == item_heights) {
                return;
            }
            list->item_heights = std::move(item_heights);
            std::fill(
                list->pooled_indices.begin(), list->pooled_indices.end(),
                UINT32_MAX);
            tree_.MarkDirty(id, DirtyFlags::Layout | DirtyFlags::Paint |
                                    DirtyFlags::HitTest);
            layout_dirty_ = true;
            paint_dirty_ = true;
        }
    }
}

void UiContext::SetListViewBindCallback(
    NodeId id, ListViewBindCallback callback) {
    if (UiNode* node = tree_.Get(id)) {
        if (auto* list = std::get_if<ListViewData>(&node->data)) {
            list->bind_item = std::move(callback);
            std::fill(
                list->pooled_indices.begin(), list->pooled_indices.end(),
                UINT32_MAX);
            tree_.MarkDirty(id, DirtyFlags::Layout | DirtyFlags::Paint);
            layout_dirty_ = true;
            paint_dirty_ = true;
        }
    }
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

void UiContext::AddEventHandler(
    NodeId id, UiEventType type, UiEventPhase phase,
    UiEventCallback callback) {
    if (!callback) {
        return;
    }
    if (UiNode* node = tree_.Get(id)) {
        node->handlers.push_back(UiEventHandler{
            .type = type,
            .phase = phase,
            .callback = std::move(callback),
        });
    }
}

void UiContext::SetViewModel(IViewModel* view_model) {
    if (view_model_ == view_model) {
        return;
    }
    view_model_ = view_model;
    for (RuntimeBinding& binding : bindings_) {
        binding.last_version = UINT64_MAX;
    }
    tree_.MarkSubtreeDirty(tree_.GetRoot(), DirtyFlags::Binding |
                               DirtyFlags::Layout | DirtyFlags::Paint);
    layout_dirty_ = true;
    paint_dirty_ = true;
}

BindingId UiContext::AddBinding(const BindingDesc& desc) {
    if (!tree_.IsAlive(desc.node) || desc.path.empty()) {
        return INVALID_BINDING;
    }
    BindingDesc stored = desc;
    BindingId id = next_binding_id_++;
    if (id == INVALID_BINDING) {
        id = next_binding_id_++;
    }
    bindings_.push_back(RuntimeBinding{
        .id = id,
        .desc = std::move(stored),
        .last_version = UINT64_MAX,
    });
    tree_.MarkDirty(desc.node, DirtyFlags::Binding | DirtyFlags::Paint);
    paint_dirty_ = true;
    return id;
}

void UiContext::RemoveBinding(BindingId id) {
    if (id == INVALID_BINDING) {
        return;
    }
    std::erase_if(bindings_, [id](const RuntimeBinding& binding) {
        return binding.id == id;
    });
}

void UiContext::RemoveBindings(NodeId node) {
    if (!node.IsValid()) {
        return;
    }
    std::erase_if(bindings_, [this, node](const RuntimeBinding& binding) {
        return IsDescendantOrSelf(tree_, binding.desc.node, node);
    });
}

AnimationId UiContext::StartTween(const TweenDesc& desc) {
    if (!tree_.IsAlive(desc.node) || std::holds_alternative<std::monostate>(desc.to)) {
        return INVALID_ANIMATION;
    }
    AnimationId id = next_animation_id_++;
    if (id == INVALID_ANIMATION) {
        id = next_animation_id_++;
    }
    VariantValue from = desc.from;
    if (std::holds_alternative<std::monostate>(from)) {
        from = ReadAnimProperty(desc.node, desc.property);
    }
    tweens_.push_back(RuntimeTween{
        .id = id,
        .desc = desc,
        .from = std::move(from),
        .elapsed = 0.0f,
    });
    return id;
}

void UiContext::StopAnimation(AnimationId id) {
    if (id == INVALID_ANIMATION) {
        return;
    }
    std::erase_if(tweens_, [id](const RuntimeTween& tween) {
        return tween.id == id;
    });
}

void UiContext::StopAnimations(NodeId node) {
    if (!node.IsValid()) {
        return;
    }
    std::erase_if(tweens_, [this, node](const RuntimeTween& tween) {
        return IsDescendantOrSelf(tree_, tween.desc.node, node);
    });
}

bool UiContext::HasAnimation(AnimationId id) const {
    if (id == INVALID_ANIMATION) {
        return false;
    }
    return std::any_of(
        tweens_.begin(), tweens_.end(),
        [id](const RuntimeTween& tween) { return tween.id == id; });
}

const LayoutBox* UiContext::GetLayout(NodeId id) const {
    const UiNode* node = tree_.Get(id);
    return node ? &node->layout : nullptr;
}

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

void UiContext::SetViewportSize(Vec2 size) {
    size = Max(size, Vec2(1.0f));
    if (SameVec2(viewport_size_, size)) {
        return;
    }
    viewport_size_ = size;
    tree_.MarkSubtreeDirty(tree_.GetRoot(), DirtyFlags::Layout |
                               DirtyFlags::Paint | DirtyFlags::HitTest);
    layout_dirty_ = true;
    paint_dirty_ = true;
}

void UiContext::SetDpiScale(float scale) {
    scale = std::max(0.01f, scale);
    if (NearlyEqual(dpi_scale_, scale)) {
        return;
    }
    dpi_scale_ = scale;
    tree_.MarkSubtreeDirty(tree_.GetRoot(), DirtyFlags::Style |
                               DirtyFlags::Layout | DirtyFlags::Text |
                               DirtyFlags::Paint);
    style_dirty_ = true;
    layout_dirty_ = true;
    paint_dirty_ = true;
}

void UiContext::SetResourceProvider(IUiResourceProvider* resources) {
    resources_ = resources;
}

TextureHandle UiContext::LoadTexture(std::string_view path) {
    return resources_ ? resources_->LoadTexture(path) : INVALID_TEXTURE;
}

void UiContext::SetTextMeasureCallbacks(
    std::function<Vec2(std::string_view, const OverlayTextStyle&)> measure,
    std::function<float(const OverlayTextStyle&)> line_height,
    OverlayShapedLineMeasure shaped_line) {
    if (measure) {
        measure_text_ = std::move(measure);
    }
    if (line_height) {
        measure_line_height_ = std::move(line_height);
    }
    measure_shaped_line_ = std::move(shaped_line);
    wrapped_text_layouts_.clear();
    tree_.MarkSubtreeDirty(tree_.GetRoot(), DirtyFlags::Text |
                               DirtyFlags::Layout | DirtyFlags::Paint);
    layout_dirty_ = true;
    paint_dirty_ = true;
}

void UiContext::SetClipboardCallbacks(
    std::function<std::string()> read,
    std::function<void(std::string_view)> write) {
    read_clipboard_ = std::move(read);
    write_clipboard_ = std::move(write);
}

std::string UiContext::ReadClipboardText() const {
    return read_clipboard_ ? read_clipboard_() : fallback_clipboard_;
}

void UiContext::WriteClipboardText(std::string_view text) {
    fallback_clipboard_ = std::string(text);
    if (write_clipboard_) {
        write_clipboard_(text);
    }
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

Vec2 UiContext::MeasureFreeContent(const UiNode& node,
                                   Vec2 content_available) {
    Vec2 content_size = Vec2(0.0f);
    for (NodeId child : node.children) {
        UiNode& child_node = tree_.GetChecked(child);
        if (!child_node.visible) {
            continue;
        }
        Vec2 child_size = MeasureNode(child, {content_available});
        const LayoutStyle& child_layout =
            child_node.resolved_style.layout;
        child_size += Vec2(
            HorizontalEdges(child_layout.margin),
            VerticalEdges(child_layout.margin));
        content_size = Max(content_size,
                           child_layout.absolute_position + child_size);
    }
    
    return content_size;
}

Vec2 UiContext::MeasureNode(NodeId id, LayoutConstraints constraints) {
    UiNode& node = tree_.GetChecked(id);
    if (!node.visible) {
        node.layout.measured_size = Vec2(0.0f);
        return node.layout.measured_size;
    }

    const auto constraints_it = cached_constraints_.find(id.index);
    if (!HasFlag(node.dirty, DirtyFlags::Layout) &&
        constraints_it != cached_constraints_.end() &&
        constraints_it->second == constraints) {
        return node.layout.measured_size;
    }

    const ResolvedStyle& style = node.resolved_style;
    const LayoutStyle& layout = style.layout;
    const UiEdges padding = MaxEdges(layout.padding, 0.0f);
    Vec2 content_size = Vec2(0.0f);
    Vec2 content_available =
        Max(constraints.available -
                Vec2(HorizontalEdges(padding), VerticalEdges(padding)),
            Vec2(0.0f));
    // Propagate authored/clamped widths before measuring wrapped children;
    // otherwise a fixed narrow panel measures at the viewport's full width.
    const float resolved_width = ApplyExplicitSize(
        layout, constraints.available, constraints.available).x;
    content_available.x = std::max(
        0.0f, resolved_width - HorizontalEdges(padding));

    if (const auto* list = std::get_if<ListViewData>(&node.data)) {
        content_size = Vec2(
            content_available.x,
            GetListContentHeight(*list));
    } else if (node.type == WidgetType::Text ||
        std::holds_alternative<InputFieldData>(node.data)) {
        content_size = MeasureTextNode(node, content_available.x);
    } else if (node.type == WidgetType::Image) {
        content_size = Vec2(64.0f);
    } else if (layout.mode == LayoutMode::Grid) {
        content_size = MeasureGridContent(node, layout, content_available);
    } else if (IsStackOrFlex(layout.mode)) {
        content_size = MeasureFlexContent(node, layout, content_available);
    } else {
        content_size = MeasureFreeContent(node, content_available);
    }

    Vec2 measured = content_size +
        Vec2(HorizontalEdges(padding), VerticalEdges(padding));
    measured = ApplyExplicitSize(layout, measured, constraints.available);
    measured = ClampLayoutSize(measured, limits_.max_layout_size);
    node.layout.measured_size = measured;
    node.dirty &= ~DirtyFlags::Layout;
    cached_constraints_[id.index] = constraints;
    ++stats_.layout_measured_count;
    return measured;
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

void UiContext::ArrangeScrollView(NodeId id) {
    UiNode& node = tree_.GetChecked(id);
    auto* scroll = std::get_if<ScrollViewData>(&node.data);
    if (!scroll) {
        return;
    }

    const UIRect content = node.layout.content_box;
    const Vec2 viewport_size = RectSizeRetained(content);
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
    scroll->content_size = Max(content_extent, viewport_size);
    const Vec2 clamped = ClampScrollOffset(node, scroll->scroll_offset);
    if (!SameVec2(clamped, scroll->scroll_offset)) {
        scroll->scroll_offset = clamped;
    }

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
    const float default_item_height =
        SanitizeListItemHeight(list->item_height);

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


void UiContext::ArrangePositionedChildren(NodeId id, const UIRect& content,
                                          Vec2 content_size) {
    UiNode& node = tree_.GetChecked(id);
for (NodeId child : node.children) {
    UiNode& child_node = tree_.GetChecked(child);
    if (!child_node.visible) {
        continue;
    }
    const LayoutStyle& child_layout = child_node.resolved_style.layout;
    // Measurement can happen before an anchored parent has its final size.
    // Re-resolve explicit percent/stretch dimensions against the actual
    // arranged content box so nested Flex/Vertical/Grid containers do not
    // accidentally retain root-viewport dimensions.
    Vec2 child_size = ApplyExplicitSize(
        child_layout, child_node.layout.measured_size, content_size);
    Vec2 child_min = content.min + child_layout.absolute_position;
    if (child_layout.mode == LayoutMode::Anchor) {
        const Vec2 anchor_min =
            content.min + content_size * child_layout.anchor.min;
        const Vec2 anchor_max =
            content.min + content_size * child_layout.anchor.max;
        if (!SameVec2(child_layout.anchor.min,
                      child_layout.anchor.max)) {
            child_min = anchor_min + child_layout.anchor.offset_min;
            child_size =
                Max(anchor_max + child_layout.anchor.offset_max -
                        child_min,
                    Vec2(0.0f));
        } else {
            child_min = anchor_min +
                child_layout.absolute_position -
                child_size * child_layout.anchor.pivot;
        }
    }
    ArrangeNode(child, MakeRect(child_min, child_size));
}
}

void UiContext::ArrangeNode(NodeId id, const UIRect& rect) {
    UiNode& node = tree_.GetChecked(id);
    if (!node.visible) {
        return;
    }

    const UIRect clamped_rect = ClampLayoutRect(rect, limits_.max_layout_size);
    const LayoutStyle& layout = node.resolved_style.layout;
    const UiEdges margin = MaxEdges(layout.margin, 0.0f);
    const UiEdges padding = MaxEdges(layout.padding, 0.0f);
    node.layout.margin_box = clamped_rect;
    node.layout.border_box = InsetByEdges(clamped_rect, margin);
    node.layout.padding_box = node.layout.border_box;
    node.layout.content_box = InsetByEdges(node.layout.padding_box, padding);
    ++stats_.layout_arranged_count;

    const UIRect content = node.layout.content_box;
    const Vec2 content_size = RectSizeRetained(content);

    if (std::holds_alternative<ScrollViewData>(node.data)) {
        ArrangeScrollView(id);
        return;
    }
    if (std::holds_alternative<ListViewData>(node.data)) {
        ArrangeListView(id);
        return;
    }

    if (layout.mode == LayoutMode::Grid) {
        ArrangeGridChildren(id, content, content_size, layout);
        return;
    }

    if (IsStackOrFlex(layout.mode)) {
        ArrangeStackChildren(id, content, content_size, layout);
        return;
    }

    ArrangePositionedChildren(id, content, content_size);
}

void UiContext::PaintScrollbars(const UiNode& node, UiDrawList& out) {
    const auto* scroll = std::get_if<ScrollViewData>(&node.data);
    if (!scroll) {
        return;
    }
    const UIColor track = {0.0f, 0.0f, 0.0f, 0.28f};
    const UIColor thumb = {1.0f, 1.0f, 1.0f, 0.38f};

    const ScrollbarGeometry vertical =
        MakeScrollbarGeometry(node, *scroll, ScrollbarAxis::Vertical);
    if (vertical.visible) {
        out.AddRect(vertical.track, track, 2.0f, node.id);
        out.AddRect(vertical.thumb, thumb, 2.0f, node.id);
    }

    const ScrollbarGeometry horizontal =
        MakeScrollbarGeometry(node, *scroll, ScrollbarAxis::Horizontal);
    if (horizontal.visible) {
        out.AddRect(horizontal.track, track, 2.0f, node.id);
        out.AddRect(horizontal.thumb, thumb, 2.0f, node.id);
    }
}

bool UiContext::BeginScrollbarDrag(NodeId id, Vec2 position) {
    UiNode* node = tree_.Get(id);
    if (!node) {
        return false;
    }
    auto* scroll = std::get_if<ScrollViewData>(&node->data);
    if (!scroll) {
        return false;
    }

    auto begin_axis = [&](ScrollbarAxis axis,
                          const ScrollbarGeometry& geometry) {
        if (!geometry.visible || !RectContains(geometry.track, position)) {
            return false;
        }
        scroll->dragging = true;
        scroll->dragging_vertical = axis == ScrollbarAxis::Vertical;
        scroll->dragging_horizontal = axis == ScrollbarAxis::Horizontal;
        if (axis == ScrollbarAxis::Vertical) {
            const float anchor = RectContains(geometry.thumb, position) ?
                position.y - geometry.thumb.min.y :
                RectHeight(geometry.thumb) * 0.5f;
            scroll->drag_thumb_anchor = Vec2(0.0f, anchor);
        } else {
            const float anchor = RectContains(geometry.thumb, position) ?
                position.x - geometry.thumb.min.x :
                RectWidth(geometry.thumb) * 0.5f;
            scroll->drag_thumb_anchor = Vec2(anchor, 0.0f);
        }
        UpdateScrollbarDrag(id, position);
        return true;
    };

    const ScrollbarGeometry vertical =
        MakeScrollbarGeometry(*node, *scroll, ScrollbarAxis::Vertical);
    if (begin_axis(ScrollbarAxis::Vertical, vertical)) {
        return true;
    }
    const ScrollbarGeometry horizontal =
        MakeScrollbarGeometry(*node, *scroll, ScrollbarAxis::Horizontal);
    return begin_axis(ScrollbarAxis::Horizontal, horizontal);
}

bool UiContext::UpdateScrollbarDrag(NodeId id, Vec2 position) {
    UiNode* node = tree_.Get(id);
    if (!node) {
        return false;
    }
    auto* scroll = std::get_if<ScrollViewData>(&node->data);
    if (!scroll || !scroll->dragging) {
        return false;
    }

    Vec2 offset = scroll->scroll_offset;
    if (scroll->dragging_vertical) {
        const ScrollbarGeometry geometry =
            MakeScrollbarGeometry(*node, *scroll, ScrollbarAxis::Vertical);
        if (geometry.visible && geometry.movable_length > 0.0f) {
            const float thumb_min =
                position.y - scroll->drag_thumb_anchor.y;
            const float t = std::clamp(
                (thumb_min - geometry.track.min.y) /
                    geometry.movable_length,
                0.0f, 1.0f);
            offset.y = geometry.max_offset * t;
        }
    }
    if (scroll->dragging_horizontal) {
        const ScrollbarGeometry geometry =
            MakeScrollbarGeometry(*node, *scroll, ScrollbarAxis::Horizontal);
        if (geometry.visible && geometry.movable_length > 0.0f) {
            const float thumb_min =
                position.x - scroll->drag_thumb_anchor.x;
            const float t = std::clamp(
                (thumb_min - geometry.track.min.x) /
                    geometry.movable_length,
                0.0f, 1.0f);
            offset.x = geometry.max_offset * t;
        }
    }

    const Vec2 before = scroll->scroll_offset;
    SetScrollOffset(id, offset);
    return !SameVec2(before, scroll->scroll_offset);
}

void UiContext::EndScrollbarDrag(NodeId id) {
    UiNode* node = tree_.Get(id);
    if (!node) {
        return;
    }
    if (auto* scroll = std::get_if<ScrollViewData>(&node->data)) {
        scroll->dragging = false;
        scroll->dragging_vertical = false;
        scroll->dragging_horizontal = false;
        scroll->drag_thumb_anchor = Vec2(0.0f);
    }
}

bool UiContext::SetSliderValueFromPointer(NodeId id, Vec2 position) {
    UiNode* node = tree_.Get(id);
    if (!node) {
        return false;
    }
    auto* slider = std::get_if<SliderData>(&node->data);
    if (!slider) {
        return false;
    }
    const UIRect rect = node->layout.content_box;
    const float width = std::max(1.0f, RectWidth(rect));
    const float t = std::clamp((position.x - rect.min.x) / width, 0.0f, 1.0f);
    const float old = slider->value;
    slider->value = slider->min + (slider->max - slider->min) * t;
    if (NearlyEqual(old, slider->value)) {
        return false;
    }
    tree_.MarkDirty(id, DirtyFlags::Paint);
    paint_dirty_ = true;
    CommitTwoWayBinding(id, UiProperty::Value, static_cast<double>(slider->value));
    return true;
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

void UiContext::CommitTwoWayBinding(
    NodeId id, UiProperty property, const VariantValue& value,
    BindingUpdateSourceTrigger trigger) {
    if (!view_model_) {
        return;
    }
    for (RuntimeBinding& binding : bindings_) {
        if (binding.desc.node != id ||
            binding.desc.property != property ||
            binding.desc.mode != BindingMode::TwoWay ||
            binding.desc.update_source_trigger != trigger) {
            continue;
        }
        if (view_model_->SetValue(binding.desc.path, value)) {
            binding.last_version = view_model_->GetVersion(binding.desc.path);
        }
    }
}

void UiContext::LayoutIfNeeded() {
    ResolveStylesIfNeeded();
    if (!layout_dirty_ &&
        !HasFlag(tree_.GetChecked(tree_.GetRoot()).dirty, DirtyFlags::Layout)) {
        return;
    }
    ScopedStatsTimer timer(stats_.layout_ms);
    const Vec2 logical_viewport =
        viewport_size_ / std::max(0.01f, dpi_scale_);
    MeasureNode(tree_.GetRoot(), {logical_viewport});
    ArrangeNode(tree_.GetRoot(), {Vec2(0.0f), logical_viewport});
    layout_dirty_ = false;
    paint_dirty_ = true;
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
            const InputSelectionRange selection = GetInputSelection(*input);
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
        if (!geometry.display_text.empty()) {
            OverlayTextStyle text_style = geometry.text_style;
            text_style.color = with_opacity(text_style.color);
            out.AddText(
                node.layout.content_box, geometry.display_text, text_style,
                TextAnchorFromAlign(style.text_align), id);
        }
        if (HasFlag(node.state, UiStateFlags::Focused)) {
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

bool UiContext::ApplyActivationProperty(
    NodeId id, UiProperty property, const VariantValue& value) {
    bool enabled = false;
    if (!VariantToBool(value, &enabled)) {
        return false;
    }
    if (property == UiProperty::Visible) {
        SetVisible(id, enabled);
        return true;
    }
    if (property == UiProperty::Enabled) {
        SetEnabled(id, enabled);
        return true;
    }
    return false;
}

bool UiContext::ApplyTextProperty(
    NodeId id, UiNode* node, const VariantValue& value,
    std::string_view format) {
    const std::string text = FormatBindingValue(format, value);
    if (node->type == WidgetType::Button) {
        for (NodeId child : node->children) {
            const UiNode* child_node = tree_.Get(child);
            if (child_node && child_node->type == WidgetType::Text) {
                SetText(child, text);
                return true;
            }
        }
    }
    SetText(id, text);
    return true;
}

bool UiContext::ApplyTextureProperty(
    NodeId id, const VariantValue& value) {
    if (const auto* path = std::get_if<std::string>(&value)) {
        const TextureHandle texture = LoadTexture(*path);
        if (texture == INVALID_TEXTURE) {
            return false;
        }
        SetTexture(id, texture);
        return true;
    }
    double numeric = 0.0;
    if (!VariantToDouble(value, &numeric) || !std::isfinite(numeric) ||
        numeric < 0.0 || numeric >= 18446744073709551616.0 ||
        std::floor(numeric) != numeric) {
        return false;
    }
    SetTexture(
        id, TextureHandle::FromPacked(static_cast<uint64_t>(numeric)));
    return true;
}

bool UiContext::ApplyStyleProperty(
    NodeId id, UiNode* node, UiProperty property,
    const VariantValue& value) {
    if (property == UiProperty::Opacity) {
        double opacity = 0.0;
        if (!VariantToDouble(value, &opacity)) {
            return false;
        }
        node->style.opacity = std::clamp(
            static_cast<float>(opacity), 0.0f, 1.0f);
        tree_.MarkDirty(id, DirtyFlags::Style | DirtyFlags::Paint);
        style_dirty_ = true;
        paint_dirty_ = true;
        return true;
    }
    if (property == UiProperty::BackgroundColor ||
        property == UiProperty::TextColor) {
        UIColor color;
        if (!VariantToColor(value, &color)) {
            return false;
        }
        if (property == UiProperty::BackgroundColor) {
            SetBackgroundColor(id, color);
        } else {
            SetTextColor(id, color);
        }
        return true;
    }
    if (property == UiProperty::Width || property == UiProperty::Height) {
        double number = 0.0;
        if (!VariantToDouble(value, &number)) {
            return false;
        }
        LayoutStyle layout = node->style.layout;
        if (property == UiProperty::Width) {
            layout.width = UiLength::Px(static_cast<float>(number));
        } else {
            layout.height = UiLength::Px(static_cast<float>(number));
        }
        SetLayout(id, layout);
        return true;
    }
    if (property == UiProperty::Position) {
        Vec2 position;
        if (!VariantToVec2(value, &position)) {
            return false;
        }
        LayoutStyle layout = node->style.layout;
        layout.absolute_position = position;
        SetLayout(id, layout);
        return true;
    }
    return false;
}

bool UiContext::ApplyValueProperty(
    NodeId id, UiNode* node, UiProperty property,
    const VariantValue& value) {
    if (property == UiProperty::Value) {
        double numeric = 0.0;
        if (!VariantToDouble(value, &numeric)) {
            return false;
        }
        if (auto* slider = std::get_if<SliderData>(&node->data)) {
            slider->value = std::clamp(
                static_cast<float>(numeric), slider->min, slider->max);
            tree_.MarkDirty(id, DirtyFlags::Paint);
            paint_dirty_ = true;
            return true;
        }
        if (auto* progress =
                std::get_if<ProgressBarData>(&node->data)) {
            progress->value = std::clamp(
                static_cast<float>(numeric), progress->min,
                progress->max);
            tree_.MarkDirty(id, DirtyFlags::Paint);
            paint_dirty_ = true;
            return true;
        }
        return false;
    }
    if (property == UiProperty::Checked) {
        bool checked = false;
        if (!VariantToBool(value, &checked)) {
            return false;
        }
        if (auto* toggle = std::get_if<ToggleData>(&node->data)) {
            toggle->checked = checked;
            tree_.SetState(id, UiStateFlags::Checked, checked);
            tree_.MarkDirty(id, DirtyFlags::Style | DirtyFlags::Paint);
            style_dirty_ = true;
            paint_dirty_ = true;
            return true;
        }
    }
    return false;
}

bool UiContext::ApplyPropertyValue(
    NodeId id, UiProperty property, const VariantValue& value,
    std::string_view format) {
    UiNode* node = tree_.Get(id);
    if (!node) {
        return false;
    }
    switch (property) {
        case UiProperty::Visible:
        case UiProperty::Enabled:
            return ApplyActivationProperty(id, property, value);
        case UiProperty::Text:
            return ApplyTextProperty(id, node, value, format);
        case UiProperty::Texture:
            return ApplyTextureProperty(id, value);
        case UiProperty::Opacity:
        case UiProperty::BackgroundColor:
        case UiProperty::TextColor:
        case UiProperty::Width:
        case UiProperty::Height:
        case UiProperty::Position:
            return ApplyStyleProperty(id, node, property, value);
        case UiProperty::Value:
        case UiProperty::Checked:
            return ApplyValueProperty(id, node, property, value);
    }
    return false;
}


VariantValue UiContext::ReadAnimProperty(
    NodeId id, AnimProperty property) const {
    const UiNode* node = tree_.Get(id);
    if (!node) {
        return {};
    }
    switch (property) {
        case AnimProperty::Opacity:
            return static_cast<double>(node->style.opacity);
        case AnimProperty::PositionX:
            return static_cast<double>(node->style.layout.absolute_position.x);
        case AnimProperty::PositionY:
            return static_cast<double>(node->style.layout.absolute_position.y);
        case AnimProperty::Width:
            if (node->style.layout.width.unit == LengthUnit::Px) {
                return static_cast<double>(node->style.layout.width.value);
            }
            return static_cast<double>(RectWidth(node->layout.border_box));
        case AnimProperty::Height:
            if (node->style.layout.height.unit == LengthUnit::Px) {
                return static_cast<double>(node->style.layout.height.value);
            }
            return static_cast<double>(RectHeight(node->layout.border_box));
        case AnimProperty::BackgroundColor:
            return node->style.background_color;
        case AnimProperty::TextColor:
            return node->style.text_color;
    }
    return {};
}

bool UiContext::ApplyAnimProperty(
    NodeId id, AnimProperty property, const VariantValue& value) {
    UiNode* node = tree_.Get(id);
    if (!node) {
        return false;
    }
    switch (property) {
        case AnimProperty::Opacity: {
            double opacity = 0.0;
            if (!VariantToDouble(value, &opacity)) {
                return false;
            }
            node->style.opacity = std::clamp(
                static_cast<float>(opacity), 0.0f, 1.0f);
            tree_.MarkDirty(id, DirtyFlags::Style | DirtyFlags::Paint);
            style_dirty_ = true;
            paint_dirty_ = true;
            return true;
        }
        case AnimProperty::PositionX:
        case AnimProperty::PositionY: {
            double position = 0.0;
            if (!VariantToDouble(value, &position)) {
                return false;
            }
            LayoutStyle layout = node->style.layout;
            if (property == AnimProperty::PositionX) {
                layout.absolute_position.x = static_cast<float>(position);
            } else {
                layout.absolute_position.y = static_cast<float>(position);
            }
            node->style.layout = layout;
            tree_.MarkDirty(id, DirtyFlags::Transform | DirtyFlags::Layout |
                                    DirtyFlags::Paint | DirtyFlags::HitTest);
            style_dirty_ = true;
            layout_dirty_ = true;
            paint_dirty_ = true;
            return true;
        }
        case AnimProperty::Width:
        case AnimProperty::Height: {
            double size = 0.0;
            if (!VariantToDouble(value, &size)) {
                return false;
            }
            LayoutStyle layout = node->style.layout;
            if (property == AnimProperty::Width) {
                layout.width = UiLength::Px(static_cast<float>(size));
            } else {
                layout.height = UiLength::Px(static_cast<float>(size));
            }
            node->style.layout = layout;
            tree_.MarkDirty(id, DirtyFlags::Layout | DirtyFlags::Paint |
                                    DirtyFlags::HitTest);
            style_dirty_ = true;
            layout_dirty_ = true;
            paint_dirty_ = true;
            return true;
        }
        case AnimProperty::BackgroundColor: {
            UIColor color;
            if (!VariantToColor(value, &color)) {
                return false;
            }
            node->style.background_color = color;
            tree_.MarkDirty(id, DirtyFlags::Style | DirtyFlags::Paint);
            style_dirty_ = true;
            paint_dirty_ = true;
            return true;
        }
        case AnimProperty::TextColor: {
            UIColor color;
            if (!VariantToColor(value, &color)) {
                return false;
            }
            node->style.text_color = color;
            tree_.MarkDirty(id, DirtyFlags::Style | DirtyFlags::Paint);
            style_dirty_ = true;
            paint_dirty_ = true;
            return true;
        }
    }
    return false;
}

void UiContext::UpdateBindings() {
    if (bindings_.empty()) {
        return;
    }
    if (!view_model_) {
        for (RuntimeBinding& binding : bindings_) {
            binding.last_version = UINT64_MAX;
        }
        return;
    }
    std::erase_if(bindings_, [this](const RuntimeBinding& binding) {
        return !tree_.IsAlive(binding.desc.node);
    });
    for (RuntimeBinding& binding : bindings_) {
        const uint64_t version = view_model_->GetVersion(binding.desc.path);
        if (version == binding.last_version) {
            continue;
        }
        VariantValue value;
        if (view_model_->GetValue(binding.desc.path, value)) {
            ApplyPropertyValue(
                binding.desc.node, binding.desc.property, value,
                binding.desc.format);
            binding.last_version = version;
        }
    }
}

void UiContext::UpdateAnimations(float dt) {
    if (tweens_.empty()) {
        return;
    }
    dt = std::max(0.0f, dt);
    for (RuntimeTween& tween : tweens_) {
        if (!tree_.IsAlive(tween.desc.node)) {
            tween.elapsed = std::numeric_limits<float>::infinity();
            continue;
        }
        tween.elapsed += dt;
        const float local_time = tween.elapsed - std::max(0.0f, tween.desc.delay);
        if (local_time < 0.0f) {
            continue;
        }
        const float duration = std::max(0.0f, tween.desc.duration);
        const float raw_t = duration <= 0.0f ? 1.0f : local_time / duration;
        const float t = EaseValue(tween.desc.ease, raw_t);
        const VariantValue value =
            InterpolateVariant(tween.from, tween.desc.to, t);
        ApplyAnimProperty(tween.desc.node, tween.desc.property, value);
    }
    std::erase_if(tweens_, [](const RuntimeTween& tween) {
        if (!std::isfinite(tween.elapsed)) {
            return true;
        }
        const float local_time = tween.elapsed - std::max(0.0f, tween.desc.delay);
        return local_time >= std::max(0.0f, tween.desc.duration);
    });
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

void UiContext::Update(float dt) {
    UpdateBindings();
    UpdateAnimations(dt);
    ResolveStylesIfNeeded();
    UpdateStyleTransitions(dt);
    LayoutIfNeeded();
}

NodeId UiContext::HitTestNode(NodeId id, Vec2 position) {
    if (!tree_.IsAlive(id)) {
        return {};
    }
    ++stats_.hit_test_count;
    const UiNode& node = tree_.GetChecked(id);
    if (!node.visible || !node.enabled ||
        !RectContains(node.layout.border_box, position)) {
        return {};
    }

    const bool self_hit_testable =
        node.resolved_style.pointer_events != UiPointerEvents::None;

    if (self_hit_testable) {
        if (const auto* scroll = std::get_if<ScrollViewData>(&node.data)) {
            const ScrollbarGeometry vertical =
                MakeScrollbarGeometry(node, *scroll, ScrollbarAxis::Vertical);
            if (vertical.visible && RectContains(vertical.track, position)) {
                return id;
            }
            const ScrollbarGeometry horizontal =
                MakeScrollbarGeometry(
                    node, *scroll, ScrollbarAxis::Horizontal);
            if (horizontal.visible &&
                RectContains(horizontal.track, position)) {
                return id;
            }
        }
    }

    std::vector<NodeId> children = node.children;
    std::stable_sort(
        children.begin(), children.end(),
        [this](NodeId lhs, NodeId rhs) {
            const UiNode& left = tree_.GetChecked(lhs);
            const UiNode& right = tree_.GetChecked(rhs);
            if (left.z_index == right.z_index) {
                return lhs.index < rhs.index;
            }
            return left.z_index < right.z_index;
        });
    for (auto it = children.rbegin(); it != children.rend(); ++it) {
        if (NodeId hit = HitTestNode(*it, position); hit.IsValid()) {
            return hit;
        }
    }

    if (!self_hit_testable) {
        return {};
    }
    if (node.type == WidgetType::Text &&
        style_rules_.empty() &&
        node.resolved_style.background_color.a <= 0.0f) {
        return {};
    }
    return id;
}

NodeId UiContext::HitTest(Vec2 position) {
    LayoutIfNeeded();
    const NodeId modal = GetTopModalRoot();
    last_hit_test_ = HitTestNode(modal.IsValid() ? modal : tree_.GetRoot(), position);
    return last_hit_test_;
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
    constexpr NavigationDirection kDebugDirections[] = {
        NavigationDirection::Up,
        NavigationDirection::Down,
        NavigationDirection::Left,
        NavigationDirection::Right,
        NavigationDirection::Next,
        NavigationDirection::Previous,
    };

    std::function<void(NodeId, uint32_t)> visit =
        [&](NodeId id, uint32_t depth) {
            if (!tree_.IsAlive(id)) {
                return;
            }
            const UiNode& node = tree_.GetChecked(id);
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
            if (const auto* list = std::get_if<ListViewData>(&node.data)) {
                inspector_node.list_item_count = list->item_count;
                inspector_node.list_first_visible_index =
                    list->first_visible_index;
                inspector_node.list_visible_count = list->visible_count;
                inspector_node.list_pooled_count =
                    static_cast<uint32_t>(list->pooled_items.size());
                inspector_node.list_variable_item_heights =
                    !list->item_heights.empty();
                inspector_node.list_items.reserve(list->pooled_items.size());
                for (size_t i = 0; i < list->pooled_items.size(); ++i) {
                    NodeId item = list->pooled_items[i];
                    const UiNode* item_node = tree_.Get(item);
                    const uint32_t item_index =
                        i < list->pooled_indices.size() ?
                            list->pooled_indices[i] : UINT32_MAX;
                    inspector_node.list_items.push_back(UiInspectorListItem{
                        .node = item,
                        .item_index = item_index,
                        .rect = item_node ? item_node->layout.border_box :
                            UIRect{},
                        .visible = item_node ? item_node->visible : false,
                    });
                }
            }
            if (node.focusable &&
                node.navigation.mode != NavigationMode::None) {
                inspector_node.navigation_links.reserve(
                    sizeof(kDebugDirections) / sizeof(kDebugDirections[0]));
                for (NavigationDirection direction : kDebugDirections) {
                    const NodeId explicit_target =
                        ResolveExplicitNavigation(id, direction);
                    const NodeId target = explicit_target.IsValid() ?
                        explicit_target :
                        ResolveAutomaticNavigation(id, direction, focusables);
                    if (target.IsValid() && target != id) {
                        inspector_node.navigation_links.push_back(
                            UiInspectorNavigationLink{
                                .direction = direction,
                                .target = target,
                                .explicit_link = explicit_target.IsValid(),
                            });
                    }
                }
            }
            snapshot.nodes.push_back(std::move(inspector_node));
            for (NodeId child : node.children) {
                visit(child, depth + 1);
            }
        };
    visit(tree_.GetRoot(), 0);
    return snapshot;
}

std::vector<NodeId> UiContext::BuildPath(NodeId target) const {
    std::vector<NodeId> path;
    NodeId current = target;
    while (tree_.IsAlive(current)) {
        path.push_back(current);
        current = tree_.GetChecked(current).parent;
    }
    std::reverse(path.begin(), path.end());
    return path;
}

void UiContext::DispatchToPath(
    UiEvent& event, const std::vector<NodeId>& path,
    UiEventPhase phase) {
    if (path.empty()) {
        return;
    }
    if (phase == UiEventPhase::Capture) {
        for (size_t i = 0; i + 1 < path.size(); ++i) {
            if (!tree_.IsAlive(path[i])) {
                continue;
            }
            event.current_target = path[i];
            event.phase = phase;
            const UiNode& node = tree_.GetChecked(path[i]);
            std::vector<UiEventHandler> handlers;
            for (const UiEventHandler& handler : node.handlers) {
                if (handler.type == event.type && handler.phase == phase) {
                    handlers.push_back(handler);
                }
            }
            for (const UiEventHandler& handler : handlers) {
                if (!tree_.IsAlive(path[i])) {
                    return;
                }
                if (handler.callback) {
                    handler.callback(event);
                    if (event.stop_propagation) {
                        return;
                    }
                }
            }
        }
        return;
    }
    if (phase == UiEventPhase::Target) {
        NodeId target = path.back();
        if (!tree_.IsAlive(target)) {
            return;
        }
        event.current_target = target;
        event.phase = phase;
        const UiNode& node = tree_.GetChecked(target);
        std::vector<UiEventHandler> handlers;
        for (const UiEventHandler& handler : node.handlers) {
            if (handler.type == event.type && handler.phase == phase) {
                handlers.push_back(handler);
            }
        }
        for (const UiEventHandler& handler : handlers) {
            if (!tree_.IsAlive(target)) {
                return;
            }
            if (handler.callback) {
                handler.callback(event);
                if (event.stop_propagation) {
                    return;
                }
            }
        }
        return;
    }
    for (auto it = path.rbegin() + 1; it != path.rend(); ++it) {
        if (!tree_.IsAlive(*it)) {
            continue;
        }
        event.current_target = *it;
        event.phase = phase;
        const UiNode& node = tree_.GetChecked(*it);
        std::vector<UiEventHandler> handlers;
        for (const UiEventHandler& handler : node.handlers) {
            if (handler.type == event.type && handler.phase == phase) {
                handlers.push_back(handler);
            }
        }
        for (const UiEventHandler& handler : handlers) {
            if (!tree_.IsAlive(*it)) {
                return;
            }
            if (handler.callback) {
                handler.callback(event);
                if (event.stop_propagation) {
                    return;
                }
            }
        }
    }
}

void UiContext::DispatchEvent(UiEvent& event) {
    BeginMutationDeferral();
    const std::vector<NodeId> path = BuildPath(event.target);
    DispatchToPath(event, path, UiEventPhase::Capture);
    if (!event.stop_propagation) {
        DispatchToPath(event, path, UiEventPhase::Target);
    }
    if (!event.stop_propagation) {
        DispatchToPath(event, path, UiEventPhase::Bubble);
    }
    EndMutationDeferral();
}

NodeId UiContext::GetPointerCapture(uint32_t pointer_id) const {
    const auto it = pointer_captures_.find(pointer_id);
    if (it == pointer_captures_.end() || !tree_.IsAlive(it->second)) {
        return {};
    }
    return it->second;
}

NodeId UiContext::GetPointerPressed(uint32_t pointer_id) const {
    const auto it = pointer_pressed_.find(pointer_id);
    if (it == pointer_pressed_.end() || !tree_.IsAlive(it->second)) {
        return {};
    }
    return it->second;
}

void UiContext::CapturePointer(uint32_t pointer_id, NodeId id) {
    if (!tree_.IsAlive(id)) {
        pointer_captures_.erase(pointer_id);
        RefreshPointerDebugState();
        return;
    }
    pointer_captures_[pointer_id] = id;
    captured_ = id;
}

void UiContext::ReleasePointerCapture(uint32_t pointer_id) {
    pointer_captures_.erase(pointer_id);
    RefreshPointerDebugState();
}

void UiContext::PressPointer(uint32_t pointer_id, NodeId id) {
    if (!tree_.IsAlive(id)) {
        pointer_pressed_.erase(pointer_id);
        RefreshPointerDebugState();
        return;
    }
    pointer_pressed_[pointer_id] = id;
    pressed_ = id;
    SetPressed(id, true);
}

NodeId UiContext::ReleasePointerPressed(uint32_t pointer_id) {
    const NodeId id = GetPointerPressed(pointer_id);
    pointer_pressed_.erase(pointer_id);
    if (tree_.IsAlive(id) && !HasPressedPointer(id)) {
        SetPressed(id, false);
    }
    RefreshPointerDebugState();
    return id;
}

bool UiContext::HasPressedPointer(NodeId id) const {
    if (!tree_.IsAlive(id)) {
        return false;
    }
    return std::any_of(
        pointer_pressed_.begin(), pointer_pressed_.end(),
        [this, id](const auto& entry) {
            return entry.second == id && tree_.IsAlive(entry.second);
        });
}

void UiContext::ClearPointerStateForNode(NodeId id) {
    if (!tree_.IsAlive(id)) {
        return;
    }
    std::vector<NodeId> released_pressed;
    std::erase_if(
        pointer_pressed_, [this, id, &released_pressed](const auto& entry) {
            if (!tree_.IsAlive(entry.second) ||
                IsDescendantOrSelf(tree_, entry.second, id)) {
                if (tree_.IsAlive(entry.second)) {
                    released_pressed.push_back(entry.second);
                }
                return true;
            }
            return false;
        });
    std::erase_if(
        pointer_captures_, [this, id](const auto& entry) {
            return !tree_.IsAlive(entry.second) ||
                IsDescendantOrSelf(tree_, entry.second, id);
        });
    for (NodeId pressed_node : released_pressed) {
        if (tree_.IsAlive(pressed_node) &&
            !HasPressedPointer(pressed_node)) {
            SetPressed(pressed_node, false);
        }
    }
    RefreshPointerDebugState();
}

void UiContext::RefreshPointerDebugState() {
    std::erase_if(pointer_pressed_, [this](const auto& entry) {
        return !tree_.IsAlive(entry.second);
    });
    std::erase_if(pointer_captures_, [this](const auto& entry) {
        return !tree_.IsAlive(entry.second);
    });

    if (!tree_.IsAlive(pressed_) ||
        std::none_of(
            pointer_pressed_.begin(), pointer_pressed_.end(),
            [this](const auto& entry) {
                return entry.second == pressed_ &&
                    tree_.IsAlive(entry.second);
            })) {
        pressed_ = pointer_pressed_.empty() ?
            NodeId{} : pointer_pressed_.begin()->second;
    }
    if (!tree_.IsAlive(captured_) ||
        std::none_of(
            pointer_captures_.begin(), pointer_captures_.end(),
            [this](const auto& entry) {
                return entry.second == captured_ &&
                    tree_.IsAlive(entry.second);
            })) {
        captured_ = pointer_captures_.empty() ?
            NodeId{} : pointer_captures_.begin()->second;
    }
}

void UiContext::SetHover(NodeId id, const UiPointerEvent& event) {
    if (id == hovered_) {
        return;
    }
    if (tree_.IsAlive(hovered_)) {
        tree_.SetState(hovered_, UiStateFlags::Hover, false);
        UiEvent leave{
            .type = UiEventType::PointerLeave,
            .target = hovered_,
            .pointer = event,
        };
        DispatchEvent(leave);
    }
    hovered_ = id;
    if (tree_.IsAlive(hovered_)) {
        tree_.SetState(hovered_, UiStateFlags::Hover, true);
        UiEvent enter{
            .type = UiEventType::PointerEnter,
            .target = hovered_,
            .pointer = event,
        };
        DispatchEvent(enter);
    }
    style_dirty_ = true;
    paint_dirty_ = true;
}

void UiContext::SetPressed(NodeId id, bool pressed) {
    if (tree_.IsAlive(id)) {
        tree_.SetState(id, UiStateFlags::Pressed, pressed);
        style_dirty_ = true;
        paint_dirty_ = true;
    }
}

void UiContext::SetFocused(NodeId id) {
    if (!tree_.IsAlive(id) || focused_ == id || !IsAllowedByModal(id)) {
        return;
    }
    ClearFocus();
    focused_ = id;
    tree_.SetState(id, UiStateFlags::Focused, true);
    EnsureFocusedVisible(id);
    UiEvent event{.type = UiEventType::Focus, .target = id};
    DispatchEvent(event);
    style_dirty_ = true;
    paint_dirty_ = true;
}

void UiContext::ClearFocus() {
    if (!tree_.IsAlive(focused_)) {
        focused_ = {};
        return;
    }
    NodeId old = focused_;
    if (UiNode* node = tree_.Get(old)) {
        if (auto* input = std::get_if<InputFieldData>(&node->data)) {
            const bool had_composition =
                input->composing || !input->composition_text.empty();
            ClearInputComposition(*input);
            if (had_composition) {
                tree_.MarkDirty(old, DirtyFlags::Text | DirtyFlags::Paint);
            }
            CommitTwoWayBinding(
                old, UiProperty::Text, std::string(input->text),
                BindingUpdateSourceTrigger::OnCommit);
        }
    }
    focused_ = {};
    tree_.SetState(old, UiStateFlags::Focused, false);
    UiEvent event{.type = UiEventType::Blur, .target = old};
    DispatchEvent(event);
    style_dirty_ = true;
    paint_dirty_ = true;
}

void UiContext::SetNavigation(
    NodeId id, const NavigationConfig& navigation) {
    if (UiNode* node = tree_.Get(id)) {
        node->navigation = navigation;
    }
}

const NavigationConfig* UiContext::GetNavigation(NodeId id) const {
    const UiNode* node = tree_.Get(id);
    return node ? &node->navigation : nullptr;
}

NodeId UiContext::GetTopModalRoot() const {
    for (auto it = modal_stack_.rbegin(); it != modal_stack_.rend(); ++it) {
        if (tree_.IsAlive(it->root)) {
            return it->root;
        }
    }
    return {};
}

NodeId UiContext::GetTopModal() const {
    return GetTopModalRoot();
}

bool UiContext::IsAllowedByModal(NodeId id) const {
    const NodeId modal = GetTopModalRoot();
    return !modal.IsValid() || IsDescendantOrSelf(tree_, id, modal);
}

void UiContext::PushModal(NodeId modal_root) {
    if (!tree_.IsAlive(modal_root)) {
        return;
    }
    std::erase_if(modal_stack_, [modal_root](const RuntimeModal& modal) {
        return modal.root == modal_root;
    });
    modal_stack_.push_back(RuntimeModal{
        .root = modal_root,
        .previous_focus = focused_,
    });
    if (tree_.IsAlive(focused_) && !IsAllowedByModal(focused_)) {
        ClearFocus();
    }
}

bool UiContext::PopModal(NodeId modal_root) {
    if (modal_stack_.empty()) {
        return false;
    }
    auto it = modal_stack_.end();
    if (modal_root.IsValid()) {
        it = std::find_if(
            modal_stack_.begin(), modal_stack_.end(),
            [modal_root](const RuntimeModal& modal) {
                return modal.root == modal_root;
            });
        if (it == modal_stack_.end()) {
            return false;
        }
    } else {
        it = modal_stack_.end() - 1;
        while (it != modal_stack_.begin() && !tree_.IsAlive(it->root)) {
            --it;
        }
        if (!tree_.IsAlive(it->root)) {
            modal_stack_.clear();
            return false;
        }
    }

    const RuntimeModal modal = *it;
    modal_stack_.erase(it);
    if (tree_.IsAlive(focused_) &&
        IsDescendantOrSelf(tree_, focused_, modal.root)) {
        ClearFocus();
    }
    if (tree_.IsAlive(modal.previous_focus) &&
        IsAllowedByModal(modal.previous_focus)) {
        SetFocused(modal.previous_focus);
    }
    return true;
}

void UiContext::SetTransitions(
    NodeId id, std::vector<UiTransitionDesc> transitions) {
    if (UiNode* node = tree_.Get(id)) {
        node->transitions = std::move(transitions);
    }
}

void UiContext::CollectFocusable(
    NodeId id, std::vector<NodeId>& out) const {
    if (!tree_.IsAlive(id)) {
        return;
    }
    const UiNode& node = tree_.GetChecked(id);
    if (!node.visible || !node.enabled) {
        return;
    }
    if (node.focusable && node.navigation.mode != NavigationMode::None) {
        out.push_back(id);
    }
    for (NodeId child : node.children) {
        CollectFocusable(child, out);
    }
}

NodeId UiContext::ResolveExplicitNavigation(
    NodeId current, NavigationDirection direction) const {
    const UiNode* node = tree_.Get(current);
    if (!node) {
        return {};
    }
    NodeId target = {};
    switch (direction) {
        case NavigationDirection::Up:
            target = node->navigation.up;
            break;
        case NavigationDirection::Down:
            target = node->navigation.down;
            break;
        case NavigationDirection::Left:
            target = node->navigation.left;
            break;
        case NavigationDirection::Right:
            target = node->navigation.right;
            break;
        case NavigationDirection::Next:
            target = node->navigation.next;
            break;
        case NavigationDirection::Previous:
            target = node->navigation.previous;
            break;
        case NavigationDirection::Submit:
        case NavigationDirection::Cancel:
        default:
            return {};
    }
    const UiNode* target_node = tree_.Get(target);
    if (!target_node || !target_node->visible || !target_node->enabled ||
        !target_node->focusable || !IsAllowedByModal(target)) {
        return {};
    }
    return target;
}

NodeId UiContext::ResolveAutomaticNavigation(
    NodeId current, NavigationDirection direction,
    const std::vector<NodeId>& focusables) const {
    if (focusables.empty()) {
        return {};
    }
    if (!tree_.IsAlive(current)) {
        return focusables.front();
    }
    const auto current_it =
        std::find(focusables.begin(), focusables.end(), current);
    if (direction == NavigationDirection::Next ||
        direction == NavigationDirection::Previous) {
        if (current_it == focusables.end()) {
            return focusables.front();
        }
        const ptrdiff_t index =
            std::distance(focusables.begin(), current_it);
        const ptrdiff_t count = static_cast<ptrdiff_t>(focusables.size());
        const ptrdiff_t next = direction == NavigationDirection::Next ?
            (index + 1) % count : (index + count - 1) % count;
        return focusables[static_cast<size_t>(next)];
    }

    Vec2 axis(0.0f);
    switch (direction) {
        case NavigationDirection::Up:
            axis = Vec2(0.0f, -1.0f);
            break;
        case NavigationDirection::Down:
            axis = Vec2(0.0f, 1.0f);
            break;
        case NavigationDirection::Left:
            axis = Vec2(-1.0f, 0.0f);
            break;
        case NavigationDirection::Right:
            axis = Vec2(1.0f, 0.0f);
            break;
        default:
            return {};
    }

    const UIRect current_rect = tree_.GetChecked(current).layout.border_box;
    const Vec2 current_center =
        (current_rect.min + current_rect.max) * 0.5f;
    NodeId best = {};
    float best_score = std::numeric_limits<float>::max();
    for (NodeId candidate : focusables) {
        if (candidate == current) {
            continue;
        }
        const UIRect rect = tree_.GetChecked(candidate).layout.border_box;
        const Vec2 center = (rect.min + rect.max) * 0.5f;
        const Vec2 delta = center - current_center;
        const float along = Dot(delta, axis);
        if (along <= 0.0001f) {
            continue;
        }
        const float distance = std::max(0.0001f, Length(delta));
        const float cross = std::abs(axis.x * delta.y - axis.y * delta.x);
        const float angle_penalty = cross / distance;
        const float score = angle_penalty * 10000.0f + distance;
        if (score < best_score) {
            best_score = score;
            best = candidate;
        }
    }
    return best;
}

void UiContext::EnsureFocusedVisible(NodeId id) {
    if (!tree_.IsAlive(id)) {
        return;
    }
    NodeId scroll_id = tree_.GetChecked(id).parent;
    while (tree_.IsAlive(scroll_id)) {
        UiNode& scroll_node = tree_.GetChecked(scroll_id);
        auto* scroll = std::get_if<ScrollViewData>(&scroll_node.data);
        if (scroll) {
            const UIRect viewport = scroll_node.layout.content_box;
            const UIRect item = tree_.GetChecked(id).layout.border_box;
            Vec2 offset = scroll->scroll_offset;
            if (item.min.y < viewport.min.y) {
                offset.y -= viewport.min.y - item.min.y;
            } else if (item.max.y > viewport.max.y) {
                offset.y += item.max.y - viewport.max.y;
            }
            if (item.min.x < viewport.min.x) {
                offset.x -= viewport.min.x - item.min.x;
            } else if (item.max.x > viewport.max.x) {
                offset.x += item.max.x - viewport.max.x;
            }
            SetScrollOffset(scroll_id, offset);
        }
        scroll_id = scroll_node.parent;
    }
}

bool UiContext::MoveFocus(NavigationDirection direction) {
    LayoutIfNeeded();
    std::vector<NodeId> focusables;
    const NodeId modal = GetTopModalRoot();
    CollectFocusable(modal.IsValid() ? modal : tree_.GetRoot(), focusables);
    if (focusables.empty()) {
        return false;
    }
    if (!tree_.IsAlive(focused_) || !IsAllowedByModal(focused_)) {
        SetFocused(focusables.front());
        return true;
    }

    NodeId target = ResolveExplicitNavigation(focused_, direction);
    if (!target.IsValid()) {
        target = ResolveAutomaticNavigation(focused_, direction, focusables);
    }
    if (!tree_.IsAlive(target) || target == focused_) {
        return false;
    }
    SetFocused(target);
    return true;
}

bool UiContext::SubmitFocused(const UiNavigationEvent& navigation) {
    const NodeId target = focused_;
    if (!tree_.IsAlive(target) || !IsAllowedByModal(target) ||
        !IsEffectivelyVisibleAndEnabled(tree_, target)) {
        return false;
    }
    UiEvent submit{
        .type = UiEventType::NavigationSubmit,
        .target = target,
        .navigation = navigation,
    };
    DispatchEvent(submit);
    if (focused_ != target || !tree_.IsAlive(target) ||
        !IsAllowedByModal(target) ||
        !IsEffectivelyVisibleAndEnabled(tree_, target)) {
        return true;
    }

    UiNode& node = tree_.GetChecked(target);
    if (!node.enabled) {
        return true;
    }
    if (auto* button = std::get_if<ButtonData>(&node.data)) {
        UiEvent click{
            .type = UiEventType::Click,
            .target = target,
            .navigation = navigation,
        };
        DispatchEvent(click);
        commands_.Execute(button->command, this, target);
        return true;
    }
    if (auto* toggle = std::get_if<ToggleData>(&node.data)) {
        toggle->checked = !toggle->checked;
        tree_.SetState(target, UiStateFlags::Checked, toggle->checked);
        CommitTwoWayBinding(target, UiProperty::Checked, toggle->checked);
        CommitTwoWayBinding(
            target, UiProperty::Checked, toggle->checked,
            BindingUpdateSourceTrigger::OnCommit);
        UiEvent click{
            .type = UiEventType::Click,
            .target = target,
            .navigation = navigation,
        };
        DispatchEvent(click);
        commands_.Execute(toggle->command, this, target);
        style_dirty_ = true;
        paint_dirty_ = true;
        return true;
    }
    return submit.handled;
}

bool UiContext::CancelNavigation(const UiNavigationEvent& navigation) {
    if (tree_.IsAlive(focused_)) {
        UiEvent cancel{
            .type = UiEventType::NavigationCancel,
            .target = focused_,
            .navigation = navigation,
        };
        DispatchEvent(cancel);
        if (cancel.handled || cancel.stop_propagation ||
            !tree_.IsAlive(focused_)) {
            return true;
        }
    }
    if (IsModalActive() && PopModal()) {
        return true;
    }
    if (tree_.IsAlive(focused_)) {
        ClearFocus();
        return true;
    }
    return false;
}

bool UiContext::HandleNavigationEvent(const UiNavigationEvent& event) {
    switch (event.direction) {
        case NavigationDirection::Up:
        case NavigationDirection::Down:
        case NavigationDirection::Left:
        case NavigationDirection::Right:
        case NavigationDirection::Next:
        case NavigationDirection::Previous:
            return MoveFocus(event.direction);
        case NavigationDirection::Submit:
            return SubmitFocused(event);
        case NavigationDirection::Cancel:
            return CancelNavigation(event);
    }
    return false;
}

UiInputResult UiContext::ProcessInput(const UiInputFrame& input) {
    ScopedStatsTimer timer(stats_.event_ms);
    LayoutIfNeeded();

    // Event handlers may enqueue hierarchy mutations. Keep all event groups in
    // one deferral scope so a frame observes a stable tree from pointer input
    // through IME composition, then commits mutations in submission order.
    BeginMutationDeferral();
    UiInputResult result;
    ProcessPointerEvents(input.pointer_events, &result);
    ProcessNavigationEvents(input.navigation_events, &result);
    ProcessKeyEvents(input.key_events, &result);
    ProcessTextEvents(input.text_events, &result);
    ProcessTextCompositionEvents(input.text_composition_events, &result);
    EndMutationDeferral();
    last_input_result_ = result;
    return result;
}

void UiContext::ProcessPointerEvents(
    std::span<const UiPointerEvent> events, UiInputResult* output) {
    UiInputResult& result = *output;
    for (const UiPointerEvent& input_pointer : events) {
        UiPointerEvent pointer = input_pointer;
        const float inverse_dpi = 1.0f / std::max(0.01f, dpi_scale_);
        pointer.position *= inverse_dpi;
        if (pointer.type != UiPointerEventType::Wheel) {
            pointer.delta *= inverse_dpi;
        }
        const NodeId pointer_capture =
            GetPointerCapture(pointer.pointer_id);
        const NodeId hit = pointer_capture.IsValid() ?
            pointer_capture : HitTest(pointer.position);
        switch (pointer.type) {
            case UiPointerEventType::Move:
                HandlePointerMove(pointer, hit, pointer_capture, result);
                break;
            case UiPointerEventType::Down:
                HandlePointerDown(pointer, hit, result);
                break;
            case UiPointerEventType::Up:
                HandlePointerUp(pointer, hit, pointer_capture, result);
                break;
            case UiPointerEventType::Wheel:
                HandlePointerWheel(pointer, hit, result);
                break;
            case UiPointerEventType::Cancel:
                HandlePointerCancel(pointer);
                break;
        }
    }
}

void UiContext::HandlePointerMove(
    const UiPointerEvent& pointer, NodeId hit, NodeId pointer_capture,
    UiInputResult& result) {
    SetHover(hit, pointer);
    if (tree_.IsAlive(pointer_capture)) {
        if (UiNode* node = tree_.Get(pointer_capture)) {
            if (auto* slider =
                    std::get_if<SliderData>(&node->data);
                slider && slider->dragging) {
                SetSliderValueFromPointer(
                    pointer_capture, pointer.position);
            }
            if (auto* scroll =
                    std::get_if<ScrollViewData>(&node->data);
                scroll && scroll->dragging) {
                UpdateScrollbarDrag(
                    pointer_capture, pointer.position);
            }
        }
    }
    if (tree_.IsAlive(hit)) {
        UiEvent event{
            .type = UiEventType::PointerMove,
            .target = hit,
            .pointer = pointer,
        };
        DispatchEvent(event);
        result.pointer_consumed = true;
    }
}

void UiContext::HandlePointerDown(
    const UiPointerEvent& pointer, NodeId hit, UiInputResult& result) {
    const auto clear_focused_input = [this]() {
        const UiNode* focused_node = tree_.Get(focused_);
        if (focused_node &&
            std::holds_alternative<InputFieldData>(
                focused_node->data)) {
            ClearFocus();
        }
    };
    if (tree_.IsAlive(hit)) {
        result.pointer_consumed = true;
        CapturePointer(pointer.pointer_id, hit);
        PressPointer(pointer.pointer_id, hit);
        UiNode& node = tree_.GetChecked(hit);
        if (node.focusable) {
            SetFocused(hit);
        } else if (!IsDescendantOrSelf(tree_, hit, focused_)) {
            clear_focused_input();
        }
        if (auto* input_field =
                std::get_if<InputFieldData>(&node.data)) {
            SetInputCaret(
                *input_field,
                InputCaretFromPosition(
                    node, *input_field, pointer.position),
                false);
            tree_.MarkDirty(hit, DirtyFlags::Paint);
            paint_dirty_ = true;
        }
        if (auto* button = std::get_if<ButtonData>(&node.data)) {
            button->pressed_inside = true;
        }
        if (auto* slider = std::get_if<SliderData>(&node.data)) {
            slider->dragging = true;
            SetSliderValueFromPointer(hit, pointer.position);
        }
        if (std::holds_alternative<ScrollViewData>(node.data)) {
            BeginScrollbarDrag(hit, pointer.position);
        }
        UiEvent event{
            .type = UiEventType::PointerDown,
            .target = hit,
            .pointer = pointer,
        };
        DispatchEvent(event);
    } else {
        clear_focused_input();
    }
}

void UiContext::HandlePointerUp(
    const UiPointerEvent& pointer, NodeId hit, NodeId pointer_capture,
    UiInputResult& result) {
    const NodeId release_target =
        tree_.IsAlive(pointer_capture) ? pointer_capture : hit;
    if (tree_.IsAlive(release_target)) {
        result.pointer_consumed = true;
        UiEvent event{
            .type = UiEventType::PointerUp,
            .target = release_target,
            .pointer = pointer,
        };
        DispatchEvent(event);
    }
    // Without capture, hit already came from this position. Avoid
    // walking the UI tree a second time on every pointer release.
    const NodeId clicked = pointer_capture.IsValid()
        ? HitTest(pointer.position)
        : hit;
    const NodeId pressed =
        ReleasePointerPressed(pointer.pointer_id);
    if (tree_.IsAlive(pressed)) {
        UiNode& pressed_node = tree_.GetChecked(pressed);
        bool pressed_inside = false;
        if (auto* button =
                std::get_if<ButtonData>(&pressed_node.data)) {
            pressed_inside = button->pressed_inside;
            button->pressed_inside = false;
        }
        if (auto* slider =
                std::get_if<SliderData>(&pressed_node.data)) {
            slider->dragging = false;
            CommitTwoWayBinding(
                pressed, UiProperty::Value,
                static_cast<double>(slider->value),
                BindingUpdateSourceTrigger::OnCommit);
        }
        if (std::holds_alternative<ScrollViewData>(
                pressed_node.data)) {
            EndScrollbarDrag(pressed);
        }
        if (pressed_inside &&
            IsDescendantOrSelf(tree_, clicked, pressed)) {
            UiEvent click{
                .type = UiEventType::Click,
                .target = pressed,
                .pointer = pointer,
            };
            DispatchEvent(click);
            if (auto* button =
                    std::get_if<ButtonData>(&pressed_node.data)) {
                commands_.Execute(
                    button->command, this, pressed);
            }
        }
        if (IsDescendantOrSelf(tree_, clicked, pressed)) {
            if (auto* toggle =
                    std::get_if<ToggleData>(&pressed_node.data)) {
                toggle->checked = !toggle->checked;
                tree_.SetState(
                    pressed, UiStateFlags::Checked,
                    toggle->checked);
                CommitTwoWayBinding(
                    pressed, UiProperty::Checked,
                    toggle->checked);
                CommitTwoWayBinding(
                    pressed, UiProperty::Checked,
                    toggle->checked,
                    BindingUpdateSourceTrigger::OnCommit);
                UiEvent click{
                    .type = UiEventType::Click,
                    .target = pressed,
                    .pointer = pointer,
                };
                DispatchEvent(click);
                commands_.Execute(
                    toggle->command, this, pressed);
                style_dirty_ = true;
                paint_dirty_ = true;
            }
        }
    }
    ReleasePointerCapture(pointer.pointer_id);
    SetHover(clicked, pointer);
}

void UiContext::HandlePointerWheel(
    const UiPointerEvent& pointer, NodeId hit, UiInputResult& result) {
    if (tree_.IsAlive(hit)) {
        NodeId scroll_target = FindScrollAncestor(hit);
        if (tree_.IsAlive(scroll_target)) {
            const Vec2 scroll_delta(
                -pointer.delta.x * 40.0f,
                -pointer.wheel_delta * 40.0f);
            ScrollNode(scroll_target, scroll_delta);
        }
        result.pointer_consumed = true;
        UiEvent event{
            .type = UiEventType::PointerMove,
            .target = hit,
            .pointer = pointer,
        };
        DispatchEvent(event);
    }
}

void UiContext::HandlePointerCancel(const UiPointerEvent& pointer) {
    if (const NodeId pressed =
            ReleasePointerPressed(pointer.pointer_id);
        tree_.IsAlive(pressed)) {
        if (UiNode* node = tree_.Get(pressed)) {
            if (auto* slider =
                    std::get_if<SliderData>(&node->data)) {
                slider->dragging = false;
            }
            if (std::holds_alternative<ScrollViewData>(
                    node->data)) {
                EndScrollbarDrag(pressed);
            }
        }
    }
    ReleasePointerCapture(pointer.pointer_id);
}


void UiContext::ProcessNavigationEvents(
    std::span<const UiNavigationEvent> events, UiInputResult* output) {
    UiInputResult& result = *output;
    for (const UiNavigationEvent& navigation : events) {
        if (HandleNavigationEvent(navigation)) {
            result.keyboard_consumed = true;
            result.navigation_consumed = true;
        }
    }
}

namespace {

bool IsInputEditNavigationKey(KeyCode key) {
  return key == KeyCode::Left || key == KeyCode::Right ||
         key == KeyCode::Home || key == KeyCode::End ||
         key == KeyCode::Backspace || key == KeyCode::Delete;
}

std::optional<NavigationDirection> ResolveNavigationForKey(
    const UiKeyEvent& key, bool focused_input_edit_key) {
  switch (key.key) {
    case KeyCode::Tab:
      return (key.modifiers & ToMask(InputModifier::Shift)) != 0
                 ? NavigationDirection::Previous
                 : NavigationDirection::Next;
    case KeyCode::Up:
      return NavigationDirection::Up;
    case KeyCode::Down:
      return NavigationDirection::Down;
    case KeyCode::Left:
      return focused_input_edit_key ? std::nullopt
                                    : std::optional<NavigationDirection>(
                                          NavigationDirection::Left);
    case KeyCode::Right:
      return focused_input_edit_key ? std::nullopt
                                    : std::optional<NavigationDirection>(
                                          NavigationDirection::Right);
    default:
      return std::nullopt;
  }
}

}  // namespace

void UiContext::ProcessKeyEvents(
    std::span<const UiKeyEvent> events, UiInputResult* output) {
    UiInputResult& result = *output;
    for (const UiKeyEvent& key : events) {
        if (key.type == UiKeyEventType::Down) {
            if (key.key == KeyCode::Escape && tree_.IsAlive(focused_)) {
                if (UiNode* node = tree_.Get(focused_)) {
                    if (auto* input_field =
                            std::get_if<InputFieldData>(&node->data);
                        input_field && input_field->composing) {
                        ClearInputComposition(*input_field);
                        tree_.MarkDirty(
                            focused_,
                            DirtyFlags::Text | DirtyFlags::Layout |
                                DirtyFlags::Paint);
                        layout_dirty_ = true;
                        paint_dirty_ = true;
                        result.keyboard_consumed = true;
                        continue;
                    }
                }
            }
            const bool focused_input_edit_key =
                tree_.IsAlive(focused_) &&
                std::holds_alternative<InputFieldData>(
                    tree_.GetChecked(focused_).data) &&
                IsInputEditNavigationKey(key.key);
            if (key.key == KeyCode::Escape) {
                if (IsModalActive() && PopModal()) {
                    result.keyboard_consumed = true;
                    result.navigation_consumed = true;
                } else if (tree_.IsAlive(focused_)) {
                    ClearFocus();
                    result.keyboard_consumed = true;
                    result.navigation_consumed = true;
                }
            }
            const std::optional<NavigationDirection> navigation =
                ResolveNavigationForKey(key, focused_input_edit_key);
            const bool can_enter_ui = !keyboard_arrows_require_focus_ ||
                key.key == KeyCode::Tab || tree_.IsAlive(focused_) || IsModalActive();
            if (navigation && can_enter_ui && MoveFocus(*navigation)) {
                result.keyboard_consumed = true;
                result.navigation_consumed = true;
                continue;
            }
        }
        const NodeId target = focused_;
        if (!tree_.IsAlive(target) || !IsAllowedByModal(target) ||
            !IsEffectivelyVisibleAndEnabled(tree_, target)) {
            continue;
        }
        result.keyboard_consumed = true;
        UiEvent event{
            .type = key.type == UiKeyEventType::Down ?
                UiEventType::KeyDown : UiEventType::KeyUp,
            .target = target,
            .key = key,
        };
        DispatchEvent(event);
        if (focused_ != target || !tree_.IsAlive(target) ||
            !IsAllowedByModal(target) ||
            !IsEffectivelyVisibleAndEnabled(tree_, target)) {
            continue;
        }
        if (key.type == UiKeyEventType::Down &&
            HandleFocusedInputFieldKey(key)) {
            continue;
        }
        if (key.type == UiKeyEventType::Down &&
            (key.key == KeyCode::Enter || key.key == KeyCode::Space)) {
            if (UiNode* node = tree_.Get(target)) {
                if (auto* button = std::get_if<ButtonData>(&node->data)) {
                    UiEvent click{
                        .type = UiEventType::Click,
                        .target = target,
                    };
                    DispatchEvent(click);
                    commands_.Execute(button->command, this, target);
                } else if (auto* toggle =
                               std::get_if<ToggleData>(&node->data)) {
                    toggle->checked = !toggle->checked;
                    tree_.SetState(
                        target, UiStateFlags::Checked,
                        toggle->checked);
                    CommitTwoWayBinding(
                        target, UiProperty::Checked, toggle->checked);
                    CommitTwoWayBinding(
                        target, UiProperty::Checked, toggle->checked,
                        BindingUpdateSourceTrigger::OnCommit);
                    UiEvent click{
                        .type = UiEventType::Click,
                        .target = target,
                    };
                    DispatchEvent(click);
                    commands_.Execute(toggle->command, this, target);
                    style_dirty_ = true;
                    paint_dirty_ = true;
                }
            }
        }
    }
}

bool UiContext::HandleFocusedInputFieldKey(const UiKeyEvent& key) {
    UiNode* node = tree_.Get(focused_);
    auto* input = node ? std::get_if<InputFieldData>(&node->data) : nullptr;
    if (!input) {
        return false;
    }

    bool text_changed = false;
    bool caret_changed = false;
    bool shortcut_consumed = false;
    const bool extend_selection =
        (key.modifiers & ToMask(InputModifier::Shift)) != 0;
    const auto style = TextStyleFromResolved(node->resolved_style);
    const auto shaped = MeasureInputLine(input->text, style, measure_shaped_line_);
    NormalizeInputBoundaries(*input, shaped);
    const size_t before_caret = input->caret_byte_index;
    const InputSelectionRange before_selection = GetInputSelection(*input);
    const bool primary_shortcut = IsPrimaryShortcut(key.modifiers);

    switch (key.key) {
        case KeyCode::A:
            if (primary_shortcut) {
                SelectAllInputText(*input);
                shortcut_consumed = true;
            }
            break;
        case KeyCode::C:
            if (primary_shortcut) {
                const std::string selected = GetInputSelectionText(*input);
                if (!selected.empty()) {
                    WriteClipboardText(selected);
                }
                shortcut_consumed = true;
            }
            break;
        case KeyCode::X:
            if (primary_shortcut) {
                const std::string selected = GetInputSelectionText(*input);
                if (!selected.empty()) {
                    WriteClipboardText(selected);
                }
                text_changed = DeleteInputSelection(*input);
                caret_changed = text_changed;
                shortcut_consumed = true;
            }
            break;
        case KeyCode::V:
            if (primary_shortcut) {
                text_changed = InsertInputText(*input, ReadClipboardText());
                caret_changed = text_changed;
                shortcut_consumed = true;
            }
            break;
        case KeyCode::Left: {
            const size_t next = before_selection.active && !extend_selection
                ? before_selection.start
                : AdjacentInputBoundary(input->text, input->caret_byte_index, shaped, false);
            SetInputCaret(*input, next, extend_selection);
            break;
        }
        case KeyCode::Right: {
            const size_t next = before_selection.active && !extend_selection
                ? before_selection.end
                : AdjacentInputBoundary(input->text, input->caret_byte_index, shaped, true);
            SetInputCaret(*input, next, extend_selection);
            break;
        }
        case KeyCode::Home:
            SetInputCaret(*input, 0, extend_selection);
            break;
        case KeyCode::End:
            SetInputCaret(*input, input->text.size(), extend_selection);
            break;
        case KeyCode::Backspace:
            text_changed = DeleteInputSelection(*input) ||
                           DeleteAdjacentInputCluster(*input, shaped, false);
            caret_changed = text_changed;
            break;
        case KeyCode::Delete:
            text_changed = DeleteInputSelection(*input) ||
                           DeleteAdjacentInputCluster(*input, shaped, true);
            caret_changed = text_changed;
            break;
        case KeyCode::Enter:
            CommitTwoWayBinding(
                focused_, UiProperty::Text, std::string(input->text),
                BindingUpdateSourceTrigger::OnCommit);
            break;
        default:
            break;
    }

    if (text_changed) {
        NormalizeInputBoundaries(
            *input, MeasureInputLine(input->text, style, measure_shaped_line_), true);
        ClearInputSelection(*input);
    }
    const InputSelectionRange after_selection = GetInputSelection(*input);
    caret_changed = caret_changed || before_caret != input->caret_byte_index ||
                    before_selection.active != after_selection.active ||
                    before_selection.start != after_selection.start ||
                    before_selection.end != after_selection.end;
    if (text_changed || caret_changed) {
        tree_.MarkDirty(
            focused_, DirtyFlags::Text | DirtyFlags::Layout |
                          DirtyFlags::Paint);
        layout_dirty_ = layout_dirty_ || text_changed;
        paint_dirty_ = true;
    }
    if (text_changed) {
        CommitTwoWayBinding(
            focused_, UiProperty::Text, std::string(input->text));
    }
    return text_changed || caret_changed || shortcut_consumed ||
           key.key == KeyCode::Enter;
}

void UiContext::ProcessTextEvents(
    std::span<const std::string> events, UiInputResult* output) {
    UiInputResult& result = *output;
    if (!events.empty() && tree_.IsAlive(focused_)) {
        if (UiNode* node = tree_.Get(focused_)) {
            if (auto* input_field =
                    std::get_if<InputFieldData>(&node->data)) {
                const auto style = TextStyleFromResolved(node->resolved_style);
                NormalizeInputBoundaries(*input_field,
                    MeasureInputLine(input_field->text, style, measure_shaped_line_));
                ClearInputComposition(*input_field);
                bool text_changed = DeleteInputSelection(*input_field);
                for (const std::string& text : events) {
                    const std::string sanitized = SanitizeUtf8(text);
                    if (sanitized.empty()) {
                        continue;
                    }
                    input_field->text.insert(
                        input_field->caret_byte_index, sanitized);
                    input_field->caret_byte_index += sanitized.size();
                    text_changed = true;
                }
                ClearInputSelection(*input_field);
                if (text_changed) {
                    NormalizeInputBoundaries(*input_field, MeasureInputLine(
                        input_field->text, style, measure_shaped_line_), true);
                    ClearInputSelection(*input_field);
                    tree_.MarkDirty(
                        focused_, DirtyFlags::Text | DirtyFlags::Layout |
                                      DirtyFlags::Paint);
                    layout_dirty_ = true;
                    paint_dirty_ = true;
                    result.keyboard_consumed = true;
                    CommitTwoWayBinding(
                        focused_, UiProperty::Text,
                        std::string(input_field->text));
                }
            }
        }
    }
}

void UiContext::ProcessTextCompositionEvents(
    std::span<const UiTextCompositionEvent> events,
    UiInputResult* output) {
    UiInputResult& result = *output;
    if (!events.empty() && tree_.IsAlive(focused_)) {
        if (UiNode* node = tree_.Get(focused_)) {
            if (auto* input_field =
                    std::get_if<InputFieldData>(&node->data)) {
                bool text_changed = false;
                bool composition_changed = false;
                const auto style = TextStyleFromResolved(node->resolved_style);
                const auto initial_shape =
                    MeasureInputLine(input_field->text, style, measure_shaped_line_);
                NormalizeInputBoundaries(*input_field, initial_shape);
                input_field->composition_anchor_byte_index =
                    ClampInputBoundary(
                        input_field->text,
                        input_field->composition_anchor_byte_index,
                        initial_shape);
                for (const UiTextCompositionEvent& composition : events) {
                    result.keyboard_consumed = true;
                    switch (composition.type) {
                        case UiTextCompositionEventType::Update: {
                            const std::string sanitized =
                                SanitizeUtf8(composition.utf8);
                            if (sanitized.empty()) {
                                if (input_field->composing ||
                                    !input_field->composition_text.empty()) {
                                    ClearInputComposition(*input_field);
                                    composition_changed = true;
                                }
                            } else {
                                if (!input_field->composing) {
                                    input_field->composition_anchor_byte_index =
                                        input_field->caret_byte_index;
                                }
                                if (!input_field->composing ||
                                    input_field->composition_text !=
                                        sanitized) {
                                    input_field->composition_text = sanitized;
                                    input_field->composing = true;
                                    composition_changed = true;
                                }
                            }
                            break;
                        }
                        case UiTextCompositionEventType::Commit: {
                            std::string committed =
                                SanitizeUtf8(composition.utf8);
                            if (committed.empty() &&
                                input_field->composing) {
                                committed = input_field->composition_text;
                            }
                            if (input_field->composing &&
                                !input_field->has_selection) {
                                SetInputCaret(
                                    *input_field,
                                    input_field
                                        ->composition_anchor_byte_index,
                                    false);
                            }
                            if (InsertInputText(*input_field, committed)) {
                                NormalizeInputBoundaries(*input_field, MeasureInputLine(
                                    input_field->text, style, measure_shaped_line_), true);
                                ClearInputSelection(*input_field);
                                text_changed = true;
                            }
                            if (input_field->composing ||
                                !input_field->composition_text.empty()) {
                                composition_changed = true;
                            }
                            ClearInputComposition(*input_field);
                            break;
                        }
                        case UiTextCompositionEventType::Cancel:
                            if (input_field->composing ||
                                !input_field->composition_text.empty()) {
                                ClearInputComposition(*input_field);
                                composition_changed = true;
                            }
                            break;
                    }
                }
                if (text_changed || composition_changed) {
                    tree_.MarkDirty(
                        focused_,
                        DirtyFlags::Text | DirtyFlags::Layout |
                            DirtyFlags::Paint);
                    layout_dirty_ = true;
                    paint_dirty_ = true;
                }
                if (text_changed) {
                    CommitTwoWayBinding(
                        focused_, UiProperty::Text,
                        std::string(input_field->text));
                }
            }
        }
    }
}

bool UiContext::WantsPointerCapture() const {
    const auto has_alive_node = [this](const auto& nodes) {
        return std::any_of(
            nodes.begin(), nodes.end(), [this](const auto& entry) {
                return tree_.IsAlive(entry.second);
            });
    };
    return last_input_result_.pointer_consumed ||
        tree_.IsAlive(hovered_) ||
        has_alive_node(pointer_captures_) ||
        has_alive_node(pointer_pressed_);
}

bool UiContext::WantsKeyboardCapture() const {
    return last_input_result_.keyboard_consumed || tree_.IsAlive(focused_);
}

void UiContext::MarkPaintDirty() {
    paint_dirty_ = true;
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


static void ParseLayoutJson(LayoutStyle& layout, const Json& json) {
    if (!json.is_object()) {
        return;
    }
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

static void ParseStyleJson(UiStyle& style, const Json& json) {
    if (!json.is_object()) {
        return;
    }
    ParseLayoutJson(style.layout, json);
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
    if (auto it = json.find("flexBasis"); it != json.end()) {
        if (auto value = ParseLength(*it)) patch.flex_basis = *value;
    }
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
    if (auto it = json.find("flexWrap"); it != json.end() &&
        it->is_boolean()) {
        patch.flex_wrap = it->get<bool>();
    }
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

std::optional<UiStateFlags> ParseStateSelector(std::string_view state) {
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

std::optional<UiStyleSelector> ParseStyleSelectorString(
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

static std::vector<UiTransitionDesc> ParseTransitionsJson(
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

struct UiDocumentLoadState {
    uint32_t node_count = 0;
    bool node_limit_reported = false;
    bool depth_limit_reported = false;
};

template <typename LoadResult>
std::string LimitedJsonString(
    UiContext& context, LoadResult& result, const Json& json,
    std::string_view source, std::string_view field_name,
    UiLoadSeverity severity = UiLoadSeverity::Error) {
    std::string value = json.get<std::string>();
    const uint32_t max_bytes = context.GetLimits().max_text_bytes;
    if (value.size() > max_bytes) {
        AddLoadError(
            result, source,
            std::string(field_name) + " exceeds max text bytes (" +
                std::to_string(value.size()) + " > " +
                std::to_string(max_bytes) + ")",
            severity);
        const size_t clamped = ClampUtf8Boundary(value, max_bytes);
        value.resize(clamped);
    }
    bool repaired = false;
    value = SanitizeUtf8(value, &repaired);
    if (repaired) {
        AddLoadError(
            result, source,
            std::string(field_name) + " contains invalid UTF-8",
            severity);
        if (value.size() > max_bytes) {
            const size_t clamped = ClampUtf8Boundary(value, max_bytes);
            value.resize(clamped);
        }
    }
    return value;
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

template <typename LoadResult>
void ParseThemeTokens(
    UiContext& context, LoadResult& result, const Json& json,
    std::string_view source) {
    if (!json.is_object()) {
        AddLoadError(result, source, "tokens must be an object",
                     UiLoadSeverity::Warning);
        return;
    }
    for (const auto& entry : json.items()) {
        if (entry.value().is_string()) {
            context.SetThemeToken(
                entry.key(),
                LimitedJsonString(
                    context, result, entry.value(), source,
                    "theme token '" + entry.key() + "'",
                    UiLoadSeverity::Warning));
        } else if (entry.value().is_number() || entry.value().is_boolean()) {
            context.SetThemeToken(entry.key(), entry.value().dump());
        } else {
            AddLoadError(
                result, source,
                "theme token '" + entry.key() +
                    "' must be a string, number, or boolean",
                UiLoadSeverity::Warning);
        }
    }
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

static bool ParseStyleRuleJson(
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

static NodeId LoadJsonNode(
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

UiDocumentLoadResult UiContext::LoadDocument(
    std::string_view path, NodeId parent) {
    std::string text;
    if (resources_) {
        text = resources_->LoadTextFile(path);
    }
    if (text.empty()) {
        text = ReadTextFileFallback(path);
    }
    if (text.empty()) {
        UiDocumentLoadResult result;
        AddLoadError(result, path, "failed to read UI document",
                     UiLoadSeverity::Error);
        return result;
    }
    return LoadDocumentFromJson(text, parent, path);
}

UiStyleSheetLoadResult UiContext::LoadStyleSheet(std::string_view path) {
    std::string text;
    if (resources_) {
        text = resources_->LoadTextFile(path);
    }
    if (text.empty()) {
        text = ReadTextFileFallback(path);
    }
    if (text.empty()) {
        UiStyleSheetLoadResult result;
        AddLoadError(result, path, "failed to read UI stylesheet",
                     UiLoadSeverity::Error);
        return result;
    }
    return LoadStyleSheetFromJson(text, path);
}

UiStyleSheetLoadResult UiContext::LoadStyleSheetFromJson(
    std::string_view json_text, std::string_view source_name) {
    UiStyleSheetLoadResult result;
    Json json = Json::parse(
        json_text.begin(), json_text.end(), nullptr, false);
    if (json.is_discarded()) {
        AddLoadError(result, source_name, "invalid stylesheet JSON",
                     UiLoadSeverity::Error);
        return result;
    }
    if (!json.is_object()) {
        AddLoadError(result, source_name, "stylesheet root must be an object",
                     UiLoadSeverity::Error);
        return result;
    }
    if (auto tokens = json.find("tokens"); tokens != json.end()) {
        ParseThemeTokens(*this, result, *tokens, source_name);
    }

    auto rules = json.find("rules");
    if (rules == json.end()) {
        AddLoadError(result, source_name, "stylesheet is missing rules",
                     UiLoadSeverity::Warning);
    } else if (!rules->is_array()) {
        AddLoadError(result, source_name, "stylesheet rules must be an array",
                     UiLoadSeverity::Error);
    } else {
        for (const Json& rule_json : *rules) {
            UiStyleRule rule;
            if (ParseStyleRuleJson(rule, result, rule_json, source_name)) {
                AddStyleRule(std::move(rule));
                ++result.rule_count;
            }
        }
    }

    result.ok = std::none_of(
        result.errors.begin(), result.errors.end(),
        [](const UiLoadError& error) {
            return error.severity == UiLoadSeverity::Error;
        });
    return result;
}

UiDocumentLoadResult UiContext::LoadDocumentFromJson(
    std::string_view json_text, NodeId parent, std::string_view source_name) {
    UiDocumentLoadResult result;
    Json json = Json::parse(
        json_text.begin(), json_text.end(), nullptr, false);
    if (json.is_discarded()) {
        AddLoadError(result, source_name, "invalid UI document JSON",
                     UiLoadSeverity::Error);
        return result;
    }
    const Json* root_json = &json;
    if (json.is_object()) {
        if (auto tokens = json.find("tokens"); tokens != json.end()) {
            ParseThemeTokens(*this, result, *tokens, source_name);
        }
        if (auto stylesheets = json.find("stylesheets");
            stylesheets != json.end()) {
            if (!stylesheets->is_array()) {
                AddLoadError(
                    result, source_name,
                    "stylesheets must be an array",
                    UiLoadSeverity::Warning);
            } else {
                for (const Json& stylesheet : *stylesheets) {
                    if (!stylesheet.is_string()) {
                        AddLoadError(
                            result, source_name,
                            "stylesheet reference must be a string",
                            UiLoadSeverity::Warning);
                        continue;
                    }
                    const std::string stylesheet_reference =
                        LimitedJsonString(
                            *this, result, stylesheet, source_name,
                            "stylesheet reference");
                    if (stylesheet_reference.empty()) {
                        continue;
                    }
                    const std::string stylesheet_path =
                        ResolveReferencedPath(
                            source_name, stylesheet_reference);
                    UiStyleSheetLoadResult sheet_result =
                        LoadStyleSheet(stylesheet_path);
                    result.errors.insert(
                        result.errors.end(),
                        sheet_result.errors.begin(),
                        sheet_result.errors.end());
                }
            }
        }
        if (auto root_it = json.find("root"); root_it != json.end()) {
            root_json = &*root_it;
        }
    }
    if (!parent.IsValid()) {
        parent = tree_.GetRoot();
    }
    UiDocumentLoadState state;
    result.root = LoadJsonNode(
        *this, result, state, *root_json, parent, source_name, 0);
    result.ok = result.root.IsValid() &&
        std::none_of(
            result.errors.begin(), result.errors.end(),
            [](const UiLoadError& error) {
                return error.severity == UiLoadSeverity::Error;
            });
    return result;
}

OverlayUI::OverlayUI()
    : retained_(std::make_unique<UiContext>()) {
}

OverlayUI::~OverlayUI() = default;

UiContext& OverlayUI::Retained() {
    return *retained_;
}

const UiContext& OverlayUI::Retained() const {
    return *retained_;
}

UiDrawList& OverlayUI::RetainedDrawList() {
    return retained_draw_list_;
}

const UiDrawList& OverlayUI::RetainedDrawList() const {
    return retained_draw_list_;
}

void OverlayUI::SetRetainedDrawCallback(RetainedDrawCallback callback) {
    retained_draw_callback_ = std::move(callback);
}

bool OverlayUI::WantsPointerCapture() const {
    return retained_->WantsPointerCapture();
}

bool OverlayUI::WantsKeyboardCapture() const {
    return retained_->WantsKeyboardCapture();
}

void OverlayUI::BeginRetainedFrame(Vec2 display_size, float dpi_scale) {
    retained_->SetViewportSize(display_size);
    retained_->SetDpiScale(dpi_scale);
    retained_->BeginFrame(0.0f);
    retained_draw_list_.Clear();
}

void OverlayUI::ProcessRetainedInput(const UiInputFrame& input) {
    retained_->ProcessInput(input);
}

void OverlayUI::BuildRetainedDrawList(float dt) {
    retained_->Update(dt);
    retained_->BuildDrawList(retained_draw_list_);
    if (retained_draw_callback_) {
        retained_draw_callback_(*retained_, retained_draw_list_);
    }
    retained_->EndFrame();
}

}  // namespace leisure
