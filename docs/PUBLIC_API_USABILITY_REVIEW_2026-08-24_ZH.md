# Leisure Engine Public API 易用性审查

Status: Reviewed; lifecycle/result phase implemented

Review date: 2026-08-24

Scope: `engine/include/leisure/`、全部 examples、parked editor baseline 与
Leisure Aquarium。此次允许 source-breaking 重构，不保留 deprecated compatibility
layer；目标是长期清晰度、误用防护和可组合错误处理，而不是维持旧调用形式。

## 1. 结论

Leisure Engine 的能力覆盖已经较完整，但 public API 仍明显保留了“功能逐个加入”时期
的痕迹：同一件事有多条入口、必有服务仍暴露为 nullable pointer、失败信息经 manager
级可变字符串传递、high-level facade 与 RHI/Renderer implementation 能力混在同一个
用户视野里。当前主要易用性成本不是缺少 convenience function，而是调用者必须记住
大量隐式前置条件和组合规则。

本轮优先执行以下原则：

1. 一种生命周期只保留一个主扩展模型。
2. 一次操作的 value/error 必须由同一个返回值携带，不读取“上一次错误”。
3. API 类型表达 optional、ownership、lifetime 和线程归属；不让注释承担全部约束。
4. 普通游戏代码面向 Engine、World、Scene 与 Assets facade；RHI 和完整 IRenderer 是
   advanced API，不作为日常资产加载入口。
5. 删除旧入口并迁移所有仓库内消费者，不积累 deprecated overload。

## 2. 审查开始时的调用面快照

- 最大 public headers：`overlay_ui.h` 1658 行、`render_graph.h` 977 行、
  `resource_manager.h` 829 行、`engine.h` 712 行、`renderer.h` 607 行。
- examples/editor/Aquarium 中原有约 47 次 `Engine::Set*Callback`，同时 Aquarium 已经实现
  `Application`；原实现同一帧会分别执行 Application update 与 user callback phase。
- 同一消费者集合中约有 37 次 `GetRenderer()`、56 次 `GetScene()`、55 次
  `GetWindow()`、40 次 `GetRenderAssets()`。这些初始化后必有的服务仍返回 raw pointer，
  导致每个调用点自行猜测是否需要 null check。
- `ResourceManager` 的 load API 主要返回 invalid handle，并把诊断写入共享
  `GetLastError()`；shader、custom mesh、post-process、save、RenderGraph 又各自使用不同
  result 结构。

数字只用于确认 API 摩擦面，不作为最终架构指标。

## 3. 问题与目标 API

### A1. Application 与 Engine callbacks 是两套相互覆盖的生命周期

当前同时存在 `Application::OnStart/OnUpdate/OnShutdown`、`SetUpdateCallback`、旧名
`SetRenderCallback`、ToolUI/OverlayUI/RenderGraph/PreRender/close/suspended 等单槽 setter。
问题包括：

- 设置新的 callback 会静默覆盖旧 callback，没有 registration token 或 owner。
- `ApplicationUpdate` 与 `UserUpdate` 是两个相邻 frame phase，调用顺序属于隐式知识。
- callback capture 生命周期由调用者自行保证；`SetApplication(Application*)` 也允许在
  running 状态替换并触发同步 shutdown。
- legacy pre-render 暴露裸 command buffer，绕过 RenderGraph resource declaration。

目标：`Application` 是唯一产品生命周期和逐帧扩展点，覆盖 update、ToolUI、OverlayUI、
RenderGraph、close request 与 suspended tick。小型 example 使用同一类型提供的 callback
adapter；Engine 通过 `Run(Application&)` / `Tick(Application&)` 显式借用它。删除
`SetApplication`、普通 `Set*Callback`、`SetRenderCallback` 和 `SetPreRenderCallback`。
平台启动 cover handoff 是 host/presentation transaction，可暂时保留独立 hook。

### A2. Initialize 返回 bool，却要求读取另一个可变结果

`Initialize()` 返回 `bool`，详细 stage/message 位于
`GetLastInitializationResult()`。调用者容易忽略诊断，且结果与具体调用不是同一个值。

目标：`Initialize()` 直接返回 `EngineInitializationResult`；失败值携带 stage/message，
成功值可直接用于条件判断。删除 manager 级 last initialization result。

### A3. 必有服务与可选服务都使用 nullable mutable pointer

成功初始化后，Renderer、World、Window、Input、Events、Memory、RuntimePaths、
ResourceLocator、ResourceManager 与 RenderAssetManager 都是 Engine contract 的必有部分，
但 getter 返回 pointer。`const Engine` 还能通过多个 getter 获得 mutable subsystem pointer，
constness 不表达真实权限。

目标：必有服务返回 reference，并提供正确 const overload；只有配置上可选的 Physics、
Audio、Performance、ToolUI 与 OverlayUI 使用 nullable pointer。进一步通过 World 删除
Engine 上重复的 Scene/physics forwarding API。

### A4. EngineConfig 是扁平 capability bag

窗口、graphics、UI、runtime path、performance、memory、physics、audio、shadow、threading
和 frames-in-flight 约 40 个字段共享一个层级。相关字段的有效组合只能靠长注释和
Initialize validation 记忆。

目标：分组为 `application`、`window`、`graphics`、`runtime`、`ui`、`simulation`、
`diagnostics` 等 typed config；跨字段 invariant 在组内验证并返回结构化错误。避免 bool
参数控制含义不同的 load/creation 行为。

### A5. Engine facade 混合 lifecycle、assets 与 advanced graphics

Engine 同时暴露 window/presentation、World、RHI device、swapchain、完整 IRenderer、
model/environment/skybox convenience 与 render threading。用户难以判断哪个层级是推荐
入口，资产代码常在 ResourceManager、RenderAssetManager 与 IRenderer 之间跳转。

目标：Engine 只做 composition/lifecycle 和稳定 service access；普通资源操作统一由
Assets facade 完成。RHI/swapchain/IRenderer 明确归入 advanced graphics access，不与
`LoadModel` convenience 混在 Engine 顶层。

### A6. 资源错误模型不可组合，也不适合并发

invalid handle + `GetLastError()` 会被下一次 load 覆盖，无法把错误与异步 request 一起
移动；`bool + out pointer` 又允许部分输出和旧值混淆。

目标：建立统一无异常 `Result<T, Error>` contract。Asset error 至少携带 category、
requested identifier、resolved path 与 detail；load/commit/instantiate/environment API
返回 request-local result。删除 public last-error 状态和 output pointer overload。

### B1. IRenderer 同时是资源设备、pass library 与 frame orchestrator

607 行接口暴露 shader/material/mesh/texture/buffer CRUD、pipeline、draw/dispatch、
RenderGraph transient pool、threading 与统计。它对高级渲染扩展仍有价值，但不应成为
普通 game 加载纹理和模型的默认入口。

目标：长期拆为 `RenderResources`、`RenderCommands`、`FrameRenderer` 等窄 contract；
Assets facade 只获得资源能力，RenderGraph executor 只获得 pass execution 能力。现有
typed generational handles 与唯一 GPU ownership 保持不变。

### B2. Scene/World pointer API 允许混用稳定 handle 与不稳定地址

Scene 同时提供 handle 和 `SceneNode*` 重载；model instantiation result 还保存 owning
Scene raw pointer。短时访问方便，但跨删除、clear 或 future world clone 时容易保留悬空
地址。

目标：结构修改和长期引用只使用 `SceneNodeHandle`；解析节点得到有作用域的借用。
移除重复 pointer mutation overload，并让 result 显式记录 World/Scene identity。

### B3. UI public surface 暴露过多 runtime implementation

`overlay_ui.h` 1658 行同时包含 immediate overlay、retained tree、layout、binding、style、
animation、input、document 与 inspector。发现能力和编译依赖都偏重。

目标：保留 `OverlayUI`/`UiContext` facade，但把 document、style、binding、animation 与
debug inspector 拆成独立 public headers；implementation-only helper 移入 private tree。

## 4. 实施顺序与验收

1. Lifecycle/result：单一 Application path、直接 Initialize result、删除 legacy callback。
2. Service access：必有 reference、可选 pointer、移除 Engine Scene/physics duplication。
3. Assets result：统一 Result/Error，删除 last-error/output-pointer API。
4. Config groups：迁移 examples/editor/Aquarium 后删除 flat fields。
5. Renderer/UI 窄接口：按 ownership 和用户任务拆分，不机械拆文件。

### 4.1 本轮已落地

- `Application` 已成为唯一产品级生命周期入口，覆盖 start/update、ToolUI、OverlayUI、
  RenderGraph、close request、suspended tick 与 shutdown。
- `Run(Application&)` / `Tick(Application&)` 显式借用长生命周期对象；小型 examples 使用
  单个 `ApplicationCallbacks` bundle。Engine 的普通 `Set*Callback`、`SetApplication`、
  `UserUpdate` phase 和裸 command-buffer pre-render path 已删除。
- `Initialize` 已直接返回 request-local `EngineInitializationResult`；
  `GetLastInitializationResult` 状态已删除。
- examples 已迁移到 callback bundle，Editor 与 Leisure Aquarium 已迁移到 Application
  overrides。关闭、暂停、UI 和 RenderGraph 不再在启动/关闭时动态注册或清空。
- 已增加 ADR 0010、frame scheduler/adapter 测试和 architecture regression gate。

### 4.2 后续决策边界

A3-A6 与 B1-B3 是长期目标，不应在一次机械 source rewrite 中同时完成。下一阶段先设计
`EngineServices`/advanced graphics 边界与通用 `Result<T, Error>` 的具体形态，再迁移所有
消费者并删除旧入口；config 分组和 Renderer/UI 拆分必须各自有独立 ADR、编译基线与
Aquarium smoke。本文不把这些尚未实施的目标描述为当前 API。

每阶段必须满足：

- 全部 examples 和 editor 编译；
- 全部 no-window CTest；
- D3D12/Vulkan RHI conformance；
- Leisure Aquarium 重新编译并完成 D3D12 startup、首帧、场景 ready、动画和 shutdown
  smoke；
- README、ADR 与 leisure-engine skill 同步。

### 4.3 本轮验证结果

- `dev-windows-d3d12` 全目标构建通过，包含全部 examples。
- 官方 fixed-frame runner 实际运行 `primitives`、`gltf_demo`、
  `directional_shadow`、`post_processing`、`pbr_refraction`、
  `pbr_scattering`：6/6 exit 0，截图非纯色，performance report schema 有效。
- `editor-compile` 的 `leisure_editor` 构建通过。
- `test-windows-d3d12`：48/48 CTest 通过，包含 D3D12、D3D12 WARP、Vulkan
  offscreen conformance 与 architecture boundary check。
- Leisure Aquarium 使用独立 Release build 目录成功链接；D3D12 隔离用户目录 smoke
  在 baseline scene ready 后确认 39/39 active fish GPU skeletal motion，定时退出为 0，
  `OnShutdown` 执行且 stderr 为 0。

## 5. 明确不采用

- 不保留 deprecated callback/getter/overload 作为“临时兼容”。
- 不用 exception 统一错误模型。
- 不通过新增更多 Engine convenience 掩盖 Assets/Renderer 边界。
- 不以 optional/reference wrapper 到处替代清晰的必有 reference 与可选 pointer。
- 不在本轮引入 ECS；World/Scene 易用性重构与 ECS 数据布局是不同议题。
