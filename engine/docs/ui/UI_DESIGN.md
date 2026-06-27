# Leisure Engine UI 设计文档

状态：已落地首版  
位置：引擎内部设计文档，放在 `engine/docs/ui/`，不随 public include API 暴露给普通引擎用户。

## 总体结构

`leisure_engine` 现在有两套 UI：

1. **Tool UI**
   - 公共 API：`engine/include/leisure/ui/tool_ui.h`
   - Engine 入口：`EngineConfig::enable_tool_ui`、`Engine::SetToolUICallback`、`Engine::GetToolUI`
   - 当前 backend：`engine/src/ui/imgui_layer.*`
   - 用途：调试窗口、性能窗口、example 参数面板、未来 editor 工具。
   - 约束：用户代码只能使用 `leisure::ToolUI`，不能 include `<imgui.h>` 或调用 `ImGui::*`。

2. **Runtime Overlay UI**
   - 公共 API：`engine/include/leisure/ui/overlay_ui.h`
   - Engine 入口：`EngineConfig::enable_overlay_ui`、`Engine::SetOverlayUICallback`、`Engine::GetOverlayUI`
   - 内部实现：`engine/src/ui/overlay_renderer.*`
   - 用途：游戏运行时 HUD、头顶血条、名字、世界坐标提示、图标、简单文本。
   - 约束：不依赖 ImGui API，不向用户暴露 GLFW/Vulkan/Metal/D3D12 类型。

这两套系统职责不同，不互相替代。Tool UI 是工具控件系统；Runtime Overlay UI 是游戏画布/overlay 绘制系统。

## 当前公共 API

Runtime Overlay API 当前支持：

- `RectFilled`
- `RectOutline`
- `Image`
- `Text`
- `MeasureText`
- `WorldToScreen`
- `GetDisplaySize`
- `GetDPIScale`

典型用法：

```cpp
config.enable_overlay_ui = true;

engine.SetOverlayUICallback(
    [&](OverlayUI& ui, const RenderFrameData& frame_data) {
        const FrameParams& frame = frame_data.views.empty()
            ? frame_data.frame
            : frame_data.views.front().frame;

        WorldToScreenResult screen =
            ui.WorldToScreen(actor_position + Vec3(0.0f, 1.8f, 0.0f),
                             frame);
        if (!screen.visible) return;

        ui.Text(screen.position + Vec2(0.0f, -30.0f),
                "Enemy",
                {.size = 14.0f,
                 .color = {1.0f, 1.0f, 1.0f, 1.0f},
                 .outline_color = {0.0f, 0.0f, 0.0f, 1.0f},
                 .outline_width = 1.0f},
                UIAnchor::TopCenter);

        ui.RectFilled({screen.position + Vec2(-30.0f, -10.0f),
                       screen.position + Vec2(30.0f, -4.0f)},
                      {0.03f, 0.03f, 0.03f, 0.85f});
    });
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

实现方式：

- `Engine` 先让应用更新场景并构建 `RenderFrameData`。
- `Engine` 调用 `SetOverlayUICallback(OverlayUI&, RenderFrameData&)` 收集 Runtime Overlay draw commands。
- `Renderer::RenderFrame` 先调用 `AddDefaultFramePasses` 添加 Main Scene 或 PostProcessing passes。
- `Renderer` 再调用 `LateRenderGraphCallback`。
- `OverlayRenderer` 在 late 阶段追加 `Runtime Overlay UI` pass。
- `Engine` 在 late 阶段最后追加 `Tool UI` pass。

普通应用层 `SetRenderGraphCallback` 发生在默认 frame passes 之前，因此不要用它直接添加最终 backbuffer overlay pass，否则排序会早于主场景或 tone mapping。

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
engine/src/ui/overlay_renderer.h
engine/src/ui/overlay_renderer.cpp
engine/src/ui/overlay_draw_data.h
engine/shaders/ui/overlay.vert.slang
engine/shaders/ui/overlay.frag.slang
```

数据流：

1. `OverlayUI` API 收集 rect/image/text commands。
2. `OverlayRenderer` 把 commands 展开为 `OverlayGpuVertex` 和 uint32 index buffer。
3. 按 texture 合并为 `OverlayGpuBatch`。
4. late RenderGraph pass 声明 texture reads 和 backbuffer write。
5. `Renderer::RenderRuntimeOverlay` 绑定 overlay pipeline、vertex/index buffer、batch texture 并绘制。

首版使用一个统一 shader：

- rect 使用 1x1 white texture。
- image 使用用户传入的 `TextureHandle`。
- text 使用内置 bitmap font atlas。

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
- Runtime Overlay 的圆角参数目前保留但首版未实现真实圆角。
- Runtime Overlay 还没有 clip rect/scissor、排序层、多字体、富文本。
- 当前 `WorldToScreen` 不做遮挡检测；如需“被墙挡住则隐藏”，后续可加 depth sampling 或 physics raycast 策略。

