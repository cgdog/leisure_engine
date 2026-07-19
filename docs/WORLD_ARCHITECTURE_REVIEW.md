# RuntimeWorld 架构 Review 与拆分方案

Status: Proposed（仅分析与方案；本次不实现 World）
Review date: 2026-07-19

## 结论

建议拆出 `RuntimeWorld`，但不建议现在引入一个职责宽泛的公开 `World`
类，也不建议把现有 `Scene` 直接改名为 `World`。

推荐的长期边界是：

- `Engine` 继续作为公开 facade、进程级 subsystem host 和帧调度入口。
- `RuntimeWorld` 表示一个可独立更新、可克隆、可提取渲染快照的运行时世界。
- `Scene` 继续提供层级、节点和组件的易用 API，并在内部逐步迁移到
  `EntityWorld`/SoA 数据存储。
- `Renderer` 只消费 `RenderFrameData`，不感知 `RuntimeWorld`、`Scene` 或
  ECS。

因此，推荐关系不是 `Engine -> World(包含所有东西)`，而是：

```text
Engine
  ├─ process/platform: Window, InputSystem, AudioSystem, RHI, Swapchain
  ├─ services: ResourceManager, RenderAssetManager, UI, Renderer
  ├─ FrameScheduler
  └─ active RuntimeWorld
       ├─ Scene
       │    └─ future internal EntityWorld
       ├─ PhysicsWorld and entity bindings
       ├─ animation/audio world bindings
       ├─ world clock and fixed-step state
       └─ render extraction state -> RenderFrameData

Renderer <- immutable RenderFrameData <- RuntimeWorld
```

## 为什么现在值得拆

当前 `Engine` 同时拥有窗口、输入、音频、物理、RHI、swapchain、renderer、
资源、Scene、UI、同步对象、固定步长状态和渲染帧缓存。虽然
`FrameScheduler` 已经把 23 个阶段显式化，但阶段 body 和世界状态仍集中在
`Engine`。

这会限制：

- editor edit/play world 隔离和 Play clone；
- 同进程中的 preview world、关卡切换和后台 world 加载；
- headless simulation tests；
- simulation 与 presentation 生命周期的独立测试；
- 把 physics、animation、audio entity bindings 放到一致的生命周期中。

本次 20,000 对象 benchmark 也说明了边界的重要性：低风险优化后，
`SceneUpdateAndExtraction` 仍占多线程帧约 61--63 ms。把可复用的提取缓存从
`Engine` 搬到 `RuntimeWorld` 能明确所有权，但真正的下一轮性能提升仍应来自
`Scene` 内部的数据布局、dirty propagation 和混合 ECS，而不是类名变化。

## 职责边界

| 职责 | Engine | RuntimeWorld | Scene | Renderer |
| --- | --- | --- | --- | --- |
| window、事件泵、输入设备 | 拥有 | 不拥有 | 不拥有 | 不拥有 |
| RHI、swapchain、present、frame fence | 拥有 | 不拥有 | 不拥有 | 使用 Engine 提供的 RHI |
| ResourceManager/RenderAssetManager cache | 拥有 | 只引用或使用 resource view | 保存资源 handle | 注册/解析 GPU handle |
| game entities 与层级 | 不直接拥有 | 拥有一个 Scene | 权威 API/数据 | 不感知 |
| physics simulation 与 entity binding | 创建策略/服务配置 | 拥有世界实例及绑定 | 保存或索引组件端绑定 | 不感知 |
| Audio device/mixer | 拥有 | 拥有 world source/listener bindings | 组件入口 | 不感知 |
| world time、pause、fixed-step accumulator | 调度多个 world | 拥有每个 world 的状态 | 接收 update | 不感知 |
| camera/light/draw extraction | 触发阶段 | 生产并保留快照存储 | 填充快照 | 只消费快照 |
| RenderGraph、UI late passes、present | 编排 | 不拥有 | 不拥有 | 构建/执行渲染 passes |

关键约束：

- `RuntimeWorld` 不拥有 window、RHI、swapchain、renderer 或 RenderGraph。
  否则多 world、offscreen preview 和 headless world 会再次与 presentation
  绑定。
- `RuntimeWorld` 不拥有进程级资源 cache；它只持有稳定资源 handle 或受限
  resource view。
- `RenderFrameData` 仍是严格的提取边界。Renderer 不回查 Scene。
- 当前同步渲染可复用一份 world-owned snapshot 容量；开始并行提取、跨帧消费
  或多 world 合成前，升级为按 frame slot 保存的不可变 snapshot。

## 为什么不直接把 Scene 变成 World

`Scene` 当前解决的是节点、层级、组件、相机、灯光和 draw extraction。
`RuntimeWorld` 还需要负责物理世界、world time、动画实例、音频绑定、暂停和
生命周期。这两个抽象层次不同。

直接重命名会产生三个问题：

1. 把层级 API 和 simulation container 混成一个大类；
2. 破坏现有 example/editor 的 `Scene` API，却没有获得新的所有权边界；
3. 与未来 `Scene` 内部的 `EntityWorld` 概念冲突。

命名建议保持明确：运行时容器叫 `RuntimeWorld`，Scene 内部数据层叫
`EntityWorld`。只有在多 world API 稳定并有真实外部用例后，再决定是否公开
更简短的 `World` 名称。

## 分阶段迁移方案

### Phase 0：保持当前护栏

- 保持 callback/FrameScheduler 顺序不变。
- 保持 `Engine::GetScene()`、physics、example 和 editor 行为不变。
- 用 fixed-frame screenshot、perf report、scene hierarchy 和 scheduler tests
  作为迁移基线。

### Phase 1：内部 RuntimeWorld，无公开 API 变化

- 新增 internal `RuntimeWorld`。
- 从 `Engine` 移入 `scene_`、`RenderFrameData` 可复用存储、world time、physics
  pause/step/accumulator 和 PhysicsWorld 实例。
- 让现有 `Engine::GetScene()` 与 physics API 转发到 active world。
- FrameScheduler 的 Physics、SceneUpdateAndExtraction 阶段只调用 world 方法。

退出条件：现有公开 API、callback 顺序、examples、editor 和 perf artifact 均
不变，`Engine` 不再直接编写 Scene/physics 的阶段细节。

### Phase 2：明确 active world 生命周期

- Engine 提供 world create/destroy/activate 的内部服务。
- 资源 cache、renderer 和 audio device 继续跨 world 共享。
- 明确 world shutdown、异步资源请求取消和 physics body 销毁顺序。
- 增加两个 world 独立 update/extract 的无窗口测试。

退出条件：创建第二个 world 不需要第二个 window、RHI device 或 renderer。

### Phase 3：editor Play clone 与多 world 渲染选择

- `EditorDocument` 投影到独立 play world，而不是覆盖 edit preview world。
- FrameScheduler 只更新 active play world；preview world 可按需更新。
- Engine/renderer 接受选定 world 的一个或多个 `RenderFrameData`，但合成策略
  仍留在 Engine/RenderGraph，不下沉到 world。

退出条件：进入/退出 Play 不重建或污染 edit world；preview/play 的实体 handle
和 physics 状态隔离。

### Phase 4：Scene 内部混合 ECS

- 按 `docs/HYBRID_ECS_DESIGN.md` 引入内部 `EntityWorld` 和组件 store。
- 保留 `Scene`/`SceneNode` facade；优先迁移 Transform、Hierarchy、Visibility、
  MeshRenderer、Light 和 Camera。
- 为旧递归提取和新 SoA 提取建立结果 diff test，再切换权威路径。

退出条件：`RenderFrameData` 的可见结果和绘制语义保持一致，大场景 benchmark
证明提取成本降低。

## 建议的验证门槛

- Scene hierarchy、component attach、camera/light/draw extraction 单测。
- FrameScheduler 阶段顺序和 failure short-circuit 单测。
- physics pause、single-step 和 fixed-step accumulator 单测。
- 两个 RuntimeWorld 的实体、时间、物理和 render snapshot 隔离测试。
- editor edit/play clone roundtrip。
- 8k/20k multithreaded benchmark 的 source/visible/submitted draw 可比性检查。
- Vulkan、D3D12、Metal 继续消费相同 `RenderFrameData`，不增加 backend-specific
  world 行为。

## 优先级建议

可以实施，但应作为下一次独立架构切片，不与本次 backend 修复混合提交。
建议先做 Phase 1；它是低风险、可回退且能立刻缩小 `Engine` 所有权面的步骤。
Phase 2/3 必须由真实的 editor play clone 或多 world 用例驱动。Phase 4 是大场景
性能工作的主体，不能把 `RuntimeWorld` 拆分类误当成 ECS 优化的替代品。
