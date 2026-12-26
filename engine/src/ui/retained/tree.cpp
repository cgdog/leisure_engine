#include <algorithm>
#include <utility>

#include "core/fatal_error.h"
#include "tree.h"

namespace leisure {

using retained::IsDescendantOrSelf;
using retained::IsEffectivelyVisibleAndEnabled;
using retained::WidgetTypeName;

constexpr uint32_t kInvalidIndex = UINT32_MAX;

static bool IsFocusableWidget(WidgetType type) {
    return type == WidgetType::Button ||
        type == WidgetType::Toggle ||
        type == WidgetType::Slider ||
        type == WidgetType::InputField;
}

static WidgetData DefaultWidgetData(WidgetType type) {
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

std::string_view retained::WidgetTypeName(WidgetType type) {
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

bool retained::IsDescendantOrSelf(const UiTree& tree, NodeId node, NodeId ancestor) {
    NodeId current = node;
    while (tree.IsAlive(current)) {
        if (current == ancestor) {
            return true;
        }
        current = tree.GetChecked(current).parent;
    }
    return false;
}

bool retained::IsEffectivelyVisibleAndEnabled(const UiTree& tree, NodeId node) {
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

}  // namespace leisure
