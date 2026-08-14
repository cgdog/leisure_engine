# leisure_engine 混合 ECS 架构设计

Status: 2026-07-01

本文档讨论 `leisure_engine` 是否应该迁移到 ECS，以及如何在不要求游戏业务直接感知 ECS 的前提下，把引擎底层逐步改造成数据导向的混合 ECS 架构。

结论：可以改，而且更适合采用混合 ECS，而不是一次性切到纯 ECS。推荐保留当前 `Scene` / `SceneNode` / `Component` / `SceneScript` 面向对象 API，把它们变成游戏侧和编辑器侧的稳定外观；引擎内部逐步引入 `EntityWorld`、实体 ID、组件池、系统调度和渲染/物理/音频抽取流程。这样游戏业务仍按“对象 + 组件”的方式写代码，只有引擎热路径使用 ECS/SoA 数据。

## 1. 背景

当前 `leisure_engine` 已经具备接近游戏对象模型的基础：

- `Scene` 管理根节点、层级遍历、更新、渲染抽取、灯光和相机抽取。
- `SceneNode` 持有 `Transform`、可见性、层级、`Component`、`SceneScript`，并提供 `SetMesh`、`SetMaterial`、`AddComponent<T>` 等面向对象接口。
- `MeshRenderer`、`LightComponent`、`CameraComponent` 是目前主要的内建场景组件。
- `Engine` 每帧调用应用回调、物理、`Scene::Update`、`Scene::BuildRenderFrameData`、Overlay、RenderGraph 和 UI。
- 编辑器已有 `EditorDocument` 纯数据模型和 `SceneRuntimeBridge`，用稳定 `EditorEntityId` 重建运行时 `Scene`。

这些基础说明当前架构不需要被推倒。真正需要优化的是内部数据布局、查询方式、系统执行顺序和跨系统同步，而不是让业务代码改成手写 ECS query。

## 2. 目标

混合 ECS 改造的目标：

- 游戏业务仍使用当前风格：

```cpp
auto player = scene.CreateNode("Player");
player->GetTransform().SetPosition({0.0f, 1.0f, 0.0f});
player->AddComponent<MeshRenderer>();
player->AddScript<PlayerController>();
```

- 游戏业务不需要知道实体表、组件池、archetype、query、chunk 等 ECS 细节。
- 引擎内部用稳定实体 ID 管理对象生命周期，减少 `SceneNode*` 和递归遍历对热路径的影响。
- 内建组件逐步迁移到紧凑数据存储，方便批量更新、并行化、剔除、渲染抽取、物理同步和编辑器同步。
- 保留已有 renderer、RHI、ToolUI、OverlayUI、PhysicsWorld、AudioSystem 的边界，不把 Vulkan/Jolt/miniaudio 等后端细节泄露到公共场景 API。
- 迁移过程可分阶段，每个阶段都能编译、运行现有 examples 和编辑器。

非目标：

- 不把 ECS 作为第一版游戏业务 API 强行暴露。
- 不立刻删除 `SceneNode`、`Component`、`SceneScript`。
- 不要求所有用户自定义组件都变成 SoA 存储。
- 不为了 ECS 引入运行时反射、脚本语言或完整 prefab 系统。
- 不在初期重写 renderer、physics、audio 后端。

## 3. 推荐架构

整体结构如下：

```text
Game / Examples / Editor
        |
        | stable OOP API
        v
Scene, SceneNode, Component, SceneScript
        |
        | facade / adapter
        v
EntityWorld
  - EntityId + generation
  - TransformStore
  - HierarchyStore
  - NameStore / VisibilityStore / LayerStore
  - MeshRendererStore
  - LightStore
  - CameraStore
  - ScriptHostStore
  - PhysicsBindingStore
  - AudioBindingStore
        |
        | systems / extraction
        v
RenderFrameData, PhysicsWorld sync, AudioSystem sync, Animation, Editor bridge
```

核心原则：

- `SceneNode` 是外观对象，不再长期拥有所有内建组件数据。
- `SceneNode` 内部持有 `EntityId` 和 `Scene*` 或 `EntityWorld*`，访问 transform、visible、mesh、light 等数据时转发到组件池。
- 内建组件使用 ECS 存储；用户自定义 `Component` 和 `SceneScript` 初期仍保留对象式生命周期。
- `Scene` 是公共门面，`EntityWorld` 是内部实现细节。除非后续确实需要高级 API，否则不要让普通游戏业务直接依赖 `EntityWorld`。
- `RenderFrameData` 仍是 renderer 的输入边界，renderer 不需要知道 ECS。

## 4. 关键类型设计

### 4.1 EntityId

推荐使用轻量运行时实体 ID：

```cpp
struct EntityId {
    uint32_t index = 0;
    uint32_t generation = 0;
};
```

规则：

- `index` 指向实体槽位。
- `generation` 防止删除后旧 handle 误命中新实体。
- `EntityId{0, 0}` 或专门常量表示 invalid。
- 运行时 `EntityId` 不直接写入 `.lescene`。编辑器和资产引用继续使用稳定字符串 ID 或未来 GUID。
- `SceneNode`、物理 body、音频 source、动画实例等都可以记录 `EntityId` 进行回查。

### 4.2 EntityWorld

`EntityWorld` 是 `Scene` 内部的实体和组件存储：

```text
engine/src/scene/entity_world.h
engine/src/scene/entity_world.cpp
engine/src/scene/entity_storage.h
engine/src/scene/scene_systems.cpp
```

初期不建议把这些类型放进公共头，避免太早承诺 ECS API。公共侧可以只暴露调试用的 opaque handle，例如 `SceneNode::GetEntityId()`，并且标注为高级/诊断用途。

`EntityWorld` 需要提供：

- 创建/销毁实体。
- 校验实体是否仍有效。
- 添加/移除/查询内建组件。
- 维护实体 parent/children。
- 标记 transform、renderable、light、camera 等 dirty 状态。
- 给系统提供批量遍历接口。

### 4.3 组件池

第一版不需要完整 archetype ECS。当前引擎更适合 sparse-set + SoA/packed vector 的简单组件池：

```text
ComponentStore<T>
  - std::vector<EntityId> entities
  - std::vector<T> data
  - sparse index: entity.index -> dense index
```

优点：

- 实现可控，适合当前规模。
- 删除可 swap-remove。
- 遍历某一类组件很快。
- 不要求所有组件组合都进入 archetype。
- 后续可以局部升级到 chunk/archetype，不影响公共 API。

建议优先 ECS 化的内建组件：

- `TransformComponentData`
- `HierarchyComponentData`
- `NameComponentData`
- `VisibilityComponentData`
- `LayerComponentData`
- `MeshRendererComponentData`
- `LightComponentData`
- `CameraComponentData`
- `PhysicsBodyBindingData`
- `AudioSourceBindingData`
- `AudioListenerBindingData`

用户自定义 `Component`、`SceneScript` 初期可以放在 `ScriptHostStore` 里，仍以 `std::unique_ptr<Component>` 和 `std::unique_ptr<SceneScript>` 存储。它们不是主要性能瓶颈，也不需要第一批强制 ECS 化。

## 5. SceneNode 外观层

`SceneNode` 保持游戏侧使用体验，但内部逐步变薄。

当前：

```text
SceneNode
  - std::string name_
  - Transform transform_
  - vector<unique_ptr<Component>>
  - vector<shared_ptr<SceneNode>> children_
```

目标：

```text
SceneNode
  - EntityId entity_
  - Scene* scene_
  - optional cached debug name
  - OOP component/script host for user components
```

公共方法仍保持：

- `GetName` / `SetName`
- `GetTransform`
- `SetVisible` / `IsVisible`
- `SetLayerMask` / `GetLayerMask`
- `AddComponent<T>` / `GetComponent<T>`
- `AddScript<T>`
- `AddChild` / `RemoveChild` / `GetChildren`

Mesh、material 和 draw submission 不属于 `SceneNode` API。可渲染实体显式调用
`AddComponent<MeshRenderer>()`，再通过该组件配置一个 mesh 及其多个
submesh/material slot。

实现方式：

- `GetTransform()` 初期仍可返回一个 `Transform&` 兼容现有代码；中期可以返回 `TransformFacade` 或让 `Transform` 自己成为访问 ECS 数据的代理。为了兼容，第一阶段不建议改变返回类型。
- `MeshRenderer`、`LightComponent`、`CameraComponent` 保留独立组件边界；后续迁移到 packed store 时，公共组件可作为稳定 facade。
- `AddComponent<MeshRenderer>()` 确保一个 node 最多拥有一个 renderer。renderer 持有一个 mesh 和多个 submesh/material slot，所有 slot 共享 node world transform。
- 用户自定义组件仍按当前 `Component` 生命周期运行。

需要注意：现在很多代码保存 `std::shared_ptr<SceneNode>`，包括 glTF 实例、Terrain、PhysicsWorld、编辑器 bridge。迁移时应保留 `SceneNode` 代理对象的稳定地址，不要让 `EntityId` 替代所有 public pointer。

## 6. 系统调度

推荐把 `Scene::Update` 拆成内部系统序列。公共上仍然只有 `Scene::Update(delta_time)` 和 `Scene::BuildRenderFrameData(...)`。

建议顺序：

```text
Engine frame
  1. ToolUI begin + application ToolUI callback
  2. application render/update callback
  3. Scene pre-update command flush
  4. ScriptLifecycleSystem
  5. ScriptUpdateSystem
  6. PhysicsStepSystem
  7. PhysicsTransformSyncSystem
  8. AnimationSystem
  9. TransformSystem
 10. CameraExtractionSystem
 11. LightExtractionSystem
 12. RenderExtractionSystem
 13. Overlay callback
 14. RenderGraph build and execute
 15. Overlay and ToolUI late passes
```

实际迁移时不必一次改完。可以先保持 `Engine` 的现有 frame callback 顺序，只把 `Scene::Update` 和 `BuildRenderFrameData` 内部换成系统实现。

系统职责：

- `ScriptLifecycleSystem`：处理 `OnStart`、`OnEnable`、`OnDisable`、`OnDestroy`。
- `ScriptUpdateSystem`：调用用户 `Component::OnUpdate` 和 `SceneScript::OnUpdate`。
- `TransformSystem`：根据 parent/children 和 dirty flag 更新 world transform。
- `CameraExtractionSystem`：从相机组件生成 `RenderView`。
- `LightExtractionSystem`：从灯光组件生成 `RenderFrameData` 中的 light arrays。
- `RenderExtractionSystem`：从 `MeshRendererStore` 和 transform store 生成 draw calls。
- `PhysicsTransformSyncSystem`：在物理步进后把 dynamic body transform 同步回实体，或把 kinematic/entity transform 推给物理。
- `AudioSyncSystem`：把实体 transform 同步给 3D audio source/listener。

## 7. 渲染路径迁移

当前渲染抽取流程在一次层级遍历中连接 node transform 与缓存的内建组件：

```text
Scene::BuildRenderFrameData
  - CollectFrameDataRecursive
      - extract cached LightComponent
      - join cached MeshRenderer slots with SceneNode world transform
      - append immutable DrawCall
```

目标流程：

```text
Scene::BuildRenderFrameData
  - frame_data base state
  - iterate LightStore
  - iterate CameraStore
  - iterate MeshRendererStore
  - use TransformStore world matrices
  - append DrawCall
```

收益：

- 渲染抽取不需要对每个节点做 `dynamic_cast`。
- 多 submesh、instancing、frustum culling、shadow caster、deferred/forward path 可以围绕 packed data 做批处理。
- 后续可以在 `RenderExtractionSystem` 内建立可见列表、排序 key、材质批次 key，而不改变游戏 API。

`RenderFrameData` 和 `DrawCall` 是 Scene 与 renderer 的边界。`DrawCall` 仅携带
draw-scoped 数据；相机、灯光、雾和时间等 view/scene-scoped 数据只存在于
`RenderFrameData` 对应作用域，并由 renderer 负责上传。禁止为了局部覆盖把这些
数据重新复制回 node、`MeshRenderer` 或每个 draw。

## 8. Transform 和层级

Transform 是混合 ECS 中最关键的一块。推荐把本地 transform、world transform、dirty 标记和层级拆开存储：

```cpp
struct TransformComponentData {
    Vec3 local_position;
    Quat local_rotation;
    Vec3 local_scale;
    Mat4 local_matrix;
    Mat4 world_matrix;
    Vec3 world_position;
    Quat world_rotation;
    bool local_dirty;
    bool world_dirty;
};

struct HierarchyComponentData {
    EntityId parent;
    EntityId first_child;
    EntityId next_sibling;
    EntityId previous_sibling;
};
```

也可以初期保留 `std::vector<EntityId> children`，实现更简单。等节点数量上来后再改成 sibling linked list 或 packed hierarchy。

规则：

- 修改 local transform 时标记当前实体和子树 world dirty。
- `TransformSystem` 按 parent 在前、child 在后的顺序更新 world transform。
- `SceneNode::AddChild` 和 `RemoveChild` 只修改 hierarchy store，不直接搬移大对象。
- 渲染、物理、音频、相机、灯光统一读 world transform。

## 9. 内建组件 facade

### MeshRenderer

保留 `MeshRenderer` 公共类，但把其数据迁移到 `MeshRendererStore`：

```cpp
struct MeshRendererComponentData {
    MeshHandle mesh;
    std::vector<SubmeshSlotData> slots;
    bool enabled = true;
    bool frustum_culling_enabled = true;
};
```

`MeshRenderer` facade 内部只保存：

```cpp
class MeshRenderer : public Component {
private:
    EntityId entity_;
    Scene* scene_;
};
```

组件只负责 mesh、submesh/material slot、instance 和可见性/阴影属性的 set/get。
它不提供 `AppendDrawCalls`、相机矩阵或灯光接口；draw 构建只由 Scene extraction
system 执行。

### LightComponent

`LightComponent` 适合直接搬进 packed store：

```cpp
struct LightComponentData {
    LightComponentType type;
    bool enabled;
    bool use_node_transform;
    AmbientLight ambient;
    DirectionalLight directional;
    PointLight point;
    SpotLight spot;
    AreaLight area;
};
```

`AppendToFrameData` 的逻辑可以移动到 `LightExtractionSystem`，facade 只负责 set/get。

### CameraComponent

`CameraComponentData` 保存 `Camera::Config` 和 `auto_aspect_ratio`。`CameraExtractionSystem` 从 transform + config 生成 `RenderView`。

## 10. 用户自定义组件

为满足“游戏业务不必感知 ECS”，用户组件建议继续保持当前写法：

```cpp
class PlayerController : public leisure::Component {
public:
    void OnUpdate(leisure::SceneNode& node, float dt) override {
        node.GetTransform().Translate(velocity_ * dt);
    }
};
```

内部存储：

```text
ScriptHostStore
  entity -> vector<unique_ptr<Component>>
  entity -> vector<unique_ptr<SceneScript>>
```

这样做的取舍：

- 优点：业务兼容，心智模型简单。
- 优点：迁移风险低，不需要立即设计完整 reflection/serialization。
- 缺点：用户组件本身不是数据导向的，无法自动批处理。

后续可以提供可选高级 API：

```cpp
scene.ForEach<TransformComponent, VelocityComponent>(
    [](EntityId entity, TransformComponent& transform, VelocityComponent& velocity) {
        transform.position += velocity.value;
    });
```

但这应该是高级/性能路径，而不是普通业务必须使用的路径。

## 11. 编辑器和序列化

编辑器已有 `EditorDocument`，这是迁移 ECS 的优势点。建议保持：

- `EditorDocument` 继续作为编辑器和 `.lescene` 的权威数据。
- `.lescene` 保存稳定 `EditorEntityId`、parent、transform、组件数据和资产相对路径。
- 运行时 `EntityId` 只在加载/预览期间存在，不进入存档。
- `SceneRuntimeBridge` 后续可以从“创建 `SceneNode`”改为“创建 entity + facade node”，但它的输入输出模型不需要变。

桥接关系：

```text
EditorEntityId <-> EntityId <-> SceneNode facade
```

编辑器选择、Hierarchy、Inspector 继续使用 `EditorEntityId`。Viewport picking 可以返回 runtime `EntityId`，再通过 bridge 反查 `EditorEntityId`。

## 12. 物理、音频和动画

### Physics

当前 `PhysicsWorld::CreateBody` 接受可选 `std::shared_ptr<SceneNode>`，Jolt 后端同步 `SceneNode` transform。混合 ECS 后推荐：

- 内部 `PhysicsBodyBindingData` 保存 `PhysicsBodyHandle` 和 `EntityId`。
- `PhysicsWorld` 公共 API 初期保留 `SceneNode` 参数，内部从 node 取 entity。
- 新增内部路径允许直接绑定 entity。
- 物理步进后由 `PhysicsTransformSyncSystem` 写回 `TransformStore`。

避免让 Jolt body ID 或 JPH 类型进入公共 ECS/Scene API。

### Audio

当前 audio source/listener 是 `AudioSystem` 创建的对象。建议：

- 增加 `AudioSourceBindingData` / `AudioListenerBindingData`，记录 source/listener handle 和 entity。
- `AudioSyncSystem` 每帧把 world transform 推给 3D source/listener。
- `AudioSystem` 仍是后端无关 API，不需要知道 SceneNode 细节。

### Animation

属性动画和骨骼动画可以分两层：

- CPU property animation 初期继续调用 callback，作为脚本/属性系统的一部分。
- glTF skeletal animation 和 GPU skinning palette 保持现状，后续用 entity 绑定模型实例、skin palette 和 renderer slots。

## 13. 依赖选择

不建议第一阶段引入外部 ECS 库作为公共基础设施。原因：

- 当前需求是隐藏 ECS，而不是提供完整 ECS 框架。
- 自定义 sparse-set store 足够支撑 Transform、Renderer、Light、Camera、PhysicsBinding 这些内建组件。
- 引擎有离线可配置要求，新增依赖必须完整 vendored 到 `third_party/`，会增加维护成本。
- 公共 API 不能被第三方 ECS 类型绑死。

如果后续确实要使用 EnTT/Flecs 等库，也建议只放在 `engine/src/scene` 私有实现里，并用引擎自己的 `EntityId`、component facade 和系统接口隔离。

## 14. 迁移计划

### Phase 0: 设计和测试护栏

- 保留现有 public API。
- 为 `SceneNode` 生命周期、组件生命周期、层级 transform、render frame extraction 增加非图形单元测试。
- 选定 3 个回归 examples：`primitives`、`gltf_demo`、`physics_falling`。
- 编辑器侧用现有 `.lescene` round-trip 作为回归。

完成标准：

- 不改架构，仅补齐验证入口。
- 文档明确哪些 API 是兼容承诺，哪些是内部实现。

### Phase 1: 引入实体身份，但不改变数据所有权

- 给每个 `SceneNode` 分配内部 `EntityId`。
- `Scene` 内部增加 entity registry，维护 `EntityId -> SceneNode*`。
- `RemoveNode` 销毁 entity 并 bump generation。
- 增加 debug/diagnostic 查询，便于 editor picking 和日志定位。

完成标准：

- 现有 examples 行为不变。
- 可以从 `SceneNode` 找到 entity，从 entity 安全回查 node。
- 旧 `SceneNode*` 在 entity 删除后不能误命中新对象。

### Phase 2: 建立镜像组件池

- 增加 `TransformStore`、`MeshRendererStore`、`LightStore`、`CameraStore`。
- `SceneNode` 和内建组件仍是权威数据。
- 每帧或 dirty 时把 OOP 数据同步到 store。
- `BuildRenderFrameData` 可以增加一个实验路径从 store 抽取，默认仍走旧路径。

完成标准：

- 新旧抽取结果在测试中一致。
- 可以用调试开关比较 recursive path 与 ECS extraction path。

### Phase 3: ECS 成为内建组件权威数据

- `Transform`、`MeshRenderer`、`LightComponent`、`CameraComponent` 改为 facade/proxy。
- 组件池成为权威数据。
- `BuildRenderFrameData` 默认从 store 抽取。
- 旧递归抽取路径删除或只保留诊断。

完成标准：

- `SceneNode` API 不变。
- 渲染、灯光、相机 examples 行为不变。
- draw call count、triangle count、instancing stats 不回退。

### Phase 4: 系统化更新

- `Scene::Update` 内部改为系统调度。
- 脚本生命周期从 `SceneNode::Update` 移入 `ScriptLifecycleSystem` / `ScriptUpdateSystem`。
- Transform dirty propagation 独立成 `TransformSystem`。
- Physics/audio/animation sync 独立成 systems。

完成标准：

- frame callback 外部顺序保持兼容。
- 用户 `Component::OnStart`、`OnEnable`、`OnUpdate`、`OnDisable`、`OnDestroy` 触发时机与旧行为一致或在迁移说明中明确。

### Phase 5: 可选高级 ECS API

只有在引擎内部和游戏侧确实出现性能需求后，再暴露受控高级 API：

- `EntityRef`
- `Scene::FindEntityByName`
- `Scene::GetNode(EntityId)`
- `Scene::ForEach<...>` 或有限 query
- 批量创建/销毁实体接口

这些 API 应标记为高级路径。普通业务仍优先使用 `SceneNode` 和组件 facade。

## 15. 风险和缓解

### 双写同步错误

Phase 2 中 OOP 数据和 ECS store 同时存在，最容易出现不同步。

缓解：

- 只允许一个方向为权威数据。
- 每个阶段明确 owner。
- 增加 debug assert 和 extraction diff 测试。

### SceneNode 指针生命周期

现有代码大量使用 `SceneNode*` 和 `shared_ptr<SceneNode>`。

缓解：

- 不在初期删除 `SceneNode` 对象。
- `Scene` 继续拥有 node facade，entity 删除时 node facade 失效或按旧语义释放。
- 不让 `EntityId` 替代所有 public pointer。

### 用户组件生命周期回归

`OnStart`、`OnEnable`、`OnDisable`、`OnDestroy` 的触发顺序对游戏代码很敏感。

缓解：

- 迁移前补测试。
- 系统化更新时逐条对齐当前 `SceneNode::Update` 和析构逻辑。

### Transform 返回引用兼容性

`SceneNode::GetTransform()` 当前返回 `Transform&`，业务可能长期保存引用。

缓解：

- 初期保留 `Transform` 对象作为 facade 或缓存对象。
- 不在第一轮改返回类型。
- 如果未来要改为 `TransformRef`，需要单独做 breaking change 评估。

### 编辑器运行时桥复杂度

编辑器既有 `EditorEntityId`，运行时又会新增 `EntityId`。

缓解：

- 明确 `.lescene` 永远保存 `EditorEntityId`。
- `SceneRuntimeBridge` 负责双向映射。
- 不把运行时 entity generation 写入文档。

## 16. 不推荐方案

### 直接暴露纯 ECS 给业务

例如要求业务写：

```cpp
registry.view<Transform, MeshRenderer>().each(...);
```

不推荐作为默认 API。它会让游戏业务直接依赖引擎内部数据布局，降低当前 `SceneNode` 组件模型的易用性，也会让编辑器、序列化和脚本生命周期更早承受复杂度。

### 一次性重写 Scene

不推荐一次 PR 删除 `SceneNode` 和现有组件。渲染、物理、编辑器、glTF、Terrain、examples 都依赖当前模型，一次性重写风险过高。

### 把第三方 ECS 类型写进公共头

不推荐让 `entt::entity`、`flecs::entity` 等类型出现在 `engine/include/leisure/...`。即使后续内部使用第三方库，也应该用 `leisure::EntityId` 或更高层 facade 隔离。

## 17. 推荐优先级

如果要开始实施，建议顺序是：

1. 补测试：组件生命周期、层级 transform、render extraction、editor scene bridge。
2. 加内部 `EntityId` 和 registry，不改变 public 行为。
3. 加 `TransformStore`，先镜像再替换。
4. 加 `MeshRendererStore` / `LightStore` / `CameraStore`，让 `BuildRenderFrameData` 从 store 抽取。
5. 把内建组件变成 facade。
6. 把脚本、物理、音频、动画同步拆成 systems。
7. 评估是否需要暴露高级 query API。

这个顺序能让每一步都有明确收益，同时避免把游戏业务 API 过早绑定到某一种 ECS 实现。

## 18. 最终形态

最终 `leisure_engine` 可以呈现两层体验：

普通游戏业务层：

```cpp
auto enemy = scene.CreateNode("Enemy");
enemy->AddComponent<MeshRenderer>();
enemy->AddScript<EnemyAI>();
enemy->GetTransform().SetPosition(spawn_position);
```

引擎内部数据层：

```text
EntityWorld
  TransformSystem updates packed transforms
  RenderExtractionSystem builds DrawCall arrays
  LightExtractionSystem builds light arrays
  PhysicsTransformSyncSystem syncs body transforms
  AudioSyncSystem syncs spatial sources
```

这样既保留面向对象组件式开发的手感，又能让引擎核心路径逐步获得 ECS 的数据局部性、批处理和系统化调度能力。
