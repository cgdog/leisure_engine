# Shader API 重构方案

> 本文记录早期 Shader API 重构的历史方案。当前权责、完成状态与后续约束以
> [`SHADER_MATERIAL_ARCHITECTURE.md`](SHADER_MATERIAL_ARCHITECTURE.md) 为准。

## 1. 背景与结论

当前 `MaterialPipelineDesc` 由 vertex/fragment shader 路径、入口点和
`GraphicsPipelineDesc` 组成，`RenderAssetManager::LoadMaterialPipeline` 最终直接
返回 `PipelineHandle`。因此它并不是 Unity 意义上的 Shader API，而是一个位于资源层的
graphics pipeline（PSO）创建快捷方式。

这个设计存在三个问题：

1. `MaterialPipeline` 容易与 render pipeline（Forward、Deferred、RenderGraph）混淆。
2. `Material` 直接持有 `PipelineHandle`，把材质资产绑定到了某个底层 PSO，而 PSO 实际还受
   render pass、附件格式、vertex layout、shader variant 等条件影响。
3. shader 组合、固定渲染状态、参数反射和 pipeline 缓存没有形成一个稳定的高层资源概念。

建议引入引擎级 `Shader` 资源替代 `MaterialPipeline`。对游戏和编辑器公开的关系为：

```text
Shader（程序、Pass、固定状态、参数声明）
  └── Material（引用 Shader，保存参数值、纹理和 keyword）
        └── Renderer 根据绘制上下文解析 Shader Pass
              └── 内部创建/复用 GraphicsPipeline variant
```

公开层不再把 graphics pipeline 当作材质身份。`PipelineHandle`、
`GraphicsPipelineDesc` 和 `CreateGraphicsPipeline` 保留给 renderer、RenderGraph 高级扩展和
RHI 内部，不再作为普通材质 API。

### 当前实现进度

已完成：

- 单 stage 已使用 `ShaderModuleHandle`，高层资源使用独立 `ShaderHandle`。
- `Material`、`MeshRenderer`、glTF 和普通 `DrawCall` 已改为引用 Shader；`SceneNode`
  只负责层级与组件所有权，不保存材质或 Shader facade。
- 原低层 `DrawCall::pipeline_override` 曾作为迁移过渡，现已删除；技术绘制由明确的 pass
  descriptor/technique 路径表达。
- Renderer 已支持按 pass type/name 解析 Shader pass，Deferred 使用 `GBuffer` pass。
- `MaterialPipelineDesc`、`LoadMaterialPipeline` 和场景层 Pipeline API 已删除。
- `.leshader` JSON loader 已实现严格 schema、properties、keywords、显式 `frame_inputs`、
  逻辑相对 stage 引用、mount 越界检查和结构化诊断；固定管线状态属于 Material。
- `RenderAssetManager::LoadShader` 已接入逻辑资源缓存，首批内建 Shader 已资产化。
- Shader 创建会校验声明 property 与所有 Pass 的 Slang reflection；绘制前会校验 Material
  参数名称、类型和纹理类别。
- Slang `#include` 会递归解析并限制在 stage 的逻辑 mount 内；绝对路径、逻辑 URI、宏展开
  include、缺失文件和 symlink/`..` 越界都会在 reflection/编译前被拒绝。
- 离线 SPIR-V manifest schema 2 记录每个 stage 的递归 include 路径、大小和 SHA-256，依赖
  变化但 artifact 未重编译时 CI 会失败。
- `Material` 已保存规范化 keyword 集合并随 `DrawCall` 传递；Renderer 会校验 keyword 声明，
  将 keyword 作为 Slang define 参与反射、artifact cache 和 Shader Pass variant key。
- Shader 创建阶段不再创建 GPU pipeline；Pass module 和 PSO 在对应 keyword 组合首次实际使用时
  惰性创建，并由 Shader 统一持有和销毁。
- 高层 Shader Pass 的 PSO cache 已将 color format、color attachment count 和 depth presence
  纳入同一 resolver；不同渲染阶段不再先解析默认 PSO、再隐式改写 native pipeline。
- Renderer 强制加载内建 `Builtin/Error` Shader；无效 Shader handle、缺少可见颜色 Pass、variant
  创建失败和 Material 接口错误会输出去重诊断，并在 Forward/GBuffer 路径绘制洋红棋盘回退。
- Shader 支持稳定 handle 的版本化原位重载；成功后版本号递增，失败保留旧描述和 variants。
  被替换的 GPU modules/pipelines 会等待重载时已存在的所有 frame-slot fence 完成后再销毁。
  `RenderAssetManager::ReloadShader` 已提供逻辑 `.leshader` 资源的显式重载入口。
- 可选的开发期自动重载会对 `.leshader`、stage 和递归 include 记录 size、mtime 与内容 hash，
  在 fence 后的帧边界按 poll interval 检查；变化连续稳定超过 debounce 后才提交。Editor 默认开启，
  普通运行时通过 `EngineConfig::enable_shader_hot_reload` 显式选择，发布默认关闭。
- Vulkan 的初始 Shader 版本继续使用离线 SPIR-V；重载版本首次解析 variant 时会强制重新调用
  Slang 编译到 artifact cache，确保源文件/include 修改真正进入 GPU module，而不是误用旧 `.spv`。
- `ShaderReloadStatus` 暴露稳定 handle/version、依赖列表、Pending/Reloaded/Failed 状态、成功/失败
  计数和最近诊断；Editor 将 `.leshader` 显示为 Shader、`.slang` 显示为 Shader Source，并提供
  状态详情与手动 Reload Shader 操作。
- Material/DrawCall 记录其创作时的 Shader version。声明了 properties 的 Shader 会在绘制快照上
  执行确定性 schema 迁移：同名同类型值和 buffers 保留，新增属性补默认值，类型变化重置默认，
  已删除属性清理，并按旧/新 version 输出一次迁移摘要。空 properties 仍表示开放参数集合。
- Renderer 已提供稳定 `MaterialHandle` 资源表和 Create/Update/Get/Destroy API；资源化 Material
  在 Shader 原位重载时持久执行同一 schema 迁移并清理失效 keywords。MeshRenderer/SceneNode 和
  DrawCall 已能提交 MaterialHandle，Renderer 在录制绘制前解析共享资源并叠加 per-draw overrides。
- `MaterialInstance` 以 parent MaterialHandle 加稀疏 parameters、enabled keywords 和 disabled keywords
  表达；任意层级实例使用同一 MaterialHandle 提交并递归解析，拒绝缺失 parent、循环依赖、错误类型
  和未声明 keyword。Shader reload 会迁移稀疏 overrides，但不会把父级默认值复制进实例。
- 普通 Scene 提交已只接受 renderer-owned `MaterialHandle`；`MeshRenderer` 不再保存值对象
  `Material`，逐节点/逐 submesh 的动态数据统一写入稀疏 overrides。
- Engine 内建与 examples 的 graphics Shader 组合均已资产化为 `.leshader`；引擎只分发
  `engine/shaders` 中真正的内建资源，示例专用 Shader 位于对应 `examples/*/assets`，可复用的
  示例资源位于 `examples/common/assets`，并只发布到 `resources/game`。固定管线状态由 Material
  明确持有；折射通过 `frame_inputs: ["scene_color"]` 声明帧资源需求，不依赖 Shader 名称约定。
- `RenderAssetManager` 已删除裸 vertex/fragment stage-pair `CreateShader`、临时值对象
  `CreateMaterial` 等便捷接口；普通游戏层只通过逻辑资源路径加载 Shader 并创建 MaterialHandle。
- 内建 Shader schema 回归测试逐一编译引擎级 `.leshader` 并核对 properties 与 Slang
  reflection；示例 Shader 由 `leisure_example_assets` 分别编译 SPIR-V/DXIL，并通过示例 smoke 验证。
- Shader pass 与低层 pipeline variant 现统一使用结构化 `PipelineVariantKey`；key 显式包含 color/depth
  attachments、vertex bindings/attributes、sample count 和 backend compatibility bits。默认值会在进入
  全局 PSO cache 前规范化，Vulkan/Metal pipeline 创建也实际消费 sample count。

当前方案中的核心架构项已实现；后续扩展（更多 vertex layouts、MSAA render target、额外 pass
语义）建立在同一 variant key 上，不再要求改变 Shader/Material 的公开身份模型。

## 2. 参考模型

整体更接近 Unity：

- `Shader` 定义可执行程序、Pass、渲染状态和可暴露属性。
- `Material` 引用 `Shader` 并保存属性值。
- 一个 Shader 可以提供 Forward、ShadowCaster、DepthOnly、GBuffer 等 Pass。
- Renderer 根据当前渲染阶段选择 Pass，并在内部解析为具体 pipeline。

内部实现借鉴 Unreal 的思路：Shader 本身不是唯一 PSO；编译后的 shader variant 与 pipeline
variant 按稳定 key 缓存。首版不引入 Unreal Material Graph、复杂 permutation domain 或自动生成
HLSL/Slang，避免一次重构跨度过大。

## 3. 命名与层次

### 3.1 高层资源

- `Shader`：面向材质的 shader 资源，包含一个或多个 pass。
- `ShaderHandle`：指向高层 `Shader` 资源的稳定句柄。
- `ShaderDesc`：从代码创建 Shader 时使用的描述。
- `ShaderPassDesc`：单个 pass 的 stage、入口点、固定状态和 tag。
- `ShaderPassType`：`Forward`、`ShadowCaster`、`DepthOnly`、`GBuffer`、`Overlay`、
  `Custom` 等语义。
- `Material`：保存 `ShaderHandle` 和该 shader 的参数值。

### 3.2 底层渲染对象

当前 `ShaderHandle` 实际表示单个 RHI shader stage。引入高层 Shader 后不能继续复用这个名字。
建议分阶段将底层对象改名为：

- `ShaderModuleHandle`：单个 vertex/fragment/compute 编译模块。
- `GraphicsPipelineHandle` 或内部 `PipelineHandle`：具体 PSO。
- `GraphicsPipelineDesc`：继续保留在低层 renderer/RHI API。

Compute shader 暂不强行套入材质 Shader。首版继续使用 `ComputePipelineHandle` 或现有低层
compute API，之后可单独设计 `ComputeShader` 资源。

## 4. 核心对象设计

以下接口是概念草案，不是最终代码签名。

```cpp
enum class ShaderPassType {
    Forward,
    ShadowCaster,
    DepthOnly,
    GBuffer,
    Overlay,
    Custom,
};

struct ShaderStageSource {
    std::string path;
    std::string entry_point = "main";
};

struct RenderState {
    Topology topology = Topology::TriangleList;
    CullMode cull = CullMode::Back;
    PolygonMode polygon_mode = PolygonMode::Fill;
    DepthState depth;
    BlendState blend;
    ColorWriteMask color_write_mask = ColorWriteMask::RGBA;
};

struct ShaderPassDesc {
    std::string name;
    ShaderPassType type = ShaderPassType::Forward;
    ShaderStageSource vertex;
    ShaderStageSource fragment;
};

struct ShaderDesc {
    std::string name;
    std::vector<ShaderPassDesc> passes;
};
```

`RenderState` 由 `Material`（或其 `MaterialInstance` override）拥有。Shader pass 只描述
GPU 程序和 pass 语义，不声明 topology、polygon mode、cull、depth、blend 或 render queue。
因此同一 Shader 可以被多个 Material 用于 opaque/transparent、solid/wireframe 等不同状态。
以下内容同样不进入 Shader 资产：

- color/depth attachment 的实际格式和数量；
- swapchain 格式；
- render pass / dynamic rendering 兼容信息；
- 由 mesh 决定的 vertex layout；
- viewport、scissor 等每次绘制动态状态；
- camera、object、light、time 等每帧数据。

Renderer 使用 Shader 程序变体、Material `RenderState` 和渲染上下文共同组成 pipeline
variant key。没有 depth attachment 时由渲染上下文强制关闭深度测试和写入。

### 4.1 Shader 资源内容

`Shader` 加载完成后应保存：

- pass 列表与 pass name/type 索引；
- 每个 stage 的编译模块；
- 合并后的参数/纹理/descriptor 反射布局；
- 固定渲染状态；
- 支持的 keyword/variant 声明；
- 加载和编译诊断信息；
- shader 源依赖和版本号，供未来热重载使用。

`Material` 不复制反射布局，只通过 `ShaderHandle` 查询。Shader 被重载后，Material 可依据属性名
重新校验已有值。

### 4.2 Material

目标接口：

```cpp
Material material = render_assets->CreateMaterial(shader, "Stone");
material.SetVector4("baseColorFactor", color);
material.SetFloat("roughnessFactor", 0.7f);
material.SetTexture("albedoTexture", texture);
material.EnableKeyword("USE_NORMAL_MAP");
```

关键变化：

- `Material::SetPipeline/GetPipeline` 改为 `SetShader/GetShader`。
- Material 的有效性由 Shader 是否有效、参数是否兼容决定，不由某个 PSO 是否已创建决定。
- 参数 setter 应利用 Shader reflection 做类型和名称校验，并给出包含 material/shader/property 的
  明确诊断。
- material 参数值仍然不能进入 pipeline cache key；只有会改变编译结果的 keyword 才进入
  shader variant key。

`MaterialInstance` 可作为后续阶段加入，用父 Material + override 降低复制成本；不是本次替换的
前置条件。

## 5. Shader 资产格式

建议使用独立声明文件 `.leshader`，而不是从文件名约定隐式拼接 vertex/fragment shader。
`.leshader` 本身和运行时引用的所有资源都使用 `ResourceLocator` 的逻辑标识：

```text
engine://shaders/pbr.leshader
game://shaders/water.leshader
```

Shader 资源保存逻辑标识作为可序列化身份。加载器解析后生成规范身份
`<scheme>://<normalized-relative-path>`；物理路径只允许用于文件 I/O、诊断、文件时间戳和磁盘
缓存，不能进入 Material、场景或其他可移植资产。这样同一个文件的词法别名不会产生两个
Shader 资源缓存项。

声明示例：

```json
{
  "name": "Builtin/PBR",
  "properties": {
    "baseColorFactor": { "type": "vector4", "default": [1, 1, 1, 1] },
    "roughnessFactor": { "type": "float", "default": 0.5 },
    "albedoTexture": { "type": "texture2D", "default": "white" }
  },
  "keywords": ["USE_ALBEDO_TEXTURE"],
  "passes": [
    {
      "name": "Forward",
      "type": "Forward",
      "vertex": { "source": "./pbr.vert.slang", "entry": "main" },
      "fragment": { "source": "./pbr.frag.slang", "entry": "main" }
    },
    {
      "name": "ShadowCaster",
      "type": "ShadowCaster",
      "vertex": { "source": "./shadow.vert.slang", "entry": "main" }
    }
  ]
}
```

`.leshader` 采用 JSON，并复用引擎现有 serialization JSON 基础设施，不引入 YAML 依赖，也不
创建 ShaderLab 式新语言。Slang 继续作为 stage 源语言，`.leshader` 只负责组合和元数据。

stage source 可以写完整逻辑标识，也可以写 `./` 相对引用。相对引用必须继承 `.leshader` 的
scheme，并相对其逻辑目录归一化；归一化结果仍须通过 `ResourceLocator` 做 mount 边界检查。
禁止相对当前工作目录、相对可执行文件或直接拼接物理路径。Shader include 也应使用同一套
mount-aware include resolver；不能由 Slang 编译器自行搜索任意工作目录。

资源错误在 Shader 层统一报告：声明文件不存在、stage 不存在、越过 mount、JSON schema
错误、编译错误和 reflection 不一致分别使用稳定错误类别，并附带逻辑标识与物理候选路径。

属性声明的建议规则：

- 显式 `properties` 是编辑器显示名、默认值、范围和序列化的权威来源。
- shader reflection 是绑定位置和二进制布局的权威来源。
- 加载时校验声明与 reflection，一致后生成 `ShaderPropertyLayout`。
- 内建 frame/object 参数不出现在 material properties 中，通过明确的 descriptor set/binding
  约定识别。

## 6. Renderer 解析与缓存

普通绘制提交的数据从 `PipelineHandle` 改为 `Material`/`MaterialHandle`，或至少提交
`ShaderHandle + MaterialParameters`。Renderer 在 render pass 中执行：

1. 根据当前阶段选择 `ShaderPassType`；例如主 Forward pass 选择 `Forward`，阴影 pass 选择
   `ShadowCaster`。
2. 根据 Material keyword 得到 `ShaderVariantKey`，获取或编译 shader modules。
3. 根据 pass 固定状态与当前绘制上下文生成 `PipelineVariantKey`。
4. 获取或创建具体 graphics pipeline。
5. 按 Shader reflection 绑定 material、frame、object 和 scene 数据。

建议 key 分两层：

```text
ShaderVariantKey = ShaderId + ShaderVersion + PassId + SortedKeywords

PipelineVariantKey = ShaderVariantKey
                   + VertexLayout
                   + ColorAttachmentFormats
                   + ColorAttachmentCount
                   + DepthAttachmentFormat
                   + SampleCount
                   + PassFixedState
                   + BackendRelevantCompatibilityBits
```

当前 renderer 已有 render-target format variant 机制，可迁入新的 resolver，而不是删除重写。
外层 `RenderAssetManager::pipelines_` 缓存应消失；Shader 资源缓存和 Renderer pipeline variant
缓存分别承担清晰职责。

## 7. Pass 选择与回退

不同 render pipeline 通过语义而非 pipeline handle 找 pass：

- Forward renderer：`Forward`
- Deferred geometry pass：`GBuffer`
- CSM/local shadow：`ShadowCaster`
- depth prepass：`DepthOnly`
- runtime overlay：`Overlay`

建议首版回退策略：

- 找不到 `DepthOnly` 时，可在满足条件时使用 `ShadowCaster`。
- 找不到 `ShadowCaster` 时，使用引擎内建 depth-only fallback shader；不能静默使用 Forward
  fragment pass。
- 找不到当前主渲染路径需要的 `Forward` 或 `GBuffer` 时，使用 error shader 并记录一次诊断。
- pass 选择失败必须可在 ToolUI/editor 中查看，避免只显示为“物体不见了”。

Shader 不决定整个 render pipeline。Forward/Deferred/RenderGraph 仍由 Engine/Renderer 管理；
Shader 只声明自己在这些渲染阶段可提供哪些 pass。

## 8. 公开 API 目标形态

资源加载：

```cpp
ShaderHandle shader =
    render_assets->LoadShader("engine://shaders/pbr.leshader");
Material material = render_assets->CreateMaterial(shader, "Outpost");

ModelLoadOptions options;
options.material_shader = shader;
auto model = engine.LoadModel("game://models/outpost.glb", options);
```

代码创建接口只保留给测试、引擎内部生成 shader 和低层工具，不作为普通游戏示例的推荐路径：

```cpp
ShaderHandle shader = render_assets->CreateShader({
    .name = "Example/Wireframe",
    .passes = {{
        .type = ShaderPassType::Forward,
        .vertex = {"game://shaders/simple.vert.slang"},
        .fragment = {"game://shaders/simple.frag.slang"},
    }},
});
Material wireframe;
wireframe.SetShader(shader);
wireframe.GetRenderState().polygon_mode = PolygonMode::Line;
```

高级低层接口仍可存在，但名称要明确：

```cpp
GraphicsPipelineHandle pipeline =
    renderer->CreateGraphicsPipeline(low_level_desc);
```

它服务于自定义 RenderGraph pass、后处理、内部 shadow helper 等，不称为 MaterialPipeline，
也不作为普通 Material 的引用目标。

## 9. 迁移方案

### 阶段 A：切开底层 Shader Module 与高层 Shader 语义

- 将现有单 stage `ShaderHandle`、`INVALID_SHADER`、`LoadShader` 改名为
  `ShaderModuleHandle`、`INVALID_SHADER_MODULE`、`LoadShaderModule`，不保留旧别名。
- 新增高层 `Shader`、`ShaderDesc`、`ShaderPassDesc` 和 shader resource cache。
- 首版只要求一个 `Forward` pass；内部仍由现有 `CreateGraphicsPipeline` 创建 PSO。
- 增加 `LoadShaderAsset/CreateShader/CreateMaterial(ShaderHandle)`。

### 阶段 B：Material 改为引用 Shader

- `Material` 保存 `ShaderHandle`，移除公开 pipeline getter/setter。
- `MeshRenderer` 和不可变 `RenderFrameData` 传递 material/shader 身份，不再把材质提前压成
  pipeline handle。
- Renderer 新增 `ResolveGraphicsPipeline(shader, pass, material_state, context)`。
- 将现有 attachment-format variants 并入 resolver。

### 阶段 C：迁移调用点

- 将 examples、editor、glTF 加载、terrain、particles、skybox 从
  `LoadMaterialPipeline` 迁到 Shader API。
- 常见 built-in shader 建立 `.leshader` 资产。
- wireframe、transparent 等仅固定状态不同的效果共享 Shader，由 Material 的 `RenderState`
  控制；只有程序代码确实不同的 refraction 等效果才使用不同 Shader。
- 后处理和特殊 RenderGraph pass 可暂留低层 pipeline API，之后按收益决定是否也采用 Shader。

### 阶段 D：多 Pass 与资产化

- 接入 `ShadowCaster`、`DepthOnly`、`GBuffer`。
- 增加属性默认值、编辑器 inspector、错误 shader 和诊断 UI。
- 增加 keyword variant 缓存和可选的热重载。

### 阶段 E：删除兼容层

- 删除 `MaterialPipelineDesc` 和 `LoadMaterialPipeline`。
- `LoadPipeline` 只作为明确命名的低层 API 保留或移到 Renderer。
- 更新 README 和示例，确保普通游戏代码不再出现 `PipelineHandle`。

本重构不提供 deprecated adapter，不保留旧 `MaterialPipelineDesc`、旧函数重载或旧 handle
别名。每个阶段都允许仓库内调用点同步迁移，以最终 API 的边界为准。

## 10. 首版范围与非目标

首版必须完成：

- 高层 Shader 资源与 handle；
- 单/多 pass 数据模型，至少真正使用 `Forward`；
- Material 引用 Shader；
- 固定状态与 render-target/vertex-layout variant 分离；
- reflection 合并与参数校验；
- error shader 和可定位的加载/解析诊断；
- examples/editor/glTF 主路径迁移。

首版不做：

- Material Graph；
- ShaderLab 类完整语言；
- 自动跨后端翻译体系；
- Unreal 级 permutation framework；
- 自动热重载；
- MaterialInstance 层级；
- 将 compute、ray tracing 强行统一进 Material Shader。

## 11. 需要锁定的设计决策

建议按以下结论推进：

1. 高层名称使用 `Shader`，底层单 stage 改称 `ShaderModule`。
2. Material 引用 Shader，不引用 Pipeline。
3. Shader 拥有 pass 和固定渲染状态，但不拥有 render-target 格式和 vertex layout。
4. `.leshader` 使用数据声明 + Slang 源文件，不在首版创建新 shader 编程语言。
5. 普通 scene API 隐藏 `PipelineHandle`；高级 RenderGraph API继续允许低层 pipeline。
6. 首版先完成行为等价迁移，再增加 keywords、热重载和 MaterialInstance。

这个边界能消除 `MaterialPipeline` 的命名歧义，同时保持 Vulkan PSO 的真实约束：用户操作的是
Shader 和 Material，Renderer 仍然可以在内部按渲染目标与 mesh 条件创建精确的 pipeline variant。
