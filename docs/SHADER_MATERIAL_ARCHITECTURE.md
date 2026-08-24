# Shader 与 Material 长期架构

## 1. 结论

当前重构的主方向正确：`Shader` 描述可选语义 pass 和材质 schema，`Material` 保存 Shader
身份、关键字、固定管线状态和参数，`MaterialInstance` 只保存父级及稀疏覆盖，Renderer 根据实际
render target、vertex layout 和 pass 语义延迟解析 PSO。Shader、Material 和具体 GPU pipeline
不再是一一对应关系。

本方案不承诺旧 public API 兼容性。最终目标是让场景材质、技术 pass 和 RenderGraph 资源绑定
具有不同类型，禁止通过约定或 magic handle 混用。

## 2. 权责边界

### Shader asset

`.leshader` 是面向场景材质的不可变程序资产，声明：

- 稳定 Shader 身份和版本；
- Material 可编辑属性及默认值；
- 合法静态关键字；
- Forward、GBuffer、ShadowCaster、DepthOnly 等语义 pass；
- 每个 pass 的 stage source 和 entry point；
- 需要 Renderer 准备的显式帧输入，例如
  `frame_inputs: ["scene_color", "scene_depth"]`。`scene_color` 提供 opaque
  color copy；`composited_scene_color` 则让同一 `gSceneColor` 读取低优先级透明层已合成
  颜色的 transient snapshot；`scene_depth` 提供独立 `R32_SFLOAT` opaque depth
  snapshot。只声明实际需要的输入，Renderer 才会插入对应 snapshot pass。同一透明
  优先级不得同时出现两种 color 语义，否则 Renderer fail closed，避免同一稳定距离
  序列中的绑定含义漂移。

Shader 不保存每个对象的值，不暴露 backend PSO，也不负责一帧内资源生命周期。
Renderer 必须按 `frame_inputs` 语义准备帧资源，不能用 Shader 显示名称推断特殊行为。

### Material 与 MaterialInstance

`Material` 是可序列化的场景资源，保存 `ShaderHandle`、schema-conformant 参数、规范化关键字、
固定功能 `RenderState` 与透明层 `transparent_priority`。较小 priority 先合成，同组继续按距离
由远到近并以提交序稳定；`MaterialInstance` 可稀疏覆盖该 priority。实例是父链上的稀疏差量；
解析后必须得到普通 Material 快照，循环父链、未知关键字和 schema 类型错误必须在进入 draw
队列前失败或确定性迁移。

材质参数只允许引用持久 renderer resource。RenderGraph transient resource 不能进入 Material，
否则材质寿命会错误地跨越 graph-local 资源寿命。

### Technique 与 PassParameters

Fullscreen、compute、copy、resolve、lighting composite 和 presentation 是技术 pass，不是场景
Material。它们使用强类型 `TechniqueHandle` 和 `PassParameters`；底层
`PipelineHandle` 只保留给 renderer extension 与后端实现。
`MaterialParameters` 与 `PassParameters` 是不同类型，共享的只有底层 `ShaderParameterBlock`
存储和绑定实现。

`PassParameters` 的 texture/buffer 值已使用强类型 RenderGraph view；setup 声明依赖，只有
execute callback 能解析成 renderer handle。技术 pass 不再把 transient handle 临时塞进普通
Material 参数。

### Pipeline/PSO cache

具体 PSO 是 Renderer 内部缓存结果：

```text
Shader pass + normalized keywords + RenderState
+ attachment formats/sample count
+ vertex layout/backend compatibility
→ PipelineVariantKey → backend PSO
```

应用和 SceneNode 不保存由这一组合推导出的 pipeline。原 `DrawCall::pipeline_override` 已删除；
场景 draw 始终从 Material + Shader semantic pass 解析 pipeline。Shadow depth 等技术绘制由
pass descriptor 显式传 technique pipeline，并可为 instanced vertex layout 提供独立 variant，
不会把技术 pipeline 写回场景 DrawCall。

## 3. 反射与参数 schema

`ShaderLayout::descriptor_bindings` 是 descriptor 反射的唯一事实来源。采样纹理是
`descriptor_type == CombinedImageSampler` 的 descriptor，不再维护第二份 `texture_bindings`。

Material schema 来自 `.leshader` 的 property declarations，stage reflection 用于验证 property
布局与创建 backend binding layout。两者不是同一概念：未声明为材质属性的 renderer-owned
builtin、frame/view 数据和技术资源不能被编辑器当作材质字段。

字符串参数名现在会在资源加载/反射阶段编译成稳定的 64-bit `ParameterId`，Shader property、
descriptor binding 和参数块都保存预解析 ID。renderer 的 push-constant、texture/buffer descriptor
绑定以及材质 hash/equality 使用 ID 热路径；名称仅作为资产、序列化和诊断数据保留。创建
Shader 时会拒绝同一 schema 内的 ID 冲突。所有 examples 的静态参数调用已经使用强制编译期
`ParameterId::Literal(...)`。`Material`/`MaterialInstance` 的正常 public setter 只接受
`ParameterId`，因此字符串不能意外回到游戏热路径；只有反射、glTF 属性和其他真正动态的
资源名称使用带明确意图的 `Set*Dynamic`。底层无 schema 的 `ShaderParameterBlock` 仍允许
字符串，以服务资产迁移和诊断。

参数块不持有指向 Shader registry 内部 layout 的裸指针：reload 或 registry rehash 会让这种
设计产生悬空引用。类型由 `SetFloat`/`SetVector4`/`SetTexture` 等 setter 编码，domain 由
`MaterialParameters`/`PassParameters` 类型隔离；Shader schema 的成员和类型合法性在
Create/Update Material 提交边界强制验证。数组参数尚未进入当前 Shader property 模型，未来
引入时必须在 typed schema 和 setter 中同时携带并验证元素类型及长度。

## 4. 生命周期与热重载

- Shader reload 先构建候选资源并完整验证，成功后原子替换；失败保持旧版本可用。
- Material 保存其验证时的 Shader version。版本变化时按名称和类型确定性迁移：保留兼容值、
  补默认值、重置类型变化项、删除不存在项。
- MaterialInstance 只迁移稀疏覆盖，不物化父级默认值。
- PSO cache key 包含 Shader version，旧 PSO 在没有 in-flight frame 引用后回收。
- ResourceManager 负责资产身份和路径，Renderer 只拥有 runtime handle；两者不能各自形成互不
  同步的 Shader/Material registry。

## 5. 当前确认与问题

已确认：

- Shader/Material/MaterialInstance/PSO variant 的基本分层成立；
- Shader reload 具有候选构建、schema migration 和版本更新路径；
- scene draw 能以 `MaterialHandle` 解析语义 pass；
- `MaterialParameters` 与 `PassParameters` 已完成类型分离；
- examples 的场景材质使用 Shader/Material API，底层 pipeline 创建集中在 engine 技术 pass；
- descriptor reflection 已删除 legacy sampled-texture 双数据源。

实现状态：

1. 稳定 `ParameterId`、逐 draw ID 查找、graph-view ID 传播、ParameterId-only Material API、
   typed setter 与提交边界 layout 验证、examples 静态调用点迁移已完成；数组参数在正式加入
   property model 时同步扩展；
2. ~~`PassParameters` 直接保存 RenderGraph texture/buffer view~~：已完成。setup 从参数中的 view
   声明依赖，execute 才解析 renderer handle；Material domain 没有 graph-view setter；
3. ~~引入 Technique 资源，统一 fullscreen/compute 技术程序及其反射验证~~：
   已完成强类型 handle 与统一创建/销毁/提交入口；Technique 资产化属于独立的后续资源系统
   功能，不是本轮 Material/RenderGraph domain 解耦的完成前置条件；
4. ~~从 public `DrawCall` 删除 `pipeline_override`~~：已完成；
5. Shader asset identity/cache 由 `RenderAssetManager` 管理，renderer 只拥有 runtime
   Shader/Material handle registry；Shader reload/destroy 的旧 module 和 PSO 已通过逐 frame-slot
   retirement 延迟销毁；Material/MaterialInstance 本身仅含 CPU 数据，可直接删除；
6. Shader reload 成功/失败、schema migration、父链/循环、关键字规范化、variant key 全维度和
   in-flight frame-slot retirement 均已有测试覆盖。

后续独立演进项包括 Technique 文件资产与热重载、Shader property 数组、离线 variant
prewarm/cache，以及多队列 RenderGraph 调度。这些能力可以建立在本方案的类型和生命周期边界
之上，不需要重新开放字符串 Material API、scene pipeline override 或 graph resource/material
混用。

## 6. 完成条件

- public scene `DrawCall` 无 `PipelineHandle` override；
- Material 无法存入 transient graph resource，Pass 无法误用 Material 参数类型；
- Shader layout 只有一个 descriptor schema 来源；
- 所有 examples 使用 Shader/Material 或 Technique API，不直接拼装场景 PSO；
- reload/migration/instance/variant/lifetime 测试覆盖失败路径；
- RenderGraph/PostProcess 文档中的 strong view、effect node 和 history 模型落地后，技术 pass
  参数与这里定义的 domain 边界一致。
