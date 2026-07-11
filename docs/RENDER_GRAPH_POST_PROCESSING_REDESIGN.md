# RenderGraph 与 Post Processing 长期重构方案

## 1. 结论

`leisure_engine` 的 RenderGraph 已经具备稳定排序、基础资源状态转换、transient
allocation/aliasing 和 pass profiling，但当前 API 仍以 renderer handle 和注册顺序为核心；
PostProcessing 也仍自行持有 scene color/depth 和 ping-pong render texture，并同时负责场景
渲染、效果编排、tone mapping 和 present。

长期目标是把一帧渲染表达为由逻辑资源版本连接的数据流图：

```text
Shadow pipelines
        ↓
Scene pipeline (Forward / Deferred)
        ↓ SceneOutputs
PostProcessPipeline
        ↓ DisplayOutput
Runtime Overlay → Tool UI
        ↓
PresentationPipeline → imported swapchain image
```

RenderGraph 拥有帧内逻辑资源、依赖、生命周期、同步和执行计划。Forward、Deferred、
PostProcess、Overlay 和 Present 只向图中添加可组合的子图，不拥有帧内中间纹理，也不通过
互斥分支接管整帧。

本方案不保留当前 public API 兼容性。迁移时同步更新全部 engine 调用方、tests 和 examples。

## 2. Shader/Material 重构后的边界

完整 Shader/Material 权责、审计结论和完成条件见
[`SHADER_MATERIAL_ARCHITECTURE.md`](SHADER_MATERIAL_ARCHITECTURE.md)。本节只记录与
RenderGraph/PostProcess 直接相交的规则。

当前 Shader/Material 重构建立了正确的场景材质模型：

```text
ShaderHandle
  → MaterialHandle / MaterialInstance
  → Renderer 按 pass 语义、attachment、vertex layout 等解析 PSO variant
```

RenderGraph/PostProcess 应遵守以下边界：

1. 场景 draw 继续提交 `MaterialHandle` 和稀疏 per-draw overrides。RenderGraph 不复制
   Shader pass 选择、材质 schema migration 或 PSO cache。
2. fullscreen、compute、copy、resolve 等技术 pass 不是场景 Material。它们使用内部
   `TechniqueHandle`/`PipelineHandle` 与独立的 `PassParameters`，避免重新形成
   “Material 等于底层 PSO”的旧抽象。
3. `MaterialParameters` 只表示 Shader/Material schema 下的材质值；不能继续作为所有 GPU
   参数、RenderGraph 资源绑定和 pass constants 的通用袋子。
4. Post-process effect 可以由 `.leshader` 或专用 `.leeffect` 资产描述程序与参数 schema，
   但运行时身份是 effect/technique，不是可挂到 MeshRenderer 的 Material。
5. Renderer 的 Shader variant/pipeline cache 继续负责具体附件格式、sample count、vertex
   layout 和 backend compatibility。RenderGraph 只提供编译后的 attachment/usage 上下文。

建议新增：

```cpp
class PassParameters {
public:
    void SetConstant(ParameterId, ...);
    void SetTexture(ParameterId, RGTextureView);
    void SetBuffer(ParameterId, RGBufferView);
};
```

`PassParameters` 中的资源引用必须是 graph-local view；只有执行器在录制 pass 时将其解析成
RHI/renderer resource。外部持久资源也必须先 import，不能直接把 `TextureHandle` 塞进 pass。

## 3. 当前架构问题

### 3.1 RenderGraph 资源没有版本

当前 `ReadTexture(texture)` / `WriteColor(texture)` 依靠同一资源的 last-writer/readers 和 pass
插入顺序建立边。多次写入时无法从 handle 本身判断读取哪个结果，也无法可靠发现
read-before-write、执行 dead-pass elimination 或进行自由调度。

目标采用 SSA 风格资源版本：每次 write 返回新版本，read 消费明确版本。

### 3.2 imported resource 状态契约不完整

除 backbuffer 外，当前编译器把 imported resource 的 initial/final state 推断为首末次使用状态。
跨帧 history、缓存阴影、上传/读回和图外消费者都无法得到正确同步。

Import 必须显式声明 initial/final access；也可由全局 resource-state tracker 提供 initial state，
并在执行后提交 final state。

### 3.3 access 与 subresource 模型过粗

需要支持 sampled/storage、transfer、resolve、vertex/index/indirect/uniform、depth read-only、
shader stages、mip/layer/aspect range，以及未来的 graphics/compute/transfer queue ownership。
上层声明 backend-independent usage，backend compiler 映射到 Vulkan/D3D12/Metal barrier。

### 3.4 编译验证、裁剪和诊断不足

Compile 需要检查未初始化读取、非法 Load、同 pass 冲突访问、格式/usage/attachment 不兼容、
缺失 producer、错误 imported state、无效 present root 等。诊断必须结构化，不能只有 `valid`
和日志字符串。

从 exported resources、present targets 和显式 side-effect pass 反向标记 live nodes，裁掉无人消费
的 pass 和 resource。

### 3.5 builder、compiler、executor 混合

当前 `RenderGraphContext` 同时暴露 pass context、compile result、allocator、barrier 和 profiler
callback。目标拆为：

- `RenderGraphBuilder`：创建/import/export 资源并添加 pass；
- `PassBuilder`：声明当前 pass 的 read/write；
- `RenderGraphCompiler`：验证、裁剪、调度、分配、同步；
- `ExecutableRenderGraph`：不可变编译结果；
- `RenderGraphExecutor`：持有 backend、allocator、profiler；
- `PassContext`：只解析当前 pass 已声明的 view；
- `RenderGraphInspector`：结构化调试与可视化数据。

### 3.6 PostProcessing 接管了整帧

当前 PostProcessing 创建 HDR Scene pass、效果 pass 和最终 present；Deferred 成功时 renderer
直接返回，因此 Deferred 与 PostProcess 无法自然组合。PostProcessing 自行 resize 四张持久纹理，
也绕过了 graph transient lifetime/aliasing。

Scene、Post 和 Present 必须拆成独立 pipeline stage。

### 3.7 Custom effect 模型太窄

一个 fragment module 加 `MaterialParameters` 只能表达单输入、单输出、线性 fullscreen pass。
长期需要多 pass/compute、多输入输出、depth/normals/velocity/history、resolution policy、HDR/LDR
domain、明确插入点、依赖排序和 per-view state。

## 4. RenderGraph v2 目标模型

### 4.1 强类型逻辑资源与版本

```cpp
struct RGTexture { ResourceId resource; Version version; };
struct RGBuffer  { ResourceId resource; Version version; };

graph.AddPass<PassData>(
    "Bloom Extract",
    [&](PassBuilder& b, PassData& d) {
        d.source = b.Read(source, TextureUsage::SampledFragment);
        d.output = b.CreateTexture(BloomExtent(source, 0.5f));
        d.output = b.WriteColor(d.output, DiscardStore());
    },
    [&](const PassData& d, PassContext& ctx) {
        // ctx 只能解析 d 中已声明的 view。
    });
```

同一 pass 若需要 in-place storage read/write，必须使用显式 `ReadWriteStorage`，不能靠重复声明
read/write 猜测意图。

### 4.2 资源描述

`TextureDesc` 至少包含：

- absolute 或 relative extent（相对 viewport、另一资源或 named resolution class）；
- format、dimension、mip policy、array layers、sample count；
- allowed usages；
- clear value；
- debug name 与 memory class。

相对 extent 让 resize 成为 graph/executor 的职责。跨帧 history 由独立
`HistoryResourceRegistry<ViewId>` 管理，并以 imported resource 进入每帧图。

### 4.3 Import、Export 与 Present

```cpp
auto history = graph.ImportTexture(handle, desc, initialAccess, finalAccess);
auto swapchain = graph.ImportSwapchainImage(image, presentAccess);
graph.Export(captureOutput);
presentation.Build(graph, displayColor, swapchain);
```

backbuffer 不再使用特殊 magic texture handle。Present 是独立 pipeline stage 和 graph root，
Tone Mapping 只返回 display-referred image。

### 4.4 编译流程

```text
规范化声明
→ 建立 resource versions 与 producer/consumer
→ 结构化验证
→ 从 Export/Present/SideEffect 反向裁剪
→ 稳定拓扑调度
→ 生命周期与峰值显存分析
→ 物理资源分配/aliasing
→ subresource barrier 与 queue schedule
→ 可选 render-pass merging
→ ExecutableRenderGraph
```

### 4.5 Diagnostics 与 Inspector

`GraphDiagnostic` 包含 severity、stable code、pass、resource/version 和 message。Inspector 输出：

- active/cull passes；
- producer/consumer 边；
- logical-to-physical allocation 和 alias group；
- peak transient memory；
- subresource states/barriers；
- CPU/GPU timing；
- JSON/GraphViz dump 与纹理预览所需元数据。

## 5. Frame Pipeline 契约

```cpp
struct SceneOutputs {
    RGTexture color_hdr;
    RGTexture depth;
    std::optional<RGTexture> normals;
    std::optional<RGTexture> velocity;
};

struct DisplayOutput {
    RGTexture color;
    ColorEncoding encoding;
};
```

- Forward 和 Deferred 都实现 `BuildScenePipeline()` 并返回 `SceneOutputs`。
- PostProcessPipeline 消费 `SceneOutputs`，返回 `DisplayOutput`。
- Overlay/UI 明确声明在 HDR、tone-map 后或 present 前的合成 domain。
- PresentationPipeline 验证 encoding/format，完成 output transform、copy/draw 和 present。
- RenderTexture、editor viewport、split screen、截图与多相机使用相同契约，不需要 PostProcessing
  特判 backbuffer。

## 6. PostProcessPipeline

```cpp
class IPostProcessEffect {
public:
    virtual EffectRequirements Requirements() const = 0;
    virtual RGTexture Build(RenderGraphBuilder&, const PostProcessInputs&,
                            RGTexture source, EffectBuildContext&) = 0;
};
```

效果声明：

- domain/insertion point：HDR、BeforeToneMap、ToneMap、AfterToneMap、BeforeUI；
- required scene inputs；
- input/output color encoding；
- resolution/mip policy；
- graphics/compute capability；
- temporal history policy；
- before/after dependencies 和 stable effect id；
- per-view settings 与参数 schema。

Bloom 自己构建 downsample mip pyramid、逐级 blur/upsample 和 composite 子图，不由中央类硬编码
ping/pong。ToneMap、Vignette、ColorGrading、FXAA/TAA 等分别实现 effect。Custom effect 使用相同
接口，既可由代码实现，也可由 effect asset 实例化。

## 7. 迁移阶段与完成条件

### 阶段 A：帧内资源归图管理

- PostProcessing 的 scene color/depth、bloom 和中间输出改为 transient graph textures；
- execute callback 只解析声明过的 graph resource；
- 删除 PostProcessing 的 texture create/resize/destroy；
- tests 覆盖实际 transient allocation、resolve、aliasing 和 resize-independent build。

### 阶段 B：RenderGraph v2 核心

- 引入强类型 resource/version/view；
- builder/compiler/executor 分层；
- imported initial/final access；
- structured diagnostics、export/side-effect 和 pass culling；
- 完整 texture/buffer usage 的第一版；
- 将所有 engine RenderGraph 调用方和 tests 迁移，删除旧 API。

### 阶段 C：拆分 Frame Pipeline

- Forward/Deferred 返回统一 `SceneOutputs`；
- PostProcess 不再创建 scene pass；
- ToneMap 与 Present 分离；
- Overlay/ToolUI 通过显示输出链组合；
- 删除 renderer 中 Deferred/PostProcess/Fallback 的互斥早退。

### 阶段 D：效果系统

- `PassParameters` 替代技术 pass 中的 `MaterialParameters`；
- built-in effects 组件化；
- custom effect 使用稳定 id、domain、requirements 和 effect asset；
- Bloom mip pyramid；
- history registry 支持 temporal effects。

### 阶段 E：examples 与成熟度

- 全部 examples 使用新 API，不保留 adapter；
- `post_processing` 展示自定义 effect、HDR/LDR 插入点和动态开关；
- `deferred_rendering` 同时启用 post-process；
- `render_texture`/`split_screen` 展示非 swapchain 输出；
- 增加 compile diagnostics、culling、subresource、history 和多输出测试；
- 完成 Vulkan validation smoke test、全量构建和 shader artifact/schema 检查。

只有以上阶段完成且旧 RenderGraph/PostProcessing public API 与调用方全部删除，才视为本重构完成。

## 8. 当前实施状态

已完成：

- Forward 与 Deferred 统一返回 `SceneRenderGraphOutputs`；
- PostProcessing 消费场景输出并返回 `DisplayRenderGraphOutput`；
- Tone Mapping 与 renderer-owned Presentation pass 分离；
- Forward HDR、Deferred GBuffer/lighting、PostProcess 中间图像均使用 transient graph texture；
- Deferred 与 PostProcessing 可组合，`deferred_rendering` example 已迁移验证；
- imported texture/buffer 使用显式 initial/final state contract；
- transient texture/buffer handle 包含 SSA-style content version，write 返回新版本；
- typed `AddPass<PassData>` 在 setup/execute 间共享不可变 pass data，主要 Frame Pipeline 已迁移；
- stale-version write 会产生结构化 compile error；
- Backbuffer、`ExportTexture/ExportBuffer` 和 `SetSideEffect` 构成明确 graph roots；
- compiler 从 roots 反向保留 producer chain，并在 compile result/DebugDump 报告 culled passes；
- legacy pre-render、GPU particle update 和 compute validation 已显式声明 side effect；
- public `SetupCallback/ExecuteCallback` 与旧 type-erased `AddPass` 已删除；无数据 pass 和
  `AddPass<PassData>` 均由模板在 setup 阶段构建；
- access 名称已明确为 Sampled/Storage/Attachment/Transfer 及 Uniform/Vertex/Index/Indirect；
- graph texture description 已包含 mip/layer allocation；sampled read 返回带 version、access、
  mip/layer/aspect range 的 `RenderGraphTextureView`，PostProcess fullscreen 链已端到端迁移；
- 编译器验证 texture view range/aspect，并把 range 保留到 transition/barrier；RHI texture state
  已按 layer+mip 跟踪，Vulkan/Metal barrier 消费 mip/layer range，Vulkan 同时使用 view aspect；
- storage buffer read 返回带 version/access/byte range 的 `RenderGraphBufferView`；编译器拒绝
  越界 range，barrier plan 与 Vulkan/Metal RHI barrier 均消费精确 offset/size，GPU particle
  compute 已声明实际参数、状态和 instance buffer 范围；
- transient `WriteColor/WriteDepth/WriteStorageBuffer` 返回 typed write view；Forward/Deferred
  scene outputs、GBuffer、PostProcess 和 Present 全链传递 view，不再把 attachment 输出降级成裸
  version handle；
- `ImportTexture/ImportBuffer` 返回 strong imported view；同一 read/write/resolve API 同时支持
  graph-local version 与显式 imported resource，history registry 已不向 effect 构图层暴露裸
  renderer handle；
- `PassParameters` 直接存储 graph texture/buffer view；PostProcess setup 从参数声明依赖，execute
  阶段才解析为 renderer handle，已删除独立 `graph_textures` 旁路参数；`MaterialParameters` 不具备
  graph-view setter，继续只保存持久材质资源；
- Bloom extract/blur 使用低分辨率描述，composite 明确回到全分辨率 HDR；custom/vignette 不再
  复用 bloom-size ping/pong，所有中间输出由 graph transient allocator/aliasing 处理；
- shader 参数存储已抽成 `ShaderParameterBlock`，场景材质使用 `MaterialParameters`，fullscreen、
  compute、depth/shadow、Deferred lighting 与 PostProcess 技术路径使用独立的 `PassParameters`；
- custom post process 已从 fragment+参数数组替换为拥有显式 initialize/cleanup/build 生命周期的
  `IPostProcessEffect` node；node 声明 stable id、HDR/BeforeToneMap/AfterToneMap domain 与
  before/after 依赖，使用稳定拓扑排序，缺失依赖和 cycle 会失败；
- `FullscreenPostProcessEffect` 提供单 pass node，`post_processing` example 已迁移到
  `AddEffect(std::unique_ptr<IPostProcessEffect>)`；
- Bloom、Vignette、ToneMap 均为内建 `IPostProcessEffect` node；新增独立 `ToneMap` domain，统一
  调度顺序为 HDR → BeforeToneMap → ToneMap → AfterToneMap。Bloom node 自己构建 extract、双向
  blur 与 full-resolution composite 子图，中央 PostProcessing 不再包含效果特判；
- Bloom 默认构建可配置的多级 pyramid：bright extract 后逐级缩小并执行 separable blur，再从
  最小层反向 upsample/composite，最终合成回全分辨率 HDR；每一级都是独立 graph transient，
  尺寸链、1x1 截止和空输入均有测试；
- 新增版本化 `.lepostprocess` stack asset，序列化 Bloom/Vignette/ToneMap 设置，以及 custom
  fullscreen effect 的 shader、domain、before/after 依赖、enabled 和 typed 参数；加载阶段只
  产生 CPU 描述，应用到已初始化 PostProcessing 时才创建 GPU technique。`post_processing`
  example 已从代码构造 custom effect 迁移为加载 `example_stack.lepostprocess`；
- public `DrawCall::pipeline_override` 与未使用的 particle low-level draw builder 已删除；scene draw
  只经 Material/Shader semantic pass，shadow depth technique 由 pass descriptor 选择普通/instanced
  pipeline，不再污染场景 draw 数据；
- `RenderGraphCompiler` 与 `RenderGraphExecutor` 已成为可独立调用/测试的服务；RenderGraph
  facade 的 Compile/Execute 只做委托，compiler 拥有 validation/culling/schedule/lifetime/barrier/
  alias plan，executor 拥有 runtime allocation/barrier/profiling/pass execution；
- Vulkan runtime smoke test 捕获并修复了通用 mip/layer render texture 创建 D32 image view 时误用
  color aspect 的问题；`post_processing` 以固定 3 帧、截图、自动退出方式运行成功且无 validation
  输出；
- `PostProcessHistoryRegistry` 按 view/effect/slot 管理双缓冲 persistent texture；resize/format
  变化会重建并失效历史，每帧显式 import initial/final state，commit 作为依赖 history write 的
  side-effect graph pass，仅在执行成功后交换 read/write；
- CompileResult 提供结构化 diagnostics；
- 编译器拒绝无效 transient 描述、未知 transient handle、transient read-before-write、未定义
  attachment Load、同 pass 冲突访问、attachment format mismatch 和不可采样 texture read。

完成度审计确认阶段 A-E 已完成，examples/editor 已全部迁移，全量 tests、Vulkan/Metal 构建与
Vulkan 显示冒烟均通过。PassContext/executor services 进一步瘦身与完整 queue ownership model
属于 RenderGraph 下一阶段的多队列演进项，不改变本轮已经落地的资源版本、domain、effect、
history、asset 和 frame-pipeline 边界。
