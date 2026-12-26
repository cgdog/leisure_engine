#include <algorithm>
#include <utility>

#include "geometry.h"
#include "paint.h"
#include "stats.h"
#include "tree.h"

namespace leisure {

using retained::AddElapsedMilliseconds;
using retained::CountVisibleNodes;
using retained::IsDescendantOrSelf;
using retained::NearlyEqual;
using retained::NowMilliseconds;
using retained::SameVec2;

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

const LayoutBox* UiContext::GetLayout(NodeId id) const {
    const UiNode* node = tree_.Get(id);
    return node ? &node->layout : nullptr;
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

void UiContext::MarkPaintDirty() {
    paint_dirty_ = true;
}

}  // namespace leisure
