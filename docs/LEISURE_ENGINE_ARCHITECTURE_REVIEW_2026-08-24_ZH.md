# Leisure Engine 长期架构审查

Status: In implementation

Review date: 2026-08-24

Reviewed revision: `315a90e` (`main`)

Implementation scope: 当前实施明确排除 ECS；runtime world 对外与对内类型统一采用简短
名称 `World`。ECS 相关分析仅保留为远期背景，不进入本轮路线和完成标准。

Implementation progress:

- 2026-08-24：A1 第一切片已落地。普通纹理通过 `IRenderer::AdoptTexture` 转移唯一
  GPU ownership；特殊外部生命周期改走显式 `RegisterBorrowedTexture`；editor 项目
  切换改用单一 `RenderAssetManager::ClearCaches`；ADR 0006 和所有权测试已加入。
- 2026-08-24：A2 第一切片已落地。`EngineState` 和结构化初始化阶段诊断已公开；非法
  `Tick/Run` 被拒绝；失败初始化统一执行 shutdown rollback 并回到 `Stopped`；
  `Shutdown` 幂等。逐阶段可注入 failpoint 仍是后续测试增强项。
- 2026-08-24：A3 已落地。Renderer 持久资源句柄迁移为按资源类型隔离的
  `RendererHandle<Tag>`，每个 registry 使用 index + generation allocator；slot
  复用会递增 generation，stale handle 不能解析或销毁新资源。RenderGraph 本地 SSA
  handle 保持独立身份域；契约记录于 ADR 0007，并由编译期类型断言与复用测试覆盖。
- 2026-08-24：B2 Phase 1 已落地，公开类型采用简短名称 `World`。Scene、可选
  PhysicsWorld、world clock、physics fixed-step 状态与复用 `RenderFrameData` 已从
  Engine 移入 World；Engine 保留 platform/RHI/renderer/resource 编排，并通过
  `GetWorld()` 暴露 active world，旧 `GetScene()`/physics API 保持转发兼容。无窗口
  双 World 隔离测试已加入，ECS 与 world manager 明确不在本轮范围。详见 ADR 0008。
- 2026-08-24：A4/B1 第一切片已落地。具体 `Renderer` 头已移至 private
  `engine/src/render`，D3D12/Vulkan/Metal backend 不再反向 include 它；新增
  `leisure_architecture_boundary_check` 冻结已审查的 public 模块依赖并保护 World、
  Renderer 和 typed-handle 负向规则。tracked Windows build/test/editor presets 与
  pull-request 静态门禁已加入，ADR 0003 已按现状更新为 Accepted。详见 ADR 0009。
- 2026-08-24：本轮非 ECS 实施通过 Windows Debug engine/examples/editor 构建和
  47/47 no-window CTest（含 Vulkan、D3D12、D3D12 WARP）；Leisure Aquarium 重新
  链接后通过 D3D12 实跑，加载 39 条鱼与 28 个造景对象，确认首帧、GPU 骨骼动画、
  world locomotion、定时退出和完整 shutdown。

## 1. 结论摘要

Leisure Engine 已经具备可持续演进的主体骨架：public API 与后端实现基本分离，
RHI 有明确的跨后端 contract，RenderGraph 已经能够编译资源生命周期、barrier 和
transient allocation，Scene 到 Renderer 之间也已经存在不可变的
`RenderFrameData` 边界。现阶段不建议重写引擎，也不建议先引入一个公开的纯 ECS。

以下列表记录 review 时的风险基线；已经落地的整改以本节 Implementation progress
为准，尚未完成的内容继续作为路线图：

1. CPU 资源与 GPU 资源的所有权分裂，存在 renderer handle 指向已释放 RHI 对象的
   可能性。
2. `Engine` 没有显式生命周期状态和失败回滚事务；`FrameScheduler` 虽已列出阶段，
   但阶段 body 和几乎全部 runtime state 仍集中在 `Engine`。
3. Renderer 的不同资源 handle 都是 `uint32_t` 别名，没有类型隔离和 generation，
   错误资源类型可以通过编译。
4. public header 之间已有双向依赖，单一 CMake target 无法阻止依赖方向继续恶化。
5. Renderer、ResourceManager、retained UI 和部分平台/后端实现已经形成大单体；
   其中一些不是单纯“文件太长”，而是一个对象同时拥有多种生命周期和变更原因。
6. Scene 的 OOP facade 适合业务和 editor，但每帧递归抽取、材质参数深拷贝及双份
   name/id map 已经成为明确的扩展成本。
7. 测试资产不少，但缺少版本化的默认 test preset/CI 门禁；部分 ADR 已明显落后于
   实现，架构约束仍主要依赖人工记忆。

因此推荐顺序是：先建立安全契约和自动护栏，再收缩 `Engine`、明确 `World`，随后
拆分 Renderer/资产管线，最后以数据和 benchmark 优化 Scene snapshot。本轮不实施
ECS，避免把 world、renderer 和数据布局迁移叠在同一条风险链上。

## 2. Review 范围与方法

本次 review 覆盖：

- `engine/include/leisure/` 的 public API 与 public include 依赖；
- `engine/src/` 的 Engine 帧链路、Renderer、RenderGraph、Scene、资源、UI、RHI
  backend 和平台窗口实现；
- 根目录与 `engine/CMakeLists.txt` 的 target、测试和依赖边界；
- 现有架构计划、World/Hybrid ECS 设计、RHI/RenderGraph ADR、性能基线；
- examples 与 editor 对 Engine/Renderer/资源 API 的实际使用方式。

这是一次静态架构 review，不是新的跨后端性能测试或画面回归。文档中的性能数字仅
引用仓库已有的受控 benchmark 记录；在本次 review 中没有重新宣称新的 FPS 结果。

### 2.1 当前规模快照

统计 `engine/include` 与 `engine/src` 中的 `.h/.hpp/.cpp/.mm`，包含空行和注释：

| 项目 | 当前值 |
| --- | ---: |
| 引擎源码文件 | 193 |
| 总行数 | 83,636 |
| public header 行数 | 16,191 |
| private implementation 行数 | 67,445 |

最大的实现单元如下：

| 文件 | 行数 | 主要职责 |
| --- | ---: | --- |
| `engine/src/ui/retained_overlay_ui.cpp` | 8,439 | tree、style、layout、input、focus、binding、animation、JSON、inspector |
| `engine/src/render/renderer_impl.cpp` | 7,208 | 资源、shader、material、pipeline、draw、graph、threading、profiling |
| `engine/src/rhi/backend/d3d12/d3d12_rhi_backend.cpp` | 4,864 | D3D12 几乎全部 backend object |
| `engine/src/core/resource_manager.cpp` | 4,330 | importer、cache、CPU data、GPU upload、IBL、procedural mesh |
| `engine/src/core/platform/desktop/glfw_window.cpp` | 2,830 | GLFW 与多项 Windows shell/compositor/IME 能力 |
| `engine/src/core/engine.cpp` | 2,289 | 初始化、帧阶段 body、presentation、同步、shutdown、便捷资产 API |
| `engine/src/render/render_graph.cpp` | 2,185 | graph validation、compile、barrier、aliasing、execution |

行数不是单独的失败标准，但这些文件都同时拥有多个独立变化轴；当前规模已经足以让
代码所有权、增量编译、review 范围和回归选择受到影响。特别是
`renderer_impl.cpp` 已需要 MSVC `/bigobj`，CMake 注释也明确说明它把 shader、
material、RenderGraph 和 threaded recording 合并在同一实现单元。

## 3. 当前值得保留的架构基础

后续改造应保留这些已经正确的方向：

- `RenderFrameData` 是 Scene 与 Renderer 之间的 plain-data 边界，不携带可变
  `SceneNode*`；renderer worker 只消费抽取结果。
- Scene node、ResourceManager resource、audio object 已经使用 generational handle，
  说明项目对 stale handle 的防护方向是清楚的。
- RHI public contract 不暴露 Vulkan/D3D12/Metal native type，backend 通过 factory
  创建，并有较完整的 conformance test 入口。
- RenderGraph 已不再只是 pass sorter；当前实现包含 transient texture/buffer、
  barrier plan、aliasing plan、attachment ops、profiling 和执行期资源解析。
- `ResourceLocator`、runtime mount 和 packaged asset namespace 已经替代工作目录
  fallback，这是未来 AssetId/import pipeline 的良好基础。
- `FrameScheduler` 已将 23 个阶段命名并可测试；它适合作为进一步抽取 phase body 的
  兼容护栏。
- examples 覆盖渲染、物理、动画、输入、UI、资产和序列化，是重构时很有价值的
  executable specification。
- Windows/D3D12 作为当前主要开发目标、同时保持 public contract backend-neutral
  的策略是务实的，不需要为了架构整齐同时重写三个 backend。

## 4. 优先级总览

| ID | 优先级 | 问题 | 不处理的长期后果 | 建议的第一步 |
| --- | --- | --- | --- | --- |
| A1 | P0 | CPU/GPU 资源所有权分裂 | 悬空 RHI 指针、缓存清理和异步加载难以保证正确 | 冻结唯一 GPU owner contract，并补 cache-clear 生命周期测试 |
| A2 | P0 | Engine 生命周期无显式状态和事务回滚 | partial initialization、非法 Tick/重入、失败路径不可组合 | 引入 `EngineState`、结构化初始化结果和 failpoint rollback tests |
| A3 | P0 设计 / P1 迁移 | Renderer handle 无类型和 generation | 跨类型误用可编译，stale handle 无法可靠诊断 | 先写 ADR，再迁移为 typed generational handles |
| A4 | P0 | 架构护栏不进入默认 CI | 文档和实现继续漂移，重构无法安全分阶段 | 增加 tracked presets/CI 与 dependency fitness checks |
| B1 | P1 | Renderer/`IRenderer` 是高低层混合大接口 | 新 pass、backend、threading 功能继续集中耦合 | 先把 implementation header 私有化，再按所有权拆内部组件 |
| B2 | P1 | Engine 与 world/simulation 状态未分离 | play clone、多 world、headless simulation 难实现 | 落地 `World` Phase 1 |
| B3 | P1 | public include 循环与单一 build target | 依赖方向无法强制，增量构建和替换成本上升 | 定义 target DAG，用 internal object/static targets 执行 |
| B4 | P1 | 资产加载仍是特例式半异步管线 | cancellation、priority、budget、并发 diagnostics 难统一 | 拆 CPU importer、upload queue、asset registry 和 request state |
| B5 | P1 | Scene 抽取深拷贝动态材质数据 | 大场景 CPU/allocator 成本继续随 draw 线性增长 | 压缩 draw snapshot；ECS 不在本轮范围 |
| C1 | P2 | retained UI 已形成第二个大 runtime | layout/input/style/serialization 相互回归，编译成本高 | 保留 `UiContext` facade，拆成私有 service/store |
| C2 | P2 | backend/platform 内部结构不对称 | 修复难跨 backend 映射，Windows 窗口状态机继续膨胀 | 统一 backend 内部组件形状，拆 Windows capability controllers |
| C3 | P2 | lifecycle/error/API 分发模型不统一 | async 和外部 game 集成越来越依赖约定 | 统一 `Result`/request API，收敛 callback 模型，补 SDK export |

P0 表示后续宽范围重构的前置条件，不表示必须一次完成全部最终形态。

## 5. 详细问题与建议

### A1. CPU/GPU 资源所有权存在真实的悬空窗口

review 时的纹理路径是：

```text
ResourceManager::Texture
  owns unique_ptr<IRHITexture/IRHISampler>
        |
        | RenderAssetManager::RegisterTexture
        v
Renderer::TextureResource
  stores raw IRHITexture*/IRHISampler*
```

review 时的代码证据：

- `engine/include/leisure/core/resource_manager.h:170-171`：`Texture` 拥有 RHI
  texture 和 sampler。
- `engine/src/core/render_asset_manager.cpp:761-779`：RenderAssetManager 把这两个
  裸指针登记到 renderer。
- `engine/src/render/renderer_impl.h`：review 时同一个 renderer entry
  既可能是 borrowed raw pointer，也可能拥有 `unique_ptr`，所有权模式由字段组合
  隐式表达。
- `engine/src/core/resource_manager.cpp:3132`：public `ClearCache()` 直接销毁
  ResourceManager slots。
- `engine/src/core/render_asset_manager.cpp:1051`：`ClearHandleCache()` 只清自己的 map，
  不销毁或 invalidate renderer entries。
- `editor/src/editor_app.cpp:1009-1012`：项目切换路径先清 ResourceManager，再清
  RenderAssetManager，说明正确性依赖调用顺序和“期间没有渲染访问”的外部约定。

这不是单纯的命名问题。ResourceManager cache 清理后，已有 `TextureHandle` 仍能在
Renderer 的 `textures_` 中命中，但其 native pointer 已失效。未来加入后台加载、
asset eviction、热重载或多 world 后，这个隐式顺序更难维持。

目标 contract：

- GPU object 只有一个权威 owner，推荐为 `RenderResourceRegistry`。
- CPU asset 只包含 decoded/imported data、metadata、dependency 和 source identity，
  不直接拥有 renderer 使用中的 RHI object。
- upload queue 完成后将 GPU object 转交 registry，并返回 typed generational
  handle。
- 如确实需要外部 native texture，提供显式的 `BorrowedTexture`/external import
  API，并要求 lifetime token 或 unregister callback；不要让普通注册路径隐式借用。
- cache eviction 通过 frame fence 做 deferred destruction；CPU cache 与 GPU cache
  可以独立回收，但必须通过 AssetId/handle generation 保持可观测状态。

最小落地切片：

1. 为当前 `RegisterTexture` 明确 `Adopt` 与 `Borrow` 两种语义，普通资产路径只走
   ownership transfer。
2. 增加“注册纹理后清 CPU cache，再查询/绘制”的回归测试；在最终 owner 未迁移前，
   至少让清理被拒绝或同步 invalidate renderer handle，而不是留下裸指针。
3. 把 editor project switch 收敛为一个 AssetService 操作，禁止业务层手写两个 cache
   的清理顺序。

验收标准：任何 public cache clear/asset reload 后，旧 GPU handle 要么仍被 owner
安全持有，要么因 generation 变化而稳定返回 invalid；不得存在可命中但指向已释放
对象的中间状态。

实施状态（2026-08-24）：最小切片已完成，详见 ADR 0006。Renderer 对普通资产采用
唯一 ownership；CPU cache 独立清理时 GPU 对象仍有效；协调清理会等待 GPU idle、
销毁去重后的 renderer handles，再清 CPU cache。frame-fence deferred destruction 和
generational handle 仍分别属于后续 A1/A3 工作。

### A2. Engine 需要真正的生命周期状态机和事务式初始化

`Engine` public header 直接拥有 window、events、input、audio、physics、memory、
stats、RHI、swapchain、renderer、paths、resources、shadows、scene 和 frame sync。
`engine/include/leisure/core/engine.h:595-613` 可以看到这组 ownership。

`FrameScheduler` 已经有价值，但当前 `Engine::FrameRunContext` 仍位于
`engine.cpp:113`，23 个 phase body 通过 `Engine*` 直接访问所有 private member。
这相当于把一条长函数改成了有名称的长事务，还没有形成 world、presentation 和
service 的所有权边界。

生命周期方面，`Engine::Initialize` 在 `engine.cpp:1106-1113` 用短路表达式依次
初始化五个阶段；失败时只处理 pending first-present presentation，没有统一回滚
已经成功创建的 subsystem。public API 也没有 `EngineState`/`IsInitialized`，
`Tick()` 在未成功初始化时没有状态门禁。

目标结构：

```text
Engine facade
  |
  +-- RuntimeHost / Engine::Impl
       +-- ProcessServices
       |    Window, Input, AudioDevice, ResourceLocator,
       |    AssetService, RHI, Swapchain, Renderer, tooling UI
       +-- FrameScheduler
       +-- active World
            Scene, PhysicsWorld/bindings, world clock,
            animation/audio bindings, extraction snapshots
```

同时引入显式状态：

```text
Created -> Initializing -> Ready -> Running -> Stopping -> Stopped
                    \-> Failed -> Stopping -> Stopped
```

初始化应采用“局部构建，成功后 commit”或 rollback stack。任何阶段失败后都满足同一
post-condition，而不是由调用方猜测哪些 getter 仍可用。

最小落地切片：

1. 增加 `EngineState` 和结构化 `EngineInitializeResult`；`Tick/Run` 只接受 Ready 或
   Running。
2. 给 runtime services、window、graphics、UI、finalize 注入测试 failpoint，逐阶段
   验证失败后资源和 native state 均回到 Stopped。
3. 保证 `Shutdown()` 幂等，定义重复 `Initialize()` 的行为。
4. 再按 `docs/WORLD_ARCHITECTURE_REVIEW.md` 落地 `World`：先移动
   Scene、PhysicsWorld、world time、pause/step accumulator 和 extraction storage，
   public `Engine::GetScene/GetPhysicsWorld` 暂时转发。

### A3. Renderer handle 应尽早变为强类型 generational handle

`engine/include/leisure/render/handles.h:8-29` 中 Shader、Mesh、Pipeline、Texture、
Material、Buffer 和 InstanceBuffer handle 都只是 `uint32_t` alias。因此下面这种
错误在类型系统中是合法的：

```cpp
MeshHandle mesh = texture_handle;
renderer->DestroyBuffer(material_handle);
```

Renderer 内每类 ID 又各自从 1 开始递增，所以相同数值可以同时表示多种 live
resource。当前实现不复用 ID，暂时减少了删除后误命中新对象的概率，但无法解决
跨类型误用、32 位 wrap、异步完成命中过期对象和诊断不足。相比之下，Scene、
ResourceManager 和 Audio 已经采用 typed generational handle，Renderer 是明显的不一致
点。

建议统一成内部通用、public 强类型的形式：

```cpp
template<class Tag>
struct Handle {
    uint32_t index;
    uint32_t generation;
};

using TextureHandle = Handle<TextureTag>;
using MeshHandle = Handle<MeshTag>;
```

`BACKBUFFER_TEXTURE = 0` 也应退出普通 texture handle namespace。backbuffer 是
presentation target，不是可采样的普通 texture；RenderGraph 已有
`WriteBackbuffer()`，其他 pass API 应逐步使用专门的 `BackbufferRef` 或 graph import，
而不是特殊数值。

这是 source-breaking 改动，但当前 ADR 0004 已明确 engine/examples/editor/game 会随
public RHI 改动共同迁移，不保留 deprecated compatibility layer。越晚迁移，资产、
editor serialization、UI 和更多 pass API 对 plain integer 的依赖越深。

### A4. 测试很多，但架构护栏还没有成为默认开发入口

review 时可用 test build 注册了 45 个 CTest；加入 World 与 architecture gate 后为 47
个，覆盖 RenderGraph、RHI conformance、Scene、
resource、input、UI、memory、serialization 和 shader artifact 等重要路径。这是优势。

review 时的问题在于：

- 根 CMake 的 `LEISURE_BUILD_TESTS` 默认是 OFF；
- 仓库中未找到 tracked `CMakePresets.json` 或 CI pipeline 配置；现已加入 Windows
  development/test/editor presets 和独立 architecture workflow；
- display smoke/window conformance 依赖手工 opt-in；
- ADR 0003 当时仍是 `Proposed` 且 Context 已失真；现已按当前 transient resource、
  explicit state、barrier、load/store 和 aliasing 能力更新为 Accepted；
- 旧的 `ENGINE_ARCHITECTURE_IMPROVEMENT_PLAN.md` 仍引用约 3000 行的 renderer，当前
  implementation 已超过 7200 行。

测试代码存在，不等于每次改变都受到保护。建议增加版本化 presets 和平台门禁：

- `dev-windows-d3d12`：examples + focused unit tests；
- `test-windows-d3d12`：全部 CPU tests、D3D12/WARP conformance、artifact checks；
- `test-windows-vulkan`：Vulkan conformance；
- `editor-compile`：parked editor baseline；
- package/offline configure lane；
- display-capable runner 上独立执行 screenshot/window conformance，不与无显示 CI 混淆。

建议增加 architecture fitness checks：

1. public include dependency graph 不允许新增双向 edge；最终收敛为 0 个 cycle。
2. backend source 不允许 include `renderer_impl.h`；三个 backend 的旧 include 已删除，
   现在由静态门禁防止回归。
3. private implementation header 不允许放在 public include tree。
4. renderer resource handle 不允许退回 integral alias。
5. source/skill/ADR 的 capability status 在同一变更中更新。

### B1. Renderer 应按所有权拆分，而不是只按文件拆分

当前 `IRenderer`（592 行）同时暴露：

- frame lifecycle 与 graph execution；
- shader module compile/reflection 和 high-level Shader；
- Material/MaterialInstance；
- mesh/texture/buffer/pipeline resource CRUD；
- compute、depth、scene、MRT、fullscreen、backbuffer pass；
- transient pool policy、threading configuration 和 stats。

review 时，唯一实现 `Renderer` 的 implementation header 位于 public 目录；现已移至
private `engine/src/render/renderer_impl.h`，三个 backend 的无用 include 也已删除。
Engine 仍同时保存
`unique_ptr<IRenderer>` 和 `Renderer* renderer_impl_`，OverlayRenderer 初始化需要后者，
说明现有 interface 既过大又没有覆盖实际内部需要。

`Renderer` private state 中直接拥有 shader/material/mesh/pipeline/texture/buffer 七组
registry、bind group pool、fallback resource、Forward+ buffers、RenderGraph transient
pool、GPU timestamp state、worker pool、automatic-instancing scratch、post processing 和
deferred rendering 指针。新增任一 pass 或资源策略都可能修改同一个 owner。

推荐的内部组合：

```text
FrameRenderer (orchestrator)
  +-- RenderResourceRegistry
  +-- ShaderLibrary + PipelineCache
  +-- MaterialSystem
  +-- DrawPreparation + DrawRecorder
  +-- PassLibrary / ScenePassExecutor
  +-- TransientResourcePool
  +-- RenderProfiler
```

边界规则：

- 每个 GPU resource map 只有一个 owner；其他模块持 typed handle。
- ShaderLibrary 负责 compile/reflection/permutation identity，不录制 draw。
- DrawPreparation 不创建长期资源；worker 只消费 immutable prepared packet。
- RenderGraph compiler 不依赖 Scene；executor 只依赖受限的 resource/pass service。
- `FrameRenderer` 负责顺序和兼容 facade，不重新拥有子系统数据。

第一阶段移动 private header 与删除 backend 反向 include 已完成；随后按 ownership
抽类。只把 7200 行机械拆成多个 `renderer_*.cpp`，但仍共享
一个巨型 private state，不算完成架构拆分。

完成标志可以包括：不再需要 `/bigobj`；Overlay 不再要求 concrete Renderer；focused
tests 能用窄接口构造 ShaderLibrary、TransientPool 或 DrawPreparation；新增一个 pass
不需要修改资源 registry。

### B2. World 方向正确，但不能把“拆类”等同于 Scene 性能优化

现有 `docs/WORLD_ARCHITECTURE_REVIEW.md` 的主要结论仍成立：

- Engine 拥有 process/presentation services；
- World 拥有 Scene、physics bindings、world time 和 extraction state；
- Renderer 只消费 `RenderFrameData`；
- World 不拥有 window、RHI、swapchain、renderer 或全局 asset cache。

建议现在执行 Phase 1，因为它能同时缩小 Engine、明确 editor play clone 边界，并为
headless simulation tests 建立入口。但是 World 只是所有权边界，不会自动把
递归 Scene traversal 变快。

真正的 Scene 热路径仍需要单独解决：

- `Scene::BuildRenderFrameData` 递归遍历 hierarchy；
- `engine/src/scene/scene.cpp:86` 为每个 draw 复制
  `slot->material_parameters`；
- `ShaderParameterBlock` 同时保存 string-keyed 与 `ParameterId`-keyed values、textures
  和 buffers；按 name 设置时还会复制 `MaterialValue::data`；
- `DrawCall` 因而不是紧凑的 draw packet，而是可能携带多个 unordered_map 和动态
  byte vector 的深对象。

仓库已有 benchmark 显示，20,000 object 的受控测试在低风险优化后，
`SceneUpdateAndExtraction` 仍约 61--63 ms。这个数字不应被当成跨机器门槛，但足以
说明下一步不能只继续并行 command recording。

建议顺序：

1. 先将 persistent material 与 per-draw override 编译为 immutable compact block；
   `DrawCall` 保存 handle/version 和小型 override range，避免每帧复制 map/string。
2. 统计 steady-state extraction 的 allocations、copied bytes 和 ns/draw。
3. ECS/store 迁移不在本轮实施范围；只保留 benchmark 作为未来是否重启该议题的依据。
4. 最后再考虑 parallel transform/extraction；没有明确 snapshot ownership 前，不要
   直接让 worker 读写 SceneNode tree。

### B3. “core” 目前是目录名，不是可执行的依赖层

对 public header 的直接 include 做静态分析，当前存在这些双向关系：

```text
core <-> render
core <-> rhi
core <-> scene
core <-> events
```

`engine/include/leisure/core/engine.h` 直接 include 20 个 Leisure header；
`core/resource_manager.h` 又直接依赖 animation、render 和 RHI。反向方向中，render
依赖 core Material/Layer/TypeToken，RHI 依赖 core TypeToken，Scene 也依赖 core
Transform/Camera。因此 “core” 同时表示 foundation type、runtime composition root、
资产系统和高层 gameplay type，无法作为稳定层。

整个引擎目前又只构建成一个 `leisure_engine` static target，所有 private include 都在
同一个 target 内可见。这样即使文档要求 `RHI -> Renderer` 不成立，编译系统也不会
阻止 backend include renderer implementation。

建议的逻辑 DAG：

```text
foundation: id/result/math/time/type-token
        |
        +--> platform / input / serialization
        +--> asset-model + importers        (CPU only)
        +--> rhi                            (no Renderer include)
        +--> render-contract                (handles, snapshot/pass data)
                    |                 |
                    v                 v
                  scene            render-runtime --> rhi
                    \                 /
                     v               v
                       runtime-world
                            |
                       engine-facade
```

UI runtime 可以依赖 input 与 render-contract；ToolUI/backend adapter 可以依赖
platform/RHI/render-runtime，但这些依赖不应反向进入 foundation。

物理拆分时可以先使用 internal OBJECT/static targets，最终仍聚合成现有
`leisure_engine` 对外 target，避免立刻改变 game 的 link 方式。关键收益是让 include
path 和 `target_link_libraries` 真正执行依赖方向，而不是要求 reviewer 记住规则。

### B4. ResourceManager 的半异步能力应演进为统一 AssetService

`ResourceManager` public header 827 行、implementation 4330 行，当前同时包含：

- generational slot/cache；
- CPU Texture/Mesh/Model/Environment 类型；
- glTF/FBX importer 细节；
- 普通图像、EXR、KTX2/Basis decode；
- RHI format selection、texture upload ticket 和 default sampler；
- runtime IBL bake；
- procedural mesh generation；
- `PrepareModel`/`CommitPreparedModelStep` 特例式两阶段加载；
- manager 级 mutable `last_error_`。

`PrepareModel` 是正确的第一片：worker 只做 CPU preparation，owner thread commit GPU。
但这个协议目前只覆盖 model，而且用 manager 级 `GetLastError()` 表示部分失败；当多个
request 并发后，“最近一次失败”没有稳定请求身份。

目标结构：

```text
AssetRegistry: AssetId, state, version, dependencies, diagnostics
Importer<T>: bytes/source -> CPU T
AssetRequest: Pending/Loading/Ready/Failed/Cancelled + request-local error
GPUUploadQueue: priority, byte/time budget, fence completion, cancellation
RenderResourceRegistry: GPU ownership and handle publication
DerivedArtifactCache: mip/mesh/import/IBL artifacts
```

第一步应把 glTF、FBX、texture、environment 和 procedural importer 从 manager 的
private member 拆成 CPU-only service，返回结构化 `Result<CPUAsset, AssetError>`。
随后再把 `PreparedModel` 的 request state 泛化；不要为 Texture、Audio、Shader 各自
复制一套 `PrepareX/CommitXStep`。

### C1. Retained UI 需要内部子系统化

`overlay_ui.h` 1658 行，既定义 immediate overlay，又定义 retained tree、style、
layout、widget data、input event、binding、animation、command、document loader、
inspector 和 `UiContext`。`retained_overlay_ui.cpp` 8439 行的 `UiContext` 实现跨越这些
全部职责。

UI 功能本身并非不合理；问题是任何输入法、layout、style 或 serialization 改动都在
修改同一个状态容器和实现单元。长期建议保留用户侧 `UiContext` facade，但内部拆成：

- `UiTreeStore` 与 mutation queue；
- `StyleResolver` 与 transition state；
- `LayoutEngine`；
- `InputRouter`、focus/navigation/modal/IME；
- `BindingEngine` 与 animation timeline；
- `UiPainter`/draw list builder；
- `UiDocumentLoader` 和 inspector snapshot builder。

拆分必须让每个服务拥有自己的 cache/dirty state，并通过明确输入输出协作；仅把成员
函数移动到多个 `.cpp` 不会减少耦合。现有 retained UI tests 应按这些边界分组，尤其
保留 IME、modal focus、mutation deferral、list virtualization 和 layout 的交叉测试。

### C2. Backend 与 Windows 平台能力应使用一致的内部形状

当前 Vulkan backend 已按 device/swapchain/command buffer/resource/descriptor 拆分，
而 D3D12 主要集中在一个 4864 行 `.cpp` 和一个 约 600 行 header，Metal 也较集中。
这会让同一个 RHI contract 在三个 backend 中难以逐项定位，增加 parity review 成本。

建议逐步统一 backend 私有目录形状，而不要求同步重写实现：

```text
backend/<api>/device
backend/<api>/swapchain
backend/<api>/command_buffer
backend/<api>/resource
backend/<api>/descriptor
backend/<api>/pipeline
backend/<api>/upload
backend/<api>/environment_baker
```

`glfw_window.cpp` 同时承担 GLFW 基础窗口以及 Windows tray、desktop host、activation、
topmost lease、transparency、startup reveal 和 IME。建议把 Windows 特有行为拆成多个
capability controller/state machine，由 `GlfwWindow` 组合。这样 first-present、
transparent presentation 和 desktop attachment 的状态不会继续交织在一个类中。

拆分的验收仍是 contract/conformance，而不是三个 backend 文件数量完全相等。

### C3. 收敛 public lifecycle、错误模型和 SDK 边界

当前 public API 同时存在：

- `bool` + log；
- invalid handle + manager 级 `GetLastError()`；
- 带 error enum/message 的结构化 result；
- `Application` virtual lifecycle；
- 多个 `Set*Callback`，以及 legacy `SetRenderCallback`/
  `SetPreRenderCallback`。

这种渐进演化可以理解，但 async request、tooling 和外部 game 越多，调用者越难写出
一致的恢复策略。建议定义一个不依赖 exception 的通用 `Result<T, Error>`/status
约定和 error context chain，逐步从资源、初始化和 shader 编译路径开始迁移。

`Application` 与 callback setter 也应明确一个主路径。推荐 `Application` 负责产品
lifecycle，typed registration/token 负责可选 extension hook；避免同时调用
`OnUpdate` 和一个无所有权 token 的全局 `SetUpdateCallback`。

当前 packaging 主要安装 examples/runtime assets，没有安装 public headers、导出
namespaced CMake target 或版本化 SDK config。若 Leisure Engine 的长期目标包含仓库外
game，最终应支持 `find_package(Leisure CONFIG)`；短期仍可保留 `add_subdirectory`，
但 public/private header 和 transitive dependency 的整理应按未来 SDK 质量执行。

## 6. 推荐目标架构

下面是建议的长期 ownership/data flow，不要求一次完成：

```text
Game / Editor
    |
    v
Engine facade
    |
    v
RuntimeHost ---------------- ProcessServices
    |                         - Platform/Window/Input
    |                         - Audio device/mixer
    |                         - ResourceLocator/AssetService
    |                         - RHI/Swapchain/FrameRenderer
    |                         - Tooling services
    |
    +--> active World
           - Scene facade
           - Physics world and entity bindings
           - Animation/audio bindings
           - World clock/fixed-step state
           - frame-slot RenderSnapshot storage
                    |
                    v
              RenderFrameData
                    |
                    v
              FrameRenderer
          resources / draw prep / pass library
                    |
                    v
               RenderGraph
                    |
                    v
                   RHI

CPU Importers -> AssetRegistry -> GPUUploadQueue -> RenderResourceRegistry
```

必须保持的负向规则：

- CPU importer 不依赖 RHI 或 Renderer。
- Scene/World 不依赖 Renderer implementation 或 native backend。
- Renderer 不回查 Scene/World。
- World 不拥有 window、swapchain 或 present。
- RHI/backend 不 include Renderer。
- UI document/layout/input 不依赖 concrete Renderer；paint adapter 才依赖窄的 render
  contract。
- editor ID/asset GUID 不等于 runtime handle generation，也不把 native handle 写入
  文档或存档。

## 7. 分阶段演进路线

### Milestone 0：安全契约和自动门禁

目标：在大重构前消除最危险的 lifetime 灰区，并让后续每一步可验证。

- 新增 GPU resource ownership ADR，修复 borrowed texture/cache clear 契约。
- 新增 typed generational renderer handle ADR，并完成最基础的 handle 类型迁移。
- 增加 `EngineState`、transactional initialization 和逐阶段 failpoint tests。
- 增加 tracked CMake presets/CI lanes、public include cycle check、backend include check。
- 更新 ADR 0003 为当前状态，删除/归档旧计划中已失真的实现快照。

退出条件：cache clear 不会制造悬空 GPU entry；非法 lifecycle 调用稳定失败；架构
fitness checks 在默认 test lane 中运行。

### Milestone 1：建立可执行的模块边界

- 将 `renderer_impl.h` 和其他 implementation-only header 移出 public include tree。
- 引入 `foundation`、`render-contract`、`asset-model`、`rhi`、`scene`、
  `render-runtime`、`runtime` 等 internal targets，仍聚合为 `leisure_engine`。
- 消除 public `core <-> render/rhi/scene/events` 双向 include。
- 为 Result/error context 建立统一 foundation contract。

退出条件：public include graph 无环；RHI target 不能链接或 include Renderer；单个 CPU
importer test 不需要链接 window/RHI/backend。

### Milestone 2：收缩 Engine，落地 World

- 移动 Scene、PhysicsWorld、world clock/fixed-step 和 extraction storage。
- 将 FrameRunContext 的 world phase body 下沉到 World，将 presentation phase
  下沉到 frame/presentation coordinator。
- 保持现有 Engine getter 和 callback order 的兼容转发。
- 增加两个 world 的无窗口隔离测试；随后由 editor play clone 驱动 active world API。

退出条件：第二个 World 不需要第二个 window/RHI/renderer；Engine 不直接实现
physics 和 Scene extraction phase body。

### Milestone 3：Renderer 与资产所有权子系统化

- 建立 `RenderResourceRegistry`，完成 GPU unique ownership 和 fence-deferred destroy。
- 拆 ShaderLibrary/PipelineCache、MaterialSystem、DrawPreparation、PassLibrary、
  TransientPool、Profiler。
- AssetService 使用 request-local result、priority/cancellation/budget；CPU importer 与
  GPU upload 解耦。
- 让 Overlay、post processing、particles、shadows 只依赖所需窄接口。

退出条件：Renderer 不再保存同一资源的 implicit owned/borrowed 字段组合；
`IRenderer` compatibility facade 可明显收缩；添加 importer 不修改 ResourceManager
总控 switch。

### Milestone 4：优化 Scene snapshot（不含 ECS）

- 将 material/draw override 变成 immutable compact data，移除每 draw map 深拷贝。
- 建立 extraction allocation/copy benchmark 和稳定 workload signature。
- 在 snapshot ownership 和性能数据证明必要后，再并行 transform/extraction。

退出条件：public SceneNode/Component 使用体验不变；20k workload 的 extraction 成本和
steady-state allocations 有可复现下降；Renderer 输入语义不变。

### Milestone 5：UI、平台、backend 与 SDK 收尾

- 按 service/store 拆 retained UI；保持 `UiContext` facade。
- 拆 Windows window capability controllers，统一 backend 私有结构。
- 完成 external game SDK install/export、版本与兼容策略。
- 在有对应机器时补 Linux Vulkan、macOS Metal/Vulkan 原生回归，不阻塞当前 Windows/
  D3D12 主线的内部模块化。

## 8. 建议的近期变更序列

为了控制 review 范围，建议近期按独立提交推进：

1. 只增加 GPU resource ownership ADR、失败用例和临时防护，不混入 Renderer 拆分。
2. 增加 `EngineState` 与 initialization failpoint tests，保持正常路径行为不变。
3. 增加 renderer typed handle ADR；用 compiler errors 驱动 engine/examples/editor 一次
   完整迁移。
4. 移动 `renderer_impl.h` 到 private tree，删除 RHI backend 的无用 include；不改变
   runtime 行为。
5. 增加 internal target DAG 和 include fitness check；先保持最终产物仍是一个 static
   library。
6. 实施 World Phase 1，并用原有 FrameScheduler/callback tests 锁住顺序。
7. 单独优化 immutable material override snapshot；不实施 ECS store。

每个提交都应包含对应 ADR/架构文档、focused tests 和受影响 example；不要把 handle、
world、renderer 和 asset async 同时放进一个迁移分支。

## 9. 可量化验收指标

架构目标需要能被自动观察：

| 维度 | 建议指标 |
| --- | --- |
| 资源安全 | 普通 renderer registry 中 0 个无 lifetime token 的 borrowed RHI object |
| 句柄安全 | renderer public resource handle 100% typed + generation；0 个 integral alias |
| 生命周期 | 每个 init failpoint 后 state=Stopped、native/GPU resource=0；Shutdown 幂等 |
| 依赖方向 | public include graph 0 cycle；RHI/backend 到 Renderer include edge=0 |
| Scene 热路径 | steady-state allocations/frame、copied bytes/draw、raw extraction ms/percentile |
| Renderer | 不再需要 `/bigobj`；resource/pass/threading focused tests 可独立构造 |
| 资产管线 | request-local diagnostics；cancel/priority/budget/late-completion 都有测试 |
| 回归 | unit/conformance/editor compile/package lanes 在版本化 CI 中可重复执行 |
| 文档治理 | Accepted ADR 与实现一致；过时计划明确 superseded，而不是累积状态段落 |

文件行数可以作为告警信号，但不建议把“每个文件必须小于 N 行”作为最终架构指标；
所有权、依赖方向、可独立测试性和热路径数据更重要。

## 10. 明确不建议的做法

- 不一次性重写 Engine、Renderer、Scene 和 ResourceManager。
- 不用 `shared_ptr` 给当前 GPU borrowed pointer 打补丁；这会把 fence lifetime 和 cache
  lifetime 混成隐式引用计数。
- 不让 World 拥有 renderer/swapchain，也不让 Renderer 感知 Scene/World。
- 不在 material snapshot 仍进行动态 map 深拷贝时先做复杂 parallel extraction。
- 不为了统一 backend 外观同时重写三个 native backend；先对齐 contract 和私有目录
  边界。
- 不把 EnTT/Flecs/native API type 暴露到 public Scene/RHI API。
- 不把机械拆文件、增加 namespace 或新增 facade 当成完成拆分；必须移动 ownership、
  缩窄依赖并新增可独立测试边界。

## 11. 与现有架构文档的关系

- `ENGINE_ARCHITECTURE_IMPROVEMENT_PLAN.md` 的“护栏先行、边界收缩、内部替换”原则
  仍有效，但实现规模和部分状态已过时；本文作为 2026-08-24 的当前快照和优先级
  重排。
- `WORLD_ARCHITECTURE_REVIEW.md` 的 ownership 边界继续采用，但实现类型名为 `World`。
- `HYBRID_ECS_DESIGN.md` 仅作为远期背景保留；本轮明确不实施 ECS。
- ADR 0004 的 backend-neutral RHI contract 继续作为渲染后端约束。
- ADR 0003 应根据当前 RenderGraph 实现更新状态与 Context；本文不替代具体 ADR。

最终建议可以概括为一句话：先让 lifetime、state、handle 和 dependency direction
成为编译器与测试能够执行的契约，再对 Engine、Renderer、Asset 和 Scene 做渐进式
内部替换。这样既能保住 Leisure Engine 已经建立的多后端能力，也能避免未来每增加
一个功能都继续扩大同一批总控对象。
