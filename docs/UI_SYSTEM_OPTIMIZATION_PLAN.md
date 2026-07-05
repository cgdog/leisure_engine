# leisure_engine UI 系统优化方案

## 当前结论

当前 UI 系统已经有两条清晰路径：

- `ToolUI`：面向开发工具和 examples 的 backend-neutral immediate-mode API，
  由 Dear ImGui 的 Vulkan/Metal backend 实现。
- `OverlayUI`：面向 runtime HUD 的轻量绘制 API，由引擎自己的
  `OverlayRenderer` 生成几何并走 RenderGraph late pass。

最大的问题不是单个控件缺失，而是输入捕获、backend 复用和 runtime HUD
交互边界还没有完全沉到引擎层。优化前 examples 必须手动查询
`ToolUI::WantsMouseCapture()` / `WantsKeyboardCapture()`，否则鼠标在工具
窗口上移动、拖拽或滚轮时也会驱动场景相机。这个模式容易遗漏，已经在
多个 example 中形成重复代码。

## 目标

1. UI 捕获输入时，默认阻止 gameplay/camera 从 `InputSystem` 读到这些输入。
2. 保留 backend-neutral API，不让 game/example 直接依赖 ImGui。
3. 降低 Vulkan/Metal ToolUI backend 的重复实现成本。
4. 为未来 runtime `OverlayUI` 交互能力留出明确扩展点。
5. 给 UI 输入捕获和关键 example 提供可回归验证。

## 非目标

- 不把 `EventBus` 在第一阶段改成 filtered event bus。`EventBus` 继续表示
  raw platform/input event，供调试、录制和底层工具使用。
- 不在第一阶段把 `OverlayUI` 改成完整 retained-mode UI。
- 不一次性重写 Dear ImGui backend，只先实现收益最高、风险最小的输入捕获。

## Review 结果

### P0：输入捕获应由 Engine/InputSystem 统一处理（本次已落地）

现状：

- `ToolUI` 暴露 capture 查询，但 `Engine` 的窗口回调会无条件把键盘、鼠标
  事件送入 `InputSystem`。
- 多个 examples 在 update 中重复写 `tool_ui && tool_ui->WantsMouseCapture()`。
- 忘记写这段逻辑时，工具窗口上的鼠标操作会穿透到场景相机或 gameplay。

方案：

- 给 `InputSystem` 增加 `InputCaptureState`，包含 `keyboard` 和 `mouse`。
- `Engine` 在每帧 ToolUI 构建完成后，把 ToolUI capture 状态同步到
  `InputSystem`。
- `InputSystem` 在 capture 生效时：
  - keyboard capture：清空键盘按键状态，并忽略新的键盘事件。
  - mouse capture：清空鼠标按钮、delta、scroll 状态；鼠标移动只更新绝对
    position，不累计 gameplay delta。
  - action maps 在 capture 更新后再 evaluate，使当前帧 UI capture 能阻止
    gameplay action。
- `Engine` 暴露只读查询 API，方便应用显示状态或做额外策略判断。

边界：

- capture 从 ToolUI 和 Runtime `OverlayUI::Retained()` 反馈到
  `InputSystem`。Overlay immediate 绘制 API 仍是 draw-only；正式 runtime
  交互走 retained tree，并复用同一个 `InputCaptureState`。
- `EventBus` 仍发布 raw event，不作为 gameplay 输入门控。gameplay 应优先
  使用 `InputSystem` device/action API。

### P1：抽出共享 Dear ImGui adapter

现状：

- `engine/src/ui/imgui_layer.cpp` 和 `engine/src/ui/metal_imgui_layer.cpp`
  复制了大量 widget wrapper、字体查找、draw 统计、drag/drop 和 capture
  查询代码。
- 每新增一个 `ToolUI` 控件都需要在两个 backend 文件里同步实现，容易漂移。

方案：

- 新增一个共享的 `ImGuiToolUIAdapter`，实现 backend-independent widget API。
- Vulkan/Metal backend 只保留初始化、NewFrame、Render、Image texture
  binding、swapchain recreate 等 backend-specific 代码。
- 共享字体候选、draw 统计、payload copy、item 状态查询等 helper。

### P2：OverlayUI 交互扩展

现状：

- Runtime `OverlayUI` 已有 retained-mode MVP，覆盖 hit testing、focus、
  hover/pressed、Button、per-pointer capture、OneWay ViewModel binding 和显式 property
  tween、Toggle/Slider/InputField 基础交互、基础 TwoWay binding、
  ScrollView clipping/wheel scrolling/scrollbar thumb dragging、焦点导航、
  modifier-aware keyboard bridge、backend-neutral controller/gamepad
  navigation events、pointerEvents hit-test passthrough、自动 state transition、InputField
  caret/selection/clipboard/composition 编辑和固定/变高行垂直 ListView
  虚拟化、modal hit-test/focus trap，并提供 retained tree inspector snapshot/debug overlay
  与 navigation/ListView virtualization range 可视化；immediate HUD primitive
  仍保持无交互。

方案：

- 在 retained tree 上继续扩展 world-space click target、InputField
  平台 IME 候选窗定位、virtual keyboard 等文本编辑能力。
- 保持 immediate HUD primitive 不处理状态，避免重新变成 ad hoc input
  region API。

### P3：UI 回归验证

方案：

- 为 `InputSystem` 增加捕获过滤单元测试。
- 给典型 example 保留 fixed-frame screenshot / smoke test 能力，覆盖
  ToolUI 显示时相机不响应 UI 区域输入的用例。
- 后续可以为 in-app browser 或自动化窗口输入加轻量 UI capture 回归。

## 本次执行范围

本次 goal 已落地 P0，并为后续阶段留下明确文档：

1. 新增 `InputCaptureState` 和 `InputSystem` capture API。
2. 调整 `Engine` 帧顺序，让 ToolUI capture 在 `InputSystem::Update()` 前生效。
3. ToolUI build 后同步 capture 状态到 `InputSystem`。
4. 增加单元测试覆盖 keyboard/mouse capture。
5. 迁移关键 examples，删除重复 ToolUI capture 判断，改为依赖
   `InputSystem` 的 filtered device/action 状态。

P1/P2/P3 中未落地的内容保留为后续可执行任务，不阻塞 P0。
