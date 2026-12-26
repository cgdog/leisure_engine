# Runtime UI 长期架构评审与演进方案

## 1. 结论

当前 Runtime UI 已经不是“缺几个控件的早期 MVP”，而是一套功能较完整、但边界开始失控的单体实现。它已经具备 retained tree、样式与主题、absolute/anchor/stack/flex/grid 布局、路由事件、焦点与多指针捕获、键鼠/手柄导航、modal、动画、数据绑定、ScrollView、虚拟化 ListView、InputField、JSON 文档加载、Inspector 和回归测试。

长期最重要的决定不是继续补控件，而是进行一次允许破坏 API 的架构收敛：

1. 将 `OverlayUI` 拆成独立的 Debug Draw 与 Runtime UI 两个公共系统；正式游戏 UI 只保留 retained 模型。
2. 将 `UiContext` 单体拆为 Core、Style、Layout、Input、Text、Assets、Animation/Binding、Render Compiler 等可独立测试的模块。
3. 用不可变 `UiRenderPacket` 建立 game/UI thread 与 render thread 的明确边界；UI renderer 只消费 packet。
4. 重做文本栈，采用 shaping、fallback、双向文本、字形缓存和多 atlas，而不是继续扩展当前 `stb_truetype` 单字体动态 atlas。
5. 把 JSON 运行时解析升级为源文档到编译 UI asset 的正式资源管线，并支持 prefab、主题、依赖、诊断和开发期热重载。
6. 把 accessibility、IME、safe area、触摸/手柄导航、多 viewport/canvas 当成基础架构要求，而不是末期补丁。

不建议保留现有公共 API 的兼容层。当前系统仍处于引擎开发阶段，趁使用面有限时一次性建立正确边界，成本最低。

## 2. 评审范围与代码事实

本次阅读了以下主路径：

- 公共 API：`engine/include/leisure/ui/overlay_ui.h`
- retained 帧入口：`engine/src/ui/retained_overlay_ui.cpp`，各职责实现位于 `engine/src/ui/retained/`。详见 [UI 源码入口](../engine/docs/ui/UI_DESIGN.md#retained-ui-源码入口)。
- immediate helper：`engine/src/ui/overlay_ui.cpp`
- GPU backend：`engine/src/ui/overlay_renderer.*`、`overlay_draw_data.h`
- Engine 帧集成与输入捕获：`engine/src/core/engine.cpp`
- shader：`engine/shaders/ui/overlay.*.slang`
- 示例：`examples/runtime_overlay`、`examples/retained_runtime_ui`
- 测试：`engine/tests/retained_overlay_ui_tests.cpp`
- 既有文档：`docs/UI_SYSTEM_OPTIMIZATION_PLAN.md`、`docs/retained_runtime_ui_design.md`

关键事实：

- `overlay_ui.h` 约 1600 行，同时公开 immediate draw、retained tree、样式、布局、事件、binding、animation、document loader、inspector 和 backend 抽象。
- 原先集中在 `retained_overlay_ui.cpp` 的实现已按职责拆分。当前各模块仍通过同一个 `UiContext` 共享状态，公共接口的分层属于后续工作。
- retained 单元测试约 105 个，核心行为已有不错的回归基础，但测试集中在一个 target/文件中。
- renderer 在 UI 构建阶段直接把 draw list 翻译为 CPU 顶点、索引和 batches；draw data 持有可变 vector，尚未形成明确的不可变跨线程快照。
- 文本使用 `imstb_truetype`、单字体文件、单张动态 atlas；`font_family` 已进入样式/主题 API，但 renderer 没有对应的字体族解析和 fallback 架构。
- Engine 在本帧 gameplay update 前使用 retained UI 的上一轮 capture 查询，真正的 retained input processing 在 scene extraction 后发生。这种时序虽然避免了直接穿透，但捕获语义存在一帧历史状态，且 UI callback、输入、update、layout、paint 的所有权不够直观。
- `OverlayRenderer` 需要把 `IRenderer` `dynamic_cast` 为具体 `Renderer`，说明 UI backend 没有站在稳定的 renderer/RHI 公共边界上。

## 3. 当前架构中值得保留的部分

以下方向正确，应迁移而不是推倒概念：

- generational `NodeId`，避免外部长期持有裸指针；
- deferred mutation，避免事件派发期间破坏树；
- capture/target/bubble 路由事件和 per-pointer capture；
- dirty 驱动的 style/layout/paint；
- retained tree 生成无状态 draw command 的思路；
- ViewModel/Command 与游戏对象解耦；
- modal focus trap、显式/自动导航、虚拟化列表；
- 安全限制和结构化文档加载诊断；
- backend-neutral API 和 RenderGraph late pass；
- Inspector snapshot、统计和 screenshot smoke 的可观测性方向。

## 4. 主要问题与优先级

### P0：公共边界和实现边界已经失控

`OverlayUI` 同时承担低层画笔、世界投影 helper、retained context 宿主和 renderer 抽象；`UiContext` 又同时拥有几乎所有子系统。直接后果是头文件巨大、编译耦合高、实现无法独立替换、测试难以按模块建立不变量，未来任何文本、布局或资源变更都容易影响整个系统。

长期方案：

- `DebugCanvas`：只提供 frame-local rect/line/text/image/world marker，用于 HUD 调试和性能 overlay。
- `UiRuntime`：正式 retained UI 生命周期入口，不继承 renderer 类。
- `UiDocumentInstance`：一个页面/界面的实例和局部状态容器。
- `IUiRenderBackend`：仅消费 `UiRenderPacket`，不拥有 UI tree。
- `UiRenderer`：通过 `IRenderer` 的正式 overlay packet 提交接口工作，移除对具体 `Renderer` 的 `dynamic_cast`。

不要让 immediate API 与 retained API 共享同一个巨型公共类；它们只共享稳定的绘制 packet 格式和文本/资源服务。

### P0：帧时序和线程边界不够清晰

当前 retained UI 输入在 gameplay update 后处理，而输入 capture 在 update 前读取上一状态。UI 构建、业务 callback、输入、动画、布局和 GPU geometry 都隐含在 `OverlayRenderer` 的调用链里。未来启用 render thread、多个 window/canvas 或异步资源后，这个边界会成为 correctness 风险。

目标时序：

1. 平台层生成不可变 `InputFrame`，包含 pointer、key、text、composition、navigation 和窗口 metrics。
2. `UiRuntime::Tick` 先处理输入并产生 `UiConsumption` 与 commands。
3. Engine 再计算 gameplay action map；消费应按事件/设备/上下文表达，而不是简单清空整类设备状态。
4. 应用 commands/model changes，更新 animation/style/layout/paint。
5. 编译不可变 `UiRenderPacket`，带 frame id、viewport、资源引用和 clip/batch 数据。
6. render thread 仅消费 packet；下一帧 UI 树可继续更新。

需要定义 mutation 生效点：事件 handler 内修改在当前 input transaction 结束后提交；model/binding 在 layout 前稳定；paint 后的修改进入下一帧。

### P0：文本系统不足以支撑正式游戏 UI

当前方案适合 demo，但不适合长期产品：没有 shaping、script-aware fallback、kerning/ligature 的完整布局抽象、BiDi、复杂换行、emoji/color glyph、多字体/多字号 atlas 生命周期；动态扩 atlas 还会在运行帧触发整张纹理上传。`font_family` API 与 backend 实际能力不一致。

建议建立独立 Text 模块：

- `FontDatabase`：字体族、weight/style、fallback chain、locale/script 选择；
- `TextShaper`：采用 HarfBuzz；Unicode 分段、BiDi 和 line break 可使用 ICU 或轻量 vendored 等价实现；
- `TextLayout`：paragraph/run/line/glyph cluster、caret mapping、selection rect、ellipsis；
- `GlyphCache`：多 atlas page、LRU/预算、增量 upload、SDF/MSDF 或高质量 bitmap 策略；
- `TextLayoutCache`：以文本、字体链、locale、width、direction、features 为 key；
- renderer 只接收已 shaped 的 glyph instances。

依赖必须遵循仓库离线要求，源码和许可证 vendored 到 `third_party/`。在文本栈完成前，不应承诺 rich text、RTL 或完整 IME correctness。

### P0：文档与资源管线仍是运行时 JSON loader

JSON loader 已有安全限制，但源 JSON 不应成为 shipping runtime 的最终格式。缺少稳定 schema/version、资源依赖图、prefab/variant、编译期 selector/token 校验、资源预加载、增量热重载和 binary packet。

建议采用两段式管线：

```text
.leui.json / .leuistyle.json / prefab
        -> UiAssetCompiler（schema、引用、binding、command、locale 校验）
        -> .leui（版本化 binary，字符串表、节点模板、resolved selector plan、依赖表）
        -> UiAssetManager
        -> UiDocumentInstance
```

开发构建可监视源文件并重新编译；实例热重载通过稳定 authoring id 做状态迁移，保留 focus、scroll、input text 和 animation state。shipping 构建只加载编译 asset。

### P1：样式与布局需要明确语义，而非继续扩展字段

现有 `UiStyle` 同时混合 authored、resolved 和部分 widget 表现，`ResolvedStyle` 只是类型别名；继承、默认值和状态覆盖依赖实现约定。布局 dirty 仍有 context 级全局 bool，局部 dirty 的收益会被全树入口削弱。

建议：

- 分离 `AuthoredStyle`、`ComputedStyle`、`AnimatedStyle`；computed style 使用紧凑、可比较的 immutable 数据。
- selector 编译为匹配计划，theme token 使用 typed id，不在热路径做字符串查找。
- 明确哪些属性继承、哪些触发 measure/arrange/paint/composite/hit-test。
- 将 layout cache key 定义为 constraints + computed style version + content version。
- 引入局部 layout roots，避免任意节点变化都触发 root traversal。
- transform、opacity、clip、z-order 建立独立 composition/stacking context；动画 transform/opacity 不应触发布局。
- 完成 aspect ratio、min/max、overflow、baseline、content sizing、scrollbar policy、percentage cycle 等规则，并写成规范测试。

无需追求 CSS 兼容；需要的是一份小而确定、可测试的 Leisure UI layout specification。

### P1：渲染能力与批处理策略需要升级

当前 draw command 最终展开为 CPU 顶点/索引并按纹理 batch，能工作，但扩展 mask、nine-slice、复杂圆角、阴影、渐变、材质效果和大量文本时会快速膨胀。

建议的 `UiRenderPacket` 至少包含：

- typed primitives：solid/rounded rect、border、image、nine-slice、glyph run、custom material；
- transform/opacity/clip stack；
- clip 策略：scissor 优先，rounded/complex clip 使用 stencil 或 mask atlas；
- resource table：稳定 texture/font/material handles 和明确生命周期；
- immutable instance/vertex ranges，可由 render backend 上传到 per-frame ring buffer；
- 保序 batching：在 stacking context 内合并 pipeline/material/texture，而不破坏 painter order；
- UI 专用 GPU/CPU timings、primitive、glyph、clip、upload 和 overdraw 统计。

圆角、border、shadow、gradient 宜优先采用实例化参数化 shader，减少 CPU tessellation。支持自定义 UI material，但必须经过受控的 primitive/clip/composite contract。

### P1：输入、焦点和平台服务需要正式抽象

现有事件/焦点基础不错，但应补齐：

- 输入消费从 `keyboard/mouse bool` 升级为 event-id 或 action-context 级结果；raw event 仍可供录制与调试。
- pointer 坐标统一为 window logical space，单独记录 framebuffer scale、viewport transform 和 safe area；避免用渲染尺寸/内容尺寸平均值代表 DPI。
- IME platform bridge：composition、candidate window rect、surrounding text、selection、confirm/cancel。
- 虚拟键盘 show/hide、遮挡区域与 viewport resize policy。
- 手柄导航 repeat/dead-zone/device switch、focus memory、自动 scroll into view。
- tooltip、popup、dropdown、context menu 统一使用 overlay layer/portal，而不是依赖普通父子 clipping。
- drag/drop、long press、double click、gesture recognizer、touch slop 和 pointer cancellation。
- 多 window/multi viewport 每个 surface 独立 input routing 和 focus scope。

### P1：Accessibility 与本地化必须进入核心模型

Accessibility 不应等控件做完再补。每个 widget 要能生成 semantic tree：role、label、value、state、actions、bounds、focus order、live region。平台 adapter 再映射到 NSAccessibility、UI Automation 等接口。

文本节点应持有 localization key + args 或稳定 localized value，而不是仅有最终字符串。locale 变化必须使受影响文本的 shaping/layout dirty。布局需要 mirrored direction、BiDi、字体 fallback、数字/日期格式和 pseudo-localization 测试。

### P2：控件和表现能力缺口

在上述架构稳定后，再实现：

- reusable widget composition/template，而不是不断扩充 `WidgetType` variant；
- radio group、dropdown/combobox、tab view、tree view、table/data grid；
- tooltip、popup、menu、toast、dialog service；
- drag/drop、resizable/splitter；
- multiline/password/numeric InputField、validation 和 undo/redo；
- nine-slice image、gradient、shadow、mask、material effect；
- animation timeline、sequence/parallel、event marker、enter/exit transition；
- world-space canvas、camera-space canvas 和 screen overlay canvas；
- screen reader semantics 与高对比/字体缩放/reduced-motion 设置。

World-space UI 不应直接复用当前 `WorldLabel` helper 作为正式方案。它需要独立 canvas transform、ray hit testing、depth/occlusion policy、像素密度策略和 XR pointer 扩展点。

## 5. 目标架构

```text
Game / ViewModel / Commands
            |
       UiRuntime (per window)
            |
   +--------+---------+----------------+
   | Core   | Input   | Assets         |
   | Tree   | Focus   | DocumentInstance|
   +--------+---------+----------------+
   | Style  | Layout  | Text           |
   +--------+---------+----------------+
   | Animation / Binding / Semantics    |
   +------------------------------------+
                 |
          UiRenderCompiler
                 |
       immutable UiRenderPacket
                 |
          IUiRenderBackend
                 |
       IRenderer / RenderGraph / RHI

DebugCanvas -----------------> DebugDrawPacket
                                (可复用 UI backend 的 primitives，
                                 但不拥有 retained tree)
```

建议目录：

```text
engine/include/leisure/ui/
  ui_runtime.h
  ui_document.h
  ui_handle.h
  ui_input.h
  ui_style.h
  ui_layout.h
  ui_text.h
  ui_render_packet.h
  debug_canvas.h

engine/src/ui/
  core/ style/ layout/ input/ text/ assets/
  animation/ binding/ semantics/ render/ debug/
```

只把应用真正需要的 facade 和 value types 放进公共头；树 slot、JSON parser、selector matcher、glyph atlas、paint traversal 和 backend batch 全部保持私有。

## 6. 关键 API 方向

建议废弃 `Engine::SetOverlayUICallback(OverlayUI&, RenderFrameData&)` 作为正式 UI 构建模型，改为：

```cpp
UiRuntime& Engine::GetUiRuntime();
UiDocumentHandle UiRuntime::Load(UiAssetHandle asset);
UiInstanceHandle UiRuntime::Instantiate(UiDocumentHandle doc, UiLayer layer);
void UiRuntime::SetViewModel(UiInstanceHandle, IUiViewModel*);
UiSubscription UiRuntime::BindCommand(CommandId, UiCommandCallback);
```

每帧不重建界面；应用只更新 ViewModel、发送 UI actions 或显式修改实例。Debug HUD 使用独立 callback：

```cpp
Engine::SetDebugCanvasCallback(
    [](DebugCanvas& canvas, const RenderFrameData& frame) { ... });
```

内部边界：

```cpp
UiTickResult UiRuntime::Tick(const UiFrameContext&, const InputFrame&);
std::shared_ptr<const UiRenderPacket> UiRuntime::AcquireRenderPacket() const;
```

实际实现应遵循仓库 ownership 规则；若 `shared_ptr` 不在允许范围，使用 frame-slot ownership 或唯一所有权 queue。重点是 packet 不可变且生命周期显式。

## 7. 分阶段实施计划

### Phase 0：冻结与测量（1 个小阶段）

- 暂停向 `overlay_ui.h` 和 `retained_overlay_ui.cpp` 增加新控件。
- 为现有行为建立 capability matrix 和 API inventory。
- 增加 1k/10k 节点、长列表、文本 churn、深 clip、频繁 theme switch benchmark。
- 记录 layout/paint/text cache hit、CPU geometry、GPU upload、batch、atlas upload。
- 固化 retained showcase 的多 DPI、resize、键鼠、手柄和输入法 screenshot/input trace。

退出条件：有可重复基线，迁移期间能判断 correctness 与性能是否退化。

### Phase 1：拆边界但保持行为

- 新建模块化内部目录和 `UiRuntime` facade。
- 将 tree/style/layout/event/widget/asset/parser/paint/inspector 从单文件迁出。
- 将 immediate overlay 改名并隔离为 `DebugCanvas`。
- 新增 renderer 公共 UI packet 提交接口，消除 `dynamic_cast<Renderer*>`。
- 把现有测试按模块拆分，保留相同行为。

退出条件：旧 showcase 视觉一致；所有单测通过；公共头显著缩小；各模块可独立测试。

### Phase 2：确定性帧模型与 render packet

- Engine 调整为 UI input -> command/model -> gameplay actions -> layout/paint 的确定顺序。
- 引入 immutable `UiRenderPacket`、frame slots、resource lifetime 和 render-thread consumption。
- 引入局部 layout roots、computed style cache 和 transform/composite dirty。
- GPU buffer 改为 per-frame ring/streaming 策略。

退出条件：render thread 开关下结果一致；无上一帧 capture 依赖；静态 UI 不发生 layout/paint/geometry rebuild。

### Phase 3：正式文本系统

- vendored shaping/Unicode 依赖并完成 license/CMake/offline 验证。
- 实现 FontDatabase、fallback、shaping、BiDi、line breaking、glyph cache。
- InputField 改为 cluster-aware caret/selection，接入平台 IME candidate rect。
- 加入英文、中文、阿拉伯文、混排、emoji、fallback 和 DPI golden tests。

退出条件：`font_family` 等 API 与实际能力一致；复杂文本和输入法不依赖字节索引。

### Phase 4：编译 UI asset 管线

- 定义版本化 `.leui` schema 和 compiler。
- 实现 prefab/variant、style/theme asset、依赖表、binding/command 校验。
- 接入 `RenderAssetManager`/资源路径架构，开发期热重载与状态迁移。
- shipping 构建不解析源 JSON。

退出条件：示例完全由 asset 实例化；缺失资源和非法 binding 在编译期报告；包内资产可离线运行。

### Phase 5：平台、语义和产品控件

- accessibility semantic tree 与平台 adapter；
- safe area、virtual keyboard、multi-window/canvas；
- portal/popup、tooltip、menu、drag/drop；
- nine-slice、mask、shadow、gradient、custom material；
- world-space UI canvas；
- 高级控件和可视化 authoring 工具。

退出条件：主菜单、HUD、设置、复杂滚动页、文本输入、手柄操作和 world-space UI 都不需要应用绕过 UI public contract。

## 8. 测试与质量门槛

每个阶段至少覆盖：

- Unit：tree generations、dirty propagation、selector、measure/arrange、event routing、focus/capture、shaping、asset validation。
- Property/fuzz：随机树 mutation、JSON/compiled asset、Unicode、极端尺寸、NaN/Inf、clip stack。
- Golden：不同 DPI/viewport/locale/theme/graphics backend 的截图。
- Input trace replay：pointer capture、modal、IME、手柄导航、热重载期间 focus。
- Performance：10k 静态节点零重排、10k virtual list 有界实例、文本 churn、atlas 压力、packet build/upload 时间。
- Threading：packet 生命周期、resource destruction、render lag 多帧、窗口 resize/swapchain recreate。
- Backend conformance：Vulkan 以及未来 Metal/D3D12 的 blend、sRGB、clip、纹理绑定、字体采样一致性。

建议设定预算而不是只看“能跑”：UI CPU tick、layout、paint、upload 各自有 p95/p99；静态帧必须接近零工作；节点、draw primitive、glyph、atlas page 和临时内存均有硬预算与可见诊断。

## 9. 迁移与删除策略

由于不要求兼容性，建议明确删除而不是长期双轨：

- `OverlayUI::Retained()`、`RetainedDrawList()` 和 retained callback 在新 facade 完成后删除。
- `OverlayUI` 名称释放；debug immediate API 使用 `DebugCanvas`。
- `UiNode` 内部字段不再全部公开，修改必须通过 subsystem API 维护 dirty/invariant。
- `ResolvedStyle = UiStyle` 删除，改为真正的 computed style。
- 运行时 JSON loader 仅保留开发/compiler 入口，不进入 shipping runtime。
- `IUiResourceProvider` 被引擎统一 asset service 取代。
- 单文件实现和单一测试 target 在 Phase 1 结束时删除。
- 当前 `docs/retained_runtime_ui_design.md` 标记为历史 MVP 设计；本文件成为长期架构决策输入，真正落地时再拆为 ADR（线程/packet、文本栈、asset 格式、accessibility）。

## 10. 不建议做的事情

- 不继续在当前 `UiContext` 中增加更多 widget switch/variant 分支。
- 不为保持旧接口在新系统外再包一层永久 adapter。
- 不自研完整 Unicode shaping/BiDi。
- 不把 Dear ImGui 用作正式 runtime UI backend；它继续服务 ToolUI。
- 不追求 HTML/CSS 兼容或通用浏览器布局。
- 不让 UI render backend 访问 retained tree 或 ViewModel。
- 不允许 callback 在 render thread 读取游戏可变状态。
- 不先做可视化编辑器再定义 compiled asset、prefab 和 stable authoring id。

## 11. 推荐的下一步

下一次进入编码前，先做 Phase 0，并为以下四项分别写 ADR：

1. Runtime UI / DebugCanvas 公共边界；
2. UI frame transaction 与 immutable render packet ownership；
3. 文本 shaping、字体 fallback 和 glyph cache 依赖选择；
4. `.leui` 编译资产格式、版本和热重载状态迁移。

其中 Phase 1 和 Phase 2 应优先于任何新控件；文本与 asset pipeline 紧随其后。完成这四个阶段后，Runtime UI 才适合被视为可长期承载游戏产品界面的引擎子系统。
