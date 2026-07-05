# `std::shared_ptr` 使用评审与重构计划

本文档基于 `docs/about_shared_ptr.md` 的结论，针对 `leisure_engine`
当前代码里的 `std::shared_ptr` 使用做一次工程评审，并给出分阶段重构方案。

## 结论

当前 `std::shared_ptr` 的使用不应被视为长期合理的默认模型。它只能在有明确
共享所有权或异步 lifetime pin 语义时保留。Scene、Transform、ResourceManager、
Material/RenderAssetManager、AudioSystem、OverlayUI 这些核心或常用域不应该
继续把共享所有权作为主要 API。

问题不只是“指针解引用会 cache miss”。更准确地说，风险来自：

- 控制块和对象分离导致额外内存与间接访问。
- 拷贝、析构、`weak_ptr::lock()` 会更新引用计数。
- 多线程频繁复制同一个 `shared_ptr` 时，引用计数所在 cache line 会发生
  cache coherence traffic。
- “最后一个 owner 释放”的模型会让资源、GPU 对象和场景对象的销毁时机变得
  不可预测。

`leisure_engine` 已经有大量 handle 型 API，例如 `MeshHandle`、`TextureHandle`、
`PipelineHandle`、`InstanceBufferHandle`。后续应把 CPU 资源、Scene node 和
material/pipeline 关系也逐步收拢到“明确 owner + handle/raw observer”的模型。

本项目当前处于快速迭代期，且没有正式业务接入。因此重构不需要保留
public API 兼容性：旧 API 可以直接删除或改签名，examples、editor 和 tests
作为同一仓库内调用点同步更新。方案优先选择长期正确的所有权模型，不设计
兼容过渡层或迁移窗口。

## 当前分布

重构后，排除 `third_party/`、`build*/` 和文档后，代码内只剩 5 处
`shared_ptr`/`weak_ptr`/`make_shared` token 命中，全部进入显式 allowlist：

- `engine/include/leisure/events/event_bus.h`
  - `EventBus` 的内部 `State` 用 `shared_ptr` 拥有。
  - `EventSubscription` 通过 `weak_ptr` 回到 dispatcher state，使 subscription
    可以安全晚于 `EventBus` 析构。
- `engine/src/serialization/save_system.cpp`
  - `SaveAsync` 捕获 `shared_ptr<std::mutex>`，确保异步写入期间互斥量不会随
    `SaveSystem` 析构而释放。

新增的 `tools/check_shared_ptr_allowlist.py` 会扫描 `engine/include`、
`engine/src`、`examples` 和 `editor`，只允许上述精确命中。后续新增
`std::shared_ptr`/`std::weak_ptr` 必须先说明 owner/lifetime 原因，再扩展
allowlist。

重构前的一次粗略搜索排除 `third_party/`、`build*/` 和文档后，
`shared_ptr`/`weak_ptr`/`make_shared` 主要集中在：

- `engine/include`：约 100 行命中。
- `engine/src`：约 110 行命中。
- `editor/src`、`editor/tests` 和 examples：主要是 Scene/Resource 公共 API 的
  下游使用。

主要类别如下。

### 1. Scene 树

相关文件：

- `engine/include/leisure/scene/scene.h`
- `engine/include/leisure/scene/node.h`
- `engine/src/scene/scene.cpp`
- `engine/src/scene/node.cpp`

现状：

- `Scene` 已经通过 slot pool 拥有 runtime scene nodes；slot 内部是
  `std::unique_ptr<SceneNode>`，并带 generation 与 free list。
- `Scene::root_nodes_` 是 `std::vector<SceneNode*>`。
- `SceneNode::children_` 是 `std::vector<SceneNode*>`。
- `Scene::CreateNode`、`DetachNode`、`SceneNode::DetachChild` 都返回
  `SceneNode*` observer，不再暴露 `shared_ptr<SceneNode>`。
- `SceneNodeHandle` 已经存在，`Scene` 提供 `CreateNodeHandle`、`GetNode`、
  `GetNodeHandle` 和 `IsNodeHandleValid`。
- `Scene::GetRootNodes()` 和 `SceneNode::GetChildren()` 返回
  `std::span<SceneNode* const>`，不再暴露内部 `std::vector` 引用。
- `Scene::ForEachRootNode()` 和 `SceneNode::ForEachChild()` 提供模板 visitor
  遍历入口。

评审：

- Scene hierarchy 已不再因遍历、reparent 或 detach 触发 `shared_ptr` 引用计数
  更新。
- 当前剩余问题主要是部分 API 仍以 `SceneNode*` observer 为主入口。底层已经能用
  generation handle 检测失效，examples 的长期 node 状态也已基本迁移到 handle。
- `GetRootNodes()` / `GetChildren()` 已收敛为 span，但 span 元素仍是 raw node
  observer；长期引用仍应继续迁移到 `SceneNodeHandle`。

目标：

- `Scene` 成为 node 的唯一 owner。
- parent/children 用 `SceneNode*` 或 `SceneNodeHandle` 表达非 owning 关系。
- 外部长期引用使用 generation handle，而不是强持有 node。

### 2. Transform 层级

相关文件：

- `engine/include/leisure/core/transform.h`
- `engine/src/core/transform.cpp`

现状评审：

- 原实现中 `Transform::SetParent` 会构造
  `std::shared_ptr<Transform>(this, [](Transform*) {})`，把非 owning 的 `this`
  伪装成 shared pointer。
- 这没有真正共享所有权，反而让所有权语义更难读。

已执行的第一步：

- `Transform::children_` 已改为 `std::vector<Transform*>`。
- `Transform::AddChild(Transform*)` 成为真实实现。
- 原 `Transform::AddChild(std::shared_ptr<Transform>)` 入口已移除，调用方必须
  显式传入 `Transform*`，避免把非 owning 层级关系误读为共享所有权。
- `Transform::~Transform` 会从父节点摘除自己，并清理子节点的 parent 指针。

后续：

- examples/tests 中仍可用 `shared_ptr<Transform>` 管理独立 Transform 生命周期，
  但调用 `AddChild` 时需要传 `child.get()`，Transform 层级本身不再参与 ownership。

### 3. Material 和 pipeline

相关文件：

- `engine/include/leisure/core/material.h`
- `engine/include/leisure/scene/mesh_renderer.h`
- `engine/src/scene/mesh_renderer.cpp`
- `engine/include/leisure/core/render_asset_manager.h`
- `engine/src/core/render_asset_manager.cpp`

现状：

- `Material` 内部保存 `std::shared_ptr<Shader>`。
- `MeshRenderer::SubmeshSlot` 保存 `std::shared_ptr<Material>`。
- `RenderAssetManager` 用 `shared_ptr<MaterialPipeline>` 缓存 pipeline wrapper。

评审：

- `Material` 更像小型参数对象，已经有 `PipelineHandle` 可以表达 GPU pipeline。
  每个 submesh 用 `shared_ptr<Material>` 会引入不必要的堆分配和共享生命周期。
- Material override 在 editor 中经常是“复制一份参数并烘焙到 MeshRenderer”，
  不是天然 shared ownership。

目标：

- `MeshRenderer::SubmeshSlot` 改为 `std::optional<Material>` 或 `MaterialHandle`。
- 节点上的 material override 默认按值存储。
- `Material` 不直接强持有 `Shader/MaterialPipeline`，而是保存 `PipelineHandle`
  或轻量 `MaterialPipelineHandle`。
- `RenderAssetManager` 内部用 `std::unique_ptr<MaterialPipeline>` 或稳定 pool
  管理 pipeline wrapper，对外返回 handle/raw observer。

直接重构策略：

- 删除 `SetMaterial(std::shared_ptr<Material>)`，改成 `SetMaterial(Material)` 或
  `SetMaterial(Material&&)`，repo 内调用点同步改为显式拷贝/移动。
- 删除 `GetMaterialResource()`，统一使用 `GetMaterial()` 或未来的
  `MaterialHandle` 查询。
- `RenderAssetManager` 对外返回 handle 或 non-owning observer，不再把
  `std::shared_ptr<MaterialPipeline>` 当成资源身份。
- 不设计兼容过渡层；以相关 tests/examples/editor 全量编译通过作为完成标准。

### 4. ResourceManager 和 glTF 子资源

相关文件：

- `engine/include/leisure/core/resource_manager.h`
- `engine/src/core/resource_manager.cpp`

现状：

- `ResourceManager` 用 `unordered_map<string, shared_ptr<Texture/Mesh/GLTFModel/
  EnvironmentMap>>` 做缓存。
- `GLTFModel` 内部的 meshes/materials 已改为 `vector<Mesh>` / `vector<Material>`；
  textures 仍保存 `vector<shared_ptr<Texture>>`。
- `EnvironmentMap` 内部保存多个 `shared_ptr<Texture>`。

评审：

- 资源缓存是当前 `shared_ptr` 使用最多的合理来源，但它仍然把资源 lifetime
  交给所有外部引用共同决定。
- 对游戏引擎而言，更理想的是 ResourceManager 明确拥有 CPU 资源，外部拿
  serializable handle 或短期 observer。
- GPU 侧已经有 renderer-owned handles；CPU 侧缺少对应的 typed/generation
  resource handle。

目标：

- 引入 CPU 资源 handle，例如：

```cpp
struct ResourceId {
    uint32_t index = 0;
    uint32_t generation = 0;
};

struct TextureResourceHandle { ResourceId id; };
struct MeshResourceHandle { ResourceId id; };
struct GLTFModelHandle { ResourceId id; };
```

- `ResourceManager` 变成唯一 owner：

```cpp
TextureResourceHandle LoadTexture(std::string_view path, bool srgb);
Texture* Get(TextureResourceHandle handle);
const Texture* Get(TextureResourceHandle handle) const;
void Release(TextureResourceHandle handle); // 可选，或交给 cache/level lifetime
```

- cache map 从 path 指向 handle，不再指向 `shared_ptr`。
- `GLTFModel` 子资源优先改为值、`unique_ptr` 或 resource handles。
- `EnvironmentMap` 保存 texture resource handles 或 GPU `TextureHandle` 组合。

直接重构策略：

- 直接把 `LoadTexture`、`LoadMesh`、`LoadGLTF`、`LoadEnvironmentMap` 等 public API
  改为返回 typed handle，必要时新增 `Get(handle)` observer。
- editor/examples/tests 同步迁移到 handle/raw observer。
- 删除旧 `shared_ptr` 返回 API，不保留过渡版本。
- 内部存储直接从 `shared_ptr` map 切换到 pool/slot map；path cache 指向 handle。

### 5. 可保留的 `shared_ptr`

以下用法暂时合理，优先级较低：

- `EventBus` 的内部 `State`：`EventSubscription` 可能晚于 `EventBus` 析构，
  `weak_ptr<State>` 是清晰的订阅失效模型。
- `SaveSystem` 异步写入捕获 mutex：为了跨异步任务 pin 住状态。

## 重构阶段

### Phase 0：审计和低风险清理

状态：已完成。

- 写入本方案。
- 清掉 `Transform` 的伪 shared ownership。
- 更新 repo 内调用点，显式使用 `Transform*` 表达非 owning 子节点关系。
- 验证 `leisure_transform_tests`。

### Phase 1：API 卫生和误导性入口删除

目标是先删除最容易传播错误所有权语义的 API，降低 ref-count bump，并让新代码
无法继续依赖“shared_ptr 作为默认资源引用”的模式。

- 将只读/只用对象的函数参数从 `shared_ptr<T>` 改成 `const T&` 或 `T*`。
- 给资源和 material 增加 non-owning/handle getter，例如
  `GetPipelineHandle()`、`GetMaterial()`。
- 删除容易误导所有权的 API，并同步修调用点：
  - `SceneNode::GetMaterialResource()`
  - `MeshRenderer::GetMaterialResource()`
- 给 review checklist 增加规则：新增 engine hot path 代码不得默认使用
  `shared_ptr`；必须说明共享所有权原因。

### Phase 2：Material/render path 改为值或 handle

状态：已完成。

目标是让每帧 draw submission 不依赖 material 的 shared ownership。

- 已完成：`SubmeshSlot::material` 改成 `std::optional<Material>`。
- 已完成：删除 `SceneNode` / `MeshRenderer` 的
  `SetMaterial(shared_ptr<Material>)` 和 `SetSubmeshMaterial(shared_ptr<Material>)`，
  调用点改为按值/移动传递。
- 已完成：删除 `SceneNode::GetMaterialResource()`、
  `MeshRenderer::GetMaterialResource()` 和
  `MeshRenderer::GetSubmeshMaterialResource()`。
- 已完成：`RenderAssetManager::CreateMaterial` 改为返回 `Material` 值。
- 已完成：examples/editor 不再使用 `std::shared_ptr<Material>` 作为 material
  消费 API；`animation_demo` 和 glTF scene instance 读取 glTF source material 时
  使用 `const Material*` observer。
- 已完成：`Material` 内的 `shared_ptr<Shader>` 改成 `PipelineHandle`。
- 已完成：删除 material-facing `Shader` / `MaterialPipeline` shared wrapper；
  `RenderAssetManager::LoadMaterialPipeline` 直接返回 `PipelineHandle`，不再维护
  `material_pipelines_` shared cache。
- 已完成：examples/editor 改用 `LoadMaterialPipeline` 和 `PipelineHandle`，
  不再调用旧 `LoadMaterialShader`。

验证：

- `leisure_scene_hierarchy_tests`
- material asset/editor tests
- `gltf_demo`、`animation_demo`、`deferred_rendering`、`forward_plus_lights`
  smoke tests。

### Phase 3：Scene node ownership 收敛

状态：进行中。

目标是让 `Scene` 成为唯一 owner，外部不再强持有 node。

已完成：

- 已完成：`PhysicsWorld::CreateBody` 和 `CreateCharacterController` 参数从
  `const std::shared_ptr<SceneNode>&` 改为 `SceneNode*`。
- 已完成：Jolt 后端的 body/controller 记录保存 `Scene* + SceneNodeHandle`，
  不再用 `std::weak_ptr<SceneNode>` 或长期裸 `SceneNode*` 表达同步目标。
- 已完成：`GLTFSceneInstance` 保存 `SceneNodeHandle`，并通过当前 `Scene`
  解析 glTF 生成的 scene nodes，不再长期保存裸 `SceneNode*`。
- 已完成：editor 的 glTF reparent 路径先从 `Scene` detach 出真实 owner，再
  `AddChild` 移动到目标 node，避免把 observer 当作 owner。
- 已完成：physics examples 和 editor runtime bridge 调用点改为显式传入
  `node` raw observer。
- 已完成：`Scene` 内部新增带 generation/free-list 的 slot pool，slot 内用
  `std::unique_ptr<SceneNode>` 持有对象，成为 runtime scene node 的唯一 owner。
- 已完成：`Scene::root_nodes_` 改为 `std::vector<SceneNode*>`。
- 已完成：`SceneNode::children_` 改为 `std::vector<SceneNode*>`。
- 已完成：`Scene::CreateNode`、`Scene::AddNode`、`Scene::DetachNode`、
  `SceneNode::AddChild`、`SceneNode::DetachChild` 的 public API 不再暴露
  `std::shared_ptr<SceneNode>` ownership。
- 已完成：examples/editor/tests 中长期保存 scene node 的位置改为
  `SceneNode*` observer，并补齐 raw pointer 成员的 `nullptr` 默认值。
- 已完成：`Engine::CreateSkybox`、`Engine::LoadEnvironmentMap` out 参数、
  `Terrain::CreateNode` 改为返回/写入 `SceneNode*`。
- 已完成：`SceneNode::AddChild` 增加 ancestor cycle 防护，避免 raw hierarchy
  形成递归环。
- 已完成：新增 `SceneNodeHandle`，`Scene` slot pool 在 remove/clear 后 bump
  generation，旧 handle 不会因 slot 复用而复活。
- 已完成：`SceneRuntimeBridge` 的 `EditorEntityId -> runtime node` 长期映射改为
  保存 `SceneNodeHandle`，`ResolveNode` 时通过当前 Scene 校验。
- 已完成：`SceneRuntimeBridge` 的反向 `runtime node -> EditorEntityId` 映射也从
  `const SceneNode*` key 改为 `SceneNodeHandle` key；`ResolveEntity` 先通过
  `Scene::GetNodeHandle` 校验 node 归属和 generation，再查询 editor entity。
- 已完成：`Scene::GetRootNodes()` 和 `SceneNode::GetChildren()` 改为返回
  `std::span<SceneNode* const>`，并新增 `ForEachRootNode` / `ForEachChild`
  模板 visitor API。
- 已完成：engine scene traversal、editor runtime bridge 和 editor runtime
  inspection 的递归遍历已迁到 `ForEachChild` visitor，不再直接依赖
  `SceneNode::GetChildren()` 暴露的 raw observer span。
- 已完成：examples 中跨帧保存 node 列表的 `std::vector<SceneNode*>`
  已消除；`physics`、`directional_shadow`、`post_processing`、`primitives`、
  `terrain`、`forward_plus_lights` 和 `multithreaded_rendering` 改为保存
  `SceneNodeHandle`，`frustum_culling` 和 `deferred_rendering` 中不需要保存 node
  的列表已删除。
- 已完成：examples/gameplay/demo 中跨帧保存单个 node 的状态字段已迁移到
  `SceneNodeHandle`；`tower_defense`、`island_outpost`、`runtime_overlay`、
  `animation_demo` 和 `gltf_demo` 不再长期保存裸 `SceneNode*`。
- 已完成：`Scene::AddNode`、`Scene::RemoveNode` 和 `Scene::DetachNode`
  增加 `SceneNodeHandle` overload；已持有 handle 的调用点无需先转换成长期裸
  `SceneNode*` 再做 scene mutation。
- 已完成：`Scene::CreateNode` 主 API 改为返回 `SceneNodeHandle`；
  创建后立刻配置的调用点显式改用 `CreateNodeForSetup` 短期 observer helper。
  examples、editor、RenderAssetManager、Terrain 和 Engine 内部调用点已同步到新
  API，旧的 `CreateNodeHandle` 入口已删除。

仍未完成：

- `Scene::GetRootNodes()` 和 `SceneNode::GetChildren()` 仍作为 public span API
  存在，当前主要用于测试结构断言和短期检查；后续可继续评估是否缩窄为
  visitor-only public API。
- `CreateLight`、`CreateUpdateScript` 和 `Terrain::CreateNode` 等更高层 helper
  仍返回短期 observer/component 指针；后续可按使用场景继续补充 handle-first
  变体。

已引入：

```cpp
struct SceneNodeHandle {
    uint32_t index = 0;
    uint32_t generation = 0;
};

struct SceneNodeHandleHash {
    std::size_t operator()(const SceneNodeHandle& handle) const;
};
```

重构顺序：

- 用 `Scene::CreateNode` 返回 `SceneNodeHandle` 或 `SceneNode&`，删除返回
  `shared_ptr<SceneNode>` 的旧签名。当前已落地为 `CreateNode` 返回
  `SceneNodeHandle`，并新增 `CreateNodeForSetup` 供创建后立即配置的短期 observer
  调用点使用。
- 新增 visitor/span 风格遍历 API，删除对 `vector<shared_ptr<SceneNode>>` 的暴露。
- `SceneNode::children_` 已改成 `vector<SceneNode*>`。
- `Scene::root_nodes_` 已改成 pointer 列表。
- node 实体存储已放入 slot pool，slot 内部使用 `unique_ptr<SceneNode>`，并带
  free list / generation index。
- `PhysicsWorld::CreateBody` 参数从 `const shared_ptr<SceneNode>&` 改成
  `SceneNode*`；Jolt 后端内部已转换成 `SceneNodeHandle`，并不拥有 node。
- `GLTFSceneInstance` 改为保存 `SceneNodeHandle` 或 `SceneNode*`。
- examples/editor 从保存 `shared_ptr<SceneNode>` 迁移为保存 handle/raw observer。
- 删除 `AddNode(shared_ptr<SceneNode>)`、`DetachNode()` 返回 shared pointer、
  `SceneNode::AddChild(shared_ptr<SceneNode>)` 和 `DetachChild()` 返回 shared pointer；
  对应操作改为 handle/raw pointer + 明确的 destroy/detach 语义。

风险：

- Scene mutation 与遍历同时发生时，raw pointer/handle 失效规则必须明确。
- editor undo/redo、Hierarchy drag/drop、SceneRuntimeBridge 对 node 地址稳定性有
  假设，迁移时必须优先跑 editor 相关测试。

### Phase 4：ResourceManager handle 化

状态：主体已落地，剩余为低优先级调用风格收敛和验证补强。

目标是让 CPU 资源和 GPU handle 一样可统计、可序列化、可集中释放。

已完成：

- 已完成：`GLTFModel::materials_` 从 `std::vector<std::shared_ptr<Material>>`
  改为 `std::vector<Material>`，glTF material 子资源不再使用共享所有权；
  renderer、animation demo 等调用点改为按需取得 `const Material*` observer。
- 已完成：`GLTFModel::meshes_` 从 `std::vector<std::shared_ptr<Mesh>>`
  改为 `std::vector<Mesh>`，glTF mesh 子资源不再使用共享所有权；
  renderer、animation demo 等调用点改为按 `const Mesh&` 上传或读取。
  `LoadMesh(.gltf/.glb)` 暂时通过拷贝第一份 glTF mesh 写入 mesh resource pool。
- 已完成：新增 `ResourceId`、`TextureResourceHandle`、`MeshResourceHandle`、
  `GLTFModelResourceHandle` 和 `EnvironmentMapResourceHandle`。
  `ResourceManager` 的 texture/mesh/glTF/environment cache 现在从 path/name 指向 typed handle，
  实际资源由 `std::vector<ResourceSlot<T>>` 中的 `std::unique_ptr<T>` 独占持有。
- 已完成：`ResourceManager::LoadTexture`、`LoadMesh` 和 `CreateProceduralMesh`
  不再返回 `std::shared_ptr<Texture/Mesh>`，改为返回 typed handle；调用点通过
  `GetTexture(handle)` / `GetMesh(handle)` 获取短期 observer。
- 已完成：`ResourceManager::LoadGLTF` 和 `LoadEnvironmentMap` 不再返回
  `std::shared_ptr<GLTFModel/EnvironmentMap>`，改为返回 typed handle；调用点通过
  `GetGLTFModel(handle)` / `GetEnvironmentMap(handle)` 获取短期 observer。
- 已完成：`RenderAssetManager::UploadMesh` 和
  `RenderAssetManager::UploadMeshWithSubmeshes` 删除 `std::shared_ptr<Mesh>`
  overload，对外只接收 `const Mesh&` 或 `MeshData`；内部 `LoadMesh` /
  `CreateProceduralMesh` 已改为通过 `MeshResourceHandle` 查询 observer。
- 已完成：`RenderAssetManager::RegisterTexture` 删除
  `std::shared_ptr<Texture>` 参数，对外只接收 `const Texture&`；
  `LoadTexture` 已改为通过 `TextureResourceHandle` 查询 observer。
- 已完成：`RenderAssetManager::CreateGLTFSceneInstance` 不再接收
  `std::shared_ptr<GLTFModel>`，改为接收 `const GLTFModel&` observer。
- 已完成：`SkeletalAnimator` 不再持有 `std::shared_ptr<const GLTFModel>`，
  改为保存 `const GLTFModel*` observer，模型 lifetime 由 ResourceManager handle
  管理。
- 已完成：`GLTFModel::textures_` 从 `std::vector<std::shared_ptr<Texture>>`
  改为 `std::vector<std::unique_ptr<Texture>>`，glTF texture 子资源不再共享所有权。
- 已完成：`EnvironmentMap::GetSkybox()`、`GetIrradiance()`、
  `GetPrefiltered()` 和 `GetBRDFLUT()` 不再返回 `std::shared_ptr<Texture>`，
  改为返回 `const Texture*` observer；旧的三纹理 out-param overload 也改为输出
  non-owning pointer。
- 已完成：`EnvironmentMap` 内部的 skybox/irradiance/prefiltered/BRDF LUT
  texture 从 `std::shared_ptr<Texture>` 改为 `std::unique_ptr<Texture>`。

后续：

- `RenderAssetManager` 已在 mesh/texture 注册入口接收 `const Mesh&`、
  `const Texture&` 或 `MeshData`；后续可进一步直接接收 CPU resource handle，
  减少 manager 间重复查询。
- `GLTFModel` 子资源已经消除 mesh/material/texture shared_ptr；后续可决定是否把
  glTF 子 texture 也迁入 ResourceManager texture pool，而不是作为模型内嵌资源。
- editor preview cache 保存 resource handle 和 file stamp，不保存 shared owner。
- 补充 handle invalidation/cache-hit 单元测试，以及按需把 RenderAssetManager 的
  `LoadXxx` 入口进一步改成直接接收 CPU resource handle。
- 已完成：`leisure_resource_manager_tests` 覆盖 mesh resource handle cache hit 和
  `ClearCache` 后旧 handle 失效。
- 已完成：`examples/resource_test` 的 Transform hierarchy 演示改为栈对象 +
  `Transform*` observer，不再用 `std::shared_ptr<Transform>` 演示层级关系。

验证：

- `leisure_resource_manager_tests`
- asset preview/material validation/editor asset tests
- runtime examples smoke。

### Phase 5：约束和性能验证

- 已完成：`AudioSystem` 的 source/listener public API 不再返回
  `std::shared_ptr<AudioSourceComponent>` 或
  `std::shared_ptr<AudioListenerComponent>`；新增 `AudioSourceHandle` 和
  `AudioListenerHandle`，AudioSystem 通过 generation slot pool 独占持有对象，
  examples/audio 改为 handle + `GetSource` / `GetListener` observer 风格。
- 已完成：`UiContext::SetViewModel` 不再接收
  `std::shared_ptr<IViewModel>`；retained OverlayUI 绑定层改为 non-owning
  `IViewModel*` observer，examples/tests/docs 同步为应用层拥有 view model。
- 已完成：`LocalShadowMap::AddRenderGraphPasses` 不再用
  `std::shared_ptr<std::vector<DrawCall>>` pin 住每帧 draw list；draw list 改为
  `LocalShadowMap` 成员中的 graph pass 临时缓冲，RenderGraph lambda 只捕获
  `this`/layer，减少渲染图路径的 ref-count bump。
- 已完成：新增 `tools/check_shared_ptr_allowlist.py`，扫描 `engine/include`、
  `engine/src`、`examples` 和 `editor`，只允许 EventBus subscription state 与
  SaveSystem async mutex pin 两类精确命中。运行方式：

  ```sh
  python3 tools/check_shared_ptr_allowlist.py
  ```

- 已完成：`AGENTS.md` 中已写入编码规则：
  - hot path 禁止默认 `shared_ptr`。
  - `shared_ptr` 必须表达真实共享所有权或 async pin。
  - 函数只使用对象时用 `T&`/`T*`。
  - 长期跨系统引用优先 handle。
- 已完成：allowlist 检查已通过 `LEISURE_BUILD_TESTS` 接入 CTest：

  ```sh
  ctest --test-dir build -R leisure_shared_ptr_allowlist_check --output-on-failure
  ```

- 后续可增加 microbenchmark：
  - Scene traversal with N nodes。
  - Material draw-call extraction。
  - Resource cache lookup/load-hit。
- 如果 CI 使用 `LEISURE_BUILD_TESTS=ON` 的配置，新增共享所有权会在 code review
  前通过 `leisure_shared_ptr_allowlist_check` 失败。

## 推荐优先级

1. 已完成：保持已完成的 `Transform` 清理，并跑测试。
2. 已完成：做 Material/render path，因为它靠近 draw submission，收益清晰，
   迁移边界比 Scene/ResourceManager 小。
3. 已完成：做 Scene handle/stable pool，为未来 ECS 和 multithreaded frame
   snapshot 铺路。
4. 已完成：做 ResourceManager handle 化，收益最大但牵涉
   editor/examples/glTF/IBL，适合作为单独里程碑。
5. 已完成：清理高层系统的遗留 shared API，保留真正需要共享所有权或 async
   pin 的 allowlist，并用脚本约束新增命中。

## 不建议的做法

- 不建议把所有 `shared_ptr` 机械改成裸指针。必须先明确 owner。
- 不建议在没有 generation handle 的情况下让外部长时间保存裸 `SceneNode*`。
- 不建议用自定义 shared pointer 替代所有 `std::shared_ptr`。如果语义仍然是
  无约束共享所有权，只是换了实现，生命周期问题仍然存在。
- 不建议一次性改 ResourceManager、Scene、Material 三条主线。它们影响 editor、
  examples 和 runtime 渲染，应分阶段验证。
