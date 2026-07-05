#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <variant>
#include <vector>

#include <leisure/input/input_types.h>
#include <leisure/math/math.h>
#include <leisure/render/frame_data.h>
#include <leisure/render/handles.h>

namespace leisure {

struct UIRect {
    Vec2 min = Vec2(0.0f);
    Vec2 max = Vec2(0.0f);
};

struct UIColor {
    float r = 1.0f;
    float g = 1.0f;
    float b = 1.0f;
    float a = 1.0f;

    Vec4 ToVec4() const { return Vec4(r, g, b, a); }
};

enum class UIAnchor : uint8_t {
    TopLeft,
    TopCenter,
    TopRight,
    CenterLeft,
    Center,
    CenterRight,
    BottomLeft,
    BottomCenter,
    BottomRight,
};

enum class OverlayEdge : uint8_t {
    Left,
    Top,
    Right,
    Bottom,
};

using OverlayFontHandle = uint32_t;
inline constexpr OverlayFontHandle INVALID_OVERLAY_FONT = 0;

struct OverlayTextStyle {
    OverlayFontHandle font = INVALID_OVERLAY_FONT;
    float size = 16.0f;
    UIColor color = {};
    UIColor outline_color = {0.0f, 0.0f, 0.0f, 1.0f};
    float outline_width = 0.0f;
};

struct OverlayPanelStyle {
    UIColor background = {0.02f, 0.025f, 0.03f, 0.78f};
    UIColor border = {1.0f, 1.0f, 1.0f, 0.18f};
    float border_thickness = 1.0f;
    float radius = 0.0f;
};

struct OverlayProgressBarStyle {
    UIColor background = {0.03f, 0.035f, 0.04f, 0.86f};
    UIColor fill = {0.18f, 0.72f, 0.95f, 1.0f};
    UIColor border = {0.0f, 0.0f, 0.0f, 0.75f};
    float border_thickness = 1.0f;
    float radius = 0.0f;
    float segment_gap = 2.0f;
};

struct OverlayLabelStyle {
    OverlayTextStyle text = {};
    UIColor background = {0.02f, 0.025f, 0.03f, 0.78f};
    UIColor border = {1.0f, 1.0f, 1.0f, 0.16f};
    Vec2 padding = Vec2(8.0f, 4.0f);
    float border_thickness = 1.0f;
    float radius = 0.0f;
};

enum class OverlayLayoutDirection : uint8_t {
    Horizontal,
    Vertical,
};

enum class OverlayLayoutAlignment : uint8_t {
    Start,
    Center,
    End,
    Stretch,
};

struct OverlayLayoutItem {
    Vec2 size = Vec2(0.0f);
};

struct OverlayLinearLayoutStyle {
    OverlayLayoutDirection direction = OverlayLayoutDirection::Horizontal;
    Vec2 padding = Vec2(0.0f);
    float gap = 0.0f;
    OverlayLayoutAlignment alignment = OverlayLayoutAlignment::Start;
};

struct OverlayFlowLayoutStyle {
    OverlayLayoutDirection direction = OverlayLayoutDirection::Horizontal;
    Vec2 padding = Vec2(0.0f);
    Vec2 gap = Vec2(0.0f);
    OverlayLayoutAlignment main_alignment = OverlayLayoutAlignment::Start;
    OverlayLayoutAlignment cross_alignment = OverlayLayoutAlignment::Start;
    bool wrap = true;
};

struct OverlayLayoutResult {
    UIRect used_rect = {};
    Vec2 required_size = Vec2(0.0f);
    uint32_t item_count = 0;
    uint32_t line_count = 0;
    bool overflow = false;
};

struct WorldToScreenResult {
    Vec2 position = Vec2(0.0f);
    float depth = 0.0f;
    bool visible = false;
};

enum class LengthUnit : uint8_t {
    Auto,
    Px,
    Percent,
    Stretch,
};

struct UiLength {
    LengthUnit unit = LengthUnit::Auto;
    float value = 0.0f;

    static UiLength Auto();
    static UiLength Px(float value);
    static UiLength Percent(float value);
    static UiLength Stretch(float weight = 1.0f);
};

struct UiEdges {
    float left = 0.0f;
    float top = 0.0f;
    float right = 0.0f;
    float bottom = 0.0f;
};

enum class LayoutMode : uint8_t {
    Absolute,
    Anchor,
    Horizontal,
    Vertical,
    Flex,
    Grid,
};

enum class AlignItems : uint8_t {
    Start,
    Center,
    End,
    Stretch,
};

enum class JustifyContent : uint8_t {
    Start,
    Center,
    End,
    SpaceBetween,
};

struct UiAnchorLayout {
    Vec2 min = Vec2(0.0f);
    Vec2 max = Vec2(0.0f);
    Vec2 pivot = Vec2(0.5f);
    Vec2 offset_min = Vec2(0.0f);
    Vec2 offset_max = Vec2(0.0f);
};

struct LayoutStyle {
    LayoutMode mode = LayoutMode::Absolute;
    UiLength width = UiLength::Auto();
    UiLength height = UiLength::Auto();
    UiLength min_width = UiLength::Auto();
    UiLength min_height = UiLength::Auto();
    UiLength max_width = UiLength::Auto();
    UiLength max_height = UiLength::Auto();
    UiLength flex_basis = UiLength::Auto();
    std::vector<UiLength> grid_columns;
    std::vector<UiLength> grid_rows;
    uint32_t grid_column = UINT32_MAX;
    uint32_t grid_row = UINT32_MAX;
    uint32_t grid_column_span = 1;
    uint32_t grid_row_span = 1;
    bool flex_wrap = false;
    UiEdges margin = {};
    UiEdges padding = {};
    float gap = 0.0f;
    AlignItems align_items = AlignItems::Start;
    JustifyContent justify_content = JustifyContent::Start;
    Vec2 absolute_position = Vec2(0.0f);
    UiAnchorLayout anchor = {};
};

enum class TextAlign : uint8_t {
    Left,
    Center,
    Right,
};

enum class TextOverflow : uint8_t {
    Clip,
    Ellipsis,
    Visible,
};

enum class UiPointerEvents : uint8_t {
    Auto,
    None,
};

struct UiStyle {
    LayoutStyle layout = {};
    UIColor background_color = {0.0f, 0.0f, 0.0f, 0.0f};
    std::string background_color_token;
    UIColor border_color = {0.0f, 0.0f, 0.0f, 0.0f};
    std::string border_color_token;
    float border_width = 0.0f;
    float border_radius = 0.0f;
    UIColor tint_color = {};
    std::string tint_color_token;
    float opacity = 1.0f;
    std::string font_family;
    std::string font_family_token;
    float font_size = 16.0f;
    UIColor text_color = {};
    std::string text_color_token;
    TextAlign text_align = TextAlign::Left;
    TextOverflow overflow = TextOverflow::Clip;
    bool wrap = false;
    UiPointerEvents pointer_events = UiPointerEvents::Auto;
    std::vector<std::string> classes;
};

using ResolvedStyle = UiStyle;

struct LayoutBox {
    UIRect margin_box = {};
    UIRect border_box = {};
    UIRect padding_box = {};
    UIRect content_box = {};
    Vec2 measured_size = Vec2(0.0f);
};

struct NodeId {
    uint32_t index = UINT32_MAX;
    uint32_t generation = 0;

    bool IsValid() const { return index != UINT32_MAX; }
    friend bool operator==(NodeId, NodeId) = default;
    friend bool operator!=(NodeId, NodeId) = default;
};

enum class DirtyFlags : uint32_t {
    None = 0,
    Style = 1u << 0,
    Layout = 1u << 1,
    Paint = 1u << 2,
    Text = 1u << 3,
    Transform = 1u << 4,
    HitTest = 1u << 5,
    Binding = 1u << 6,
    Children = 1u << 7,
    All = 0xFFFFFFFFu,
};

DirtyFlags operator|(DirtyFlags lhs, DirtyFlags rhs);
DirtyFlags operator&(DirtyFlags lhs, DirtyFlags rhs);
DirtyFlags operator~(DirtyFlags value);
DirtyFlags& operator|=(DirtyFlags& lhs, DirtyFlags rhs);
DirtyFlags& operator&=(DirtyFlags& lhs, DirtyFlags rhs);
bool HasFlag(DirtyFlags value, DirtyFlags flag);

enum class UiStateFlags : uint32_t {
    None = 0,
    Hover = 1u << 0,
    Pressed = 1u << 1,
    Focused = 1u << 2,
    Disabled = 1u << 3,
    Checked = 1u << 4,
    Selected = 1u << 5,
    Active = 1u << 6,
    Error = 1u << 7,
};

UiStateFlags operator|(UiStateFlags lhs, UiStateFlags rhs);
UiStateFlags operator&(UiStateFlags lhs, UiStateFlags rhs);
UiStateFlags operator~(UiStateFlags value);
UiStateFlags& operator|=(UiStateFlags& lhs, UiStateFlags rhs);
UiStateFlags& operator&=(UiStateFlags& lhs, UiStateFlags rhs);
bool HasFlag(UiStateFlags value, UiStateFlags flag);

enum class WidgetType : uint16_t {
    Panel,
    Text,
    Image,
    Button,
    Toggle,
    Slider,
    ProgressBar,
    ScrollView,
    ListView,
    InputField,
    Custom,
};

enum class ImageScaleMode : uint8_t {
    Stretch,
    Contain,
    Cover,
};

struct PanelData {};

struct TextData {
    std::string text;
};

struct ImageData {
    TextureHandle texture = INVALID_TEXTURE;
    UIRect uv = {Vec2(0.0f), Vec2(1.0f)};
    Vec2 source_size = Vec2(0.0f);
    ImageScaleMode scale_mode = ImageScaleMode::Stretch;
};

struct ButtonData {
    std::string command;
    bool pressed_inside = false;
};

struct ToggleData {
    bool checked = false;
    std::string command;
};

struct SliderData {
    float value = 0.0f;
    float min = 0.0f;
    float max = 1.0f;
    bool dragging = false;
};

struct ProgressBarData {
    float value = 0.0f;
    float min = 0.0f;
    float max = 1.0f;
};

struct ScrollViewData {
    Vec2 scroll_offset = Vec2(0.0f);
    Vec2 content_size = Vec2(0.0f);
    bool allow_horizontal = false;
    bool allow_vertical = true;
    bool dragging = false;
    bool dragging_vertical = false;
    bool dragging_horizontal = false;
    Vec2 drag_thumb_anchor = Vec2(0.0f);
};

using ListViewBindCallback = std::function<void(NodeId item_node, uint32_t index)>;

struct ListViewData {
    uint32_t item_count = 0;
    float item_height = 32.0f;
    std::vector<float> item_heights;
    ListViewBindCallback bind_item;
    std::vector<NodeId> pooled_items;
    std::vector<uint32_t> pooled_indices;
    uint32_t first_visible_index = 0;
    uint32_t visible_count = 0;
    uint32_t buffer_items = 2;
};

struct InputFieldData {
    std::string text;
    size_t caret_byte_index = 0;
    size_t selection_anchor_byte_index = 0;
    size_t composition_anchor_byte_index = 0;
    std::string composition_text;
    bool has_selection = false;
    bool composing = false;
};

using WidgetData = std::variant<
    PanelData,
    TextData,
    ImageData,
    ButtonData,
    ToggleData,
    SliderData,
    ProgressBarData,
    ScrollViewData,
    ListViewData,
    InputFieldData>;

enum class UiPointerEventType : uint8_t {
    Move,
    Down,
    Up,
    Wheel,
    Cancel,
};

enum class UiPointerKind : uint8_t {
    Mouse,
    Touch,
    Pen,
    Unknown,
};

struct UiPointerEvent {
    UiPointerEventType type = UiPointerEventType::Move;
    uint32_t pointer_id = 0;
    UiPointerKind kind = UiPointerKind::Mouse;
    Vec2 position = Vec2(0.0f);
    Vec2 delta = Vec2(0.0f);
    MouseButton button = MouseButton::Left;
    float wheel_delta = 0.0f;
    double timestamp = 0.0;
};

enum class UiKeyEventType : uint8_t {
    Down,
    Up,
};

struct UiKeyEvent {
    UiKeyEventType type = UiKeyEventType::Down;
    KeyCode key = KeyCode::Unknown;
    InputModifierMask modifiers = 0;
    bool repeat = false;
};

enum class NavigationDirection : uint8_t {
    Up,
    Down,
    Left,
    Right,
    Next,
    Previous,
    Submit,
    Cancel,
};

struct UiNavigationEvent {
    NavigationDirection direction = NavigationDirection::Next;
    uint32_t device_id = 0;
    bool repeat = false;
    double timestamp = 0.0;
};

enum class UiTextCompositionEventType : uint8_t {
    Update,
    Commit,
    Cancel,
};

struct UiTextCompositionEvent {
    UiTextCompositionEventType type = UiTextCompositionEventType::Update;
    std::string utf8;
};

struct UiInputFrame {
    std::vector<UiPointerEvent> pointer_events;
    std::vector<UiKeyEvent> key_events;
    std::vector<UiNavigationEvent> navigation_events;
    std::vector<std::string> text_events;
    std::vector<UiTextCompositionEvent> text_composition_events;
};

struct UiInputResult {
    bool pointer_consumed = false;
    bool keyboard_consumed = false;
    bool navigation_consumed = false;
};

enum class UiEventType : uint8_t {
    PointerEnter,
    PointerLeave,
    PointerMove,
    PointerDown,
    PointerUp,
    Click,
    Focus,
    Blur,
    KeyDown,
    KeyUp,
    NavigationSubmit,
    NavigationCancel,
};

enum class UiEventPhase : uint8_t {
    Capture,
    Target,
    Bubble,
};

struct UiEvent {
    UiEventType type = UiEventType::Click;
    NodeId target = {};
    NodeId current_target = {};
    UiEventPhase phase = UiEventPhase::Target;
    UiPointerEvent pointer = {};
    UiKeyEvent key = {};
    UiNavigationEvent navigation = {};
    bool handled = false;
    bool stop_propagation = false;
};

using UiEventCallback = std::function<void(UiEvent&)>;

struct UiEventHandler {
    UiEventType type = UiEventType::Click;
    UiEventPhase phase = UiEventPhase::Target;
    UiEventCallback callback;
};

enum class EaseType : uint8_t {
    Linear,
    OutQuad,
    OutCubic,
};

enum class UiTransitionProperty : uint8_t {
    BackgroundColor,
    TextColor,
    Opacity,
};

struct UiTransitionDesc {
    UiTransitionProperty property = UiTransitionProperty::BackgroundColor;
    float duration = 0.12f;
    EaseType ease = EaseType::OutQuad;
};

enum class NavigationMode : uint8_t {
    Automatic,
    Explicit,
    None,
};

struct NavigationConfig {
    NavigationMode mode = NavigationMode::Automatic;
    NodeId up = {};
    NodeId down = {};
    NodeId left = {};
    NodeId right = {};
    NodeId next = {};
    NodeId previous = {};
};

struct UiNode {
    NodeId id = {};
    WidgetType type = WidgetType::Panel;
    std::string name;
    NodeId parent = {};
    std::vector<NodeId> children;
    bool visible = true;
    bool enabled = true;
    bool focusable = false;
    bool clipping = false;
    int32_t z_index = 0;
    UiStyle style = {};
    ResolvedStyle resolved_style = {};
    ResolvedStyle transition_target_style = {};
    LayoutBox layout = {};
    DirtyFlags dirty = DirtyFlags::All;
    UiStateFlags state = UiStateFlags::None;
    bool has_transition_target_style = false;
    NavigationConfig navigation = {};
    std::vector<UiTransitionDesc> transitions;
    WidgetData data = PanelData{};
    std::vector<UiEventHandler> handlers;
};

struct UiStyleSelector {
    std::optional<WidgetType> type;
    std::optional<std::string> name;
    std::optional<std::string> class_name;
    UiStateFlags required_states = UiStateFlags::None;
};

struct UiStylePatch {
    std::optional<LayoutMode> layout_mode;
    std::optional<UiLength> width;
    std::optional<UiLength> height;
    std::optional<UiLength> flex_basis;
    std::optional<std::vector<UiLength>> grid_columns;
    std::optional<std::vector<UiLength>> grid_rows;
    std::optional<uint32_t> grid_column;
    std::optional<uint32_t> grid_row;
    std::optional<uint32_t> grid_column_span;
    std::optional<uint32_t> grid_row_span;
    std::optional<bool> flex_wrap;
    std::optional<UiEdges> margin;
    std::optional<UiEdges> padding;
    std::optional<float> gap;
    std::optional<AlignItems> align_items;
    std::optional<JustifyContent> justify_content;
    std::optional<Vec2> position;
    std::optional<UiAnchorLayout> anchor;
    std::optional<UIColor> background_color;
    std::optional<std::string> background_color_token;
    std::optional<UIColor> border_color;
    std::optional<std::string> border_color_token;
    std::optional<float> border_width;
    std::optional<float> border_radius;
    std::optional<UIColor> tint_color;
    std::optional<std::string> tint_color_token;
    std::optional<float> opacity;
    std::optional<std::string> font_family;
    std::optional<std::string> font_family_token;
    std::optional<float> font_size;
    std::optional<UIColor> text_color;
    std::optional<std::string> text_color_token;
    std::optional<TextAlign> text_align;
    std::optional<TextOverflow> overflow;
    std::optional<bool> wrap;
    std::optional<UiPointerEvents> pointer_events;
};

struct UiStyleRule {
    UiStyleSelector selector = {};
    UiStylePatch patch = {};
    std::vector<UiTransitionDesc> transitions;
    int priority = 0;
};

struct UiTheme {
    std::unordered_map<std::string, std::string> tokens;
};

enum class UiDrawCommandType : uint8_t {
    Rect,
    Image,
    Text,
    Line,
    PushClip,
    PopClip,
};

struct UiDrawCommand {
    UiDrawCommandType type = UiDrawCommandType::Rect;
    uint32_t layer = 0;
    NodeId source = {};
    UIRect rect = {};
    UIRect uv = {Vec2(0.0f), Vec2(1.0f)};
    TextureHandle texture = INVALID_TEXTURE;
    UIColor color = {};
    float radius = 0.0f;
    float thickness = 0.0f;
    std::string text;
    OverlayTextStyle text_style = {};
    UIAnchor text_anchor = UIAnchor::TopLeft;
};

class UiDrawList {
public:
    void Clear();
    void PushClip(const UIRect& rect, NodeId source = {});
    void PopClip(NodeId source = {});
    void AddRect(
        const UIRect& rect, const UIColor& color, float radius = 0.0f,
        NodeId source = {}, float thickness = 0.0f);
    void AddImage(
        const UIRect& rect, TextureHandle texture, const UIRect& uv,
        const UIColor& tint, NodeId source = {});
    void AddText(
        const UIRect& rect, std::string_view text,
        const OverlayTextStyle& style, UIAnchor anchor,
        NodeId source = {});
    void AddLine(
        Vec2 from, Vec2 to, const UIColor& color, float thickness = 1.0f,
        NodeId source = {});
    void SetCommandLimit(uint32_t max_draw_commands);

    std::span<const UiDrawCommand> Commands() const;
    bool Empty() const { return commands_.empty(); }

private:
    bool CanAddDrawableCommand();

    std::vector<UiDrawCommand> commands_;
    uint32_t drawable_command_count_ = 0;
    uint32_t command_limit_ = UINT32_MAX;
};

class UiTree {
public:
    UiTree();

    NodeId CreateNode(WidgetType type, std::string name = {});
    void DestroyNode(NodeId id);
    bool IsAlive(NodeId id) const;
    UiNode* Get(NodeId id);
    const UiNode* Get(NodeId id) const;
    UiNode& GetChecked(NodeId id);
    const UiNode& GetChecked(NodeId id) const;
    void AddChild(NodeId parent, NodeId child);
    void RemoveChild(NodeId child);
    void SetSiblingIndex(NodeId child, uint32_t index);
    NodeId GetRoot() const { return root_; }
    NodeId FindByName(std::string_view name) const;
    NodeId FindByPath(std::string_view path) const;
    void MarkDirty(NodeId id, DirtyFlags flags);
    void MarkSubtreeDirty(NodeId id, DirtyFlags flags);
    void SetState(NodeId id, UiStateFlags state, bool enabled);
    size_t AliveCount() const;

private:
    struct NodeSlot {
        UiNode node;
        uint32_t generation = 1;
        bool alive = false;
        uint32_t next_free = UINT32_MAX;
    };

    NodeId AllocateSlot(WidgetType type, std::string name);
    void RemoveFromParent(NodeId child);
    NodeId FindByNameRecursive(NodeId id, std::string_view name) const;
    NodeId FindPathPart(NodeId parent, std::string_view name) const;

    std::vector<NodeSlot> slots_;
    uint32_t free_head_ = UINT32_MAX;
    NodeId root_ = {};
};

using VariantValue = std::variant<
    std::monostate,
    bool,
    int64_t,
    double,
    std::string,
    Vec2,
    UIColor>;

using BindingId = uint32_t;
inline constexpr BindingId INVALID_BINDING = 0;

enum class UiProperty : uint8_t {
    Visible,
    Enabled,
    Text,
    Texture,
    Opacity,
    BackgroundColor,
    TextColor,
    Width,
    Height,
    Position,
    Value,
    Checked,
};

enum class BindingMode : uint8_t {
    OneWay,
    TwoWay,
};

enum class BindingUpdateSourceTrigger : uint8_t {
    OnChange,
    OnCommit,
    Explicit,
};

struct BindingDesc {
    NodeId node = {};
    UiProperty property = UiProperty::Text;
    std::string path;
    std::string format;
    BindingMode mode = BindingMode::OneWay;
    BindingUpdateSourceTrigger update_source_trigger =
        BindingUpdateSourceTrigger::OnChange;
};

class IViewModel {
public:
    virtual ~IViewModel() = default;
    virtual bool GetValue(std::string_view path, VariantValue& out) const = 0;
    virtual bool SetValue(std::string_view path, const VariantValue& value) = 0;
    virtual uint64_t GetVersion(std::string_view path) const = 0;
};

using AnimationId = uint32_t;
inline constexpr AnimationId INVALID_ANIMATION = 0;

enum class AnimProperty : uint8_t {
    Opacity,
    PositionX,
    PositionY,
    Width,
    Height,
    BackgroundColor,
    TextColor,
};

struct TweenDesc {
    NodeId node = {};
    AnimProperty property = AnimProperty::Opacity;
    VariantValue from = {};
    VariantValue to = {};
    float duration = 0.2f;
    float delay = 0.0f;
    EaseType ease = EaseType::OutCubic;
};

struct CommandContext {
    class UiContext* ui = nullptr;
    NodeId source = {};
    VariantValue parameter = {};
};

using CommandCallback = std::function<void(const CommandContext&)>;

class CommandSystem {
public:
    void Register(std::string name, CommandCallback callback);
    bool Execute(
        std::string_view name, class UiContext* ui, NodeId source,
        VariantValue parameter = {}) const;
    bool HasCommand(std::string_view name) const;
    void Clear();

private:
    std::unordered_map<std::string, CommandCallback> commands_;
};

struct UiStats {
    uint32_t node_count = 0;
    uint32_t visible_node_count = 0;
    uint32_t style_resolved_count = 0;
    uint32_t layout_measured_count = 0;
    uint32_t layout_arranged_count = 0;
    uint32_t painted_node_count = 0;
    uint32_t draw_command_count = 0;
    uint32_t draw_batch_count = 0;
    uint32_t text_layout_count = 0;
    uint32_t hit_test_count = 0;
    float style_ms = 0.0f;
    float layout_ms = 0.0f;
    float event_ms = 0.0f;
    float paint_ms = 0.0f;
    float total_ms = 0.0f;
};

struct UiLimits {
    uint32_t max_nodes_per_document = 10000;
    uint32_t max_tree_depth = 128;
    uint32_t max_text_bytes = 1u << 20;
    uint32_t max_draw_commands = 100000;
    float max_layout_size = 100000.0f;
};

enum class UiLoadSeverity : uint8_t {
    Warning,
    Error,
};

struct UiLoadError {
    std::string file;
    std::string message;
    UiLoadSeverity severity = UiLoadSeverity::Warning;
};

struct UiDocumentLoadResult {
    NodeId root = {};
    std::vector<UiLoadError> errors;
    bool ok = false;
};

struct UiStyleSheetLoadResult {
    uint32_t rule_count = 0;
    std::vector<UiLoadError> errors;
    bool ok = false;
};

struct UiInspectorListItem {
    NodeId node = {};
    uint32_t item_index = 0;
    UIRect rect = {};
    bool visible = false;
};

struct UiInspectorNavigationLink {
    NavigationDirection direction = NavigationDirection::Next;
    NodeId target = {};
    bool explicit_link = false;
};

struct UiInspectorNode {
    NodeId id = {};
    NodeId parent = {};
    uint32_t depth = 0;
    WidgetType type = WidgetType::Panel;
    std::string name;
    bool visible = false;
    bool enabled = false;
    bool focusable = false;
    UiStateFlags state = UiStateFlags::None;
    DirtyFlags dirty = DirtyFlags::None;
    UIRect border_box = {};
    UIRect content_box = {};
    ResolvedStyle resolved_style = {};
    uint32_t child_count = 0;
    uint32_t list_item_count = 0;
    uint32_t list_first_visible_index = 0;
    uint32_t list_visible_count = 0;
    uint32_t list_pooled_count = 0;
    bool list_variable_item_heights = false;
    std::vector<UiInspectorListItem> list_items;
    std::vector<UiInspectorNavigationLink> navigation_links;
};

struct UiInspectorSnapshot {
    NodeId root = {};
    NodeId hovered = {};
    NodeId pressed = {};
    NodeId captured = {};
    NodeId focused = {};
    NodeId top_modal = {};
    NodeId last_hit_test = {};
    UiStats stats = {};
    std::vector<UiInspectorNode> nodes;
};

struct UiInspectorOverlayOptions {
    Vec2 position = Vec2(12.0f, 12.0f);
    Vec2 size = Vec2(380.0f, 280.0f);
    bool show_layout_rects = true;
    bool show_dirty = true;
    bool show_tree = true;
};

class IUiResourceProvider {
public:
    virtual ~IUiResourceProvider() = default;
    virtual TextureHandle LoadTexture(std::string_view path) = 0;
    virtual std::string LoadTextFile(std::string_view path) = 0;
    virtual bool Exists(std::string_view path) const = 0;
};

class UiContext {
public:
    UiContext();
    explicit UiContext(IUiResourceProvider* resources);

    UiTree& Tree() { return tree_; }
    const UiTree& Tree() const { return tree_; }
    CommandSystem& Commands() { return commands_; }
    const CommandSystem& Commands() const { return commands_; }

    void BeginFrame(float dt);
    UiInputResult ProcessInput(const UiInputFrame& input);
    void Update(float dt);
    void LayoutIfNeeded();
    void BuildDrawList(UiDrawList& out);
    void EndFrame();

    NodeId Create(WidgetType type, std::string name = {});
    NodeId CreatePanel(std::string name = {});
    NodeId CreateText(std::string name, std::string text);
    NodeId CreateImage(std::string name, TextureHandle texture);
    NodeId CreateButton(std::string name, std::string label = {});
    NodeId CreateToggle(std::string name, bool checked = false);
    NodeId CreateSlider(
        std::string name, float value = 0.0f, float min = 0.0f,
        float max = 1.0f);
    NodeId CreateProgressBar(
        std::string name, float value = 0.0f, float min = 0.0f,
        float max = 1.0f);
    NodeId CreateInputField(std::string name, std::string text = {});
    NodeId CreateScrollView(std::string name = {});
    NodeId CreateListView(
        std::string name = {}, uint32_t item_count = 0,
        float item_height = 32.0f);
    void Destroy(NodeId id);

    NodeId Find(std::string_view name) const;
    NodeId FindByPath(std::string_view path) const;

    void SetVisible(NodeId id, bool visible);
    void SetEnabled(NodeId id, bool enabled);
    void SetFocusable(NodeId id, bool focusable);
    void SetZIndex(NodeId id, int32_t z_index);
    void SetText(NodeId id, std::string_view text);
    std::string GetText(NodeId id) const;
    void SetTexture(NodeId id, TextureHandle texture);
    void SetImageScaleMode(NodeId id, ImageScaleMode scale_mode);
    void SetImageSourceSize(NodeId id, Vec2 source_size);
    void SetLayout(NodeId id, const LayoutStyle& layout);
    void SetStyle(NodeId id, const UiStyle& style);
    void SetBackgroundColor(NodeId id, const UIColor& color);
    void SetTextColor(NodeId id, const UIColor& color);
    void SetCommand(NodeId id, std::string command);
    void SetToggleChecked(NodeId id, bool checked);
    bool GetToggleChecked(NodeId id) const;
    void SetSliderValue(NodeId id, float value);
    float GetSliderValue(NodeId id) const;
    void SetProgressBarValue(NodeId id, float value);
    float GetProgressBarValue(NodeId id) const;
    void SetScrollOffset(NodeId id, Vec2 offset);
    Vec2 GetScrollOffset(NodeId id) const;
    Vec2 GetScrollContentSize(NodeId id) const;
    void SetListViewItemCount(NodeId id, uint32_t item_count);
    void SetListViewItemHeight(NodeId id, float item_height);
    void SetListViewItemHeights(NodeId id, std::vector<float> item_heights);
    void SetListViewBindCallback(NodeId id, ListViewBindCallback callback);
    void AddClass(NodeId id, std::string class_name);
    void RemoveClass(NodeId id, std::string_view class_name);
    void AddStyleRule(UiStyleRule rule);
    void ClearStyleRules();
    void SetTheme(UiTheme theme);
    const UiTheme& GetTheme() const { return theme_; }
    void SetThemeToken(std::string name, std::string value);
    void ClearTheme();
    void AddEventHandler(
        NodeId id, UiEventType type, UiEventPhase phase,
        UiEventCallback callback);
    void EnqueueMutation(std::function<void()> mutation);
    void FlushMutations();
    void SetViewModel(std::shared_ptr<IViewModel> view_model);
    std::shared_ptr<IViewModel> GetViewModel() const { return view_model_; }
    BindingId AddBinding(const BindingDesc& desc);
    void RemoveBinding(BindingId id);
    void RemoveBindings(NodeId node);
    AnimationId StartTween(const TweenDesc& desc);
    void StopAnimation(AnimationId id);
    void StopAnimations(NodeId node);
    bool HasAnimation(AnimationId id) const;

    const LayoutBox* GetLayout(NodeId id) const;
    NodeId HitTest(Vec2 position);
    NodeId GetHovered() const { return hovered_; }
    NodeId GetFocused() const { return focused_; }
    void SetFocused(NodeId id);
    void ClearFocus();
    bool MoveFocus(NavigationDirection direction);
    void PushModal(NodeId modal_root);
    bool PopModal(NodeId modal_root = {});
    NodeId GetTopModal() const;
    bool IsModalActive() const { return GetTopModal().IsValid(); }
    void SetNavigation(NodeId id, const NavigationConfig& navigation);
    const NavigationConfig* GetNavigation(NodeId id) const;
    void SetTransitions(NodeId id, std::vector<UiTransitionDesc> transitions);
    UiInspectorSnapshot BuildInspectorSnapshot() const;

    UiDocumentLoadResult LoadDocument(
        std::string_view path, NodeId parent = {});
    UiDocumentLoadResult LoadDocumentFromJson(
        std::string_view json, NodeId parent = {},
        std::string_view source_name = {});
    UiStyleSheetLoadResult LoadStyleSheet(std::string_view path);
    UiStyleSheetLoadResult LoadStyleSheetFromJson(
        std::string_view json, std::string_view source_name = {});
    void SetLimits(const UiLimits& limits);
    const UiLimits& GetLimits() const { return limits_; }

    void SetViewportSize(Vec2 size);
    Vec2 GetViewportSize() const { return viewport_size_; }
    void SetDpiScale(float scale);
    float GetDpiScale() const { return dpi_scale_; }
    void SetResourceProvider(IUiResourceProvider* resources);
    TextureHandle LoadTexture(std::string_view path);
    void SetTextMeasureCallbacks(
        std::function<Vec2(std::string_view, const OverlayTextStyle&)> measure,
        std::function<float(const OverlayTextStyle&)> line_height);
    void SetClipboardCallbacks(
        std::function<std::string()> read,
        std::function<void(std::string_view)> write);
    const UiStats& GetStats() const { return stats_; }
    bool WantsPointerCapture() const;
    bool WantsKeyboardCapture() const;

private:
    struct LayoutConstraints {
        Vec2 available = Vec2(0.0f);
        friend bool operator==(const LayoutConstraints&,
                               const LayoutConstraints&) = default;
    };

    void ResolveStylesIfNeeded();
    void ResolveNodeStyle(NodeId id, const ResolvedStyle* parent);
    void ApplyStylePatch(ResolvedStyle& style, const UiStylePatch& patch);
    std::optional<std::string_view> ResolveThemeToken(
        std::string_view token) const;
    std::optional<UIColor> ResolveThemeColor(std::string_view token) const;
    bool MatchesSelector(const UiStyleSelector& selector,
                         const UiNode& node) const;
    Vec2 MeasureNode(NodeId id, LayoutConstraints constraints);
    void ArrangeNode(NodeId id, const UIRect& rect);
    void PaintNode(NodeId id, UiDrawList& out);
    NodeId HitTestNode(NodeId id, Vec2 position);
    NodeId FindScrollAncestor(NodeId id) const;
    bool ScrollNode(NodeId id, Vec2 delta);
    Vec2 ClampScrollOffset(const UiNode& node, Vec2 offset) const;
    void ArrangeScrollView(NodeId id);
    void ArrangeListView(NodeId id);
    void PaintScrollbars(const UiNode& node, UiDrawList& out);
    bool BeginScrollbarDrag(NodeId id, Vec2 position);
    bool UpdateScrollbarDrag(NodeId id, Vec2 position);
    void EndScrollbarDrag(NodeId id);
    bool SetSliderValueFromPointer(NodeId id, Vec2 position);
    size_t InputCaretFromPosition(
        const UiNode& node, const InputFieldData& input,
        Vec2 position) const;
    void CommitTwoWayBinding(
        NodeId id, UiProperty property, const VariantValue& value,
        BindingUpdateSourceTrigger trigger =
            BindingUpdateSourceTrigger::OnChange);
    void CollectFocusable(NodeId id, std::vector<NodeId>& out) const;
    NodeId ResolveExplicitNavigation(
        NodeId current, NavigationDirection direction) const;
    NodeId ResolveAutomaticNavigation(
        NodeId current, NavigationDirection direction,
        const std::vector<NodeId>& focusables) const;
    void EnsureFocusedVisible(NodeId id);
    bool HandleNavigationEvent(const UiNavigationEvent& event);
    bool SubmitFocused(const UiNavigationEvent& event);
    bool CancelNavigation(const UiNavigationEvent& event);
    void BeginMutationDeferral();
    void EndMutationDeferral();
    void DestroyNow(NodeId id);
    NodeId GetTopModalRoot() const;
    bool IsAllowedByModal(NodeId id) const;
    std::string ReadClipboardText() const;
    void WriteClipboardText(std::string_view text);
    void DispatchEvent(UiEvent& event);
    void DispatchToPath(
        UiEvent& event, const std::vector<NodeId>& path,
        UiEventPhase phase);
    std::vector<NodeId> BuildPath(NodeId target) const;
    NodeId GetPointerCapture(uint32_t pointer_id) const;
    NodeId GetPointerPressed(uint32_t pointer_id) const;
    void CapturePointer(uint32_t pointer_id, NodeId id);
    void ReleasePointerCapture(uint32_t pointer_id);
    void PressPointer(uint32_t pointer_id, NodeId id);
    NodeId ReleasePointerPressed(uint32_t pointer_id);
    bool HasPressedPointer(NodeId id) const;
    void ClearPointerStateForNode(NodeId id);
    void RefreshPointerDebugState();
    void SetHover(NodeId id, const UiPointerEvent& event);
    void SetPressed(NodeId id, bool pressed);
    void MarkPaintDirty();
    Vec2 MeasureTextNode(const UiNode& node, float max_width);
    void UpdateBindings();
    void UpdateAnimations(float dt);
    void UpdateStyleTransitions(float dt);
    void StartStyleTransitions(
        NodeId id, const ResolvedStyle& previous,
        const ResolvedStyle& target,
        std::span<const UiTransitionDesc> transitions);
    void ApplyActiveStyleTransitions(NodeId id, ResolvedStyle& style);
    bool ApplyPropertyValue(
        NodeId id, UiProperty property, const VariantValue& value,
        std::string_view format = {});
    VariantValue ReadAnimProperty(NodeId id, AnimProperty property) const;
    bool ApplyAnimProperty(
        NodeId id, AnimProperty property, const VariantValue& value);

    UiTree tree_;
    CommandSystem commands_;
    std::vector<UiStyleRule> style_rules_;
    UiTheme theme_;
    UiDrawList cached_draw_list_;
    struct RuntimeBinding {
        BindingId id = INVALID_BINDING;
        BindingDesc desc = {};
        uint64_t last_version = UINT64_MAX;
    };
    struct RuntimeTween {
        AnimationId id = INVALID_ANIMATION;
        TweenDesc desc = {};
        VariantValue from = {};
        float elapsed = 0.0f;
    };
    struct RuntimeStyleTransition {
        NodeId node = {};
        UiTransitionProperty property = UiTransitionProperty::BackgroundColor;
        VariantValue from = {};
        VariantValue to = {};
        float duration = 0.12f;
        float elapsed = 0.0f;
        EaseType ease = EaseType::OutQuad;
    };
    struct RuntimeModal {
        NodeId root = {};
        NodeId previous_focus = {};
    };
    std::vector<std::function<void()>> deferred_mutations_;
    std::shared_ptr<IViewModel> view_model_;
    std::vector<RuntimeBinding> bindings_;
    BindingId next_binding_id_ = 1;
    std::vector<RuntimeTween> tweens_;
    AnimationId next_animation_id_ = 1;
    std::vector<RuntimeStyleTransition> style_transitions_;
    std::vector<RuntimeModal> modal_stack_;
    IUiResourceProvider* resources_ = nullptr;
    Vec2 viewport_size_ = Vec2(1280.0f, 720.0f);
    float dpi_scale_ = 1.0f;
    bool style_dirty_ = true;
    bool layout_dirty_ = true;
    bool paint_dirty_ = true;
    bool in_frame_ = false;
    double frame_start_ms_ = 0.0;
    uint32_t mutation_deferral_depth_ = 0;
    bool flushing_mutations_ = false;
    NodeId hovered_ = {};
    NodeId pressed_ = {};
    NodeId captured_ = {};
    std::unordered_map<uint32_t, NodeId> pointer_pressed_;
    std::unordered_map<uint32_t, NodeId> pointer_captures_;
    NodeId focused_ = {};
    UiInputResult last_input_result_ = {};
    UiStats stats_ = {};
    UiLimits limits_ = {};
    std::unordered_map<uint32_t, LayoutConstraints> cached_constraints_;
    std::function<Vec2(std::string_view, const OverlayTextStyle&)>
        measure_text_;
    std::function<float(const OverlayTextStyle&)> measure_line_height_;
    std::function<std::string()> read_clipboard_;
    std::function<void(std::string_view)> write_clipboard_;
    std::string fallback_clipboard_;
    NodeId last_hit_test_ = {};
};

class UiInspector {
public:
    void DrawOverlay(
        UiContext& ui, UiDrawList& out,
        const UiInspectorOverlayOptions& options = {}) const;
    void Select(NodeId id) { selected_ = id; }
    NodeId GetSelected() const { return selected_; }
    void SetShowLayoutRects(bool enabled) { show_layout_rects_ = enabled; }
    void SetShowDirty(bool enabled) { show_dirty_ = enabled; }

private:
    NodeId selected_ = {};
    bool show_layout_rects_ = true;
    bool show_dirty_ = true;
};

class OverlayUI {
public:
    using RetainedDrawCallback =
        std::function<void(UiContext&, UiDrawList&)>;

    OverlayUI();
    virtual ~OverlayUI();

    virtual Vec2 GetDisplaySize() const = 0;
    virtual float GetDPIScale() const = 0;
    UiContext& Retained();
    const UiContext& Retained() const;
    UiDrawList& RetainedDrawList();
    const UiDrawList& RetainedDrawList() const;
    void SetRetainedDrawCallback(RetainedDrawCallback callback);
    bool WantsPointerCapture() const;
    bool WantsKeyboardCapture() const;
    UIRect GetDisplayRect() const;
    UIRect GetSafeArea(Vec2 margin) const;
    UIRect InsetRect(const UIRect& rect, Vec2 inset) const;
    UIRect AnchorRect(
        const UIRect& bounds, Vec2 size, UIAnchor anchor) const;
    UIRect ClampRectToBounds(
        const UIRect& rect, const UIRect& bounds) const;
    UIRect ReserveArea(
        UIRect* available, OverlayEdge edge, float size,
        float gap = 0.0f) const;

    virtual WorldToScreenResult WorldToScreen(
        const Vec3& world_position,
        const FrameParams& frame,
        const RenderViewport& viewport = {}) const = 0;
    WorldToScreenResult WorldToScreen(
        const Vec3& world_position,
        const RenderFrameData& frame_data) const;

    virtual void RectFilled(
        const UIRect& rect, const UIColor& color,
        float radius = 0.0f) = 0;
    virtual void RectOutline(
        const UIRect& rect, const UIColor& color,
        float thickness = 1.0f,
        float radius = 0.0f) = 0;
    virtual void Line(
        Vec2 start, Vec2 end, const UIColor& color,
        float thickness = 1.0f) = 0;
    virtual void Image(
        TextureHandle texture, const UIRect& rect,
        const UIColor& tint = {}) = 0;
    virtual void Text(
        Vec2 position, std::string_view text,
        const OverlayTextStyle& style = {},
        UIAnchor anchor = UIAnchor::TopLeft) = 0;
    virtual Vec2 MeasureText(
        std::string_view text,
        const OverlayTextStyle& style = {}) const = 0;
    virtual float MeasureLineHeight(
        const OverlayTextStyle& style = {}) const = 0;
    OverlayTextStyle FitTextToWidth(
        std::string_view text, float max_width,
        const OverlayTextStyle& style = {},
        float min_size = 10.0f) const;
    Vec2 MeasureTextWrapped(
        std::string_view text, float max_width,
        const OverlayTextStyle& style = {},
        float line_gap = 0.0f) const;
    void TextFitted(
        Vec2 position, std::string_view text, float max_width,
        const OverlayTextStyle& style = {},
        UIAnchor anchor = UIAnchor::TopLeft,
        float min_size = 10.0f);
    void TextWrapped(
        Vec2 position, std::string_view text, float max_width,
        const OverlayTextStyle& style = {},
        UIAnchor anchor = UIAnchor::TopLeft,
        float line_gap = 0.0f);

    void Polyline(
        std::span<const Vec2> points, const UIColor& color,
        float thickness = 1.0f);
    bool WorldLine(
        const Vec3& start, const Vec3& end, const FrameParams& frame,
        const UIColor& color, float thickness = 1.0f,
        const RenderViewport& viewport = {});
    bool WorldLine(
        const Vec3& start, const Vec3& end,
        const RenderFrameData& frame_data,
        const UIColor& color, float thickness = 1.0f);
    bool WorldPolyline(
        std::span<const Vec3> points, const FrameParams& frame,
        const UIColor& color, float thickness = 1.0f,
        const RenderViewport& viewport = {});
    bool WorldPolyline(
        std::span<const Vec3> points, const RenderFrameData& frame_data,
        const UIColor& color, float thickness = 1.0f);

    void Panel(
        const UIRect& rect, const OverlayPanelStyle& style = {});
    void ProgressBar(
        const UIRect& rect, float value,
        const OverlayProgressBarStyle& style = {});
    void SegmentedProgressBar(
        const UIRect& rect, float value, uint32_t segment_count,
        const OverlayProgressBarStyle& style = {});
    Vec2 MeasureLabel(
        std::string_view text,
        const OverlayLabelStyle& style = {}) const;
    Vec2 MeasureLabelWrapped(
        std::string_view text, float max_text_width,
        const OverlayLabelStyle& style = {},
        float line_gap = 0.0f) const;
    void Label(
        Vec2 position, std::string_view text,
        const OverlayLabelStyle& style = {},
        UIAnchor anchor = UIAnchor::TopLeft);
    void Label(
        const UIRect& rect, std::string_view text,
        const OverlayLabelStyle& style = {},
        UIAnchor text_anchor = UIAnchor::Center);
    void LabelWrapped(
        const UIRect& rect, std::string_view text,
        const OverlayLabelStyle& style = {},
        UIAnchor text_anchor = UIAnchor::Center,
        float line_gap = 0.0f);
    OverlayLayoutResult MeasureLinearLayout(
        std::span<const OverlayLayoutItem> items,
        const OverlayLinearLayoutStyle& style = {}) const;
    OverlayLayoutResult LinearLayout(
        const UIRect& rect,
        std::span<const OverlayLayoutItem> items,
        std::span<UIRect> output_rects,
        const OverlayLinearLayoutStyle& style = {}) const;
    OverlayLayoutResult MeasureFlowLayout(
        Vec2 max_size,
        std::span<const OverlayLayoutItem> items,
        const OverlayFlowLayoutStyle& style = {}) const;
    OverlayLayoutResult FlowLayout(
        const UIRect& rect,
        std::span<const OverlayLayoutItem> items,
        std::span<UIRect> output_rects,
        const OverlayFlowLayoutStyle& style = {}) const;
    bool WorldLabel(
        const Vec3& world_position, const FrameParams& frame,
        std::string_view text, const OverlayLabelStyle& style = {},
        Vec2 screen_offset = Vec2(0.0f),
        UIAnchor anchor = UIAnchor::BottomCenter,
        const RenderViewport& viewport = {});
    bool WorldLabel(
        const Vec3& world_position, const RenderFrameData& frame_data,
        std::string_view text, const OverlayLabelStyle& style = {},
        Vec2 screen_offset = Vec2(0.0f),
        UIAnchor anchor = UIAnchor::BottomCenter);
    bool WorldProgressBar(
        const Vec3& world_position, const FrameParams& frame,
        Vec2 size, float value,
        const OverlayProgressBarStyle& style = {},
        Vec2 screen_offset = Vec2(0.0f),
        UIAnchor anchor = UIAnchor::Center,
        const RenderViewport& viewport = {});
    bool WorldProgressBar(
        const Vec3& world_position, const RenderFrameData& frame_data,
        Vec2 size, float value,
        const OverlayProgressBarStyle& style = {},
        Vec2 screen_offset = Vec2(0.0f),
        UIAnchor anchor = UIAnchor::Center);

protected:
    void BeginRetainedFrame(Vec2 display_size, float dpi_scale);
    void ProcessRetainedInput(const UiInputFrame& input);
    void BuildRetainedDrawList(float dt);

private:
    std::unique_ptr<UiContext> retained_;
    UiDrawList retained_draw_list_;
    RetainedDrawCallback retained_draw_callback_;
};

}  // namespace leisure
