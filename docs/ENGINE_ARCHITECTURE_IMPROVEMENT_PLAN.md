# leisure_engine 引擎架构长期改进计划

Status: 2026-07-04

## 2026-07-21 可读性与热路径复核落地

本轮针对当前可安全落地的局部坏味道完成了行为保持式重构，没有改变
public gameplay/RHI API：

- `Engine::Initialize` 从单一长流程拆为 runtime services、window、graphics、
  user interfaces 和 finalization 五个有序阶段。阶段名现在直接表达依赖顺序，
  任一阶段失败仍沿用原有 fail-fast 行为。
- `RenderGraphCompiler::Compile` 拆为 validation、resource plan、barrier plan 和
  aliasing plan。导入纹理/缓冲区由“每个 resource use 线性扫描全部 imports”改为
  compile 内一次建表、常数时间查找；pass validation 的临时 hash map 也改为复用。
- retained UI 的 `ProcessInput` 按 pointer/navigation/key/text/composition 分派；
  `ArrangeNode` 按 grid、stack/flex、wrapped flex 和 positioned/anchor 分派。
  PointerUp 在没有 pointer capture 时不再重复执行第二次整棵 UI 树 hit-test。
- glTF importer 从约千行的单一过程拆为 texture、material、mesh、scene node、
  skin、animation 和 instance 阶段。accessor 读取统一走有完整范围检查的 view，
  通过 `memcpy` 读取可能未对齐的标量，并正确解码 normalized integer attributes；
  非三角 primitive、非法 element count 和越界 index 会被诊断并跳过。
- 新增 normalized `UNSIGNED_BYTE` texcoord 的真实 glTF 加载回归测试。完整 Release
  CTest 43/43 通过；下游 `leisure_aquarium` Release 构建和 57/57 CTest 通过，
  Windows D3D12/Vulkan 均完成定时启动、场景加载和正常退出。
- standalone examples 原先会在并行构建时由多个 POST_BUILD 步骤同时写同一个
  `resources` 目录，能随机触发 copy failure。共享 shader 和 example assets 现由
  单一 `leisure_example_assets` 目标准备，相关 examples 只依赖该目标；Release
  全目标并行构建已通过。

没有为了减少文件行数机械拆分后端实现：D3D12/Vulkan backend 内的长函数仍按
资源创建或命令提交等单一后端事务组织。下文列出的 Renderer 子系统化、异步资产
管线和 hybrid ECS 属于需要独立设计与性能基线的长期演进，不适合混入本轮局部重构。

2026-07-19 focused follow-up: `RuntimeWorld` 的职责边界、命名、迁移阶段和验收
门槛已在 [WORLD_ARCHITECTURE_REVIEW.md](WORLD_ARCHITECTURE_REVIEW.md) 中复核。
结论仍是保留 public `Engine`/`Scene` facade，先引入 internal `RuntimeWorld`；
本轮未实现 World 代码。

本文是对当前 `leisure_engine` 的长期架构 review。目标不是立刻重写引擎，而是识别未来 6-18 个月最可能限制性能、可扩展性、可移植性和开发灵活性的结构问题，并把它们拆成可以验证、可以渐进落地的改进计划。

结论：当前引擎已经有可继续演进的骨架。`Engine`、`Scene`、`Renderer`、`RHI`、`ResourceManager`、`ToolUI`、`OverlayUI`、physics、audio、serialization、examples 和 editor 都已经形成工作流。长期不建议推倒重来，建议用“护栏先行、边界收缩、内部替换”的方式演进。

## 最高优先级结论

当前最值得优先处理的架构问题有七类：

1. `Engine` 仍是总控对象，直接拥有窗口、输入、音频、物理、RHI、swapchain、renderer、resources、scene、UI、同步对象和主循环阶段。长期需要收缩成 public facade 与 lifecycle host。
2. `Renderer` 仍承担资源注册、shader/reflection、material binding、Forward+、deferred、post-processing、draw submission、culling 和 pass 录制。长期需要拆成资源、shader、材质、pass、draw 和 lighting 子系统。
3. `RenderGraph` 已经有 pass order、resource lifetime、per-resource initial/final state、access transition、barrier-state inspection、compiled barrier plan、per-pass barrier emission batch/hook、entry/exit barrier inspection 与 execution emission、第一片 RHI command-buffer barrier consumption、第一片 RHI attachment load/store/clear ops contract、第一片 compiled attachment-op context consumption、第一片 depth-only pass descriptor/attachment-op consumption、第一片 transient/imported texture/buffer metadata inspection、第一片 transient allocation/aliasing inspection、第一片 transient GPU allocation/context resolve/barrier mapping、第一片 fence-safe transient resource pool、可配置 transient pool budget/eviction policy 与 telemetry、第一片 transient buffer bounded oversized reuse、第一片 transient texture oversized reuse opt-in policy 与 attachment logical extent guard、sampled oversized reuse guard/rejection telemetry、第一片 texture sampling subrect metadata contract、ToolUI consumer、普通材质与内建 post-processing 的 material/shader UV transform consumer、第一片 profiling label、第一片 CPU pass timing/perf-report、第一片 GPU debug marker scope、第一片 GPU timestamp query contract、第一片 RenderGraph GPU pass timing/perf artifact、第一片 fixed-frame smoke perf artifact schema/profile-summary guard、第一片 display-enabled smoke CTest lane、第一片 no-window display-smoke command-contract guard、第一片 reviewed display-baseline manifest guard、第一片 RHI window/swapchain conformance harness 与 summary checker、第一片 backbuffer/present RHI consumption、attachment load/store/clear inspection，以及 compile-result debug dump，但还不是完整 frame graph。下一步要补实际 display-CI 执行、实际 reviewed display baselines，把 texture subrect metadata 扩展到 PBR、runtime overlay 或后端 view 以安全放行 sampled transient texture 复用，以及更完整 GPU profiler artifact。
4. RHI 已经显著去 Vulkan 化，但长期 contract 还要继续靠 conformance tests 锁住。重点是 bind-group/shader artifact/offscreen render/readback/format fallback/window surface、capability artifact 和未来 D3D12 的一致行为。
5. `Scene` 的 OOP 节点模型适合易用性和 editor，但热路径不适合大场景。应按 `docs/HYBRID_ECS_DESIGN.md` 渐进迁移到混合 ECS，保留 `SceneNode` facade。
6. `ResourceManager` 仍把 CPU 解析、GPU 上传、cache、diagnostics、glTF、KTX2、EXR、IBL bake 和 procedural mesh 聚在一起。长期要拆成 asset identity、CPU loaders、GPU upload queue、async requests 和 import/bake cache。
7. 性能基础设施还不够系统。`PerformanceStats` CPU scope 入口、Engine/FrameScheduler phase timing 接入、fixed-frame perf artifact CPU-scope schema 和性能 overlay 摘要已有第一片 guard，后续还需要 Renderer 内部阶段 scope、更完整 GPU profile scopes、timestamp queries、fixed-frame visual smoke、RHI conformance、perf trend artifacts 和大场景 benchmark。

## Review 依据

本次判断主要参考这些当前边界：

- `engine/include/leisure/core/engine.h`：`Engine` public facade 和内部 subsystem ownership。
- `engine/src/core/engine.cpp`：初始化、帧调度、frame sync、RenderGraph、UI、physics、scene、present 的集中流程。
- `engine/include/leisure/render/renderer.h` 和 `engine/include/leisure/render/renderer_impl.h`：renderer public 面与内部聚合职责。
- `engine/src/render/renderer_impl.cpp`：当前 renderer 最大的单体实现，约 3000 行，是长期拆分重点。
- `engine/include/leisure/render/render_graph.h` 和 `engine/src/render/render_graph.cpp`：当前 RenderGraph 编译结果、资源生命周期和 barrier inspection 边界。
- `engine/include/leisure/rhi/` 与 `engine/src/rhi/backend/`：RHI contract、Vulkan/Metal 后端和现有 conformance 方向。
- `engine/include/leisure/scene/scene.h`、`engine/include/leisure/scene/node.h`、`engine/src/scene/`：当前 Scene/SceneNode/Component 模型。
- `engine/include/leisure/core/resource_manager.h` 和 `engine/src/core/resource_manager.cpp`：同步资源加载、路径解析、纹理/glTF/HDR/KTX2/IBL 入口。
- `docs/HYBRID_ECS_DESIGN.md`：Scene 混合 ECS 的迁移方向。
- `docs/RHI_CONFORMANCE_TEST_PLAN.md`：RHI 多后端 contract 和 conformance 测试路线。
- `docs/EXAMPLE_SMOKE_TESTING.md`：fixed-frame example smoke、截图 diff 和 perf artifact 流程。
- `editor/docs/EDITOR_IMPLEMENTATION_PLAN.md`：editor/runtime projection、资产浏览器、material asset、dirty guard、play session 等工具链背景。

## 架构目标

长期目标：

- `Engine` 继续保持用户侧易用入口，但内部变成薄的 lifecycle facade、subsystem host 和 frame scheduler。
- `SceneNode`/Component 继续作为游戏和 editor 的友好 API，热路径迁移到 `EntityId`、组件池、系统调度和 data extraction。
- Renderer 拆成可测试、可替换的模块，RenderGraph 负责 pass ordering、resource lifetime、barrier 和 transient allocation。
- RHI 成为 Vulkan/Metal/D3D12 的可观测 contract，而不是“Vulkan wrapper 再适配其他后端”。
- Resource pipeline 支持稳定 asset identity、可诊断路径解析、异步 CPU load、GPU upload queue、placeholder/fallback 和离线 artifact/cache。
- 性能和回归测试变成常规开发护栏，而不是功能完成后的补充。

非目标：

- 不短期删除现有 public API。
- 不让普通游戏代码直接依赖 Vulkan、Metal、Jolt、miniaudio 或第三方 ECS 类型。
- 不一次性重写 `Renderer`、`Scene` 或 `ResourceManager`。
- 不为了架构洁癖破坏 examples 和 editor 已有工作流。
- 不引入 C++20 modules。

## 当前优势

当前代码已经具备几个重要优势：

- 引擎 public 层已经有清晰命名空间和主要 subsystem 概念。
- Vulkan 是可用主后端，Metal 已经有编译和 conformance 方向，D3D12 可作为后续 contract 验证目标。
- RenderGraph 已经不是纯 immediate pass 调用，已经能做 dependency sort、compile inspection、resource lifetime、per-resource initial/final state、access/barrier state inspection、compiled barrier plan、entry/exit barrier inspection 与 execution emission、per-pass barrier emission batches、transient allocation/aliasing inspection，并能通过 `IRHICommandBuffer::ResourceBarrier` 消费已存在的 renderer texture/buffer barriers 和 backbuffer present/color-attachment barriers；RHI command buffer 也已经有显式 attachment load/store/clear ops contract；compile result 能列出 transient texture/buffer descriptors、实际使用的 imported texture/buffer handles、显式 imported texture/buffer metadata，以及 attachment load/store/clear ops；scene/MRT/fullscreen/backbuffer overlay pass setup 已开始从 compiled RenderGraph context 读取 attachment ops。
- Editor 已经形成资产、场景、material、preview、validation、dirty guard 和 play session 的早期闭环。
- RHI conformance 与 per-backend capability artifact/schema validator、example smoke、ResourceLocator、ResourceManager diagnostics、FrameScheduler、RenderGraph、PerformanceStats CPU scopes 与 overlay 摘要、Serialization tests 等护栏已经开始建立。
- Examples 覆盖渲染、动画、物理、audio、serialization、terrain、post-processing、overlay、forward+/deferred 等功能，是重构回归观测资产。

## 系统级改进方向

### 1. Engine 与帧调度

问题：

- `Engine` 同时负责 subsystem owner、lifecycle、主循环、帧同步、UI 顺序、RenderGraph 拼装、资源入口和用户回调。
- 帧顺序难以独立测试，也不利于 fixed update、多 world、editor play mode clone、headless tests 或后台加载。

方向：

- 保留 `Engine` public API，把内部拆成 `EngineContext`、`FrameScheduler`、`RuntimeWorld` 和可选 `Subsystem` hooks。
- `FrameScheduler` 明确阶段：platform events、input begin/update、time update、audio、fixed simulation、game update、scene systems、render extraction、UI build、RenderGraph compile/execute、present、stats end；fixed-step accumulator/policy helper、manual-vs-automatic fixed-step planning、phase profiling sink、Engine phase timing 和 Engine physics fixed-step consumption 已有第一片 guard，后续接入 game fixed update。
- `RuntimeWorld` 持有 scene、physics bindings、audio bindings、animation instances、resource view 和 render extraction state，让 editor 可以创建 play world clone。
- `EngineConfig` 后续增加 fixed timestep、headless/offscreen、subsystem enable policy 和 profiling policy。

完成标准：

- `Engine::Run` 只负责编排，不直接写大量 phase body。
- 帧阶段可以单元测试和 profile。
- Editor 能创建独立 runtime world，而不是只能重建唯一 runtime scene。

### 2. Scene 与混合 ECS

问题：

- 当前 `Scene`/`SceneNode` 的递归 OOP 模型易用，但对大量实体、频繁查询、并行更新和 cache locality 不友好。
- `shared_ptr<SceneNode>`、组件对象、递归遍历和 `dynamic_cast` 不适合长期热路径。

方向：

- 按 `docs/HYBRID_ECS_DESIGN.md` 推进混合 ECS，不把 ECS 直接暴露给普通游戏代码。
- 第一阶段只加内部 `EntityId` 与 generation registry，`SceneNode` 保留稳定地址。
- 第二阶段建立 mirror stores：Transform、Hierarchy、MeshRenderer、Light、Camera、Visibility、Layer。
- 第三阶段让 render extraction 同时支持旧递归路径和 ECS store 路径，并做 diff 测试。
- 第四阶段让内建组件 store 成为权威数据，`SceneNode` 和内建组件类变成 facade。
- 后续把 physics/audio/animation/script lifecycle 纳入系统调度。

完成标准：

- `.lescene` 和 editor 仍使用稳定 editor/entity ID，不把 runtime `EntityId` 写入资产。
- `RenderFrameData` 输出可和旧路径对比。
- Hierarchy、Inspector、Viewport picking、Play mode 不回退。

### 3. Renderer 与 RenderGraph

问题：

- Renderer 职责仍然太集中，后续新增透明、shadow、GI、GPU-driven、multi-view、VR 或更多后端时会继续膨胀。
- RenderGraph 目前能排序和 inspect，并已能声明 transient texture/buffer descriptors、列出 imported texture/buffer uses、可选 imported resource metadata、显式 attachment load/store/clear ops，生成 compiled barrier plan，按目标 pass 分组 barrier emission batches，通过 renderer 把已存在的 imported texture/buffer barriers 转发给 RHI command buffer，生成第一片 transient allocation/aliasing inspection plan，并把 backbuffer pass-use state 明确为 `ColorAttachment`、entry/exit state 明确为 `Present`；RHI 已支持显式 attachment ops，renderer clear/load 路径已改为调用该 contract，scene/MRT/fullscreen/backbuffer overlay/depth-only shadow pass setup 已能从 compiled RenderGraph context 取 attachment ops；RenderGraph transient allocation slot 已能通过 renderer frame-slot allocator 创建真实 texture/buffer，执行回调可 resolve transient handle，transient barrier 会映射到实际 handle；renderer 会在 frame fence 完成后把 transient resources 归还到 free pool，并按 desc 复用；free pool 已有可配置预算与闲置淘汰策略，且公开 free/in-flight 字节、分配、复用、淘汰 telemetry，example perf-report 会输出当前 transient pool 状态；transient buffer 已有第一片 bounded oversized reuse 策略，允许同 usage 且浪费字节受 policy 限制的较大 buffer 复用；transient texture 已有显式 opt-in oversized reuse policy 和 telemetry 计数，默认仍保持 exact descriptor，并在 attachment-only 复用较大 allocation 时刷新 renderer logical extent 以保护 attachment 尺寸语义；sampled 跨尺寸复用会被拒绝，直到 texture view/subrect 语义完整落地，拒绝原因和 missed-reuse counter 已能进入 transient-pool telemetry/perf artifact；`TextureSamplingRegion` 已作为第一片 subrect metadata contract 进入 `TextureInfo`/`TextureBindingInfo`，Vulkan/Metal ToolUI image 预览已按 UV scale/offset 消费该 metadata，Renderer 也会按 `gTexture` -> `gTextureUvTransform` 约定把采样 subrect 自动注入材质推常量，`textured_quad`、`simple_color` 和内建 post-processing shader 已作为第一批 shader consumer 使用该 transform；RenderGraph pass 已有 profiling label，并会进入 compile result、debug dump、execute context、CPU pass timing snapshot、GPU pass timing snapshot、example perf-report profile summary 和 RHI debug marker scope；fixed-frame smoke runner 会验证 perf artifact schema，防止 draw-count、CPU/GPU pass timing、profile summary 或 transient-pool telemetry 字段退化；CTest 已有默认关闭的 display-enabled smoke lane，可在有显示环境的 CI 中打开并跑真实 example present path，也有 no-window display-smoke command-contract guard 验证截图、退出、perf-report、baseline/manifest 和 variation 参数不会在配置层退化；display baseline manifest 会记录并校验 screenshot 文件名、大小和 SHA-256，CI 可要求 reviewed baseline manifest；RHI window/swapchain conformance harness 已有第一片 no-window self-test/dry-run、summary checker 和 opt-in 真实 acquire-clear-capture-present 路径；Vulkan 会在 `VK_EXT_debug_utils` 可用时发出 command-buffer label，Metal 先保持 no-op contract；RHI 已有第一片 timestamp query pool/write/readback contract，Vulkan conformance 会验证 timestamp tick readback，Metal 先按 capability skip；RenderGraph entry/exit barriers 会在执行时发出，renderer 会把 Backbuffer barrier 映射到 typed RHI backbuffer barrier，Vulkan swapchain begin/end 不再隐式做 present/color transition，direct public backbuffer pass helper 仍会发兼容 fallback barrier。但 sampled transient texture 跨尺寸复用真正执行仍需扩展到 PBR/runtime overlay 或后端 texture view，backbuffer/present 还需要在 display-capable CI 中实跑 window/swapchain conformance 和实际 reviewed display-smoke baseline 产物验证。

方向：

- 在现有 renderer 内部先抽 helper，再拆文件，最后再收缩 public 面。
- 推荐拆分：
  - `RenderResourceRegistry`：shader/mesh/texture/buffer/pipeline handles、lifetime、debug names。
  - `ShaderSystem`：Slang compile、reflection、entry point、defines、permutation、artifact cache。
  - `MaterialBindingSystem`：bind group layout、fallback textures、material parameters、environment binding。
  - `DrawSubmission`：visible list、sort key、batching、instancing、indirect draw 准备。
  - `LightingSystem`：directional/local lights、Forward+、deferred lighting、shadow data。
  - `PassLibrary`：scene/depth/deferred/post/overlay/fullscreen pass descriptors。
  - `RenderGraphCompiler`：resource desc、lifetime、barrier、aliasing、debug dump。
- RenderGraph 下一步 API：把当前 `CreateTexture`/`CreateBuffer`、`ImportTexture`/`ImportBuffer`、per-resource state、attachment-op inspection、compiled barrier plan、entry/exit barrier execution emission、per-pass barrier emission batch/hook、第一片 RHI command-buffer barrier consumption、第一片 RHI attachment-op contract、第一片 compiled attachment-op context consumption、第一片 depth-only pass descriptor/attachment-op consumption、第一片 transient allocation/aliasing inspection、第一片 transient GPU allocation/context resolve/barrier mapping、第一片 fence-safe transient resource pool、可配置 transient pool policy/telemetry、第一片 transient buffer oversized reuse、第一片 transient texture oversized reuse logical extent guard、第一片 texture sampling subrect metadata/ToolUI consumer、普通材质与内建 post-processing 的 material/shader UV transform consumer、第一片 profiling label、第一片 CPU/GPU pass timing perf-report、第一片 GPU debug marker scope、第一片 GPU timestamp query contract、第一片 RHI window/swapchain conformance harness/summary checker、第一片 backbuffer/present RHI consumption 和 debug dump 扩展到 queue hint、display-CI 实跑、PBR/runtime overlay 或后端 texture view 消费 subrect 的 sampled transient texture 复用策略。

完成标准：

- `Renderer` 单体职责明显变薄。
- RenderGraph compile result 可 dump pass order、resource desc、barriers、transient allocations。
- Forward、deferred、post-processing、overlay examples 行为不回退。

### 4. RHI 与多后端 contract

问题：

- RHI 已经完成大量后端中立化，但真正的跨后端能力必须由 conformance tests 持续约束。
- Vulkan、Metal、未来 D3D12 在 descriptor/bind group、shader artifact、surface/swapchain、texture format、barrier 和 readback 上仍需要一套共同语言。

方向：

- 继续保持 public RHI 不暴露 ordinary native handles，native interop 只允许在 backend-private 或 debug extension 层。
- 扩展 `RHIBackendCapabilities`：format features、bindless、descriptor indexing、argument/root binding、timeline/fence、MSAA、copy queue、timestamp query、texture compression families、readback、swapchain capture。
- 固化 bind group contract：Vulkan descriptor set、Metal argument buffer/direct binding、D3D12 descriptor heap/root signature 都映射到同一组 public concepts。
- Shader artifact 从 runtime cache 继续走向 offline manifest/prebuild：source、target、entry、defines、debug info、reflection、include graph、artifact hash。
- RenderGraph barrier plan 最终由 RHI command buffer 消费，而不是每个后端靠 pass helper 隐式猜状态。

完成标准：

- Vulkan 和 Metal 通过同一批 offscreen conformance tests。
- Unsupported feature 通过 capabilities 显式 skip，并在通过 CTest 校验的 conformance artifact 中留下 backend/device/format feature 快照，而不是靠崩溃或 backend-specific branch。
- D3D12 开始时主要是在 contract 上补实现，不需要重写 renderer 上层语义。

### 5. Resource 与资产管线

问题：

- `ResourceManager` 当前仍偏同步、偏单体。
- editor 已经有 asset manifest/import settings/material asset/reference diagnostics，runtime 仍主要以路径和 renderer handles 为中心。
- CPU loading、GPU upload、IBL bake、cache key、diagnostics 和 fallback 策略混在一起，限制异步化和离线导入。

方向：

- 统一 editor/runtime asset identity：把 editor manifest GUID 发展成 runtime 可理解的 `AssetId`，但渲染热路径不每帧查字符串。
- 拆 CPU loaders：`TextureLoader`、`GLTFLoader`、`AudioLoader`、`EnvironmentLoader`、`MaterialLoader`、`ProceduralMeshFactory`。
- 引入 `GPUUploadQueue`：staging buffer、mipmap、format fallback、transfer barriers、fence-deferred release。
- `RenderAssetManager` 管 renderer handle cache、placeholder、async request 状态和 GPU lifetime。
- IBL bake 拆到 `EnvironmentImporter` 或 `IBLBakeService`，支持离线缓存和 runtime fallback。
- 资源失败信息统一使用 `ResourceLocator` / `ResourceLocation` 诊断结构，避免 editor/runtime 各写一套错误文案。

完成标准：

- 大纹理、glTF、environment map 可以异步加载并有 placeholder。
- Runtime 和 editor 对 missing/outside-root/type-mismatch/stale-index 的诊断一致。
- Resource cache key 语义有单测，路径、色彩空间、import settings、backend format 都能明确进入 identity。

### 6. 性能与可扩展性

问题：

- 现在有 `PerformanceStats`，但缺少系统级 CPU/GPU profiling、memory telemetry、descriptor/cache metrics 和 benchmark trends。
- 大场景能力会受 scene recursion、renderer sorting/batching、descriptor allocation、resource upload、Forward+ CPU light assignment 影响。

方向：

- 建立 profiling primitives：CPU scope、GPU timestamp query、frame markers、per-pass timing、descriptor/bind-group allocation counters、GPU memory budget。
- 建立固定 benchmark scenes：大量静态 mesh、大量动态 transforms、大量 point/spot lights、大量 instancing、大 texture streaming、animation crowd。
- 优化顺序：
  1. Scene extraction 和 transform/bounds update。
  2. Draw sort key、material/pipeline batching、instance merge。
  3. Descriptor/bind group cache 和 transient allocator。
  4. Resource upload queue 和 streaming。
  5. Forward+ compute light culling。
  6. GPU culling、indirect draw、meshlet/cluster，等需求明确后再做。

完成标准：

- 每个代表 example/benchmark 输出 CPU time、GPU time、draw count、pipeline switch、descriptor allocations、GPU memory。
- 性能退化有 trend artifact，而不是只靠人工观察。

### 7. Editor 与 runtime 收敛

问题：

- Editor 当前通过 document projection 重建 runtime scene，这适合早期功能，但长期局部同步、play mode、prefab、streaming 和引用修复会变复杂。
- Material/asset/editor manifest 语义如果不进入 runtime asset identity，未来会产生两套资产系统。

方向：

- `EditorDocument` 继续做编辑权威数据，runtime world 是 projection。
- Play mode 使用 isolated runtime world clone，退出时选择丢弃或应用变化。
- Asset dependency graph 从 material->texture 逐步扩展到 glTF、scene、prefab、shader、environment。
- Inspector 操作从 snapshot command 逐步转成 typed command，改善 merge、diff 和 dirty tracking。
- Asset Browser diagnostics 与 runtime loader diagnostics 共享 helper 和 resolver 结果。

完成标准：

- 编辑器可局部同步 runtime，不需要频繁全量 rebuild。
- Play/Edit 边界清晰。
- ECS/Resource/RHI 改造不破坏现有编辑器资产工作流。

## 分阶段路线图

### Phase 0：护栏和边界冻结

目标：为后续重构建立安全网，不做大范围行为改动。

交付：

- 保持并扩展 `docs/ARCHITECTURE_DECISIONS/`，记录 FrameScheduler、RenderGraph、RHI、Asset pipeline、Scene/ECS 的关键决策。
- 扩展 engine core tests：Transform、Scene hierarchy、RenderGraph、ResourceLocator、ResourceManager cache key、第一片 SaveSystem Serialization guard、第一片 EventBus/Input action guard 已落地，EventBus cross-thread publish、InputAction rebinding 和 keyboard/mouse multi-device binding 已有第一片覆盖。
- 将 fixed-frame example smoke 接入有显示环境的 CI/job，保存 screenshot、diff、perf JSON 和 logs。
- 继续完善 RHI conformance，确保 Vulkan/Metal 同一 contract。
- `PerformanceStats` CPU scope 入口、Engine/FrameScheduler phase timing、perf artifact CPU-scope schema 和性能 overlay 摘要已有第一片 guard，后续接 Renderer 内部阶段 scope 和更完整 GPU profiler artifact。

完成标准：

- 任意内部重构前都能运行 core tests、RHI conformance 和代表 examples smoke。
- 文档明确哪些 public API 保持兼容，哪些内部边界允许变更。

### Phase 1：Engine 收缩和 RuntimeWorld

目标：保留 public `Engine`，把主循环阶段和世界状态拆开。

交付：

- `EngineContext` 提供 subsystem 引用。
- `FrameScheduler` 覆盖全部 frame phases，并支持 fixed update policy；第一片 accumulator helper/guard、manual-vs-automatic fixed-step planning 和 Engine physics phase consumption 已落地，后续把 game fixed update 改为消费该结果。
- `RuntimeWorld` 承载 scene/physics/audio/animation/render extraction state。
- `Subsystem` 或轻量 phase hook 支持 audio、physics、resource streaming、tools。
- ToolUI/Overlay/game input 的 capture/routing policy 明确化。

完成标准：

- `Engine::Run` 变薄，phase body 可独立测试。
- Editor 可以创建 isolated play world。

### Phase 2：RenderGraph/RHI contract 深化

目标：把渲染重构前最底层的状态与资源 contract 固定住。

交付：

- RenderGraph transient/imported texture and buffer descriptor inspection、attachment load/store/clear inspection、per-resource initial/final state、compiled barrier plan、entry/exit barrier execution emission、per-pass barrier emission batch/hook、第一片 RHI command-buffer barrier consumption、第一片 RHI attachment-op contract、第一片 compiled attachment-op context consumption、第一片 depth-only pass descriptor/attachment-op consumption、第一片 transient allocation/aliasing inspection、第一片 transient GPU allocation/context resolve/barrier mapping、第一片 fence-safe transient resource pool、可配置 transient pool budget/eviction policy 与 telemetry、第一片 transient buffer bounded oversized reuse、第一片 transient texture oversized reuse opt-in policy、attachment logical extent guard 与 sampled oversized reuse guard/rejection telemetry、第一片 texture sampling subrect metadata/ToolUI consumer、普通材质与内建 post-processing 的 material/shader UV transform consumer、第一片 profiling label、第一片 CPU/GPU pass timing perf-report、第一片 fixed-frame smoke perf artifact schema/profile-summary guard、第一片 display-enabled smoke CTest lane、第一片 no-window display-smoke command-contract guard、第一片 reviewed display-baseline manifest guard、第一片 display-smoke screenshot variation guard、第一片 shader offline artifact manifest guard、第一片 KTX2 RGBA32 transcode fallback support guard、第一片 format/feature 可读诊断 guard、第一片 GPU debug marker scope、第一片 GPU timestamp query contract、第一片 RHI window/swapchain conformance harness/summary checker、第一片 backbuffer/present RHI consumption，以及 compile-result debug dump。第一片已落地；后续补 display-capable CI 实跑、实际 reviewed display-smoke baselines、subrect metadata 的 PBR/runtime overlay 或后端 view 消费、sampled texture pool 复用执行和更完整 GPU profiler artifact。
- Transient allocator 已接入 allocation slot、第一片 fence-safe frame-slot pool、可配置预算、闲置淘汰策略、pool telemetry、perf-report 输出，同 usage/容量足够/浪费字节受 policy 限制的 buffer oversized reuse，以及默认关闭的 texture oversized reuse policy/telemetry、renderer attachment logical extent guard、sampled oversized reuse guard、sampled oversized rejection counter、第一片 sampling subrect metadata、`textured_quad`、`simple_color` 和内建 post-processing material/shader UV transform 消费；后续 texture 跨尺寸采样复用执行应继续扩展到 PBR/runtime overlay 或后端 texture view，再把 aliasing plan inspection 继续推到更完整的 GPU resource lifetime 管理。
- Shader offline artifact manifest/prebuild 第一版已落地：SPIR-V 产物有
  checked-in manifest、生成/校验工具和 no-window CTest；后续扩展到
  Metal/D3D12 target artifact、compiler identity、reflection metadata。
- RHI capabilities 和 conformance 覆盖更多 texture/import/shader/bind-group cases；per-backend capability artifact 已能记录 backend/device identity、`RHIBackendCapabilities` 和所有 public texture format feature，并由 no-window summary checker 校验 schema/计数/format 列表、case/backend log artifact contract；RHI window/swapchain harness 已能默认 dry-run、校验 summary artifact，并在 opt-in display lane 跑 acquire-clear-capture-present，后续继续补剩余 import fallback 诊断、format capability skip、display CI artifact 和 backend 差异。

完成标准：

- Pass 不再依赖隐式 backend helper 猜资源状态。
- RenderGraph dump 能解释每个资源的 lifetime、barrier 和 allocation。

### Phase 3：Renderer 模块化

目标：在不改用户 API 的前提下拆薄 renderer。

交付：

- `RenderResourceRegistry`、`ShaderSystem`、`MaterialBindingSystem`、`DrawSubmission`、`LightingSystem`、`PassLibrary`。
- Scene/deferred/post/overlay pass 使用统一 pass descriptor。
- Draw sort key、batch key、descriptor/bind-group cache。
- Forward+ CPU path 保留，compute path 作为可选实现。

完成标准：

- `renderer_impl.cpp` 不再继续承担所有职责。
- 新模块能通过单元测试或 conformance/example smoke 验证。

### Phase 4：Scene 混合 ECS

目标：把热路径从递归节点迁到数据导向 store。

交付：

- `EntityId` + generation registry。
- Transform/Hierarchy/MeshRenderer/Light/Camera mirror stores。
- Render extraction diff tests。
- 内建组件 facade。
- Physics/audio/animation sync systems。

完成标准：

- `SceneNode` public 使用方式兼容。
- 大量实体场景下 extraction 和 transform update 可度量改善。

### Phase 5：资产管线和异步加载

目标：把 runtime resource 从同步 loader 升级为资产请求和上传管线。

交付：

- Runtime/editor 共享 `AssetId` 语义。
- CPU loader 层与 GPU upload 层拆分。
- `AssetRequest`/`AssetFuture` 或 job-based async loading。
- `GPUUploadQueue` 和 fence-deferred release。
- Shader/material/texture/environment artifact cache。
- IBL bake 离线或缓存化。

完成标准：

- 大资产加载不阻塞主循环。
- 有 placeholder/fallback 和可诊断失败状态。

### Phase 6：性能、大场景和 GPU-driven

目标：在可测基础上优化真实热路径。

交付：

- Job system 和 frame task graph。
- Scene extraction、bounds update、animation evaluation、light extraction 并行化。
- Hierarchical culling、transparent sort 改造、instance merge。
- Forward+ compute light culling。
- GPU timestamp、memory telemetry、perf trend reports。
- RenderGraph transient aliasing。

完成标准：

- 固定 benchmark 场景有稳定 trend 报告。
- 大量实体/灯光/资源 streaming 场景下性能退化可解释、可定位。

### Phase 7：Editor/runtime 高级能力

目标：让 editor 在新 runtime 架构上稳定工作。

交付：

- Play/Edit world clone 和切换策略。
- Prefab/scene streaming 基础。
- Asset dependency graph、batch repair、source navigation 深化。
- Inspector typed commands。
- Runtime inspection、profiling 和 RenderGraph dump 面板。

完成标准：

- Editor 可调试 runtime world、RenderGraph 和 resource requests。
- Play mode 不污染 edit document，除非用户明确应用变化。

## 推荐优先级

P0，立即做或继续做：

1. RenderGraph 从 transient/imported texture/buffer descriptor、load/store/clear、initial/final state、compiled barrier plan、entry/exit barrier execution emission、per-pass emission batch/hook、第一片 RHI command-buffer barrier consumption、第一片 RHI attachment-op contract、第一片 compiled attachment-op context consumption、第一片 depth-only pass descriptor/attachment-op consumption、第一片 transient allocation/aliasing inspection、第一片 transient GPU allocation/context resolve/barrier mapping、第一片 fence-safe transient resource pool、可配置 transient pool policy/telemetry、第一片 transient buffer bounded oversized reuse、第一片 transient texture oversized reuse opt-in policy、attachment logical extent guard 与 sampled oversized reuse guard/rejection telemetry、第一片 texture sampling subrect metadata/ToolUI consumer、普通材质与内建 post-processing 的 material/shader UV transform consumer、第一片 profiling label、第一片 CPU/GPU pass timing perf-report、第一片 fixed-frame smoke perf artifact schema/profile-summary guard、第一片 display-enabled smoke CTest lane、第一片 no-window display-smoke command-contract guard、第一片 reviewed display-baseline manifest guard、第一片 display-smoke screenshot variation guard、第一片 shader offline artifact manifest guard、第一片 KTX2 RGBA32 transcode fallback support guard、第一片 format/feature 可读诊断 guard、第一片 GPU debug marker scope、第一片 GPU timestamp query contract、第一片 RHI window/swapchain conformance harness/summary checker、第一片 backbuffer/present RHI consumption 和 debug dump 推到 display-capable CI 实跑、实际 reviewed display-smoke baselines、PBR/runtime overlay 或后端 texture view 消费 subrect metadata 与 sampled transient texture 复用执行。
2. RHI conformance 继续覆盖 Vulkan/Metal ordinary paths，尤其是 shader artifact、format fallback、bind group、offscreen render/readback；capability artifact、case/backend log artifact contract 与 summary validator 已有第一片，后续让 CI 趋势和失败日志更容易定位 backend 差异。
3. `Engine`/`FrameScheduler` 继续收缩，明确 fixed timestep 和 RuntimeWorld 入口；FrameScheduler fixed-step policy helper、manual-vs-automatic fixed-step planning、Engine physics phase consumption、phase profiling sink、Engine phase CPU scope 接入和性能 overlay 摘要已有第一片 guard。
4. 扩展 Resource loader diagnostics、Serialization、Scene hierarchy、RenderGraph、EventBus、Input action 的 core tests；Texture/Mesh/glTF/Environment missing-file logical identifier/mount/physical-candidate diagnostics、texture format unsupported、texture GPU-create failure、glTF parse failure、glTF subresource diagnostics、environment image failure、environment IBL bake failure diagnostics、SaveSystem 版本迁移、缺失迁移、未来 schema 拒绝、校验和、备份恢复、async roundtrip、empty-path failure、directory creation failure、directory target failure、same-path async serialization，以及 EventBus subscription lifecycle/event ordering/cross-thread publish、InputAction phase/map-disable cancel/rebinding/keyboard-mouse multi-device semantics 已有第一片 guard。
5. 把 fixed-frame example smoke 放到有显示环境的 CI/job 中。

P1，护栏稳定后做：

1. Renderer 内部拆出 shader/material/resource/draw/lighting helper。
2. Scene 引入内部 `EntityId` 和 mirror stores，先做 diff 测试。
3. ResourceManager 拆 CPU loaders，定义 runtime/editor 共享 AssetId。
4. Shader artifact policy 扩展到 Metal/D3D12 target、compiler identity、
   reflection metadata 和 release/debug artifact 区分。
5. CPU profiling scopes 已有第一片 `PerformanceStats` guard、Engine/FrameScheduler phase timing 接入、perf artifact schema 和性能 overlay 摘要，后续补 Renderer 内部阶段 scope 和 perf trend artifact。

P2，等主要边界稳定后做：

1. ECS store 成为内建组件权威数据。
2. GPU upload queue 和 async asset requests。
3. RenderGraph aliasing、async compute/copy queue。
4. Forward+ compute light culling、GPU culling、indirect draw。
5. Play world clone、prefab/streaming、D3D12 后端。

## 风险和缓解

- 风险：一次性拆 `Renderer` 或 `Scene` 造成大范围回归。
  缓解：先写 tests 和 compile inspection，再做 helper extraction、mirror path、diff path，最后切权威数据。

- 风险：RHI 改造同时影响 Vulkan 和 Metal。
  缓解：所有 public contract 变化先进入 conformance tests，不支持的能力必须 capabilities skip。

- 风险：ECS 化破坏 `SceneNode*` 和 `shared_ptr<SceneNode>` 生命周期假设。
  缓解：`SceneNode` 作为 facade 保留，runtime `EntityId` 先作为内部身份，不替代 public pointer。

- 风险：异步资源引入线程安全和 GPU lifetime 问题。
  缓解：先做单 producer upload queue、main-thread completion 和 fence-deferred release，再扩展多线程 job。

- 风险：测试成本太高拖慢迭代。
  缓解：分层测试。Core tests 必须快，RHI conformance/offscreen 定期跑，visual smoke 在有显示环境的 job 跑，perf trend 先记录后 gate。

## 建议的最小下一步

短期最小下一步应保持低风险、可验证：

1. 在第一片 transient GPU allocation/context resolve/barrier mapping、fence-safe pool、可配置 budget/eviction policy、telemetry、buffer oversized reuse、texture oversized reuse attachment logical extent guard、sampled oversized reuse guard/rejection telemetry、perf artifact schema guard、display smoke CTest lane、no-window display-smoke command-contract guard、reviewed baseline manifest guard、screenshot variation guard、RHI window/swapchain harness/summary checker 和 backbuffer/present RHI consumption 基础上，把 opt-in window/swapchain conformance 与 display smoke 放到 display-capable CI 中实跑，并补实际 reviewed display-smoke baseline 产物。
2. 继续把 texture oversized reuse 从 sampling subrect metadata、ToolUI consumer、`textured_quad`、`simple_color` 和内建 post-processing UV transform consumer 推到 PBR/runtime overlay 或后端 texture view 支撑的采样语义，不改变默认 exact descriptor 策略。
3. 补剩余 Resource loader external import subresource failure diagnostics、更多 Serialization permission/fsync edge-case、EventBus subscribe/unsubscribe stress 和 Input device hotplug/rebinding UI core tests；Texture/Mesh/glTF/Environment missing-file diagnostics、texture format unsupported、texture GPU-create failure、glTF parse failure、glTF non-fatal subresource diagnostics、environment image failure、environment IBL bake failure diagnostics、SaveSystem 基础 roundtrip、migration、missing-migration、newer-schema、checksum、backup、async roundtrip、empty-path failure、directory creation failure、directory target failure、same-path async serialization，以及 EventBus subscription lifecycle/event ordering/cross-thread publish、InputAction phase/rebinding/keyboard-mouse multi-device binding 基础 guard 已有第一片覆盖。
4. 把 fixed-frame screenshot smoke 接入一个本地或 CI display job，先保存 artifacts，不急着 hard gate。
5. 下一轮优先评估 PBR 多贴图 transform 的 push-constant/UBO 预算、runtime overlay image path 的 transform 注入，或 backend texture view 方案；renderer 模块化则继续从 shader/material binding 或 resource registry 的低风险 helper 开始，不直接重写 pass 执行。

这批工作不应改变用户 API，但会让后续大改更稳。
