# Leisure Engine UI 设计文档

状态：已落地首版  
位置：引擎内部设计文档，放在 `engine/docs/ui/`，不随 public include API 暴露给普通引擎用户。

## 总体结构

`leisure_engine` 现在有两套 UI：

1. **Tool UI**
   - 公共 API：`engine/include/leisure/ui/tool_ui.h`
   - Engine 入口：`EngineConfig::enable_tool_ui`、`Application::OnToolUI`、`Engine::GetToolUI`
   - 当前 backend：`engine/src/ui/imgui_layer.*`
   - 用途：调试窗口、性能窗口、example 参数面板、未来 editor 工具。
   - 约束：用户代码只能使用 `leisure::ToolUI`，不能 include `<imgui.h>` 或调用 `ImGui::*`。

2. **Runtime Overlay UI**
   - 公共 API：`engine/include/leisure/ui/overlay_ui.h`
   - Engine 入口：`EngineConfig::enable_overlay_ui`、`Application::OnOverlayUI`、`Engine::GetOverlayUI`
   - 内部实现：`engine/src/ui/overlay_renderer.*`
   - 用途：游戏运行时 HUD、头顶血条、名字、世界坐标提示、图标、简单文本。
   - 约束：不依赖 ImGui API，不向用户暴露 GLFW/Vulkan/Metal/D3D12 类型。

这两套系统职责不同，不互相替代。Tool UI 是工具控件系统；Runtime Overlay UI 是游戏画布/overlay 绘制系统。

## 当前公共 API

Runtime Overlay API 当前支持：

- `Retained`
- `UiContext` / `UiTree` / `UiDrawList`
- `IViewModel` / `BindingDesc`
- `TweenDesc`
- `RectFilled`
- `RectOutline`
- `Line`
- `Polyline`
- `WorldLine`
- `WorldPolyline`
- `Image`
- `Text`
- `MeasureText`
- `Panel`
- `Label`
- `MeasureLabel`
- `ProgressBar`
- `SegmentedProgressBar`
- `MeasureLinearLayout`
- `LinearLayout`
- `WorldLabel`
- `WorldProgressBar`
- `WorldToScreen`
- `GetDisplaySize`
- `GetDPIScale`

典型用法：

```cpp
config.enable_overlay_ui = true;

ApplicationCallbacks application;
application.on_overlay_ui =
    [&](OverlayUI& ui, const RenderFrameData& frame_data) {
        const FrameParams& frame = frame_data.views.empty()
            ? frame_data.frame
            : frame_data.views.front().frame;

        OverlayLabelStyle label_style;
        label_style.text.size = 14.0f;
        label_style.text.color = {1.0f, 1.0f, 1.0f, 1.0f};
        label_style.text.outline_color = {0.0f, 0.0f, 0.0f, 1.0f};
        label_style.text.outline_width = 1.0f;
        ui.WorldLabel(actor_position + Vec3(0.0f, 1.8f, 0.0f),
                      frame, "Enemy", label_style,
                      Vec2(0.0f, -30.0f),
                      UIAnchor::BottomCenter);

        ui.WorldProgressBar(actor_position + Vec3(0.0f, 1.8f, 0.0f),
                            frame, Vec2(70.0f, 7.0f), health);
    };
engine.Run(application);
```

完整示例位于：

```text
examples/runtime_overlay/runtime_overlay.cpp
```

## 渲染顺序

目标顺序：

```text
Scene / HDR / PostProcessing / ToneMapping
-> Runtime Overlay UI
-> Tool UI
-> Present
```

PostProcessing 可以让 Bloom 中间 ping-pong 纹理使用低于主 scene color 的
`BloomSettings::resolution_scale`。这不会改变 Runtime Overlay / Tool UI 的后置绘制顺序，
也不会降低最终 backbuffer 或 tone mapping 输出分辨率。

实现方式：

- `Engine` 先让应用更新场景并构建 `RenderFrameData`。
- `Engine` 调用当前 `Application::OnOverlayUI(Engine&, OverlayUI&, RenderFrameData&)` 收集 Runtime Overlay draw commands。
- `Renderer::RenderFrame` 先调用 `AddDefaultFramePasses` 添加 Main Scene 或 PostProcessing passes。
- `Renderer` 再调用 `LateRenderGraphCallback`。
- `OverlayRenderer` 在 late 阶段追加 `Runtime Overlay UI` pass。
- `Engine` 在 late 阶段最后追加 `Tool UI` pass。

普通应用层 `Application::OnRenderGraph` 发生在默认 frame passes 之前，因此不要用它直接添加最终 backbuffer overlay pass，否则排序会早于主场景或 tone mapping。

## RHI / RenderGraph 支撑

为支持真正独立的最终 overlay pass，Renderer/RHI 补了以下能力：

- `IRenderer::SetLateRenderGraphCallback`
- `IRenderer::RenderBackbufferOverlayPass`
- `Renderer::RenderRuntimeOverlay`
- `GraphicsPipelineDesc::vertex_bindings`
- `GraphicsPipelineDesc::vertex_attributes`
- Vulkan `BeginRendering(..., clear_color = nullptr)` 支持从 `PRESENT_SRC_KHR` load backbuffer 内容继续绘制。

Runtime Overlay pass 对 backbuffer 使用 load，不清屏，不绑定 depth。

## Runtime Overlay 内部实现

当前实现文件：

```text
engine/include/leisure/ui/overlay_ui.h
engine/src/ui/overlay_ui.cpp
engine/src/ui/retained_overlay_ui.cpp
engine/src/ui/retained/
engine/src/ui/overlay_renderer.h
engine/src/ui/overlay_renderer.cpp
engine/src/ui/overlay_draw_data.h
engine/shaders/ui/overlay.vert.slang
engine/shaders/ui/overlay.frag.slang
```

### Retained UI 源码入口

`retained_overlay_ui.cpp` 连接 `OverlayUI` 和 `UiContext`，负责帧开始、输入和绘制列表提交。下表中的实现位于 `engine/src/ui/retained/`，同目录的头文件只供引擎内部使用。

| 职责 | 实现文件 |
| --- | --- |
| 节点生命周期、命令、延迟变更、控件属性 | `tree.cpp`、`context.cpp`、`widgets.cpp` |
| 样式与主题、状态过渡、绑定、动画 | `style.cpp`、`binding.cpp`、`animation.cpp` |
| 测量与定位、网格、堆叠、弹性布局 | `layout.cpp`、`grid_layout.cpp`、`stack_layout.cpp` |
| 滚动容器、虚拟列表、滚动条绘制与拖动 | `scroll_view.cpp`、`scrollbar.cpp` |
| 事件派发、指针捕获、焦点与模态导航 | `events.cpp`、`navigation.cpp` |
| UTF-8 边界、输入法与编辑、文本测量与绘制 | `utf8.cpp`、`input_field.cpp`、`text_layout.cpp` |
| JSON 加载、诊断、节点、样式和属性解析 | `document.cpp`、`document_json.cpp`、`document_node.cpp`、`document_style.cpp`、`document_values.cpp` |
| 绘制命令、批次统计、检查器 | `paint.cpp`、`inspector.cpp` |

文本命中测试、插入点绘制和系统输入法候选框定位共享 `text_layout.cpp` 中的几何计算。滚动条的命中测试、绘制和拖动共享 `MakeScrollbarGeometry`。改动这些路径后运行 `leisure_retained_overlay_ui_tests` 和 `leisure_input_event_tests`。

数据流：

1. `OverlayUI::Retained()` 管理 runtime UI tree、dirty、layout、input、command、binding、tween、state transition 和 scroll/list runtime state。
2. `UiContext::Update(dt)` 先按 `IViewModel::GetVersion(path)` 更新 binding，再推进显式 tween 和自动 style transition。
3. retained tree 生成 `UiDrawList`；旧 immediate API 仍可直接提交 rect/image/text commands。
4. `OverlayRenderer` 把 retained/immediate commands 展开为 `OverlayGpuVertex` 和 uint32 index buffer。
5. 按 texture 合并为 `OverlayGpuBatch`。
6. late RenderGraph pass 声明 texture reads 和 backbuffer write。
7. `Renderer::RenderRuntimeOverlay` 绑定 overlay pipeline、vertex/index buffer、batch texture 并绘制。

首版使用一个统一 shader：

- rect/line/panel 等纯色 primitive 采样字体 atlas 中保留的白色像素，和 text 共用同一张纹理，
  减少 HUD 中“图形/文字/图形”交替造成的 batch 切换。
- image 使用用户传入的 `TextureHandle`。
- text 使用 runtime 字体 atlas；加载 TrueType/OpenType 字体时也走同一条 atlas path。

## 面向游戏开发的 HUD 基础件

`leisure_game` 的当前设计需要顶部资源栏、昼夜计时、波次预览、建造/选中面板、路线和资源警告、岛屿目标、世界空间建筑状态，以及后续战役/结算界面。

Runtime Overlay 已补齐第一批通用能力：

- `Panel` / `Label`：资源栏、告警条、岛屿目标、选中建筑摘要。
- `ProgressBar` / `SegmentedProgressBar`：昼夜进度、波次进度、血量、电池、电力、弹药和维修覆盖。
- `MeasureLabel` / `LinearLayout`：按真实文本尺寸排布资源栏、按钮条和状态块，避免字号或 DPI 变化后重叠。
- `Label` / `Text`：居中和底部锚点使用可见字形边界，中文和英文在同一 HUD 框中更容易视觉居中；
  Runtime Overlay 提交前会对矩形、线条、图片和文字位置做像素对齐，降低相机移动时的亚像素闪烁。
- `MeasureText` / `MeasureLineHeight`：前者用于可见文本尺寸，后者用于换行或多行排布的稳定行距。
- `Line` / `Polyline`：2D 屏幕空间的资源流、波次路线、小地图连线和调试叠层。
- `WorldLine` / `WorldPolyline`：世界空间物流线路、敌人进攻路线、连通性和路径调试。
- `WorldLabel` / `WorldProgressBar`：头顶名称、建筑短缺提示、信标充能、塔/敌人状态条。
- `RectFilled` / `RectOutline` 的 `radius` 现在会生成圆角几何，适合正式 HUD 面板早期打磨。
- `UiContext` / `UiTree` / `NodeId` / `UiDrawList`：正式 runtime UI 的 retained-mode MVP，覆盖 Panel/Text/Image/Button/Toggle/Slider/InputField/ScrollView/ListView、absolute/anchor/stack layout、hover/pressed/focus/click、command、per-pointer capture、自动/显式 focus navigation、modifier-aware keyboard bridge、backend-neutral controller/gamepad navigation events、pointerEvents hit-test passthrough、modal hit-test/focus trap、OneWay 和基础 TwoWay ViewModel binding、显式 property tween、自动 state transition、wheel scrolling/scrollbar thumb dragging、InputField caret/selection/clipboard/composition 编辑、焦点滚动到可见、固定/变高行垂直 ListView 虚拟化和 retained tree inspector snapshot/debug overlay（含 navigation link 与 ListView range/pool 可视化）。

Runtime Overlay 的正式交互路径现在是 retained tree；旧绘制 API 作为轻量 HUD 和兼容层保留。存档/读档、设置、战役升级这类可交互界面应优先迁到 `OverlayUI::Retained()`，内部调试窗口仍适合继续使用 `ToolUI`。

Runtime Overlay 的尺寸由调用方逐项控制：矩形范围、文本字号、label
padding、progress bar 高度、线宽和圆角都会直接影响最终大小。
`OverlayUI::GetDisplaySize()` 和 `OverlayUI::GetDPIScale()` 可用于应用层布局决策；`GetDPIScale()` 来自 framebuffer/content 尺寸比例，用于 HiDPI 文本测量和绘制。当前还没有全局 runtime HUD scale 设置。

布局能力目前是轻量 linear layout：

- `OverlayLinearLayoutStyle::direction` 支持 `Horizontal` 和 `Vertical`。
- `gap` 控制相邻 item 间距，`padding` 控制容器内边距。
- `alignment` 控制交叉轴对齐：`Start`、`Center`、`End`、`Stretch`。
- `MeasureLinearLayout` 只计算需求尺寸；`LinearLayout` 把一组
  `OverlayLayoutItem::size` 排进容器并输出 `UIRect`，调用方再用
  `Label`、`Image`、`ProgressBar` 或自定义绘制填充这些 rect。
- `LinearLayout` 会返回 `OverlayLayoutResult::overflow`，用于调试或后续自适应策略。

## 字体方案

当前首版没有引入 FreeType、HarfBuzz、msdfgen 等第三方字体库。

实现现状：

- `OverlayRenderer` 内置一个 lightweight bitmap font atlas。
- 支持 ASCII 数字、英文字母和常用符号。
- lowercase 会映射到 uppercase。
- 支持简单 outline：通过多次偏移绘制文本实现。

这个内置字体是 fallback，用于验证 Runtime Overlay API 和常见调试/游戏标签。后续正式字体路线：

1. 加载外部 bitmap/SDF font atlas。
2. 支持 MSDF atlas，用于高质量缩放、描边、阴影。
3. 可选接入 FreeType + HarfBuzz，用于 TTF/OTF、CJK fallback、复杂文本 shaping。

许可证注意：

- Dear ImGui：MIT，继续只作为 Tool UI backend。
- stb：MIT 或 Public Domain，可作为轻量字体 baking 候选。
- msdfgen / msdf-atlas-gen：MIT，可作为 MSDF 候选。
- FreeType：FreeType License 或 GPLv2，商业项目应使用 FreeType License 路径并保留版权说明。
- HarfBuzz：Old MIT 风格许可证。

正式 vendored 任何第三方库时，必须以随库 LICENSE 文件为准，并纳入发行包说明。

## 文件组织约定

后续 engine 相关设计文档统一放到：

```text
engine/docs/
```

可以按主题新增子目录，例如：

```text
engine/docs/ui/
engine/docs/render/
engine/docs/physics/
```

公共用户 API 放在：

```text
engine/include/leisure/
```

不要把内部设计文档放入 `engine/include/leisure/`。

## 后续改进

- `ToolUI` 当前仍由 Dear ImGui backend 实现。后续可以把 `imgui_layer.*` 移入 `engine/src/ui/imgui/`，进一步明确边界。
- `IRenderer::SetOverlayCallback` 仍作为旧的内部兼容钩子保留；Runtime Overlay 和 Tool UI 的正常路径已改为 late RenderGraph pass。
- Runtime Overlay 还没有 clip rect/scissor、排序层、多字体、富文本。
- 当前 `WorldToScreen` 不做遮挡检测；如需“被墙挡住则隐藏”，后续可加 depth sampling 或 physics raycast 策略。
