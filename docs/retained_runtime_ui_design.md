# Retained Mode Runtime UI 设计文档

**项目**：游戏引擎 Runtime UI System  
**架构模式**：Retained Mode 主架构，底层 Draw List 渲染提交  
**目标读者**：引擎程序、工具程序、UI/TA、使用 Codex/AI 生成实现代码的工程负责人  
**建议语言**：C++20，也可降级到 C++17  
**文档日期**：2026-07-04  
**版本**：v1.0

---

## 0. 文档使用方式

这份文档不是概念说明，而是一份可以直接拆任务实现的工程方案。建议按以下方式使用：

1. 先实现 **MVP 范围**，不要一次性做完所有高级功能。
2. 所有模块都通过明确接口连接，避免 UI 系统直接依赖具体游戏逻辑。
3. Codex/代码生成工具应按本文的「目录结构」「核心类型」「里程碑」逐段实现。
4. 每个阶段必须配测试，不要等 UI 全部可见后再补测试。
5. 正式 runtime UI 使用 retained tree；debug UI 可以另行提供 immediate API，但不属于本文 MVP。

本文默认你的引擎已有：

- 窗口与输入系统；
- 渲染设备抽象；
- 纹理资源加载；
- 字体资源加载或可接入字体后端；
- 每帧 tick/update/render 主循环；
- 日志系统。

如果这些系统尚未存在，UI 层应先以接口形式隔离，避免被外部系统阻塞。

---

## 1. 总体目标

### 1.1 目标

实现一个用于游戏 runtime 的 retained mode UI 系统，支持：

- 稳定的 UI 树：创建、挂载、销毁、查找、复用；
- 常用控件：Panel、Text、Image、Button、Toggle、Slider、ProgressBar、ScrollView、ListView、InputField；
- 布局系统：absolute、anchor、horizontal/vertical stack、flex-like、grid；
- 样式系统：颜色、字体、边距、padding、背景、边框、圆角、状态样式、主题 token；
- 输入事件：鼠标、触摸、键盘、手柄导航、文本输入；
- 焦点与导航：focus、hover、pressed、disabled、modal、popup；
- 动画：属性 tween、状态 transition、界面开合动画；
- 数据绑定：ViewModel 到 UI 属性，UI 事件到 command；
- 渲染输出：将 retained tree 转换为 draw list，交给引擎 renderer；
- 性能优化：dirty flag、局部布局、文本缓存、列表虚拟化、draw command batching；
- 可序列化 UI 文档：用于手写、工具生成、后续编辑器集成。

### 1.2 非目标

MVP 不做以下内容：

- 完整浏览器级 CSS；
- 完整 HTML/DOM 兼容；
- 完整 accessibility API；
- 富文本编辑器；
- 复杂 SVG 渲染；
- 运行时 UI 可视化编辑器；
- 网络加载 UI 页面；
- 脚本语言绑定；
- 多线程 UI 树变更。

这些可作为 Phase 3 或独立项目。

### 1.3 设计原则

1. **业务状态归游戏层/ViewModel 管理**。UI 不直接持有游戏实体引用。
2. **交互状态归 UI 系统管理**。hover、pressed、focus、scroll、selection、caret 等由 UI 内部保存。
3. **渲染提交是无状态 draw list**。retained tree 只负责生成 draw commands。
4. **默认主线程修改 UI 树**。渲染线程只消费不可变的 render packet。
5. **所有重计算都必须可 dirty 化**。不要每帧全量 layout/text measure/geometry rebuild。
6. **控件逻辑和渲染表现分离**。Button 的点击行为不应写死具体皮肤。
7. **MVP 先保证稳定和可测，再扩展美术表现**。

---

## 2. 顶层架构

### 2.1 模块图

```mermaid
flowchart TD
    Game[Game State / ViewModel] --> Binding[Binding System]
    Binding --> Tree[Retained Widget Tree]
    Input[Engine Input] --> Event[UI Event System]
    Event --> Tree
    Tree --> Style[Style Resolver]
    Tree --> Layout[Layout System]
    Tree --> Animation[Animation System]
    Style --> Layout
    Animation --> Layout
    Layout --> Paint[Paint / Render Tree Builder]
    Paint --> DrawList[UI Draw List]
    DrawList --> Renderer[Engine Renderer]
    Assets[UI Documents / Fonts / Textures] --> Tree
    Assets --> Style
    Assets --> Renderer
```

### 2.2 每帧流程

```cpp
void EngineFrame(float dt) {
    inputSystem.Poll();

    ui.BeginFrame(dt);
    ui.ApplyPendingModelChanges();
    ui.ProcessInput(inputSystem.GetFrameInput());
    ui.UpdateAnimations(dt);
    ui.ResolveStylesIfNeeded();
    ui.LayoutIfNeeded();
    ui.BuildRenderCommandsIfNeeded();
    renderer.Submit(ui.GetDrawList());
    ui.EndFrame();
}
```

实际执行顺序建议：

1. 收集输入；
2. 派发 UI 输入事件；
3. 执行 UI command/callback；
4. 应用数据绑定；
5. 更新动画；
6. 解析样式 dirty；
7. 计算布局 dirty；
8. 构建 paint/draw dirty；
9. 生成 render packet；
10. render thread 消费 packet。

### 2.3 核心分层

```text
Runtime/UI/
  Core/          Node、Tree、Context、Handle、Dirty、Lifecycle
  Style/         StyleValue、StyleSheet、Selector、Theme、Resolver
  Layout/        BoxModel、LayoutEngine、Measure、Flex、Grid、Anchor
  Events/        Input、HitTest、Dispatch、Focus、Navigation、Capture
  Widgets/       Panel、Text、Image、Button、Toggle、Slider、ScrollView...
  Animation/     Tween、Timeline、Transition、StateAnimator
  Binding/       ViewModel、Observable、BindingPath、Command
  Render/        DrawList、Paint、Batch、Clip、NineSlice、TextRun
  Text/          FontFace、FontAtlas、TextLayout、GlyphCache
  Assets/        UiDocument、Prefab、Loader、Serializer
  Debug/         Inspector、Stats、Validation
  Tests/         Unit、Golden、Stress
```

---

## 3. MVP 范围

第一版不要贪大。建议 MVP 实现：

### 3.1 MVP 必须有

- `UiContext`；
- `UiTree` / `UiNode`；
- `NodeId` generational handle；
- 父子层级；
- 基础样式：size、position、margin、padding、color、background、fontSize；
- 基础布局：absolute、vertical stack、horizontal stack；
- 基础渲染：rect、image、text；
- 基础事件：pointer move/down/up/click、keyboard focus；
- 基础控件：Panel、Text、Image、Button；
- dirty flags；
- UI 文档 JSON loader；
- 单元测试。

### 3.2 MVP 暂缓

- flex wrap；
- grid auto-placement；
- rich text；
- IME；
- accessibility；
- 双向文本；
- shader 特效；
- 可视化编辑器；
- 脚本绑定；
- 热重载。

### 3.3 MVP 验收标准

能实现以下 UI：

```text
Root Canvas
 └── MainMenu Panel
      ├── Title Text
      ├── Start Button
      ├── Settings Button
      └── Quit Button
```

并满足：

- 窗口 resize 后布局正确；
- 鼠标 hover/press/click 状态正确；
- Button click 可触发 command；
- Text 可显示 UTF-8 字符串；
- Image 可绘制纹理；
- 未改变的 UI 不重复 rebuild layout；
- 所有节点销毁后无内存泄漏；
- 至少 50 个基础单元测试通过。

---

## 4. 核心概念

### 4.1 UiContext

`UiContext` 是 UI 系统入口。它拥有或引用：

- UI tree；
- style resolver；
- layout engine；
- event dispatcher；
- focus manager；
- animation system；
- binding system；
- render builder；
- resource provider；
- frame allocator；
- logger。

建议 API：

```cpp
namespace ui {

struct UiContextDesc {
    IResourceProvider* resources = nullptr;
    IRendererBackend* renderer = nullptr;
    ITextBackend* text = nullptr;
    ILogger* logger = nullptr;
    float dpiScale = 1.0f;
    Vec2 viewportSize = {1280, 720};
};

class UiContext {
public:
    explicit UiContext(const UiContextDesc& desc);
    ~UiContext();

    UiDocumentId LoadDocument(std::string_view path);
    NodeId Instantiate(UiDocumentId doc, NodeId parent = NodeId{});
    void Destroy(NodeId node);

    void BeginFrame(float dt);
    void ProcessInput(const UiInputFrame& input);
    void Update(float dt);
    void BuildDrawList(UiDrawList& out);
    void EndFrame();

    UiTree& Tree();
    const UiTree& Tree() const;

    void SetViewportSize(Vec2 size);
    void SetDpiScale(float scale);
};

}
```

### 4.2 UiTree

`UiTree` 保存 retained 节点树。每个节点有稳定 `NodeId`。

建议不要在外部暴露裸指针。使用 generational handle 防止 use-after-free。

```cpp
struct NodeId {
    uint32_t index = UINT32_MAX;
    uint32_t generation = 0;

    bool IsValid() const { return index != UINT32_MAX; }
    friend bool operator==(NodeId, NodeId) = default;
};
```

内部 slot：

```cpp
struct NodeSlot {
    UiNode node;
    uint32_t generation = 1;
    bool alive = false;
    uint32_t nextFree = UINT32_MAX;
};
```

`UiTree` API：

```cpp
class UiTree {
public:
    NodeId CreateNode(WidgetType type, std::string name = {});
    void DestroyNode(NodeId id);

    bool IsAlive(NodeId id) const;
    UiNode* Get(NodeId id);
    const UiNode* Get(NodeId id) const;

    void AddChild(NodeId parent, NodeId child);
    void RemoveChild(NodeId child);
    void SetSiblingIndex(NodeId child, uint32_t index);

    NodeId GetRoot() const;
    NodeId FindByName(std::string_view name) const;
    NodeId FindByPath(std::string_view path) const;

    void MarkDirty(NodeId id, DirtyFlags flags);
    void MarkSubtreeDirty(NodeId id, DirtyFlags flags);
};
```

### 4.3 UiNode

节点是 UI 的基础实体。控件类型通过 `WidgetType` 区分；具体数据可以用组件结构或 variant 存储。

```cpp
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
    Custom
};

struct UiNode {
    NodeId id;
    WidgetType type = WidgetType::Panel;
    std::string name;

    NodeId parent;
    std::vector<NodeId> children;

    bool visible = true;
    bool enabled = true;
    bool focusable = false;
    bool clipping = false;
    int32_t zIndex = 0;

    Style style;
    ResolvedStyle resolvedStyle;
    LayoutBox layout;
    Transform2D transform;

    DirtyFlags dirty = DirtyFlags::All;
    UiStateFlags state = UiStateFlags::None;

    WidgetData data;
    EventHandlerList handlers;
};
```

### 4.4 DirtyFlags

Dirty 是 retained UI 性能的核心。

```cpp
enum class DirtyFlags : uint32_t {
    None      = 0,
    Style     = 1 << 0,
    Layout    = 1 << 1,
    Paint     = 1 << 2,
    Text      = 1 << 3,
    Transform = 1 << 4,
    HitTest   = 1 << 5,
    Binding   = 1 << 6,
    Children  = 1 << 7,
    All       = 0xFFFFFFFFu
};
```

规则：

| 修改内容 | 标记 dirty |
|---|---|
| width/height/margin/padding | Layout + Paint + HitTest |
| color/background/border | Paint |
| font/text/fontSize | Text + Layout + Paint |
| visibility | Layout + Paint + HitTest |
| transform | Transform + Paint + HitTest |
| children 增删 | Children + Layout + Paint |
| style class/state | Style + Layout + Paint |
| texture | Paint |
| scroll offset | Transform + Paint + HitTest |

Dirty 向上传播或向下传播要谨慎：

- layout size 变化通常需要影响父节点；
- style theme 变化通常需要影响子树；
- paint 变化通常不需要重算布局；
- text 内容变化可能影响自身 intrinsic size，进而影响父布局。

---

## 5. 坐标、单位与布局基础

### 5.1 坐标系

建议使用逻辑像素 `dp`，再通过 `dpiScale` 转换到物理像素。

```text
logical position -> multiply dpiScale -> framebuffer position
```

默认坐标：

- 原点在左上角；
- x 向右；
- y 向下；
- rect 表示为 `{x, y, width, height}`；
- 所有布局先在 logical space 计算；
- 渲染提交阶段再转换到 framebuffer space。

### 5.2 Rect 类型

```cpp
struct Vec2 {
    float x = 0;
    float y = 0;
};

struct Rect {
    float x = 0;
    float y = 0;
    float w = 0;
    float h = 0;

    bool Contains(Vec2 p) const {
        return p.x >= x && p.y >= y && p.x <= x + w && p.y <= y + h;
    }
};
```

### 5.3 Length 类型

UI 属性不能只有 float，需要支持 px、percent、auto。

```cpp
enum class LengthUnit : uint8_t {
    Auto,
    Px,
    Percent,
    Stretch
};

struct Length {
    LengthUnit unit = LengthUnit::Auto;
    float value = 0.0f;

    static Length Auto();
    static Length Px(float v);
    static Length Percent(float v);
    static Length Stretch(float weight = 1.0f);
};
```

### 5.4 Box model

每个节点有：

```text
margin
 border
  padding
   content
```

MVP 可以先忽略 border 对 layout 的复杂影响，但数据结构要预留。

```cpp
struct Edges {
    float left = 0;
    float top = 0;
    float right = 0;
    float bottom = 0;
};

struct LayoutBox {
    Rect marginBox;
    Rect borderBox;
    Rect paddingBox;
    Rect contentBox;
    Vec2 measuredSize;
};
```

---

## 6. 布局系统设计

### 6.1 LayoutMode

```cpp
enum class LayoutMode : uint8_t {
    Absolute,
    Anchor,
    Horizontal,
    Vertical,
    Flex,
    Grid
};
```

MVP 实现：

- Absolute；
- Horizontal；
- Vertical；
- Anchor 简化版。

Phase 2 实现：

- Flex grow/shrink/basis；
- Grid rows/columns；
- wrap；
- min/max constraint；
- aspect ratio。

### 6.2 布局输入

```cpp
struct LayoutStyle {
    LayoutMode mode = LayoutMode::Absolute;

    Length width = Length::Auto();
    Length height = Length::Auto();
    Length minWidth = Length::Auto();
    Length minHeight = Length::Auto();
    Length maxWidth = Length::Auto();
    Length maxHeight = Length::Auto();

    Edges margin;
    Edges padding;

    float gap = 0.0f;
    AlignItems alignItems = AlignItems::Start;
    JustifyContent justifyContent = JustifyContent::Start;

    Vec2 absolutePosition = {0, 0};
    Anchor anchor;
};
```

### 6.3 LayoutEngine API

```cpp
class LayoutEngine {
public:
    void Compute(UiTree& tree, NodeId root, Vec2 viewportSize);

private:
    Vec2 MeasureNode(UiTree& tree, NodeId id, LayoutConstraints constraints);
    void ArrangeNode(UiTree& tree, NodeId id, Rect finalRect);

    Vec2 MeasureAbsolute(UiTree&, NodeId, LayoutConstraints);
    Vec2 MeasureStack(UiTree&, NodeId, LayoutConstraints, Axis axis);

    void ArrangeAbsolute(UiTree&, NodeId, Rect);
    void ArrangeStack(UiTree&, NodeId, Rect, Axis axis);
};
```

### 6.4 Measure / Arrange 两阶段

采用类似 WPF/Flutter/Yoga 的两阶段：

1. **Measure**：计算节点期望尺寸；
2. **Arrange**：分配最终位置与大小。

伪代码：

```cpp
Vec2 LayoutEngine::MeasureNode(NodeId id, LayoutConstraints c) {
    UiNode& n = tree.Get(id);

    if (!n.visible) return {0, 0};

    if (!n.dirty.Has(Layout) && n.cachedConstraints == c) {
        return n.layout.measuredSize;
    }

    Vec2 contentSize;
    switch (n.resolvedStyle.layout.mode) {
        case LayoutMode::Absolute:
            contentSize = MeasureAbsolute(id, c);
            break;
        case LayoutMode::Vertical:
            contentSize = MeasureStack(id, c, Axis::Y);
            break;
        case LayoutMode::Horizontal:
            contentSize = MeasureStack(id, c, Axis::X);
            break;
        default:
            contentSize = MeasureAbsolute(id, c);
            break;
    }

    n.layout.measuredSize = ApplyMinMax(ResolveExplicitSize(n, contentSize), n.style);
    n.cachedConstraints = c;
    n.dirty.Clear(Layout);
    n.dirty.Set(Paint);
    return n.layout.measuredSize;
}
```

### 6.5 Text measure

Text 是特殊节点，它的 intrinsic size 由文本布局决定。

```cpp
Vec2 MeasureText(TextData& text, float maxWidth, const ResolvedTextStyle& style) {
    TextLayoutResult result = textBackend.Layout({
        .utf8 = text.value,
        .font = style.font,
        .fontSize = style.fontSize,
        .maxWidth = maxWidth,
        .wrap = style.wrap,
        .overflow = style.overflow
    });
    text.cachedLayout = result;
    return result.size;
}
```

Phase 1 可实现简单单行 text measure；Phase 2 接入完整 shaping/wrapping。

### 6.6 Anchor 布局

用于 HUD 很方便。

```cpp
struct Anchor {
    Vec2 min = {0, 0};  // 0..1
    Vec2 max = {0, 0};  // 0..1
    Vec2 pivot = {0.5f, 0.5f};
    Vec2 offsetMin = {0, 0};
    Vec2 offsetMax = {0, 0};
};
```

示例：

```json
{
  "type": "Panel",
  "name": "HealthBar",
  "layout": {
    "mode": "Anchor",
    "anchorMin": [0, 1],
    "anchorMax": [0, 1],
    "pivot": [0, 1],
    "position": [24, -24],
    "size": [300, 32]
  }
}
```

### 6.7 布局 dirty 策略

- 节点尺寸属性改变：自身 layout dirty；父节点 children/layout dirty；
- 节点位置属性改变：自身 layout dirty；通常不影响父 measure；
- 子节点增删：父 layout dirty；
- Text 内容改变：自身 text/layout dirty；父 layout dirty；
- viewport 改变：root layout dirty；
- DPI 改变：root style/layout/text/paint dirty。

---

## 7. 样式系统设计

### 7.1 样式目标

样式系统需要支持：

- inline style；
- class；
- id/name selector；
- type selector；
- state selector；
- theme token；
- inheritance；
- fallback/default style。

MVP 可以实现简化 selector，避免完整 CSS 复杂度。

### 7.2 Style 数据结构

```cpp
struct Color {
    float r = 1;
    float g = 1;
    float b = 1;
    float a = 1;
};

struct Style {
    // Layout
    LayoutStyle layout;

    // Visual
    Color backgroundColor = {0, 0, 0, 0};
    Color borderColor = {0, 0, 0, 0};
    float borderWidth = 0.0f;
    float borderRadius = 0.0f;
    Color tintColor = {1, 1, 1, 1};
    float opacity = 1.0f;

    // Text
    std::string fontFamily;
    float fontSize = 16.0f;
    Color textColor = {1, 1, 1, 1};
    TextAlign textAlign = TextAlign::Left;
    TextOverflow overflow = TextOverflow::Clip;
    bool wrap = false;

    // Interaction
    CursorType cursor = CursorType::Default;

    // Metadata
    std::vector<std::string> classes;
};
```

### 7.3 ResolvedStyle

`Style` 是用户输入；`ResolvedStyle` 是实际值。

```cpp
struct ResolvedStyle {
    LayoutStyle layout;
    Color backgroundColor;
    Color borderColor;
    float borderWidth;
    float borderRadius;
    Color tintColor;
    float opacity;
    FontId font;
    float fontSize;
    Color textColor;
    TextAlign textAlign;
    TextOverflow overflow;
    bool wrap;
};
```

### 7.4 Selector

MVP selector 支持：

```text
Button
.button
#startButton
Button:hover
Button:pressed
Button:disabled
.primary:hover
```

不支持：

```text
A > B
A B
A + B
:not()
:nth-child()
复杂 specificity
```

数据结构：

```cpp
struct StyleSelector {
    std::optional<WidgetType> type;
    std::optional<std::string> name;
    std::optional<std::string> className;
    UiStateFlags requiredStates = UiStateFlags::None;
};

struct StyleRule {
    StyleSelector selector;
    StylePatch patch;
    int priority = 0;
};
```

### 7.5 StyleResolver

```cpp
class StyleResolver {
public:
    void AddStyleSheet(StyleSheet sheet);
    void SetTheme(Theme theme);
    void Resolve(UiTree& tree, NodeId root);

private:
    ResolvedStyle ResolveNode(const UiNode& node, const ResolvedStyle* parent);
    bool Matches(const StyleSelector& selector, const UiNode& node) const;
};
```

### 7.6 状态样式

UI state flags：

```cpp
enum class UiStateFlags : uint32_t {
    None     = 0,
    Hover    = 1 << 0,
    Pressed  = 1 << 1,
    Focused  = 1 << 2,
    Disabled = 1 << 3,
    Checked  = 1 << 4,
    Selected = 1 << 5,
    Active   = 1 << 6,
    Error    = 1 << 7
};
```

当 state 改变：

```cpp
void UiTree::SetState(NodeId id, UiStateFlags state, bool enabled) {
    UiNode& n = GetChecked(id);
    UiStateFlags old = n.state;
    n.state = enabled ? (old | state) : (old & ~state);
    if (n.state != old) {
        MarkDirty(id, DirtyFlags::Style | DirtyFlags::Paint);
    }
}
```

### 7.7 Theme token

主题示例：

```json
{
  "tokens": {
    "color.panel": "#1f1f24cc",
    "color.primary": "#3a86ffff",
    "color.primary.hover": "#5a9bffff",
    "font.body": "NotoSans-Regular",
    "font.title": "NotoSans-Bold"
  }
}
```

样式中允许引用：

```json
{
  "selector": ".primaryButton",
  "style": {
    "backgroundColor": "$color.primary",
    "fontFamily": "$font.body"
  }
}
```

Resolver 在加载时把 token resolve 成实际值；theme 切换时标记 root style dirty。

---

## 8. 事件系统设计

### 8.1 输入事件模型

引擎输入系统转换为 UI 输入帧：

```cpp
struct UiInputFrame {
    std::vector<PointerEvent> pointerEvents;
    std::vector<KeyEvent> keyEvents;
    std::vector<TextInputEvent> textEvents;
    std::vector<GamepadNavEvent> navEvents;
};
```

Pointer：

```cpp
enum class PointerEventType {
    Move,
    Down,
    Up,
    Wheel,
    Cancel
};

struct PointerEvent {
    PointerEventType type;
    uint32_t pointerId = 0;
    PointerKind kind = PointerKind::Mouse;
    Vec2 position;
    Vec2 delta;
    MouseButton button = MouseButton::Left;
    float wheelDelta = 0.0f;
    double timestamp = 0.0;
};
```

Key：

```cpp
struct KeyEvent {
    KeyEventType type;
    KeyCode key;
    KeyModifiers modifiers;
    bool repeat = false;
};

struct TextInputEvent {
    std::string utf8;
};
```

### 8.2 事件阶段

使用 capture-target-bubble 三阶段：

```text
Root -> Parent -> Target       capture
Target                         target
Target -> Parent -> Root       bubble
```

```cpp
enum class EventPhase {
    Capture,
    Target,
    Bubble
};

struct UiEvent {
    EventType type;
    NodeId target;
    NodeId currentTarget;
    EventPhase phase;
    bool handled = false;
    bool stopPropagation = false;
};
```

### 8.3 事件派发 API

```cpp
using EventCallback = std::function<void(UiEvent&)>;

struct EventHandler {
    EventType type;
    EventPhase phase;
    EventCallback callback;
};

class EventDispatcher {
public:
    void Dispatch(UiTree& tree, UiEvent& event);
    void AddHandler(NodeId id, EventType type, EventPhase phase, EventCallback cb);
    void RemoveHandlers(NodeId id);
};
```

### 8.4 Hit testing

Hit test 从顶层向下，按 zIndex 和 sibling order 反向遍历。

```cpp
NodeId HitTest(UiTree& tree, NodeId root, Vec2 p) {
    UiNode& n = tree.Get(root);
    if (!n.visible || !n.enabled) return {};
    if (!n.layout.borderBox.Contains(p)) return {};

    auto children = n.children;
    SortByZAndSiblingDescending(children);

    for (NodeId child : children) {
        if (NodeId hit = HitTest(tree, child, p); hit.IsValid()) {
            return hit;
        }
    }

    if (n.resolvedStyle.pointerEvents != PointerEvents::None) {
        return root;
    }
    return {};
}
```

Hit test 要考虑：

- visible/enabled；
- opacity 为 0 是否可点，建议由 `pointerEvents` 决定；
- clipping；
- transform；
- modal layer；
- pointer capture；
- scroll view content offset。

### 8.5 Pointer capture

当前公开实现使用 `UiContext::GetPointerCapture(uint32_t pointer_id) const` 查询指定
指针实际持有的捕获节点；没有有效捕获时返回无效 `NodeId`，不包含悬停状态。
游戏输入门控可将当前位置的 `HitTest` 与鼠标指针 `0` 的实际捕获取或：滑条按住
后即使拖到面板外仍阻止场景滚轮/旋转，松开后恢复场景输入；旧悬停不能继续
屏蔽已经移到天空的指针。该查询不修改捕获状态，也不需要构建 UI 调试快照。

用于拖拽、slider、scrollbar。

```cpp
class PointerCaptureManager {
public:
    void Capture(uint32_t pointerId, NodeId node);
    void Release(uint32_t pointerId, NodeId node);
    NodeId GetCapture(uint32_t pointerId) const;
};
```

规则：

- Down 后控件可 capture pointer；
- capture 后 move/up 都派给 capture 节点；
- up/cancel 自动释放；
- 节点销毁时释放 capture。

### 8.6 Click 合成

Button 不直接监听底层 down/up 判断 click，EventSystem 应合成 click：

1. pointer down 命中节点 A；
2. A 或其父节点获得 pressed；
3. pointer up 命中仍在 A 范围内；
4. 发送 click 事件；
5. 清理 pressed。

需要处理：

- pointer 移出再移入；
- disabled；
- pointer capture；
- 双击可 Phase 2。

### 8.7 FocusManager

```cpp
class FocusManager {
public:
    NodeId GetFocused() const;
    void SetFocused(UiTree& tree, NodeId id, FocusReason reason);
    void ClearFocus(UiTree& tree);

    bool MoveFocus(UiTree& tree, NavigationDirection dir);
    void RegisterFocusable(NodeId id);
    void Unregister(NodeId id);
};
```

Focus 状态改变时：

- old focused: remove `Focused` state，发送 blur；
- new focused: add `Focused` state，发送 focus；
- 标记 style/paint dirty。

### 8.8 手柄/键盘导航

导航方向：

```cpp
enum class NavigationDirection {
    Up,
    Down,
    Left,
    Right,
    Next,
    Previous,
    Submit,
    Cancel
};
```

每个节点可配置：

```cpp
struct NavigationConfig {
    NavigationMode mode = NavigationMode::Automatic;
    NodeId up;
    NodeId down;
    NodeId left;
    NodeId right;
    NodeId next;
    NodeId previous;
};
```

Automatic 策略：

- 获取所有 visible/enabled/focusable 节点；
- 根据当前节点中心点与方向向量计算候选；
- 排除方向不匹配节点；
- 选择角度最小、距离最近者；
- ScrollView 内优先滚动到可见。

正式项目建议支持显式邻居，因为复杂 UI 自动导航常常不符合设计意图。

---

## 9. 控件系统设计

### 9.1 控件基类策略

有两种实现方式：

#### 方案 A：继承式 Widget

```cpp
class Widget {
public:
    virtual void OnEvent(UiEvent& e) {}
    virtual void OnPaint(PaintContext& ctx) {}
    virtual Vec2 Measure(LayoutConstraints c) {}
};
```

优点：直观。缺点：虚函数多、序列化和数据布局较复杂。

#### 方案 B：数据驱动 + WidgetBehavior 表

```cpp
struct WidgetBehavior {
    void (*OnEvent)(UiContext&, NodeId, UiEvent&);
    void (*OnPaint)(UiContext&, NodeId, PaintContext&);
    Vec2 (*Measure)(UiContext&, NodeId, LayoutConstraints);
};
```

优点：更接近引擎风格，易序列化，数据和行为分离。  
建议采用 **方案 B**。

### 9.2 WidgetData

```cpp
struct TextData {
    std::string text;
    TextLayoutResult cachedLayout;
};

struct ImageData {
    TextureId texture;
    Rect uv = {0, 0, 1, 1};
    ImageScaleMode scaleMode = ImageScaleMode::Stretch;
};

struct ButtonData {
    std::string command;
    bool pressedInside = false;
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

using WidgetData = std::variant<PanelData, TextData, ImageData, ButtonData, ToggleData, SliderData, ScrollViewData, ListViewData, InputFieldData>;
```

### 9.3 Panel

Panel 是容器，负责背景和子布局。

Paint：

- background rect；
- border；
- optional clipping；
- children 由 render traversal 继续处理。

### 9.4 Text

Text 属性：

```cpp
struct TextData {
    std::string text;
    std::string localizationKey;
    TextLayoutResult cachedLayout;
    bool layoutValid = false;
};
```

API：

```cpp
void SetText(NodeId id, std::string_view text);
std::string_view GetText(NodeId id) const;
```

SetText 时：

```cpp
MarkDirty(id, DirtyFlags::Text | DirtyFlags::Layout | DirtyFlags::Paint);
MarkParentDirtyForLayout(id);
```

### 9.5 Image

Image 支持：

- stretch；
- preserve aspect；
- cover；
- contain；
- nine-slice；
- tint。

MVP 先实现 stretch 和 tint。

```cpp
struct ImageData {
    TextureId texture;
    Rect uv;
    ImageScaleMode scaleMode;
    NineSlice nineSlice;
};
```

### 9.6 Button

Button 本质是可 focus/click 的容器。建议允许 Button 有子节点：

```text
Button
 ├── Background Image
 └── Label Text
```

Button 行为：

- focusable = true；
- pointer enter: Hover state；
- pointer down: Pressed state + pointer capture；
- pointer up inside: dispatch Click + execute command；
- keyboard/gamepad submit: Click + command；
- disabled: 不接收事件。

伪代码：

```cpp
void Button_OnEvent(UiContext& ctx, NodeId id, UiEvent& e) {
    UiNode& node = ctx.Tree().GetChecked(id);
    auto& button = node.GetData<ButtonData>();

    switch (e.type) {
        case EventType::PointerEnter:
            ctx.Tree().SetState(id, UiStateFlags::Hover, true);
            break;
        case EventType::PointerLeave:
            ctx.Tree().SetState(id, UiStateFlags::Hover, false);
            ctx.Tree().SetState(id, UiStateFlags::Pressed, false);
            break;
        case EventType::PointerDown:
            if (e.AsPointer().button == MouseButton::Left) {
                button.pressedInside = true;
                ctx.CapturePointer(e.AsPointer().pointerId, id);
                ctx.Focus().SetFocused(ctx.Tree(), id, FocusReason::Pointer);
                ctx.Tree().SetState(id, UiStateFlags::Pressed, true);
                e.handled = true;
            }
            break;
        case EventType::PointerUp:
            if (button.pressedInside) {
                button.pressedInside = false;
                ctx.ReleasePointer(e.AsPointer().pointerId, id);
                ctx.Tree().SetState(id, UiStateFlags::Pressed, false);
                if (ctx.HitTest(e.AsPointer().position) == id) {
                    ctx.DispatchClick(id);
                    ctx.Commands().Execute(button.command, id);
                }
                e.handled = true;
            }
            break;
        case EventType::NavigationSubmit:
            ctx.DispatchClick(id);
            ctx.Commands().Execute(button.command, id);
            e.handled = true;
            break;
        default:
            break;
    }
}
```

### 9.7 ScrollView

Phase 2 实现。结构建议：

```text
ScrollView
 ├── Viewport        clipping = true
 │    └── Content
 ├── VerticalScrollbar
 └── HorizontalScrollbar
```

数据：

```cpp
struct ScrollViewData {
    Vec2 scrollOffset;
    Vec2 contentSize;
    bool allowHorizontal = false;
    bool allowVertical = true;
    bool dragging = false;
};
```

滚动影响：

- content transform dirty；
- paint dirty；
- hit test dirty；
- 不一定 layout dirty。

### 9.8 ListView

Phase 2/3 实现虚拟化。不要为 10,000 个 item 创建 10,000 个节点。

```cpp
struct ListViewData {
    uint32_t itemCount = 0;
    float itemHeight = 32.0f;
    std::function<void(NodeId itemNode, uint32_t index)> bindItem;
    std::vector<NodeId> pooledItems;
    uint32_t firstVisibleIndex = 0;
    uint32_t visibleCount = 0;
};
```

虚拟化策略：

1. 根据 scroll offset 计算 firstVisibleIndex；
2. 根据 viewport height 计算 visibleCount；
3. 只创建 `visibleCount + buffer` 个 item 节点；
4. 复用节点并调用 bindItem；
5. content height 设置为 `itemCount * itemHeight`。

---

## 10. 数据绑定与 ViewModel

### 10.1 目标

解决 retained UI 状态同步问题：游戏数据变化时 UI 自动更新，UI 操作触发游戏 command。

### 10.2 Binding 基本模型

```text
ViewModel property -> UI property
UI event -> Command
```

示例：

```json
{
  "type": "Text",
  "name": "GoldText",
  "bindings": {
    "text": "player.gold | format:'Gold: {}'"
  }
}
```

```json
{
  "type": "Button",
  "name": "StartButton",
  "command": "mainMenu.startGame"
}
```

### 10.3 MVP Binding 设计

MVP 不实现复杂表达式语言，只支持简单路径：

```text
player.name
player.hp
settings.masterVolume
inventory.items.count
```

格式化可用内置 format string：

```cpp
struct BindingDesc {
    NodeId node;
    UiProperty property;
    std::string path;
    std::string format;
    BindingMode mode = BindingMode::OneWay;
};
```

### 10.4 ViewModel 接口

```cpp
class IViewModel {
public:
    virtual ~IViewModel() = default;

    virtual bool GetValue(std::string_view path, VariantValue& out) const = 0;
    virtual bool SetValue(std::string_view path, const VariantValue& value) = 0;
    virtual uint64_t GetVersion(std::string_view path) const = 0;
};
```

`VariantValue`：

```cpp
using VariantValue = std::variant<std::monostate, bool, int64_t, double, std::string, Vec2, Color>;
```

### 10.5 BindingSystem

```cpp
class BindingSystem {
public:
    void SetViewModel(IViewModel* vm);
    BindingId AddBinding(const BindingDesc& desc);
    void RemoveBindings(NodeId node);
    void Update(UiTree& tree);

private:
    struct RuntimeBinding {
        BindingDesc desc;
        uint64_t lastVersion = 0;
    };

    std::vector<RuntimeBinding> bindings;
};
```

Update 策略：

- 每帧检查 version；
- version 变化才读取值；
- 应用到 UI property；
- property setter 负责 dirty。

### 10.6 CommandSystem

```cpp
using CommandCallback = std::function<void(const CommandContext&)>;

struct CommandContext {
    UiContext* ui;
    NodeId source;
    VariantValue parameter;
};

class CommandSystem {
public:
    void Register(std::string name, CommandCallback cb);
    bool Execute(std::string_view name, NodeId source, VariantValue parameter = {});
};
```

示例：

```cpp
ui.Commands().Register("mainMenu.startGame", [](const CommandContext& ctx) {
    Game::StartNewGame();
});
```

### 10.7 Two-way binding

Phase 2 支持。用于 InputField、Slider、Toggle。

规则：

- UI 输入改变临时值；
- commit 时写回 ViewModel；
- ViewModel 写回时避免循环更新；
- 使用 `BindingUpdateSourceTrigger` 控制。

```cpp
enum class BindingUpdateSourceTrigger {
    OnChange,
    OnCommit,
    Explicit
};
```

---

## 11. 渲染系统设计

### 11.1 渲染策略

UI retained tree 不直接调用 GPU。它生成 `UiDrawList`：

```text
UiTree -> Paint traversal -> UiDrawList -> RendererBackend -> GPU
```

这样可以：

- 与引擎渲染后端解耦；
- 易测试；
- 易批处理；
- render thread 安全消费；
- debug UI 和 runtime UI 共享提交格式。

### 11.2 Draw command

```cpp
enum class DrawCommandType : uint8_t {
    Rect,
    Image,
    Text,
    CustomMesh,
    PushClip,
    PopClip
};

struct DrawRectCmd {
    Rect rect;
    Color color;
    float radius;
};

struct DrawImageCmd {
    Rect rect;
    Rect uv;
    TextureId texture;
    Color tint;
    NineSlice nineSlice;
};

struct DrawTextCmd {
    Rect rect;
    FontId font;
    float fontSize;
    Color color;
    TextLayoutHandle layout;
};

struct UiDrawCommand {
    DrawCommandType type;
    uint32_t layer;
    NodeId source;
    union or variant payload;
};
```

建议用 tagged struct/vector，而不是大量虚对象。

### 11.3 UiDrawList

```cpp
class UiDrawList {
public:
    void Clear();
    void PushClip(Rect rect);
    void PopClip();
    void AddRect(Rect rect, Color color, float radius = 0.0f);
    void AddImage(Rect rect, TextureId texture, Rect uv, Color tint);
    void AddText(Rect rect, TextLayoutHandle layout, Color color);

    std::span<const UiDrawCommand> Commands() const;
};
```

### 11.4 Paint traversal

```cpp
void PaintNode(UiContext& ctx, NodeId id, PaintContext& pc) {
    UiNode& n = ctx.Tree().GetChecked(id);
    if (!n.visible) return;

    if (n.resolvedStyle.opacity <= 0.0f && n.resolvedStyle.pointerEvents == PointerEvents::None) {
        return;
    }

    if (n.clipping) {
        pc.drawList.PushClip(n.layout.borderBox);
    }

    PaintBackgroundAndBorder(n, pc);
    WidgetBehaviorTable[n.type].OnPaint(ctx, id, pc);

    auto children = n.children;
    SortByZAndSiblingAscending(children);
    for (NodeId child : children) {
        PaintNode(ctx, child, pc);
    }

    if (n.clipping) {
        pc.drawList.PopClip();
    }
}
```

### 11.5 Batching

RendererBackend 应尽量合批：

Batch key：

```text
pipeline/shader + texture + fontAtlas + clipRect + blendMode
```

UI 常见性能问题：

- clip rect 过多导致 batch 断裂；
- 文本 glyph atlas 切换；
- 每个控件独立材质；
- 滥用 render target；
- 每帧重建大文本；
- 大量半透明层过度绘制。

### 11.6 Render packet

如引擎有 render thread，不要让 render thread 访问 UiTree。生成不可变 packet：

```cpp
struct UiRenderPacket {
    std::vector<UiVertex> vertices;
    std::vector<uint32_t> indices;
    std::vector<Batch> batches;
};
```

`UiContext::BuildDrawList()` 在 main thread 生成命令，`UiRendererBackend::Compile()` 转换成 packet，然后提交 render thread。

---

## 12. 文本系统设计

### 12.1 文本目标

Runtime UI 文本至少需要：

- UTF-8 输入；
- 字体资源；
- glyph atlas；
- 文本测量；
- 单行和多行布局；
- fallback font；
- localization 长文本处理；
- Phase 2 支持复杂脚本 shaping、RTL、emoji。

### 12.2 接口抽象

```cpp
class ITextBackend {
public:
    virtual ~ITextBackend() = default;

    virtual FontId LoadFont(std::string_view family, std::string_view path) = 0;
    virtual TextLayoutHandle LayoutText(const TextLayoutDesc& desc) = 0;
    virtual Vec2 GetLayoutSize(TextLayoutHandle handle) const = 0;
    virtual void BuildTextGeometry(TextLayoutHandle handle, std::vector<UiVertex>& outVertices, std::vector<uint32_t>& outIndices) = 0;
};
```

### 12.3 TextLayoutDesc

```cpp
struct TextLayoutDesc {
    std::string utf8;
    FontId font;
    float fontSize;
    float maxWidth;
    bool wrap;
    TextAlign align;
    TextOverflow overflow;
};
```

### 12.4 缓存策略

Text cache key：

```text
utf8 + font + fontSize + maxWidth + wrap + align + overflow + dpiScale
```

当以下内容变化时，text dirty：

- text；
- font；
- font size；
- max width；
- wrap；
- DPI；
- language/font fallback。

### 12.5 MVP 文本实现建议

MVP 可以先做：

- UTF-8 decode；
- 每个 codepoint 映射 glyph；
- 单行 layout；
- 简单换行；
- 左/中/右对齐；
- bitmap/SDF glyph atlas。

Phase 2 再接入完整 shaping 后端。

---

## 13. 动画系统设计

### 13.1 动画目标

支持：

- property tween；
- hover/pressed/focused 状态 transition；
- panel open/close；
- opacity/position/scale/color；
- easing；
- callback；
- timeline。

### 13.2 Animatable property

```cpp
enum class AnimProperty {
    Opacity,
    PositionX,
    PositionY,
    Width,
    Height,
    ScaleX,
    ScaleY,
    Rotation,
    BackgroundColor,
    TextColor
};
```

### 13.3 Tween

```cpp
struct TweenDesc {
    NodeId node;
    AnimProperty property;
    VariantValue from;
    VariantValue to;
    float duration = 0.2f;
    float delay = 0.0f;
    EaseType ease = EaseType::OutCubic;
};

class AnimationSystem {
public:
    AnimationId StartTween(const TweenDesc& desc);
    void Stop(AnimationId id);
    void StopAll(NodeId node);
    void Update(UiTree& tree, float dt);
};
```

### 13.4 Dirty 策略

动画更新 property 时：

| 属性 | Dirty |
|---|---|
| opacity/color | Paint |
| position/scale/rotation | Transform + Paint + HitTest |
| width/height | Layout + Paint + HitTest |
| fontSize | Text + Layout + Paint |

### 13.5 状态 transition

样式可声明：

```json
{
  "selector": ".primaryButton",
  "transitions": {
    "backgroundColor": { "duration": 0.12, "ease": "OutQuad" },
    "scale": { "duration": 0.08, "ease": "OutBack" }
  }
}
```

当 `Hover`/`Pressed` 状态改变，StyleResolver 得到新 style，AnimationSystem 对差异属性启动 tween。

MVP 可以先不做自动 transition，只提供显式 tween API。

---

## 14. UI 文档与资源格式

### 14.1 文件格式选择

建议 MVP 使用 JSON：

- 容易手写；
- 容易被 Codex 生成；
- 容易被工具导出；
- 调试简单。

后续可改为二进制 prefab cache，但源码格式仍保留 JSON 或 YAML。

文件扩展名建议：

```text
.ui.json
.uistyle.json
.uitheme.json
```

### 14.2 UI Document 示例

```json
{
  "name": "MainMenu",
  "stylesheets": ["ui/styles/default.uistyle.json"],
  "root": {
    "type": "Panel",
    "name": "Root",
    "layout": {
      "mode": "Anchor",
      "anchorMin": [0, 0],
      "anchorMax": [1, 1]
    },
    "style": {
      "backgroundColor": "#00000000"
    },
    "children": [
      {
        "type": "Panel",
        "name": "MenuPanel",
        "classes": ["panel"],
        "layout": {
          "mode": "Vertical",
          "width": 420,
          "height": "auto",
          "gap": 16,
          "padding": [32, 32, 32, 32],
          "anchorMin": [0.5, 0.5],
          "anchorMax": [0.5, 0.5],
          "pivot": [0.5, 0.5]
        },
        "children": [
          {
            "type": "Text",
            "name": "Title",
            "classes": ["title"],
            "text": "My Game"
          },
          {
            "type": "Button",
            "name": "StartButton",
            "classes": ["button", "primary"],
            "command": "mainMenu.start",
            "children": [
              { "type": "Text", "name": "Label", "text": "Start Game" }
            ]
          },
          {
            "type": "Button",
            "name": "QuitButton",
            "classes": ["button"],
            "command": "mainMenu.quit",
            "children": [
              { "type": "Text", "name": "Label", "text": "Quit" }
            ]
          }
        ]
      }
    ]
  }
}
```

### 14.3 StyleSheet 示例

```json
{
  "rules": [
    {
      "selector": ".panel",
      "style": {
        "backgroundColor": "#1f1f24dd",
        "borderRadius": 12
      }
    },
    {
      "selector": ".title",
      "style": {
        "fontFamily": "$font.title",
        "fontSize": 42,
        "textColor": "#ffffffff",
        "margin": [0, 0, 0, 24]
      }
    },
    {
      "selector": ".button",
      "style": {
        "height": 56,
        "backgroundColor": "#33333aff",
        "borderRadius": 8,
        "padding": [16, 12, 16, 12]
      }
    },
    {
      "selector": ".button:hover",
      "style": {
        "backgroundColor": "#44444eff"
      }
    },
    {
      "selector": ".button:pressed",
      "style": {
        "backgroundColor": "#222228ff"
      }
    },
    {
      "selector": ".primary",
      "style": {
        "backgroundColor": "$color.primary"
      }
    }
  ]
}
```

### 14.4 Loader 流程

```text
LoadDocument(path)
  -> parse JSON
  -> load referenced stylesheets
  -> recursively create nodes
  -> apply inline style/classes/name/type/text/texture/command
  -> register bindings
  -> mark subtree dirty All
  -> return UiDocumentId or NodeId instance
```

### 14.5 错误处理

Loader 不应 crash。错误记录到日志，并尽量创建 fallback UI。

错误示例：

- unknown widget type；
- unknown style property；
- invalid color；
- missing texture；
- invalid command name；
- duplicate node name；
- malformed binding path。

推荐结构：

```cpp
struct UiLoadError {
    std::string file;
    int line = 0;
    int column = 0;
    std::string message;
    Severity severity;
};
```

---

## 15. 资源系统接口

UI 不应直接访问引擎资源管理器实现。定义接口：

```cpp
class IResourceProvider {
public:
    virtual ~IResourceProvider() = default;

    virtual TextureId LoadTexture(std::string_view path) = 0;
    virtual FontId LoadFont(std::string_view family, std::string_view path) = 0;
    virtual std::string LoadTextFile(std::string_view path) = 0;
    virtual bool Exists(std::string_view path) const = 0;
};
```

资源引用策略：

- UI 文档使用 logical path；
- resource provider 负责映射到 pak/asset database；
- resource provider 返回 stable handle；
- UI 不拥有 GPU texture，只持有 handle；
- 资源卸载由资源系统统一管理。

---

## 16. 生命周期与内存管理

### 16.1 节点生命周期

```text
Create -> Mount -> Active -> Hidden/Disabled -> DestroyPending -> Destroyed
```

MVP 可简化为 alive/not alive，但事件和动画系统必须处理节点销毁。

销毁节点时必须：

- 递归销毁子节点；
- 移除事件 handler；
- 移除 binding；
- 停止 animation；
- 释放 pointer capture；
- 如果是 focused，清除 focus；
- 从父节点 children 移除；
- generation++；
- slot 放回 free list。

### 16.2 避免悬挂引用

禁止长期保存 `UiNode*`。外部只能保存 `NodeId`。

错误示例：

```cpp
UiNode* button = ui.Tree().Get(id);
// 后续帧使用 button，可能已失效
```

正确示例：

```cpp
NodeId button = ui.Tree().FindByName("StartButton");
if (ui.Tree().IsAlive(button)) {
    ui.SetText(button, "Start");
}
```

### 16.3 每帧分配控制

UI runtime 禁止大量 per-frame heap allocation。

建议：

- `UiDrawList` 复用 vector capacity；
- event path 使用 frame allocator；
- hit test 临时列表使用 scratch allocator；
- text layout cache 复用；
- ListView item pooling；
- 避免每帧创建 lambda/function。

### 16.4 Threading

MVP 规则：

- UI tree 只能在 main thread 修改；
- input 在 main thread 传入；
- draw list 可在 main thread 生成；
- render packet 可交给 render thread；
- render thread 不访问 UiTree。

如果后台线程要更新 ViewModel，应投递到 main thread queue：

```cpp
ui.Post([=] {
    viewModel.Set("player.gold", newGold);
});
```

---

## 17. Modal、Popup 与 Layer

### 17.1 Layer 模型

Runtime UI 常有多个层：

```text
HUDLayer
MenuLayer
PopupLayer
TooltipLayer
ModalLayer
DebugLayer
```

建议 root 下创建固定 layer 节点：

```text
UIRoot
 ├── HUDLayer
 ├── MenuLayer
 ├── PopupLayer
 ├── TooltipLayer
 └── ModalLayer
```

### 17.2 Modal 规则

当 modal 打开：

- modal 节点加入 modal stack；
- hit test 只允许 modal 顶层及其子树；
- focus trap 在 modal 子树内；
- Cancel/Back 默认关闭 modal 或发送 cancel command；
- modal 关闭后恢复之前 focus。

```cpp
class ModalManager {
public:
    void Push(NodeId modalRoot);
    void Pop(NodeId modalRoot);
    NodeId Top() const;
    bool IsBlocked(NodeId node) const;
};
```

### 17.3 Tooltip

Phase 2 实现。规则：

- hover delay 后显示；
- pointer move 超出目标隐藏；
- tooltip 不抢 focus；
- tooltip layer 最高，但 pointerEvents 默认 none。

---

## 18. UI API 草案

### 18.1 创建与属性设置

```cpp
NodeId root = ui.Tree().GetRoot();
NodeId panel = ui.Create(WidgetType::Panel, "Panel");
ui.Tree().AddChild(root, panel);

ui.SetLayout(panel, LayoutStyle{
    .mode = LayoutMode::Vertical,
    .width = Length::Px(400),
    .height = Length::Auto(),
    .padding = Edges{24, 24, 24, 24},
    .gap = 12
});

NodeId title = ui.CreateText("Title", "Main Menu");
ui.Tree().AddChild(panel, title);

NodeId start = ui.CreateButton("StartButton");
ui.SetCommand(start, "mainMenu.start");
ui.Tree().AddChild(panel, start);
```

### 18.2 便捷 API

```cpp
class UiBuilder {
public:
    NodeId Panel(std::string_view name, NodeId parent);
    NodeId Text(std::string_view name, std::string_view text, NodeId parent);
    NodeId Image(std::string_view name, TextureId texture, NodeId parent);
    NodeId Button(std::string_view name, std::string_view label, NodeId parent, std::string_view command);
};
```

### 18.3 查询 API

```cpp
NodeId UiContext::Find(std::string_view name) const;
NodeId UiContext::FindByPath(std::string_view path) const;

template<class T>
T* UiContext::GetWidgetData(NodeId id);
```

### 18.4 属性 API

```cpp
void SetVisible(NodeId id, bool visible);
void SetEnabled(NodeId id, bool enabled);
void SetText(NodeId id, std::string_view text);
void SetTexture(NodeId id, TextureId texture);
void SetStyle(NodeId id, const Style& style);
void AddClass(NodeId id, std::string_view className);
void RemoveClass(NodeId id, std::string_view className);
void SetCommand(NodeId id, std::string_view command);
```

所有 setter 都必须自动标记 dirty。禁止外部直接改内部字段。

---

## 19. 状态同步与事件副作用规则

UI event handler 中可以：

- 改 UI 属性；
- 执行 command；
- 请求打开/关闭页面；
- 修改 ViewModel；
- 播放动画。

但必须遵守：

1. 不要在事件派发迭代 children 时立即删除当前遍历结构。使用 deferred mutation queue。
2. 不要在 layout pass 中触发事件。
3. 不要在 paint pass 中修改 UI tree。
4. 不要让 render thread 调用 UI setter。
5. 不要在 binding update 中无限触发 model change。

### 19.1 Deferred mutation queue

```cpp
class UiMutationQueue {
public:
    void Enqueue(std::function<void()> fn);
    void Flush();
};
```

事件派发期间如果需要 DestroyNode，放入队列，事件结束后 flush。

MVP 可简单禁止在事件中销毁节点，并 assert；正式版建议实现 queue。

---

## 20. 性能预算

### 20.1 目标预算

参考目标，不是硬性标准：

| 场景 | 节点数 | UI CPU 预算 |
|---|---:|---:|
| HUD | 50-200 | < 0.2 ms |
| 主菜单 | 100-500 | < 0.5 ms |
| 背包/商店 | 500-2000 | < 1.5 ms |
| 大型 MMO UI | 2000-5000 | < 3 ms |

### 20.2 关键优化点

- Dirty flag；
- layout cache；
- text layout cache；
- draw command reuse；
- glyph atlas；
- image atlas；
- list virtualization；
- event hit test cache；
- z-order cache；
- style resolve cache；
- avoid per-frame string compare。

### 20.3 统计指标

`UiStats`：

```cpp
struct UiStats {
    uint32_t nodeCount;
    uint32_t visibleNodeCount;
    uint32_t styleResolvedCount;
    uint32_t layoutMeasuredCount;
    uint32_t layoutArrangedCount;
    uint32_t paintedNodeCount;
    uint32_t drawCommandCount;
    uint32_t drawBatchCount;
    uint32_t textLayoutCount;
    uint32_t hitTestCount;
    float styleMs;
    float layoutMs;
    float eventMs;
    float paintMs;
    float totalMs;
};
```

需要在 debug overlay 和日志中可读。

---

## 21. Debug 与诊断工具

### 21.1 必备 debug 功能

- 显示 UI tree；
- 选中节点并显示 layout rect；
- 显示 dirty flags；
- 显示 resolved style；
- 显示 focus node；
- 显示 hover/pressed node；
- 显示 draw command count；
- 显示 clipping rect；
- 显示 hit test target；
- 显示 layout rebuild count。

### 21.2 UiInspector API

```cpp
class UiInspector {
public:
    void DrawOverlay(UiContext& ui);
    void Select(NodeId id);
    NodeId GetSelected() const;
    void SetShowLayoutRects(bool enabled);
    void SetShowDirty(bool enabled);
};
```

Debug overlay 可以用已有 immediate UI 实现，或者直接画 rect/text draw commands。

---

## 22. 测试方案

### 22.1 单元测试

必须覆盖：

- NodeId generation；
- create/destroy node；
- parent/child add/remove；
- dirty flag propagation；
- style selector matching；
- layout measure/arrange；
- text setter dirty；
- hit test z-order；
- event capture/bubble；
- focus set/clear；
- button click；
- command execution；
- document loader invalid input。

### 22.2 Layout 测试示例

```cpp
TEST(LayoutVerticalStack, ComputesChildrenPositions) {
    UiContext ui = CreateTestUi({.viewportSize = {800, 600}});
    NodeId root = ui.Tree().GetRoot();
    NodeId panel = ui.CreatePanel("panel");
    ui.Tree().AddChild(root, panel);

    ui.SetLayout(panel, VerticalLayout({.width = 200, .padding = 10, .gap = 5}));
    NodeId a = ui.CreatePanel("a");
    NodeId b = ui.CreatePanel("b");
    ui.SetSize(a, 100, 20);
    ui.SetSize(b, 100, 30);
    ui.Tree().AddChild(panel, a);
    ui.Tree().AddChild(panel, b);

    ui.LayoutIfNeeded();

    EXPECT_EQ(ui.GetLayout(a).borderBox.y, 10);
    EXPECT_EQ(ui.GetLayout(b).borderBox.y, 35);
}
```

### 22.3 Golden image 测试

Phase 2 加入：

- 固定 viewport；
- 固定字体；
- 固定 UI document；
- 渲染到 offscreen；
- 与 reference image 比较。

注意文本抗锯齿可能平台差异大，golden 测试应允许小误差。

### 22.4 Stress 测试

- 创建/销毁 10,000 节点；
- 1,000 个 button hit test；
- 10,000 行 ListView 虚拟化；
- 大量 text 更新；
- resize viewport 100 次；
- theme 切换；
- modal stack push/pop；
- 节点销毁时仍有 animation/binding/capture/focus。

---

## 23. 建议目录结构

```text
Engine/
  Runtime/
    UI/
      CMakeLists.txt
      Public/
        UI/
          UiContext.h
          UiTypes.h
          UiNode.h
          UiTree.h
          UiStyle.h
          UiLayout.h
          UiEvents.h
          UiDrawList.h
          UiDocument.h
          UiBinding.h
          UiAnimation.h
      Private/
        Core/
          UiContext.cpp
          UiTree.cpp
          UiDirty.cpp
        Style/
          StyleResolver.cpp
          StyleSheet.cpp
          Theme.cpp
          ColorParser.cpp
        Layout/
          LayoutEngine.cpp
          LayoutStack.cpp
          LayoutAnchor.cpp
          LayoutTextMeasure.cpp
        Events/
          EventDispatcher.cpp
          HitTest.cpp
          FocusManager.cpp
          Navigation.cpp
          PointerCapture.cpp
        Widgets/
          WidgetRegistry.cpp
          PanelWidget.cpp
          TextWidget.cpp
          ImageWidget.cpp
          ButtonWidget.cpp
          ToggleWidget.cpp
          SliderWidget.cpp
          ScrollViewWidget.cpp
          ListViewWidget.cpp
        Render/
          UiDrawList.cpp
          UiPainter.cpp
          UiRenderCompiler.cpp
        Text/
          TextBackend.cpp
          FontAtlas.cpp
          TextLayout.cpp
        Binding/
          BindingSystem.cpp
          CommandSystem.cpp
          VariantValue.cpp
        Animation/
          AnimationSystem.cpp
          Tween.cpp
          Easing.cpp
        Assets/
          UiDocumentLoader.cpp
          UiJsonParser.cpp
          UiSerializer.cpp
        Debug/
          UiInspector.cpp
          UiStats.cpp
      Tests/
        UiTreeTests.cpp
        StyleTests.cpp
        LayoutTests.cpp
        EventTests.cpp
        WidgetTests.cpp
        LoaderTests.cpp
        BindingTests.cpp
        AnimationTests.cpp
```

---

## 24. Codex 实现任务拆分

### Milestone 0：基础工程骨架

目标：能编译空 UI 模块。

任务：

1. 创建目录结构；
2. 增加 `UiTypes.h`；
3. 增加基础数学类型 `Vec2`、`Rect`、`Color`；
4. 增加 `NodeId`；
5. 增加 `DirtyFlags` 和 bitwise operators；
6. 增加测试 target。

验收：

- 编译通过；
- `NodeId` equality 测试通过；
- DirtyFlags set/clear/has 测试通过。

### Milestone 1：UiTree

目标：创建、销毁、层级维护稳定。

任务：

1. 实现 `UiNode`；
2. 实现 `UiTree::CreateNode`；
3. 实现 `DestroyNode` 递归销毁；
4. 实现 parent/children add/remove；
5. 实现 generation 防悬挂；
6. 实现 name/path find；
7. 实现 dirty propagation。

验收：

- 创建 1000 节点后销毁无泄漏；
- 销毁后旧 NodeId 不可访问；
- parent/child 关系正确；
- dirty propagation 测试通过。

### Milestone 2：基础样式

目标：节点可设置 inline style 并 resolve。

任务：

1. 实现 `Style`、`ResolvedStyle`；
2. 实现 color parser；
3. 实现 Length parser；
4. 实现 inline style resolve；
5. 实现 class list；
6. 实现简单 stylesheet selector。

验收：

- `.button:hover` 匹配正确；
- inline style 覆盖 stylesheet；
- state 改变触发 style/paint dirty。

### Milestone 3：布局

目标：Root、Absolute、Vertical、Horizontal 可用。

任务：

1. 实现 LayoutEngine；
2. 实现 measure/arrange；
3. 实现 box model；
4. 实现 explicit width/height；
5. 实现 margin/padding/gap；
6. 实现 viewport resize；
7. 实现 Text 简单 measure stub。

验收：

- Vertical stack 位置正确；
- Horizontal stack 位置正确；
- padding/gap 正确；
- viewport 改变触发 root layout；
- 未 dirty 时不重复 measure。

### Milestone 4：DrawList 与基础绘制

目标：能把 UI tree 转成 draw commands。

任务：

1. 实现 `UiDrawList`；
2. 实现 `UiPainter` traversal；
3. 实现 rect command；
4. 实现 image command；
5. 实现 text command stub；
6. 实现 clip push/pop。

验收：

- Panel 背景生成 Rect command；
- Image 生成 Image command；
- Text 生成 Text command；
- children 顺序和 zIndex 正确；
- clipping 命令成对出现。

### Milestone 5：事件与 Button

目标：鼠标可点击 Button。

任务：

1. 实现 HitTest；
2. 实现 EventDispatcher；
3. 实现 pointer move/down/up；
4. 实现 hover/pressed state；
5. 实现 FocusManager；
6. 实现 CommandSystem；
7. 实现 Button behavior。

验收：

- hover state 正确；
- button down/up inside 触发 click；
- up outside 不触发 click；
- disabled button 不触发；
- command 被调用一次；
- focus 切换正确。

### Milestone 6：UI Document Loader

目标：从 JSON 加载主菜单。

任务：

1. 实现 document schema；
2. 实现 JSON parse 到 intermediate AST；
3. 递归实例化节点；
4. 应用 style/layout/classes/text/texture/command；
5. 加载 stylesheet；
6. 记录 load errors。

验收：

- 示例 MainMenu 加载成功；
- 缺失属性使用默认值；
- unknown property 记录 warning；
- invalid type 记录 error 但不 crash。

### Milestone 7：文本系统接入

目标：Text 可真实显示。

任务：

1. 接入字体加载；
2. 实现 glyph atlas；
3. 实现 UTF-8 decode；
4. 实现单行 layout；
5. 实现简单换行；
6. 实现 text geometry；
7. 实现 text layout cache。

验收：

- 英文/数字显示正确；
- UTF-8 中文至少能通过 fallback 字体显示；
- text 改变后布局更新；
- 同文本重复帧不重复 layout。

### Milestone 8：Animation 与 Binding

目标：可做简单交互动画和数据绑定。

任务：

1. 实现 CommandSystem 完善；
2. 实现 IViewModel；
3. 实现 OneWay binding；
4. 实现 Tween；
5. 实现 easing；
6. 实现 open/close 动画 API。

验收：

- ViewModel 改值后 Text 自动变；
- Button command 可改 ViewModel；
- opacity tween 正确；
- position tween 正确；
- 节点销毁后 animation 自动停止。

### Milestone 9：ScrollView/ListView

目标：复杂 UI 可用。

任务：

1. 实现 ScrollView clipping；
2. 实现 wheel scrolling；
3. 实现 scrollbar；
4. 实现 ListView item pooling；
5. 实现 visible range calculation；
6. 实现 bindItem callback。

验收：

- 10000 条 item 只创建可见节点；
- scroll 后复用 item；
- hit test 考虑 scroll offset；
- 性能稳定。

---

## 25. 首批头文件建议

### 25.1 UiTypes.h

```cpp
#pragma once
#include <cstdint>
#include <string>
#include <vector>
#include <variant>
#include <optional>
#include <functional>

namespace ui {

struct Vec2 { float x = 0, y = 0; };
struct Rect { float x = 0, y = 0, w = 0, h = 0; bool Contains(Vec2 p) const; };
struct Color { float r = 1, g = 1, b = 1, a = 1; };

struct NodeId {
    uint32_t index = UINT32_MAX;
    uint32_t generation = 0;
    bool IsValid() const { return index != UINT32_MAX; }
    friend bool operator==(const NodeId&, const NodeId&) = default;
};

}
```

### 25.2 UiDirty.h

```cpp
#pragma once
#include <cstdint>

namespace ui {

enum class DirtyFlags : uint32_t {
    None      = 0,
    Style     = 1 << 0,
    Layout    = 1 << 1,
    Paint     = 1 << 2,
    Text      = 1 << 3,
    Transform = 1 << 4,
    HitTest   = 1 << 5,
    Binding   = 1 << 6,
    Children  = 1 << 7,
    All       = 0xFFFFFFFFu
};

inline DirtyFlags operator|(DirtyFlags a, DirtyFlags b) {
    return static_cast<DirtyFlags>(static_cast<uint32_t>(a) | static_cast<uint32_t>(b));
}

inline DirtyFlags operator&(DirtyFlags a, DirtyFlags b) {
    return static_cast<DirtyFlags>(static_cast<uint32_t>(a) & static_cast<uint32_t>(b));
}

inline DirtyFlags& operator|=(DirtyFlags& a, DirtyFlags b) {
    a = a | b;
    return a;
}

inline bool HasFlag(DirtyFlags value, DirtyFlags flag) {
    return (static_cast<uint32_t>(value) & static_cast<uint32_t>(flag)) != 0;
}

inline void ClearFlag(DirtyFlags& value, DirtyFlags flag) {
    value = static_cast<DirtyFlags>(static_cast<uint32_t>(value) & ~static_cast<uint32_t>(flag));
}

}
```

### 25.3 UiNode.h

```cpp
#pragma once
#include "UiTypes.h"
#include "UiDirty.h"
#include "UiStyle.h"
#include "UiLayout.h"
#include "UiEvents.h"
#include "UiWidgetData.h"

namespace ui {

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
    Custom
};

struct UiNode {
    NodeId id;
    WidgetType type = WidgetType::Panel;
    std::string name;
    NodeId parent;
    std::vector<NodeId> children;

    bool visible = true;
    bool enabled = true;
    bool focusable = false;
    bool clipping = false;
    int32_t zIndex = 0;

    Style style;
    ResolvedStyle resolvedStyle;
    LayoutBox layout;

    DirtyFlags dirty = DirtyFlags::All;
    UiStateFlags state = UiStateFlags::None;

    WidgetData data;
};

}
```

---

## 26. JSON Schema 草案

### 26.1 Node schema

```json
{
  "type": "Panel | Text | Image | Button | Toggle | Slider | ScrollView | ListView | InputField",
  "name": "string",
  "visible": true,
  "enabled": true,
  "focusable": false,
  "classes": ["string"],
  "layout": {},
  "style": {},
  "text": "string",
  "texture": "path/to/texture.png",
  "command": "namespace.command",
  "bindings": {},
  "children": []
}
```

### 26.2 Layout schema

```json
{
  "mode": "Absolute | Anchor | Horizontal | Vertical | Flex | Grid",
  "width": 100,
  "height": "auto",
  "minWidth": 0,
  "minHeight": 0,
  "maxWidth": 9999,
  "maxHeight": 9999,
  "position": [0, 0],
  "margin": [0, 0, 0, 0],
  "padding": [0, 0, 0, 0],
  "gap": 8,
  "alignItems": "Start | Center | End | Stretch",
  "justifyContent": "Start | Center | End | SpaceBetween",
  "anchorMin": [0, 0],
  "anchorMax": [1, 1],
  "pivot": [0.5, 0.5]
}
```

### 26.3 Style schema

```json
{
  "backgroundColor": "#rrggbbaa",
  "borderColor": "#rrggbbaa",
  "borderWidth": 1,
  "borderRadius": 8,
  "tintColor": "#ffffffff",
  "opacity": 1,
  "fontFamily": "NotoSans-Regular",
  "fontSize": 16,
  "textColor": "#ffffffff",
  "textAlign": "Left | Center | Right",
  "wrap": true,
  "overflow": "Clip | Ellipsis | Visible"
}
```

### 26.4 Binding schema

```json
{
  "bindings": {
    "text": {
      "path": "player.gold",
      "format": "Gold: {}",
      "mode": "OneWay"
    },
    "value": {
      "path": "settings.masterVolume",
      "mode": "TwoWay",
      "updateSourceTrigger": "OnChange"
    }
  }
}
```

---

## 27. 错误与日志规范

### 27.1 日志分类

```text
UI.Core
UI.Style
UI.Layout
UI.Events
UI.Render
UI.Text
UI.Assets
UI.Binding
UI.Animation
```

### 27.2 错误等级

| 等级 | 使用场景 |
|---|---|
| Trace | 每帧细节，默认关闭 |
| Debug | 开发调试信息 |
| Info | 文档加载、主题切换 |
| Warning | unknown property、missing optional asset |
| Error | UI document 加载失败、invalid node |
| Fatal | 不可恢复内部错误 |

### 27.3 断言策略

Debug 构建中 assert：

- invalid NodeId 访问；
- parent/child 关系破坏；
- event dispatch reentrant mutation；
- clip push/pop 不平衡；
- layout NaN；
- negative size；
- generation mismatch。

Release 构建中：

- 记录错误；
- 尽量跳过坏节点；
- 不 crash。

---

## 28. 安全边界与鲁棒性

UI 文档可能来自工具或外部数据，必须防御：

- 深度递归过深；
- 节点数量过多；
- 超大字符串；
- 非法 UTF-8；
- 无效颜色；
- NaN/Inf 数值；
- 巨大尺寸导致顶点爆炸；
- 循环引用 prefab；
- binding path 不存在。

建议限制：

```cpp
struct UiLimits {
    uint32_t maxNodesPerDocument = 10000;
    uint32_t maxTreeDepth = 128;
    uint32_t maxTextBytes = 1 << 20;
    uint32_t maxDrawCommands = 100000;
    float maxLayoutSize = 100000.0f;
};
```

---

## 29. 与游戏引擎集成

### 29.1 Game loop 集成

```cpp
void Game::Update(float dt) {
    gameplay.Update(dt);

    ui.BeginFrame(dt);
    ui.ProcessInput(input.GetUiInputFrame());
    ui.Update(dt);
    ui.EndFrame();
}

void Game::Render() {
    UiDrawList drawList;
    ui.BuildDrawList(drawList);
    renderer.DrawWorld();
    renderer.DrawUi(drawList);
}
```

### 29.2 输入消费

UI 需要返回 input consumed 状态：

```cpp
struct UiInputResult {
    bool pointerConsumed = false;
    bool keyboardConsumed = false;
    bool navigationConsumed = false;
};
```

游戏层根据结果决定是否继续处理 gameplay input。

例如：

```cpp
UiInputResult result = ui.ProcessInput(input);
if (!result.pointerConsumed) {
    gameplay.ProcessPointer(input);
}
```

### 29.3 多 Canvas

Phase 2 支持多 canvas：

- screen-space overlay；
- screen-space camera；
- world-space UI。

MVP 只做 screen-space overlay。

---

## 30. 可扩展点

### 30.1 Custom Widget

```cpp
struct CustomWidgetDesc {
    std::string typeName;
    WidgetBehavior behavior;
    std::function<WidgetData()> createDefaultData;
};

class WidgetRegistry {
public:
    void Register(std::string_view typeName, CustomWidgetDesc desc);
    const WidgetBehavior* FindBehavior(WidgetType type) const;
};
```

Custom widget 必须能：

- 从 JSON 创建；
- 响应事件；
- 参与布局；
- 参与绘制；
- 设置 dirty。

### 30.2 Custom Painter

用于复杂控件或特殊材质：

```cpp
using CustomPaintCallback = std::function<void(PaintContext&, NodeId)>;
```

但要限制使用，避免每个 UI 都变成手写渲染。

### 30.3 Scripting

Phase 3 可加脚本绑定，但 core 不应依赖脚本 VM。

```cpp
class IScriptBridge {
public:
    virtual void InvokeCommand(std::string_view command, const CommandContext& ctx) = 0;
};
```

---

## 31. 常见风险与规避

### 31.1 风险：实现成半个浏览器

规避：

- selector 只做简单子集；
- layout 只做游戏需要的模式；
- 不兼容 HTML/CSS；
- rich text、SVG、复杂 shaping 分阶段。

### 31.2 风险：UI 与游戏逻辑强耦合

规避：

- 使用 ViewModel 和 Command；
- UI 文档中只写 command name，不写 gameplay 对象；
- 游戏层注册 command；
- UI 不包含 ECS/entity 头文件。

### 31.3 风险：dirty 系统失效导致每帧全量重算

规避：

- stats 中记录每帧 style/layout/text/paint 数量；
- 单元测试检查未 dirty 不重算；
- setter 统一管理 dirty；
- 禁止外部直接写节点字段。

### 31.4 风险：事件派发中销毁节点导致崩溃

规避：

- deferred mutation；
- EventDispatcher 使用 NodeId path snapshot；
- 每次访问检查 IsAlive；
- 节点销毁清理 focus/capture/binding/animation。

### 31.5 风险：文本系统成为瓶颈

规避：

- layout cache；
- glyph atlas；
- 限制每帧 text layout 数量；
- 大量数字文本用 fixed buffer；
- localization 切换时才全量重排。

### 31.6 风险：手柄导航体验差

规避：

- 支持显式导航配置；
- debug 可视化 navigation links；
- modal focus trap；
- ScrollView 自动滚到 focused child。

---

## 32. 实现顺序总表

| 顺序 | 模块 | 必须完成 | 可延期 |
|---:|---|---|---|
| 1 | Core | NodeId、UiTree、dirty | deferred mutation |
| 2 | Style | inline、class、state | full cascade |
| 3 | Layout | absolute、stack、anchor | flex/grid |
| 4 | Render | draw list、rect/image/text stub | batching optimizer |
| 5 | Events | hit test、pointer、focus | IME、multi-touch edge cases |
| 6 | Widgets | Panel/Text/Image/Button | Scroll/List/Input |
| 7 | Assets | JSON loader | binary prefab |
| 8 | Text | simple layout | shaping/RTL/emoji |
| 9 | Binding | OneWay、command | TwoWay、expression |
| 10 | Animation | tween | timeline editor |
| 11 | Perf | stats、dirty tests | virtualization |
| 12 | Tooling | inspector overlay | visual editor |

---

## 33. Codex 执行提示模板

可以把以下提示分阶段交给 Codex。

### 33.1 生成 Core

```text
请根据 retained_runtime_ui_design.md 的 Milestone 0 和 Milestone 1 实现 Runtime/UI/Core。
要求：
1. 使用 C++20。
2. 不引入外部依赖。
3. 实现 NodeId generational handle。
4. 实现 UiTree create/destroy/addChild/removeChild/find。
5. 所有 public API 加基础注释。
6. 补充单元测试，覆盖 generation、递归销毁、dirty propagation。
7. 不要实现 Style/Layout/Event，留接口 stub。
```

### 33.2 生成 Layout

```text
请根据 retained_runtime_ui_design.md 的第 5、6、22 节实现 Runtime/UI/Layout。
要求：
1. 实现 Length、Edges、LayoutStyle、LayoutBox、LayoutEngine。
2. 支持 Absolute、Vertical、Horizontal。
3. 支持 width/height auto/px/percent。
4. 支持 margin/padding/gap。
5. 实现 Measure/Arrange 两阶段。
6. 未 dirty 且 constraints 不变时使用缓存。
7. 添加 layout 单元测试。
```

### 33.3 生成 Events/Button

```text
请根据 retained_runtime_ui_design.md 的第 8、9 节实现 Events 与 Button。
要求：
1. 实现 HitTest，考虑 visible/enabled/zIndex/sibling order。
2. 实现 EventDispatcher capture-target-bubble。
3. 实现 FocusManager。
4. 实现 PointerCaptureManager。
5. 实现 Button hover/pressed/click/command。
6. 添加测试：hover、click、disabled、up outside、focus。
```

### 33.4 生成 Loader

```text
请根据 retained_runtime_ui_design.md 的第 14、26、27 节实现 UI JSON Document Loader。
要求：
1. 支持示例 MainMenu 文档。
2. unknown property 记录 warning。
3. invalid node type 记录 error，不 crash。
4. 加载结果返回 root NodeId 和 load errors。
5. Loader 只调用 UiContext/UiTree public API，不直接改内部字段。
```

---

## 34. 最小可运行示例

### 34.1 C++ 构建 UI

```cpp
ui::UiContext ui({
    .resources = &resourceProvider,
    .renderer = &uiRenderer,
    .text = &textBackend,
    .logger = &logger,
    .dpiScale = 1.0f,
    .viewportSize = {1280, 720}
});

ui.Commands().Register("mainMenu.start", [](const ui::CommandContext&) {
    Game::StartNewGame();
});

ui::NodeId doc = ui.Instantiate(ui.LoadDocument("ui/main_menu.ui.json"));

while (running) {
    float dt = clock.Tick();
    auto input = inputSystem.BuildUiInputFrame();

    ui.BeginFrame(dt);
    ui.ProcessInput(input);
    ui.Update(dt);

    ui::UiDrawList drawList;
    ui.BuildDrawList(drawList);

    renderer.BeginFrame();
    renderer.DrawWorld();
    renderer.DrawUi(drawList);
    renderer.EndFrame();

    ui.EndFrame();
}
```

### 34.2 ViewModel 示例

```cpp
class MainMenuViewModel final : public ui::IViewModel {
public:
    bool GetValue(std::string_view path, ui::VariantValue& out) const override {
        if (path == "player.name") { out = playerName; return true; }
        if (path == "player.gold") { out = static_cast<int64_t>(gold); return true; }
        return false;
    }

    bool SetValue(std::string_view path, const ui::VariantValue& value) override {
        if (path == "player.gold") {
            gold = static_cast<int>(std::get<int64_t>(value));
            ++goldVersion;
            return true;
        }
        return false;
    }

    uint64_t GetVersion(std::string_view path) const override {
        if (path == "player.gold") return goldVersion;
        return 0;
    }

private:
    std::string playerName = "Player";
    int gold = 100;
    uint64_t goldVersion = 1;
};
```

---

## 35. Phase 2/3 路线图

### Phase 2

- ScrollView；
- ListView virtualization；
- Slider/Toggle/InputField；
- Two-way binding；
- animation transition；
- flex/grid；
- hot reload；
- UI inspector；
- IME；
- better text shaping；
- controller navigation debug。

### Phase 3

- 可视化 UI editor；
- prefab variant/override；
- timeline animation editor；
- rich text；
- localization pipeline；
- accessibility；
- world-space UI；
- shader/material UI effects；
- script binding；
- binary compiled UI assets；
- platform-specific safe area and virtual keyboard。

---

## 36. 最终建议

这套 runtime UI 应采用以下核心架构：

```text
Retained Widget Tree
    + Dirty-based Style/Layout/Paint
    + Event/Focus/Navigation
    + ViewModel/Command Binding
    + DrawList Renderer Backend
```

不要把正式 UI 做成纯 immediate mode。Immediate mode 可作为 debug UI API 另行实现，并复用 `UiDrawList` 和 renderer backend。

最重要的工程约束是：

1. 所有 UI 树修改只走 public setter/API；
2. 所有 setter 自动维护 dirty；
3. render thread 不访问 retained tree；
4. UI 文档加载不直接绑定 gameplay 对象；
5. 控件状态、事件、动画、binding 在节点销毁时必须清理；
6. 从 Milestone 0 到 9 逐步实现，每一步都配测试。

只要这些边界守住，后续增加复杂控件、编辑器、动画系统和平台适配都会比较顺滑。
