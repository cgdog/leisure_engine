# leisure_engine GPU-driven 渲染可行性评估与演进方案

Status: 2026-07-10

## 结论摘要

`leisure_engine` 改造成支持 GPU-driven 渲染是可行的，现有 compute、storage buffer、RenderGraph buffer 依赖与 barrier、实例化、Vulkan descriptor indexing 等能力已经提供了不错的起点。但当前引擎并不适合立即整体切换为“所有场景、所有 pass 都由 GPU 决定并提交”的架构。

建议结论是：**有必要建设可选的 GPU-driven opaque geometry path，但没有必要现在把整个引擎重写成纯 GPU-driven 引擎。**

推荐采用 hybrid 路线：

- CPU 保留场景权威状态、动画/物理/脚本更新、透明排序、特殊 pass 与小场景直接绘制。
- GPU-driven 路径先服务大量重复或静态/准静态 opaque mesh，负责实例可见性、LOD、draw command compaction 和 indirect draw。
- 现有 `DrawCall` 路径作为兼容和 fallback，GPU-driven 路径通过 feature gate、场景阈值和材质能力选择性启用。
- 第一阶段的成功标准不是 mesh shader 或完整 bindless，而是稳定实现“GPU frustum culling + indirect indexed draw”，并用数据证明 CPU frame time 和 draw submission 有实际收益。

在当前项目规模和 examples 负载下，GPU-driven 不是最高优先级的性能工作。它应排在 profiling/benchmark、draw sort/batching、材质绑定缓存、混合 ECS/render extraction 数据化之后或与后两者协同推进。若目标是大世界、成千上万独立物件、植被、crowd、GPU 粒子或大量 shadow caster，则值得推进；若目标主要是中小场景、编辑器预览和少量独立对象，现有 CPU culling + instancing 的性价比更高。

## 本次 review 范围

本评估基于以下当前代码边界：

- `engine/include/leisure/render/frame_data.h`：`DrawCall` 与 `RenderFrameData`。
- `engine/src/scene/scene.cpp`：递归收集每帧 draw submission。
- `engine/include/leisure/render/renderer_impl.h`、`engine/src/render/renderer_impl.cpp`：CPU visibility、自动实例化、材质绑定和逐 draw 录制。
- `engine/include/leisure/rhi/rhi_command_buffer.h`：当前 direct draw/compute/barrier contract。
- `engine/include/leisure/rhi/rhi_buffer.h`：当前 buffer usage contract。
- `engine/include/leisure/rhi/rhi_device.h`：backend capability contract。
- `engine/src/rhi/backend/vulkan/`：Vulkan feature、buffer 和 draw 实现。
- `engine/include/leisure/render/render_graph.h`、`engine/src/render/render_graph.cpp`：buffer resource dependency、transient allocation 和 barrier。
- `engine/shaders/`：实例化、Forward+、GPU particle、bindless 示例及普通 PBR shader 数据入口。
- `docs/MULTITHREADED_RENDERING_PLAN.md`、`docs/HYBRID_ECS_DESIGN.md`、`docs/ENGINE_ARCHITECTURE_IMPROVEMENT_PLAN.md`：已经确定的多线程、场景数据化和长期 renderer 拆分方向。

本文是架构方案，不修改引擎实现。

## 当前渲染路径判断

当前主场景路径本质上仍是 CPU-driven：

1. `Scene::BuildRenderFrameData` 递归遍历 `SceneNode`，为每个可渲染 submesh 生成 `DrawCall`。
2. Renderer 在 CPU 上按 layer 和 bounding sphere 做视锥剔除；启用多线程时可并行准备 visible draw list。
3. 支持 `gInstanceData` 且材质兼容的 opaque draws 可在 CPU 上按 pipeline/mesh/submesh/material 合并，随后每帧上传 instance buffer。
4. Renderer 对最终列表逐条执行 `ExecuteDrawCall`，每条 draw 解析 pipeline/mesh、绑定 pipeline、材质与 buffer、填充 push constants，然后调用 `Draw` 或 `DrawIndexed`。
5. shadow/deferred/post-processing 等路径仍主要消费 CPU 生成的 `DrawCall` 列表，部分路径会再次复制或筛选它。

这套路径已经能降低一部分 draw count，但 CPU 仍决定每个 draw 是否存在、用什么资源以及何时提交；GPU 不会生成或压缩主场景 draw commands。

## 已具备的有利基础

### 1. Compute 与 GPU writable storage buffer

RHI 已有 compute pipeline、`Dispatch`、storage buffer descriptor、compute memory barrier 和通用 `ResourceBarrier`。GPU particle system 已经证明 compute shader 写实例数据、后续 graphics pass 消费的基本工作流可以成立。

### 2. RenderGraph 已能描述 buffer 读写

RenderGraph 支持 imported/transient buffer、read/write dependency、compiled buffer barrier 和 transient buffer 分配。这让 culling pass、command generation pass 和 graphics consumption 可以进入同一张 graph，而不必在 renderer 外部手写一套同步。

不过当前 `RenderGraphBufferAccess` 只有粗粒度 `Read/Write`，后续应表达 compute shader read/write 与 indirect-command read，才能生成准确的 stage/access barrier。

### 3. 实例数据和边界数据已经存在

`InstanceData`、instance buffer、submesh range 和 per-submesh bounding sphere 已存在。CPU 自动实例化也已有稳定的 grouping key，可作为构建 GPU batch/instance table 的语义参考。

### 4. Vulkan 具备关键硬件特性的基础

Vulkan 后端使用 Vulkan 1.1 `shaderDrawParameters`，并已有 Vulkan 1.2 descriptor indexing/bindless capability 查询和示例 shader。主流 Vulkan 设备可支持 indirect draw，Vulkan 1.2/KHR 路径可支持 indirect count。

### 5. 已有 profiling、smoke 和 conformance 方向

PerformanceStats、RenderGraph CPU/GPU pass timing、fixed-frame perf artifact、RHI conformance 和 examples 为渐进改造提供了回归入口。GPU-driven 是否值得不能靠架构偏好判断，必须依靠这些测量基础。

## 关键缺口

### 1. RHI 不支持 indirect draw

当前 `IRHICommandBuffer` 只有 direct `Draw`/`DrawIndexed`，`RHIBufferUsage` 也没有 indirect/argument usage。Vulkan buffer 创建不会设置 `VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT`，command buffer 没有映射 `vkCmdDrawIndexedIndirect` 或 `vkCmdDrawIndexedIndirectCount`。

这是第一道硬缺口。没有 backend-neutral indirect contract，compute culling 即使生成 commands，也无法由现有主路径消费。

### 2. 每 draw 资源绑定模型不适合大规模 GPU command generation

当前 `DrawCall` 内含 material、transform 和 handles，`ExecuteDrawCall` 会逐 draw 解析并绑定材质资源、填 push constants。Indirect command 只能携带固定的几何参数，不能替 GPU 改 descriptor set 或 pipeline。

因此 GPU-driven 不能只是“把 `DrawIndexed` 换成 indirect”。必须先把可见实例、draw metadata、object/material parameters 搬进 GPU tables，并按兼容 pipeline/material domain 形成少量 CPU 提交的 batches。

### 3. mesh 数据不是统一 GPU geometry table

每个 `MeshResource` 当前拥有各自 vertex/index buffer，绘制前逐 draw 绑定。多 draw indirect 最容易工作在共享大 vertex/index buffer、mesh arena 或固定绑定的 geometry page 上。若保留每 mesh 独立 buffer，就只能按 mesh/buffer 分组 indirect，收益会明显受限。

第一版可以按 geometry buffer pair 分桶，避免一开始重写资源系统；中期再引入 geometry arena。

### 4. transform、bounds 和 draw metadata 每帧仍来自 OOP extraction

场景每帧递归生成富 `DrawCall` 对象，不是适合直接上传的 SoA render-world snapshot。若先做 GPU culling、却仍在 CPU 上为全部对象创建/复制 material-rich `DrawCall`，只能消除后半段 submission 成本，无法消除 extraction 成本。

这与 `HYBRID_ECS_DESIGN.md` 的 `MeshRendererStore`/render extraction 数据化方向高度相关。两项工作应共享 `RenderObjectId`、generation、dirty range 和 packed GPU record，不应分别发明数据模型。

### 5. bindless 还只是能力和示例，不是完整材质系统

现有 bindless shader 是演示性质，普通 PBR 仍使用固定 binding 和 per-draw push constants。GPU-driven 第一版可以限制为同 pipeline、同 material 的 batches，从而不强依赖 bindless；若要跨材质压成少量 multi-draw，则需要 texture/material tables、稳定 descriptor index、fallback 和资源生命周期管理。

Vulkan feature enable 也需要加固：当前 logical-device 创建会直接请求多项 descriptor indexing 特性，但支持检查并不完整。正式依赖 bindless 前必须做到逐 feature 查询、只启用已支持组合，并提供明确 capability/fallback。

### 6. 透明、skinning、shadow 和 multi-view 不能一次统一

- 透明物体通常需要 view-dependent 排序，继续走 CPU path 最稳妥。
- skeletal animation 的 joint palette 和 bounds 更新需要单独设计；第一版可继续 direct draw。
- CSM/local shadow 有不同 view/frustum，同一对象会产生多组 visibility/commands。
- split-screen/multi-view 会放大 command buffer 数量和可见性状态。

这些不是不可解决，而是不应进入第一个 vertical slice。

### 7. capability 和 fallback contract 不完整

RHI capability 尚未表达 indirect draw、indirect count、multi-draw、最大 draw count、subgroup/ballot 等能力。Metal 后端也没有 indirect contract，未来 D3D12 还需要映射 ExecuteIndirect。若 GPU-driven 逻辑直接写成 Vulkan 特例，会破坏当前跨后端方向。

## 可行性评估

| 维度 | 评价 | 说明 |
| --- | --- | --- |
| 技术可行性 | 高 | Vulkan、compute、storage buffer、barrier 和 RenderGraph 基础已具备。 |
| 架构改造量 | 中高 | 难点主要在 render data/material/geometry organization，而非 culling shader 本身。 |
| 渐进落地性 | 高 | 可保留 direct path，以 opaque static/instanced subset 做 feature-gated vertical slice。 |
| Vulkan 首发风险 | 中 | indirect 易实现；indirect count、descriptor indexing 兼容和 barrier 正确性需 conformance。 |
| 多后端风险 | 中高 | 必须先定义 contract，再分别映射 Vulkan、Metal 和未来 D3D12。 |
| 当前即时收益 | 不确定 | 缺少能证明 CPU draw submission 已成瓶颈的大场景 benchmark。 |
| 长期战略价值 | 中高 | 对大世界、植被、crowd、GPU particles、shadow-heavy 场景价值明显。 |

总体可行性：**高，但应作为可测量的 renderer capability 演进，不应作为一次性引擎改造项目。**

## 是否有必要

### 现在有必要做的

1. 建立大场景 benchmark 和 CPU/GPU 指标，确认瓶颈。
2. 给 RHI/RenderGraph 补 indirect-command 语义，即使先只用于实验路径。
3. 把 render extraction 朝 packed render object/instance/material tables 演进。
4. 把 GPU-driven 做成 opaque-only、feature-gated 的可选路径。

这些工作即使最终不全面启用 GPU-driven，也能改善 batching、资源绑定和多线程渲染结构。

### 现在没有必要做的

- 不需要删除 `DrawCall` 或 direct path。
- 不需要立刻把所有材质改成 bindless。
- 不需要先做 meshlet、mesh shader、GPU occlusion、GPU LOD 全家桶。
- 不需要让透明、skinned、overlay、editor gizmo、post-processing 同时迁移。
- 不应在 benchmark 证明收益前统一 geometry arena 或大改资产格式。

### 启动条件

满足以下任一业务目标时，应正式进入实现：

- 目标场景稳定超过约 10k 个候选 render instances，且大部分是 opaque。
- CPU `render extraction + visibility + auto-instancing + draw recording` 合计持续占 frame budget 的 15% 以上。
- shadow pass 会对大量 caster 重复进行 CPU 筛选和提交。
- 计划实现大规模植被、crowd、城市/开放世界 streaming 或高度动态 GPU 粒子渲染。

阈值只是立项参考，最终以目标机器的 benchmark 为准。

## 推荐目标架构

```text
Scene / ECS facade
        |
        v
Render extraction (CPU, dirty/incremental)
        |
        +--> DirectDrawList --------------------------+
        |    transparent/skinned/special/fallback     |
        |                                              v
        +--> GPU Scene Tables --> Compute Culling --> Indirect Commands
                 |                 |                    |
                 |                 +--> Visible IDs ----+
                 v
          Object / Mesh / Material / Bounds buffers
                                      |
                                      v
                            Opaque indirect batches
```

建议核心数据：

- `RenderObjectId`：稳定 index + generation，不直接暴露 scene pointer。
- `GPUObjectData`：world/previous-world transform、bounds、mesh draw ID、material ID、flags、layer、LOD metadata。
- `GPUMeshDrawData`：index count、first index、vertex offset、geometry page、local bounds。
- `GPUMaterialData`：PBR scalar/vector 参数和可选 texture indices。
- `GPUVisibilityData`：每 view 的 visible bit/list、LOD result。
- indirect command/count buffers：每个兼容 batch 或 geometry page 一组。

CPU 每帧只更新 dirty object/material ranges、view constants 和少量 batch submissions。Compute pass 对候选对象做剔除并写 command/instance lists，graphics pass 以少量 pipeline/material-domain batches 消费 indirect buffers。

## 分阶段实施方案

### Phase 0：测量与决策护栏

目标：先判断问题是否真实存在。

- 新增可重复的大场景 benchmark：1k/10k/50k opaque objects，分别覆盖同 mesh 同 material、同 mesh 多 material、多 mesh 多 material、动态 transform、4-cascade shadow。
- 记录 frame CPU、scene extraction、visibility、auto-instancing、material binding、command recording、GPU scene/shadow timing。
- 增加 pipeline bind、bind-group/descriptor bind、candidate/visible/submitted instance、direct/indirect draw count 指标。
- 固定目标设备和分辨率，保存 perf artifact baseline。

Gate：如果 10k/50k 场景主要受 GPU shading/triangle 吞吐限制，而 CPU submission 占比低，暂停 GPU-driven，优先做 LOD/occlusion/content 优化。

### Phase 1：RHI indirect contract

目标：建立跨后端最小可验证能力，不接主场景。

- `RHIBufferUsage` 增加 `Indirect`，Vulkan 映射 `VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT`。
- `IRHICommandBuffer` 增加 indexed indirect 和 indexed indirect count contract；count 不支持时允许 CPU-known max count 或固定 command slots fallback。
- capability 增加 `supports_draw_indirect`、`supports_draw_indirect_count`、`supports_multi_draw_indirect`、alignment/stride/max-count limits。
- RenderGraph resource state/access 增加 `IndirectRead`，准确生成 compute-write -> draw-indirect-read barrier。
- Vulkan 实现后增加 headless conformance：compute 写 command/count buffer，再 indirect draw 到 offscreen target 并 readback 校验。
- Metal 映射 indirect command buffer 或提供明确 unsupported/fallback；未来 D3D12 映射 ExecuteIndirect。

Gate：Vulkan conformance、validation layers 和 RenderGraph barrier tests 全部通过；unsupported backend 可稳定退回 direct path。

### Phase 2：最小 opaque vertical slice

目标：证明 GPU culling + indirect draw 的收益，不先依赖完整 bindless。

约束：

- 只支持 static/rigid opaque objects。
- 同一 batch 固定 pipeline、material 和 geometry buffer binding。
- 只做主 camera frustum culling。
- transparent、skinned、alpha-tested 特殊材质、multi-view 和 shadow 继续 direct。

步骤：

- 从现有自动实例化 grouping key 生成 `GPUDrivenBatch`。
- 上传 packed transform/bounds/instance records。
- RenderGraph 增加 culling compute pass，写 visible instance data、indexed indirect command 和 count。
- scene pass 先绑定 batch pipeline/material/geometry，再调用 indirect draw。
- 与 CPU visibility 结果做 debug compare；提供 freeze camera、disable culling、readback visible IDs 工具。

Gate：正确性与 direct path 一致；10k+ 合格场景 CPU render 时间有明确下降，且 GPU culling 成本没有抵消收益。

### Phase 3：GPU scene 与增量 extraction

目标：减少“每帧构造全部富 DrawCall”的 CPU 成本。

- 与 hybrid ECS 共享 `RenderObjectId` 和 renderer-facing stores。
- scene/editor API 仍保留 `SceneNode`/component facade，内部维护 packed render records。
- 对 transform、bounds、mesh、material、visibility flags 使用 dirty ranges 更新 GPU buffers。
- 把 `RenderFrameData::draws` 分成 direct submissions 和 GPU-scene updates/batch references；兼容 API 可以继续投影成 direct draw。
- GPU buffer 使用 frame-safe growth、deferred release 和稳定 capacity policy，避免每帧创建/销毁。

Gate：大量静态对象时 extraction 成本近似与 dirty object count 相关，而不是与总对象数线性相关。

### Phase 4：材质表与可选 bindless

目标：减少 material 分桶和 descriptor 绑定，扩展可合并范围。

- 先引入 `GPUMaterialData`，scalar/vector 参数用 material ID 索引。
- 再为 texture registry 提供稳定 descriptor index、fallback texture、generation/lifetime 和 capacity policy。
- PBR shader 从 per-draw model/material push constants 转成 object/material table lookup；使用 draw/instance ID 获取 object record。
- bindless 是 capability-gated 优化；不支持时按 material domain 分桶并使用普通 bind groups。
- 加 descriptor exhaustion、resource destruction、streaming replacement 和 project/cache reset 测试。

Gate：普通 PBR、procedural 和 glTF opaque 材质行为一致；bindless disabled 路径仍完整可用。

### Phase 5：shadow、LOD 与 occlusion

按收益顺序推进：

1. CSM 每 cascade GPU frustum culling 和 indirect shadow commands。
2. GPU LOD selection，加入 hysteresis，避免跳变。
3. Hi-Z depth pyramid 与保守 occlusion culling。
4. local shadow/multi-view command generation。

必须保留：camera cut/teleport 时禁用历史 occlusion、bounds 膨胀、debug visualization 和 false-negative 检测模式。

### Phase 6：高级能力，仅按产品需求建设

- skinned crowd 的 GPU animation/bounds。
- geometry arena/streaming pages。
- meshlet/cluster culling。
- mesh shader 路径。
- GPU sorting 或 order-independent transparency。

这些能力不属于基础 GPU-driven 改造的完成条件。

## 与现有计划的协调

### 与多线程渲染

多线程 extraction 和 CPU culling 仍有价值：它服务 direct fallback、透明和小场景。不要把 GPU-driven 当成取消多线程工作的理由。共享 immutable render snapshot 和 metrics，避免建立两套完全独立的数据入口。

### 与 Hybrid ECS

GPU scene records 应由 `MeshRendererStore`、Transform/Bounds store 的 extraction system 生成。优先统一 ID、lifetime、dirty propagation，再决定哪些对象走 GPU path。否则先做的临时 object table 会在 ECS 迁移时重写。

### 与 Renderer 拆分

建议落在独立内部模块：

- `GPUScene`：object/mesh/material tables 与 dirty uploads。
- `GPUCulling`：compute pipelines、per-view visibility 和 command generation。
- `IndirectDrawSubmission`：batch contract、fallback、stats。
- `DrawSubmission`：统一选择 direct、instanced direct 或 indirect。

不要继续把全部逻辑堆入 `renderer_impl.cpp`。

### 与 RenderGraph

culling、depth pyramid、command generation 必须是显式 passes，indirect/count buffers 必须声明读写状态。不要通过 pass callback 外的隐藏 barrier 或 Vulkan native handle 绕过 RenderGraph。

## 风险与缓解

| 风险 | 影响 | 缓解 |
| --- | --- | --- |
| 未证明瓶颈就投入 | 高 | Phase 0 设为硬 gate。 |
| bindless 设备兼容 | 高 | 精确 capability 查询，普通 bind-group fallback。 |
| GPU/CPU 数据生命周期错误 | 高 | generation ID、frame-safe deferred release、readback/debug compare。 |
| barrier 或 indirect count 错误 | 高 | RenderGraph typed state、validation、offscreen conformance。 |
| 透明/skinning 范围膨胀 | 中高 | 明确第一版 opaque rigid only。 |
| geometry buffer 碎片/重构过大 | 中 | 先按现有 buffer 分桶，收益确认后再 arena。 |
| 调试难度提升 | 中高 | visible ID readback、freeze、CPU/GPU compare、culling reason visualization。 |
| 小场景性能回退 | 中 | 启用阈值和 direct path，按 batch/candidate 数动态选择。 |
| 多后端语义分叉 | 高 | RHI contract/conformance 先于 Vulkan 主路径接入。 |

## 建议的 feature policy

建议配置形态：

```cpp
enum class GPUDrivenMode {
    Disabled,
    Auto,
    ForceForTesting,
};

struct GPUDrivenConfig {
    GPUDrivenMode mode = GPUDrivenMode::Auto;
    uint32_t minimum_candidate_instances = 2048;
    bool enable_frustum_culling = true;
    bool enable_occlusion_culling = false;
    bool enable_lod_selection = false;
};
```

`Auto` 必须同时满足 backend capability、pipeline/material eligibility 和 candidate threshold。`ForceForTesting` 仍不得绕过硬件 capability，只能绕过规模阈值。

## 验收指标

正确性：

- direct 与 GPU-driven 的可见对象集合在允许误差内一致。
- camera inside bounds、near-plane crossing、non-uniform scale、negative scale、zero/invalid bounds 有测试。
- resize、multi-frame resources、resource destruction、scene reload 和 editor play/stop 不产生 validation error。
- unsupported backend 和 unsupported material 自动 fallback。

性能：

- 分别报告 candidate/visible objects、CPU extraction、CPU submission、GPU culling、GPU geometry、direct/indirect draw counts。
- 目标应以 frame time 为准，而不是只看 draw count。
- 第一版建议目标：10k+ 合格 opaque instances 下，render-side CPU 时间下降至少 30%，GPU frame time无显著回退；具体阈值在 Phase 0 后按目标设备修订。

维护性：

- GPU-driven 模块不依赖 Vulkan native type。
- RHI indirect 行为有 conformance tests。
- GPU-driven disabled 时现有 examples/editor 行为不变。
- shader data layout 有 C++/Slang size/alignment guard 或生成式 reflection 校验。

## 推荐近期工作顺序

1. 先完成 benchmark 和 renderer 分阶段统计，不改主渲染语义。
2. 设计并评审 RHI indirect/count + RenderGraph `IndirectRead` contract。
3. 与 hybrid ECS 计划统一 `RenderObjectId` 和 packed extraction record。
4. 实现 Vulkan offscreen indirect conformance。
5. 新增独立 `gpu_driven` example，完成 opaque rigid vertical slice。
6. 用 benchmark 决定是否进入 GPU scene/material bindless/shadow 阶段。

最终建议：**批准“实验性 hybrid GPU-driven renderer capability”方向，不批准当前阶段的全引擎 GPU-driven 重写。** 先用一个受限但端到端的 Vulkan vertical slice 和 benchmark 给后续投资提供证据，再逐步扩大覆盖范围。
