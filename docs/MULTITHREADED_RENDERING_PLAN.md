# leisure_engine 多线程渲染方案

> 状态说明：本文保留早期架构演进记录。Vulkan secondary command buffer、
> D3D12 bundle 和 Metal parallel render encoder 已于 2026-07 落地；当前
> RHI 契约、线程所有权和跨后端映射以
> [`PARALLEL_COMMAND_RECORDING_DESIGN.md`](PARALLEL_COMMAND_RECORDING_DESIGN.md)
> 为准，受控实验约束和 Release 数据以
> [`MULTITHREADED_RENDERING_OPTIMIZATION.md`](MULTITHREADED_RENDERING_OPTIMIZATION.md)
> 为准。特别是自动实例化现已与多线程开关解耦，单线程和多线程路径提交
> 完全相同的实例化批次；旧版“关闭时逐 draw、开启时自动实例化”的 FPS
> 对比不再视为有效的线程性能数据。

## 当前结论

leisure_engine 在本方案落地前还不支持真正的多线程渲染。

当时引擎已有 `max_frames_in_flight`，可以让多个 GPU frame slot 轮转，
但这不是 CPU 侧多线程渲染。旧主循环在一个线程内顺序完成
`Scene::BuildRenderFrameData`、frame-data 复制、`RenderGraph` 搭建、
`Renderer::RenderFrame`、命令缓冲结束和提交。

物理系统内部使用 Jolt 的 worker pool，序列化支持 async write，但这
些线程设施没有参与渲染命令生成、draw 分发或 RenderGraph pass 录制。

## 当前实现状态

本仓库当前已落地 backend-neutral 多线程渲染准备与自动实例化批处理路径：

- `EngineConfig::render_threading.enabled` 默认关闭。
- `Engine::SetMultithreadedRenderingEnabled` 可在运行时打开或关闭。
- 开启后，scene pass 的 draw 可见性过滤、透明物排序准备和结果合并会
  通过 `RenderWorkerPool` 分发到 worker 线程。
- 对于支持 `gInstanceData` 的非透明 draw，无论多线程是否开启都会按
  pipeline、mesh、submesh 和完整 material 参数分组，自动生成 per-frame
  transient instance buffer，并把同组 draw 合成 instanced draw。
- 不支持实例数据、透明、已有手动 instance buffer 或带额外 material
  buffer 的 draw 会保持原逐 draw 路径。
- worker 调度使用 bounded MPMC `LockFreeQueue`，任务队列和完成队列均
  为无锁队列。
- GPU command buffer 录制仍在主线程执行，实例化走现有 backend-neutral
  RHI `Draw/DrawIndexed(..., instance_count)` 和 storage buffer 绑定。因此
  Vulkan、Metal，以及未来增加的 D3D12 backend 都能沿用同一条安全路径。
- `examples/multithreaded_rendering` 提供中等规模的独立 scene nodes、ToolUI
  开关和公平的 4,096-object 自动 A/B。example 通过
  `IRenderer::SetAutomaticInstancingEnabled(false)` 和专用非实例化 vertex shader
  保证每个 visible object 都对应一个 submitted draw；两种模式只改变 worker 路径。
- `Renderer::RenderFrame` 在同步命令录制期间直接读取 engine-owned immutable
  `RenderFrameData`，不再通过 `SubmitFrameData` 深拷贝整批 material/draw 数据。
- material batch hash 不分配临时字符串数组，draw 到 batch 的映射使用连续 index
  数组；统计中单独暴露 `auto_instancing_cpu_time_ms`。

主场景 pass 现会先在主线程解析 pipeline、bind group 和 transient shader
data，生成不可变 prepared draw packet，再由 worker 分块录制 Vulkan
secondary command buffer、D3D12 bundle 或 Metal parallel child encoder。
primary command buffer 保留 attachment、barrier、RenderGraph 和提交所有权。

## 目标

1. 多线程渲染必须是显式 opt-in，默认保持现有单线程路径。
2. 开启后使用线程安全的无锁队列分发渲染任务和回收完成结果。
3. 在 draw call 很多、CPU 录制开销明显的场景中取得稳定收益。
4. 提供一个压力 example，用 ToolUI 在运行时打开或关闭多线程渲染。
5. 保持现有 RenderGraph 资源依赖、late overlay、ToolUI、截图和
   swapchain 提交流程可预测。

## 非目标

- 不在第一阶段并行执行用户自定义 `RenderGraphCallback`。用户回调可
  以有任意副作用，先保持主线程执行。
- 不把所有 pass 一次性改成并行。先覆盖主场景几何 pass 和深度 pass，
  再扩展到 deferred、local shadow、Forward+ 相关 pass。
- 不在本阶段实现 backend-specific 并行命令录制。Vulkan secondary
  command buffer、Metal parallel command encoder 和 D3D12 command list
  可以在当前跨后端批处理路径之上继续扩展。

## 多线程渲染的优势

- **降低 CPU render frame 时间**：大量 draw call 时，剔除、排序、材
  料绑定准备和命令录制会占用主线程。并行后这些工作可以分摊到多个
  CPU core。
- **提升复杂场景吞吐**：城市、植被、碎片化静态物、阴影 caster 等场
  景常有很多小 draw。多线程录制能更好喂满 GPU。
- **降低主线程压力**：主线程能保留更多时间给输入、脚本、物理调度、
  UI 和场景管理，减少 draw-heavy 场景的卡顿。
- **改善 frame time 稳定性**：任务批量化和固定 worker pool 可以避免
  单线程偶发长尾，让 CPU 帧耗时更接近平均值。
- **为未来 backend 铺路**：Vulkan secondary command buffer、D3D12
  command list、Metal parallel command encoder 都适合类似的 pass
  分块录制模型。

## 用户开关与配置

已新增配置：

```cpp
struct RenderThreadingConfig {
    bool enabled = false;
    uint32_t worker_count = 0;       // 0 means auto
    uint32_t min_draws_per_job = 128;
    uint32_t max_jobs_per_pass = 64;
    bool record_secondary_command_buffers = true;
    uint32_t min_draws_per_recording_job = 64;
    uint32_t max_secondary_command_buffers_per_pass = 8;
};

struct EngineConfig {
    // Existing fields...
    RenderThreadingConfig render_threading;
};
```

已新增运行时 API：

```cpp
class Engine {
public:
    void SetMultithreadedRenderingEnabled(bool enabled);
    bool IsMultithreadedRenderingEnabled() const;
    void SetRenderThreadingConfig(const RenderThreadingConfig& config);
    RenderThreadingConfig GetRenderThreadingConfig() const;
    RenderThreadingStats GetRenderThreadingStats() const;
};
```

开关语义：

- 默认 `enabled = false`，完全走现有单线程渲染路径。
- 启用只在 frame boundary 生效，避免一帧中途切换 worker pool 或
  command buffer ownership。
- 如果 backend 不支持并行录制，保留配置值但当前帧回退单线程，并在
  性能统计和日志中暴露 fallback reason。
- 低 draw 数时自动走单线程 fast path，例如
  `draw_count < min_draws_per_job * 2`，避免调度成本超过收益。

## 无锁队列设计

新增 `engine/include/leisure/core/lock_free_queue.h`：

```cpp
template <typename T, size_t Capacity>
class LockFreeQueue {
public:
    bool TryPush(const T& value);
    bool TryPush(T&& value);
    bool TryPop(T* out);
    bool Empty() const;
    size_t ApproxSize() const;
};
```

实现建议：

- 使用 bounded MPMC ring buffer，采用 per-slot sequence number 的
  Vyukov 队列算法。
- `head`、`tail`、slot sequence 使用 `std::atomic<size_t>`。
- push/pop 使用 acquire/release memory order，失败时不阻塞。
- `T` 限制为 move constructible，队列容量为 2 的幂。
- 队列对象按 cache line 对齐，避免 `head` 和 `tail` false sharing。
- 不在 hot path 分配内存；job payload 只保存索引、span、frame slot、
  pass id 等小对象。

队列用途：

- `render_job_queue`：主线程或 pass compiler 推送 `RenderWorkItem`。
- `render_completion_queue`：worker 推送 `RenderWorkResult`。
- `render_recycle_queue`：回收 per-frame command chunk、临时 arena 或
  secondary command buffer wrapper。

主线程在队列满时不直接阻塞等待。推荐策略是执行一次 local help：
主线程尝试 pop 一个 job 自己处理，再继续 push。这样可以给高负载帧
提供自然 back-pressure，同时保持无锁。

## 渲染架构

### 单线程路径

保持现有路径：

1. 主线程更新 scene。
2. `Scene::BuildRenderFrameData` 生成 `RenderFrameData`。
3. `RenderGraph` 编译和执行。
4. `Renderer::RenderFrame(..., const RenderFrameData&)` 同步读取不可变快照。
5. 每个 pass 串行调用 `ExecuteDrawCall`。

这是默认路径，也是所有 backend 的 fallback。

### 多线程路径

新增内部组件：

- `RenderWorkerPool`：引擎初始化时按配置创建，启用时常驻，关闭时在
  frame boundary drain 并休眠或销毁。
- `RenderThreadingScheduler`：把 parallel-capable pass 拆成 job，负责
  队列分发、完成收集、排序和 fallback。
- `RenderFramePacket`：从 `RenderFrameData`、pipeline table、mesh table、
  texture table、frame slot allocator 中整理出的只读渲染快照。
- `RecordedPassChunk`：worker 产出的 pass 分块结果。Vulkan backend 中
  持有 secondary command buffer；fallback backend 中可持有排序后的
  draw command packet。

当前 backend-neutral 多线程一帧流程：

1. 主线程照常更新 scene 并构建不可变 `RenderFrameData`。
2. `RenderGraph` 照常在主线程 compile，得到稳定 pass 顺序和资源 barrier。
3. 对 scene pass，主线程按 draw range 切分 job 并推入无锁队列。
4. worker 从无锁队列取 job，执行 layer mask 过滤、视锥剔除、透明物
   距离排序准备，并把结果写入 chunk。
5. worker 把 completion 推入无锁完成队列。
6. 主线程收集 chunk，稳定合并 opaque draw 和透明 draw。
7. 主线程对 eligible opaque draw 做 material/mesh/pipeline 分组，生成
   transient instance buffer，把同组 draw 合成 instanced draw。
8. 主线程照常录制 RenderGraph barrier、begin/end rendering 和最终 draw。
9. ToolUI、OverlayUI、legacy pre-render、用户自定义 callback 保持主线
   程录制。

后续 backend-specific 并行命令录制可复用第 1 到第 6 步产生的 chunk。
Vulkan secondary command buffer 或 Metal parallel encoder 应作为可选
backend acceleration，而不是替代当前跨后端路径。

## Vulkan / Metal 实现要点

当前已落地路径不依赖 Vulkan-only API，也不依赖 Metal-only API：

- worker 只读 renderer resource table，并只生成 draw 指针、排序结果和
  `InstanceData` 数组。
- instance buffer 通过 renderer transient buffer pool 创建，绑定方式是
  `MaterialParameters::SetBuffer("gInstanceData", ...)`，由现有 RHI 后端处理。
- 最终命令录制仍由主线程调用 `ExecuteDrawCall`，Metal 和 Vulkan 的命令
  buffer ownership 不发生跨线程转移。
- `gInstanceData` 具有默认 identity instance buffer，因此支持 instancing
  的 shader 在单 draw 路径也能正常运行。
- Vulkan 的 transient bind-group pool 需要覆盖 draw-heavy 单线程基线；
  当前容量可覆盖 20,000 级别 draw 压力场景。

未来 Vulkan secondary command buffer 阶段需要额外满足：

- 每个 worker、每个 frame slot 拥有自己的 `VkCommandPool`，避免跨线程
  共享 command pool。
- worker 录制 secondary command buffer。主 command buffer 保留 swapchain
  acquire、RenderGraph barrier、rendering begin/end、timestamp query、
  present 相关操作。
- 使用 dynamic rendering 时，primary begin rendering 需要包含
  `VK_RENDERING_CONTENTS_SECONDARY_COMMAND_BUFFERS_BIT`；secondary command
  buffer 需要匹配的 inheritance rendering info。
- descriptor/bind group 分配必须线程本地化。当前路径仍在主线程分配，
  若未来移到 worker，应改成 per-worker/per-frame pool 或 lock-free
  free-list 回收的 chunk allocator。
- pipeline、mesh、texture、buffer table 在录制期间视作只读快照。资源销
  毁延迟到 frame fence 后，避免 worker 看到悬空 handle。
- timestamp query 仍由 primary command buffer 记录 pass 边界；如果需要
  chunk 级 CPU 统计，使用 CPU profiler，不把 GPU timestamp 分散给 worker。

## Pass 支持顺序

### Phase 1：主场景 forward pass

- 并行处理 `RenderScenePassInternal` 中的可见性过滤、draw 排序和命令录制。
- 只支持 color + depth attachment 的普通 scene pass。
- ToolUI、OverlayUI 和 fullscreen pass 继续串行。

### Phase 2：深度和阴影 pass

- 支持 CSM depth pass 和 local shadow depth pass。
- 阴影 pass 通常有大量 caster draw，是多线程录制收益明显的区域。

### Phase 3：Deferred 和 Forward+

- deferred geometry pass 可并行，lighting/fullscreen pass 保持串行。
- Forward+ light culling compute dispatch 保持 RenderGraph 串行调度，
  但 local-light shadow draw 可并行。

### Phase 4：并行 frame extraction

- 在 scene update 完成后，把 scene node 指针快照为稳定数组。
- worker 并行计算 world bounds、frustum culling、draw call 构建。
- 仍保持 component mutation 和脚本 update 在主线程。

## 性能策略

- worker pool 常驻，不每帧创建线程。
- 自动 worker 数量建议为
  `max(1, hardware_concurrency - 2)`，同时不超过 backend 支持的 command
  pool 数和 `max_jobs_per_pass`。
- job 以 draw range/chunk 为单位，默认每 job 至少 128 个 draw，避免每个
  draw 入队。
- pass 内先按 pipeline/material/mesh 粗排序，再切块，减少 worker 录制中
  的状态切换。
- 对支持 `gInstanceData` 的重复 opaque draw 自动实例化，减少主线程
  bind/draw 调用和 backend descriptor 压力。
- 每个 frame slot 预分配 job 数组、结果数组、temporary arena、secondary
  command buffer wrapper 和 descriptor chunk。
- 多线程路径只处理足够大的 pass；小 pass 自动走单线程。
- 队列只传小对象和索引，不传大 vector。
- completion 收集按 chunk id 稳定排序，保证渲染结果和调试复现稳定。
- `PerformanceStats` 记录 `render.visibility.prepare`、
  `render.threading.wait` 和 `render.auto_instancing` CPU scope，并记录 job 数、
  worker 数、queue high-water mark、fallback reason、batch 数和 draw reduction。

## Example 设计

新增 example：

```text
examples/multithreaded_rendering/
  CMakeLists.txt
  multithreaded_rendering.cpp
```

example 目标：

- 渲染很多独立 scene nodes，例如 5,000 到 20,000 个 cube 或 sphere。
- 单线程和多线程都把重复 mesh/material 的 opaque draw 合并为相同的
  instanced draw；两者唯一差异是可见 draw 是否由 worker 并行准备。
- 每个物体有独立 transform 和可选旋转动画；材质使用小调色板重复分布，
  让批处理能形成稳定的大 batch。
- 摄像机俯视大规模网格，支持 frustum culling 开关，以观察不同瓶颈。

ToolUI 控件：

- `Enable multithreaded rendering` checkbox：调用
  `Engine::SetMultithreadedRenderingEnabled`，默认关闭。
- `Object count` slider：调整物体数量，范围 512 到 8,192。
  example 默认和 benchmark 都使用 4,096 个节点；向上调整时按需扩容，避免以
  20,000 级极端 scene extraction 负载掩盖并行命令录制收益。
- `Worker count` slider：0 表示自动，1 到 N 表示固定 worker 数。
- `Min draws per job` slider：调整 job 粒度。
- `Frustum culling` checkbox。
- `Animate objects` checkbox。
- `Reset camera` button。

UI 指标：

- 当前路径：`Single-threaded`、`Multithreaded` 或 `Fallback`。
- frame CPU ms、RenderFrame CPU ms、worker record ms、main-thread wait ms。
- draw count、visible draw count、job count、worker count。
- submitted draw count、instanced batch count、instanced object count、
  draw reduction count。
- queue high-water mark 和 fallback reason。
- 自动公平 A/B：锁定 4,096 个独立 draw，禁用动画、validation、VSync 和自动
  实例化；按 single 60 帧、multi 120 帧、single 60 帧的对称顺序采样，并在每次
  模式切换后预热。展示 CPU frame、RenderFrame、visibility speedup 和工作量
  一致性 PASS/FAIL。

验收方式：

1. 默认启动为单线程，视觉输出正确。
2. UI 勾选多线程后，下一帧或下一个 frame boundary 生效。
3. 关闭多线程后回到原单线程路径。
4. 两种模式的 source、visible、submitted 计数必须一致，且 `visible == submitted`、
   instanced batch/object 与 draw reduction 必须全部为零；draw-heavy 场景的
   RenderFrame 或 visibility prepare 时间应改善，低 draw 数时不应明显变慢。
5. example 加入 `examples/CMakeLists.txt`，并纳入 smoke runner 的可选
   GPU example 列表。

以下旧 macOS Vulkan Release 固定帧数字使用了不公平的实例化条件，仅作为
历史记录，不可作为多线程 speedup 基线（8,000 objects）：

- 单线程约 `12.41 FPS`，约 7,878 个 scene draws。
- 多线程约 `119.23 FPS`，7,874 个 visible objects 合并为 32 个 instanced draws。
- 多线程 scene extraction 约 `2.41 ms`，auto-instancing 约 `0.68 ms`，GPU main
  scene pass 约 `1.22 ms`。

Debug 构建会显著放大 STL 容器、material value copy、assertion 和无优化矩阵代码
的成本，不应使用 Debug FPS 判断渲染架构是否回退；Debug 仍用于功能和诊断验证。

## 测试计划

- `lock_free_queue_tests`：
  - 单生产者/单消费者 push-pop。
  - 多生产者/多消费者压力测试。
  - 队列满、队列空、move-only payload。
  - 高并发下不丢 job、不重复 job。
- `render_threading_scheduler_tests`：
  - job 切分边界。
  - completion 乱序返回后稳定合并。
  - 小 pass fallback。
  - backend unsupported fallback。
- `renderer_multithreaded_tests`：
  - 开关默认关闭。
  - runtime toggle 只在 frame boundary 生效。
  - 单线程和多线程路径输出 draw 数一致。
- Vulkan validation：
  - secondary command buffer inheritance 正确。
  - resize、shutdown、WaitIdle、screenshot 路径无 use-after-free。
- example smoke：
  - 启动 example。
  - 截图非空。
  - ToolUI toggle 不崩溃。

## 风险与缓解

- **descriptor pool 线程安全**：改成 per-worker/per-frame pool，主线程只
  在 frame fence 后回收。
- **资源生命周期**：renderer resource table 使用 frame snapshot；资源销
  毁进入 deferred release queue。
- **RenderGraph callback 副作用**：用户 callback 和 legacy pre-render
  保持主线程，不参与 worker 录制。
- **调试确定性**：所有 job 有稳定 pass id 和 chunk id，primary 按固定顺
  序执行结果。
- **低负载回退成本**：用 draw 数阈值和 backend capability 提前选择单线
  程 fast path。
- **队列自旋浪费 CPU**：worker 使用短暂 spin 后 sleep/yield，主线程可帮
  忙执行 job，避免长时间空转。

## 推荐落地顺序

1. 添加 `RenderThreadingConfig`、runtime toggle API 和 backend capability。
2. 添加 bounded MPMC `LockFreeQueue` 及单元测试。
3. 添加 `RenderWorkerPool`、`RenderThreadingScheduler` 和 profiling 指标。
4. 为 Vulkan 添加 per-worker command pool、secondary command buffer 和
   descriptor/bind group per-worker 分配。
5. 先让普通 scene pass 支持多线程，默认仍关闭。
6. 添加 `examples/multithreaded_rendering` 并接入 ToolUI toggle。
7. 扩展到 depth/shadow、deferred geometry、Forward+ 相关 draw pass。
8. 根据 profile 决定是否并行化 scene frame extraction。
