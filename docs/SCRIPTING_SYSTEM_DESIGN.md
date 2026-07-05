# leisure_engine 脚本系统设计

Status: 2026-07-05

本文档给出 `leisure_engine` 引入脚本功能的推荐方案。当前引擎尚未接入商业
项目，可以接受 public API 破坏式重构。因此本文不以兼容现有 `SceneScript`
写法为目标，而是优先选择长期更干净、更统一的架构。

核心结论：

- 删除 `SceneScript`、`SceneUpdateScript`、`SceneNode::AddScript`、
  `Scene::CreateUpdateScript` 和 `SceneNode::scripts_`。
- C++ 直接开发游戏的能力必须保留，并作为一等 native gameplay 路径。
- C++ 游戏逻辑统一写成 `Component` 或后续命名为 `NativeBehaviour` 的原生组件。
- C# 作为主 gameplay scripting 语言，通过 `ScriptComponent` 和 `ScriptSystem`
  运行。
- Luau 作为后续可选轻量/sandbox/mod 脚本后端。
- `ScriptComponent` 是数据化、可序列化、语言无关的脚本挂载组件，不承载 C++
  原生组件的全部职责。
- `ScriptSystem` 统一负责脚本后端、实例生命周期、属性覆盖、错误诊断、Play
  Mode 和热重载。

一句话：**C++ gameplay 走 native component；C#/Luau gameplay script 走
ScriptComponent + ScriptSystem；旧 SceneScript 体系直接移除。**

## 1. 当前状态和问题

当前脚本相关代码主要在：

- `engine/include/leisure/scene/node.h`
- `engine/src/scene/node.cpp`
- `engine/include/leisure/scene/scene.h`
- `engine/src/scene/scene.cpp`

已有模型：

- `SceneScript` 定义 `OnStart`、`OnEnable`、`OnDisable`、`OnUpdate`、
  `OnDestroy`。
- `SceneUpdateScript` 是一个 `std::function<void(SceneNode&, float)>` 适配器。
- `SceneNode` 持有 `std::vector<std::unique_ptr<SceneScript>> scripts_`。
- `SceneNode::Update` 同时驱动 `Component` 和 `SceneScript` 两套生命周期。
- `Scene::CreateUpdateScript` 用于 examples 中简单 per-frame controller。

这些设计适合早期验证，但不适合作为长期脚本系统基础：

- `SceneScript` 和 `Component` 生命周期重复，造成两套行为模型。
- `SceneScript` 不是 component，无法自然进入 editor Inspector、undo/redo、
  `.lescene`、asset diagnostics 和未来 ECS component store。
- `SceneUpdateScript` 是快捷方式，但会鼓励把游戏逻辑放在匿名 lambda 中，不利于
  editor、调试、热重载、序列化和测试。
- `SceneNode::scripts_` 把脚本实例生命周期绑死在 node 的递归 update 上，未来
  难以接入 C#、Luau、Play Mode pause、fixed update、physics events 和脚本
  command queue。
- `SceneNode::AddComponent<T>` 当前对同类型 component 做去重，但脚本和部分自定义
  gameplay component 需要支持同实体多实例或显式 component id。

既然当前不需要兼容商业项目，推荐直接删除旧脚本层，避免把未来几年都背在一个
过渡 adapter 上。

## 2. 设计目标

第一版脚本系统的目标：

- 让 C++ 仍然可以直接调用引擎开发完整游戏，不依赖 C#、Luau 或托管运行时。
- 提供面向 editor 和项目脚本的 C# 主路径，体验接近 Unity 的 `Behaviour`。
- 为 Luau 预留轻量脚本后端位置，用于 mod、关卡触发器、debug command 和
  sandboxed script。
- 让脚本挂载、公开字段、错误状态、资产引用和 runtime instance 都有可序列化、
  可诊断的数据模型。
- 与当前 `EditorDocument`、`.lescene`、Asset Browser、Play Mode 和
  `SceneRuntimeBridge` 对齐。
- 与 `docs/HYBRID_ECS_DESIGN.md` 对齐，后续可以迁移到 `EntityWorld`、
  `ScriptHostStore` 和系统调度。
- 第一阶段就建立清晰生命周期和测试护栏，避免 C++ component、C# script、Luau
  script 各自定义一套规则。

非目标：

- 不保留 `SceneScript` / `SceneUpdateScript` 源码兼容。
- 不引入 C++20 modules。
- 不在第一版做 Blueprint/visual scripting。
- 不让普通脚本直接访问 RHI、Vulkan、Jolt、miniaudio handle 或 raw C++ pointer。
- 不承诺 C# sandbox。C# 项目脚本视为可信代码。
- 不在第一版实现完美热重载或完整反射生态。

## 3. 语言和开发路径

推荐分三条路径：

```text
Native gameplay:       C++ Component / NativeBehaviour
Primary scripting:     C# Behaviour
Optional lightweight:  Luau module
```

### 3.1 C++ native gameplay

C++ 是引擎的原生开发路径，必须保持一等体验。

推荐写法：

```cpp
class PlayerController final : public leisure::Component {
public:
    void OnUpdate(leisure::SceneContext& context, float dt) override {
        SceneNode& node = context.GetNode(*this);
        node.GetTransform().Translate(velocity_ * dt);
    }

private:
    leisure::Vec3 velocity_ = leisure::Vec3(0.0f);
};

auto player = scene.CreateNode("Player");
player->AddComponent<PlayerController>();
```

目标签名推荐传入 `SceneContext`，让 component 可以访问 time、input、resources、
physics、audio、commands 和 diagnostics，而不是从全局对象或裸指针反查。迁移
早期可以用 adapter 辅助 examples 改写，但不要把旧 `SceneNode&` update 签名作
为新的长期 API 承诺。

C++ native gameplay 特性：

- 不需要 `LEISURE_SCRIPT_BACKEND_CSHARP`。
- 不需要 .NET runtime。
- 编译进 game executable 或 future game dynamic library。
- 可访问完整 C++ engine public API。
- 可选注册到 native component registry，让 editor 能添加、显示和序列化字段。
- 不承诺脚本级热重载，除非后续引入 game DLL reload。

### 3.2 C#

C# 是主 gameplay scripting 语言。

适合：

- 普通 gameplay behaviour。
- 需要 editor Inspector 暴露字段的逻辑。
- 中大型项目的 gameplay 代码组织。
- Play Mode 迭代和热重载。

代价：

- 需要 native hosting、managed runtime、assembly loading、binding ABI、打包。
- 热重载依赖 assembly unload，必须有失败降级策略。
- C++/C# 边界需要严格 handle、异常和生命周期规则。

### 3.3 Luau

Luau 作为后续可选后端。

适合：

- mod。
- sandboxed user scripts。
- 关卡触发器。
- debug console commands。
- 小型数据驱动逻辑。

不作为第一主线的原因：

- 大型 gameplay 工程的 IDE、生态和静态 API 体验不如 C#。
- editor 字段反射和类型体验需要更多自建工具。

## 4. 总体架构

目标结构：

```text
Game C++ / Editor / C# project / Luau assets
        |
        v
Scene facade, Entity facade, Component model
        |
        +-- Native C++ components
        |
        +-- ScriptComponent data
              |
              v
            ScriptSystem
              - ScriptRegistry
              - ScriptInstanceStore
              - ScriptPropertyStore
              - ScriptEventQueue
              - ScriptCommandQueue
              - IScriptBackend
                    +-- CSharpScriptBackend
                    +-- LuauScriptBackend
        |
        v
Scene systems / EntityWorld / RenderFrameData / Physics / Audio / Editor bridge
```

关键边界：

- `Component` 是 C++ 原生 gameplay 和 engine built-in component 的基础。
- `ScriptComponent` 是挂在 entity 上的数据 component，描述要运行的 C# 或 Luau
  script 类型、后端、属性覆盖和运行时状态。
- `ScriptSystem` 拥有 C#/Luau 脚本实例生命周期。
- C++ native component 不通过 `ScriptSystem` 才能运行。它们由 scene component
  lifecycle 或后续 `NativeComponentSystem` 调度。
- C# 和 Luau 不直接拿 `SceneNode*`。脚本侧使用 `Entity`、`Transform`、
  `ScriptContext` 等 handle/facade。
- 所有跨语言对象使用 generation handle，避免 use-after-free。
- 第一版所有脚本和 native component update 都在主线程执行。

## 5. Component 模型重构

既然可以破坏 public API，建议先把 `Component` 做成统一 gameplay extension
模型，再在其上挂 `ScriptComponent`。

### 5.1 Component lifecycle

推荐统一生命周期：

```cpp
class Component {
public:
    virtual ~Component() = default;

    bool IsEnabled() const;
    void SetEnabled(bool enabled);

    ComponentId GetComponentId() const;
    EntityId GetEntityId() const;

protected:
    virtual void OnAttach(SceneContext& context) {}
    virtual void OnStart(SceneContext& context) {}
    virtual void OnEnable(SceneContext& context) {}
    virtual void OnDisable(SceneContext& context) {}
    virtual void OnFixedUpdate(SceneContext& context, float dt) {}
    virtual void OnUpdate(SceneContext& context, float dt) {}
    virtual void OnLateUpdate(SceneContext& context, float dt) {}
    virtual void OnDestroy(SceneContext& context) {}
    virtual void OnDetach(SceneContext& context) {}
};
```

规则：

- `OnAttach`：component 加到 entity 时调用。
- `OnStart`：第一次 enabled update 前调用一次。
- `OnEnable`：started 后启用时调用，包括 start 后第一次启用。
- `OnDisable`：started 后禁用时调用。
- `OnDestroy`：component 或 entity 销毁时调用一次。
- `OnDetach`：component 从 entity 移除时调用。
- disabled component 不会 `OnStart`，直到第一次启用。
- 销毁已 started 且 enabled 的 component 时，顺序是 `OnDisable`，再
  `OnDestroy`，再 `OnDetach`。

### 5.2 Component identity

当前 `SceneNode::AddComponent<T>` 对同类型 component 去重，这对
`MeshRenderer`、`CameraComponent` 等内建 component 有价值，但不适合所有情况。

建议新增 component identity：

```cpp
struct ComponentId {
    uint32_t index = 0;
    uint32_t generation = 0;
};
```

每个 component 实例有独立 `ComponentId`。是否允许同类型多实例由 component
policy 决定：

```cpp
enum class ComponentMultiplicity {
    SinglePerEntity,
    MultiplePerEntity,
};
```

默认策略：

- `Transform`、`MeshRenderer`、`CameraComponent`、`LightComponent`：
  `SinglePerEntity`。
- `ScriptComponent`：`MultiplePerEntity`。
- 用户 C++ component：默认 `MultiplePerEntity`，可注册为 `SinglePerEntity`。

### 5.3 C++ component registration

为了保留 C++ 直接开发能力并让 editor 能识别 native component，建议提供可选注册：

```cpp
LEISURE_REGISTER_COMPONENT(PlayerController)
    .DisplayName("Player Controller")
    .Multiplicity(ComponentMultiplicity::SinglePerEntity)
    .Property("Speed", &PlayerController::speed)
        .Range(0.0f, 20.0f)
    .Property("Target", &PlayerController::target)
        .EntityRef();
```

注册用途：

- editor Inspector 显示 C++ component。
- `.lescene` 保存 native component 类型和公开字段。
- Asset/reference diagnostics 能检查 native component 的 asset/entity 引用。
- Play Mode rebuild 时可以从 `EditorDocument` 创建 registered native component。

未注册的 C++ component 仍可通过代码添加，但 editor 不负责序列化它的字段。

### 5.4 CallbackComponent

为了替代 `SceneUpdateScript` 的 quick lambda 用法，可以提供一个普通 C++
component，而不是 script 类型：

```cpp
class CallbackComponent final : public Component {
public:
    using UpdateCallback = std::function<void(SceneContext&, float)>;

    explicit CallbackComponent(UpdateCallback update)
        : update_(std::move(update)) {}

protected:
    void OnUpdate(SceneContext& context, float dt) override {
        if (update_) {
            update_(context, dt);
        }
    }

private:
    UpdateCallback update_;
};
```

这样 examples 可以从：

```cpp
scene->CreateUpdateScript("update_controller", [&](SceneNode&, float dt) {});
```

改为：

```cpp
auto controller = scene->CreateNode("update_controller");
controller->AddComponent<CallbackComponent>(
    [&](SceneContext& context, float dt) {});
```

`CallbackComponent` 是 native C++ helper，不参与脚本 registry，不进入 C# 后端。
如果某个 lambda 需要被 editor 保存，就应该改成显式 C++ component 或 C# script。

## 6. 删除旧 SceneScript API

推荐删除：

```text
SceneScript
SceneUpdateScript
SceneNode::AddScript(...)
SceneNode::scripts_
Scene::CreateUpdateScript(...)
```

同时考虑删除或收缩：

```text
SceneNode::SetUpdateCallback(...)
```

如果仍需要 per-node callback，只保留 `CallbackComponent`。这样所有 update 行为
都经过同一 component lifecycle。

### 6.1 代码迁移规则

旧写法：

```cpp
class Controller final : public SceneScript {
    void OnUpdate(SceneNode& node, float dt) override {}
};

node->AddScript<Controller>();
```

新写法：

```cpp
class Controller final : public Component {
    void OnUpdate(SceneContext& context, float dt) override {}
};

node->AddComponent<Controller>();
```

旧写法：

```cpp
scene->CreateUpdateScript("controller", [&](SceneNode& node, float dt) {});
```

新写法：

```cpp
auto node = scene->CreateNode("controller");
node->AddComponent<CallbackComponent>(
    [&](SceneContext& context, float dt) {});
```

迁移范围：

- `examples/*` 中所有 `CreateUpdateScript` 调用。
- `examples/gltf_demo` 中自定义 `SceneScript` 派生类。
- `Readme.md` 中 `SceneScript` 文档。
- `docs/HYBRID_ECS_DESIGN.md` 中 `SceneScript` 兼容描述。
- `engine/include/leisure/scene/node.h` 和 `engine/src/scene/node.cpp`。

### 6.2 完成标准

- 代码库中 `rg "SceneScript|SceneUpdateScript|CreateUpdateScript|AddScript"` 只剩
  迁移说明或历史文档。
- 所有 examples 改成 `Component` 或 `CallbackComponent`。
- `SceneNode::Update` 只驱动 component lifecycle。
- lifecycle tests 覆盖 native component 行为。

## 7. ScriptComponent 数据模型

`ScriptComponent` 是 C#/Luau 脚本挂载点。它不是 C++ native gameplay component
的替代品。

```cpp
class ScriptComponent final : public Component {
public:
    ScriptBackendId GetBackend() const;
    void SetBackend(ScriptBackendId backend);

    const std::string& GetTypeName() const;
    void SetTypeName(std::string type_name);

    const std::string& GetAssetPath() const;
    void SetAssetPath(std::string asset_path);

    ScriptInstanceId GetInstanceId() const;
    bool HasLiveInstance() const;

    void SetPropertyOverride(std::string name, ScriptPropertyValue value);
    bool ClearPropertyOverride(std::string_view name);
    const ScriptPropertyValue* FindPropertyOverride(std::string_view name) const;
};
```

`ScriptComponent` 保存：

- backend：`CSharp` 或 `Luau`。
- type name：例如 `Game.PlayerController` 或 `scripts/player_controller.luau`。
- asset path：脚本项目、assembly、manifest 或 Luau file 的相对路径。
- enabled 状态。
- property overrides。
- runtime instance id。
- last diagnostic。

它不直接执行脚本。执行由 `ScriptSystem` 完成。

## 8. 脚本核心类型

建议新增 public headers：

```text
engine/include/leisure/scripting/script_backend.h
engine/include/leisure/scripting/script_component.h
engine/include/leisure/scripting/script_context.h
engine/include/leisure/scripting/script_property.h
engine/include/leisure/scripting/script_registry.h
engine/include/leisure/scripting/script_system.h
```

建议新增 private implementation：

```text
engine/src/scripting/script_component.cpp
engine/src/scripting/script_registry.cpp
engine/src/scripting/script_system.cpp
engine/src/scripting/csharp/csharp_script_backend.cpp
engine/src/scripting/luau/luau_script_backend.cpp
```

### 8.1 ScriptBackendId

```cpp
enum class ScriptBackendId {
    CSharp,
    Luau,
};
```

C++ native component 不放进 `ScriptBackendId`。它属于 native component system。

### 8.2 ScriptTypeId

```cpp
struct ScriptTypeId {
    ScriptBackendId backend = ScriptBackendId::CSharp;
    std::string name;
};
```

示例：

```text
CSharp: Game.PlayerController
Luau:   scripts/player_controller.luau
```

### 8.3 ScriptInstanceId

```cpp
struct ScriptInstanceId {
    uint32_t index = 0;
    uint32_t generation = 0;
};
```

运行时实例 ID 不进入 `.lescene`。

### 8.4 ScriptPropertyValue

第一版支持：

```text
Bool
Int
Float
String
Vec2
Vec3
Vec4
Color
EntityRef
AssetRef
Enum
```

后续再支持：

```text
Array
Map/Object
Quaternion
Curve
PrefabRef
AnimationClipRef
AudioClipRef
```

`AssetRef` 第一版保存 asset-root-relative path。未来资产 GUID 迁移时再统一替换。

### 8.5 ScriptPropertyDescriptor

```cpp
struct ScriptPropertyDescriptor {
    std::string name;
    std::string display_name;
    ScriptPropertyType type;
    ScriptPropertyValue default_value;
    std::optional<float> min_value;
    std::optional<float> max_value;
    std::string asset_type_hint;
    bool editable = true;
    bool runtime_read_only = false;
};
```

用途：

- editor Inspector 动态绘制字段。
- `.lescene` 只保存 override。
- C# backend 由 attributes/reflection 或 source generator 生成 descriptor。
- Luau backend 由 manifest 或旁路 `.lescriptmanifest` 生成 descriptor。

## 9. ScriptSystem

`ScriptSystem` 是 C#/Luau 脚本生命周期调度器。

```cpp
class ScriptSystem {
public:
    bool Initialize(const ScriptSystemConfig& config);
    void Shutdown();

    void RegisterBackend(std::unique_ptr<IScriptBackend> backend);

    bool LoadProjectScripts(const ScriptProjectDesc& project);
    void UnloadProjectScripts();
    bool ReloadProjectScripts(ScriptReloadPolicy policy);

    void AttachScene(Scene* scene);
    void DetachScene(Scene* scene);

    void CreatePendingInstances();
    void StartPending();
    void FixedUpdate(float fixed_delta_time);
    void Update(float delta_time);
    void LateUpdate(float delta_time);
    void DestroyPending();

    const ScriptRegistry& GetRegistry() const;
};
```

第一版最小实现：

- C# backend 可先不启用。
- `ScriptComponent` 可序列化。
- registry 可从 manifest 加载类型描述。
- runtime 能跳过 unavailable backend 并给诊断。

第二步再实现：

- C# instance create。
- `OnStart` / `OnEnable` / `OnUpdate` / `OnDisable` / `OnDestroy`。
- property override 应用。

### 9.1 IScriptBackend

```cpp
class IScriptBackend {
public:
    virtual ~IScriptBackend() = default;
    virtual ScriptBackendId GetId() const = 0;

    virtual bool Initialize(const ScriptBackendConfig& config) = 0;
    virtual void Shutdown() = 0;

    virtual bool LoadTypes(const ScriptLoadRequest& request,
                           ScriptRegistry* registry) = 0;
    virtual void UnloadTypes() = 0;

    virtual ScriptInstanceId CreateInstance(
        const ScriptCreateInstanceRequest& request) = 0;
    virtual void DestroyInstance(ScriptInstanceId instance) = 0;

    virtual void InvokeStart(ScriptInstanceId instance,
                             const ScriptInvocationContext& context) = 0;
    virtual void InvokeEnable(ScriptInstanceId instance,
                              const ScriptInvocationContext& context) = 0;
    virtual void InvokeDisable(ScriptInstanceId instance,
                               const ScriptInvocationContext& context) = 0;
    virtual void InvokeFixedUpdate(ScriptInstanceId instance,
                                   const ScriptInvocationContext& context,
                                   float delta_time) = 0;
    virtual void InvokeUpdate(ScriptInstanceId instance,
                              const ScriptInvocationContext& context,
                              float delta_time) = 0;
    virtual void InvokeLateUpdate(ScriptInstanceId instance,
                                  const ScriptInvocationContext& context,
                                  float delta_time) = 0;
    virtual void InvokeDestroy(ScriptInstanceId instance,
                               const ScriptInvocationContext& context) = 0;
};
```

### 9.2 Error policy

脚本后端回调不能把异常穿透到 engine frame loop。

错误策略：

- 捕获异常。
- 记录 scene、entity、script component id、backend、type、callback、message、
  stack trace。
- 默认禁用出错实例，避免每帧刷屏。
- editor Console 显示错误并提供选中 entity 的入口。
- release game 可配置为 fail-fast、disable-instance 或 log-only。

## 10. C# 后端设计

### 10.1 Build options

建议 CMake 选项：

```cmake
LEISURE_ENABLE_SCRIPTING=ON/OFF
LEISURE_SCRIPT_BACKEND_CSHARP=ON/OFF
LEISURE_SCRIPT_BACKEND_LUAU=ON/OFF
LEISURE_DOTNET_ROOT=/path/to/dotnet
```

规则：

- C++ native game development 不依赖这些选项。
- 默认可以先关闭 C# 后端，避免普通 C++ 构建依赖 .NET。
- 当 `LEISURE_SCRIPT_BACKEND_CSHARP=ON` 时，配置阶段必须找到 .NET SDK 或
  runtime hosting headers/libs，否则 fail fast。
- 不使用 `FetchContent`、`ExternalProject` 或配置时下载。
- 如果后续 vendored hosting headers，必须放进 `third_party/` 并附 license。
- 打包时把 `hostfxr`、runtimeconfig、managed assemblies 和脚本 DLL 放在可诊断
  的 runtime layout 下。

### 10.2 Managed projects

建议目录：

```text
scripting/csharp/Leisure.Runtime/
  Leisure.Runtime.csproj
  Behaviour.cs
  Entity.cs
  Transform.cs
  Attributes.cs
  NativeMethods.cs

examples/scripting_csharp/
  scripts/GameScripts.csproj
  scripts/PlayerController.cs
```

C# API：

```csharp
namespace Leisure;

public abstract class Behaviour {
    public Entity Entity { get; internal set; }
    public Transform Transform => Entity.Transform;

    protected virtual void OnStart() {}
    protected virtual void OnEnable() {}
    protected virtual void OnDisable() {}
    protected virtual void OnFixedUpdate(float deltaTime) {}
    protected virtual void OnUpdate(float deltaTime) {}
    protected virtual void OnLateUpdate(float deltaTime) {}
    protected virtual void OnDestroy() {}
}
```

示例：

```csharp
using Leisure;

namespace Game;

public sealed class Rotator : Behaviour {
    [Expose, Range(-360.0f, 360.0f)]
    public float Speed = 90.0f;

    protected override void OnUpdate(float dt) {
        Transform.Rotate(0.0f, Speed * dt, 0.0f);
    }
}
```

### 10.3 Native ABI

C# 不直接调用 C++ 类成员。使用稳定 C ABI 和 handle。

```cpp
extern "C" {
    LEISURE_SCRIPT_API leisure_script_result
    leisure_script_transform_get_position(
        leisure_entity_handle entity,
        leisure_script_vec3* out_position);

    LEISURE_SCRIPT_API leisure_script_result
    leisure_script_transform_set_position(
        leisure_entity_handle entity,
        leisure_script_vec3 position);
}
```

规则：

- ABI 类型只用 POD：整数、浮点、bool、固定布局 struct、UTF-8 string view。
- 不跨边界传 `std::string`、`std::vector`、glm 类型、C++ exceptions。
- 所有 engine object 都用 handle，handle 内部带 generation。
- C# wrapper 把 native error code 转换成 managed exception 或 structured log。
- 脚本 API 先覆盖 Entity、Transform、Time、Input 和少量 Physics query。
- Renderer/RHI 不开放给第一版脚本。

### 10.4 Loading and reload

第一版 C# loading：

```text
ScriptSystem.Initialize
  -> CSharpScriptBackend loads hostfxr
  -> starts .NET runtime from Leisure.Runtime.runtimeconfig.json
  -> loads Leisure.Runtime.dll
  -> loads GameScripts.dll
  -> asks managed side for script descriptors
  -> creates instances for ScriptComponent
```

热重载策略：

- editor 中编译到时间戳目录，例如 `Library/ScriptAssemblies/20260705_120103/`。
- 新 assembly 进入新的 collectible load context。
- reload 前保存 serialized property overrides。
- 调用旧实例 `OnDisable` / `OnDestroy`。
- 请求 unload 旧 load context。
- 创建新实例并恢复 property overrides。
- 编译失败时继续运行旧 assembly。
- unload 失败时记录诊断，并提示重启 Play Mode 或 editor。

第一版不要求无缝保留所有 runtime state。优先保证 editor 不崩、旧脚本不被破坏、
诊断可理解。

### 10.5 C# manifest

C# backend 生成或导出 manifest：

```json
{
  "backend": "csharp",
  "assembly": "GameScripts.dll",
  "api_version": 1,
  "types": [
    {
      "name": "Game.Rotator",
      "display_name": "Rotator",
      "base": "Leisure.Behaviour",
      "properties": [
        {
          "name": "Speed",
          "type": "Float",
          "default": 90.0,
          "min": -360.0,
          "max": 360.0
        }
      ]
    }
  ]
}
```

用途：

- editor 不需要执行 gameplay assembly 也能显示可添加脚本类型。
- `.lescene` 可以验证脚本类型是否仍存在。
- asset diagnostics 可以报告 missing script、field removed、type mismatch。

## 11. Luau 后端设计

Luau 后端后置实现，但从第一天预留接口。

推荐脚本形态：

```lua
local Player = {}

Player.Speed = 5.0

function Player:OnUpdate(dt)
    local p = self.transform:get_position()
    p.x = p.x + self.Speed * dt
    self.transform:set_position(p)
end

return Player
```

规则：

- `.luau` 文件作为资产扫描。
- 默认 sandbox，不暴露任意文件系统、进程、网络接口。
- 每个 script instance 拥有独立环境或隔离 state/thread。
- `self.entity` 和 `self.transform` 是 native handle wrapper。
- 通过 manifest 描述公开字段：

```json
{
  "backend": "luau",
  "type": "scripts/player.luau",
  "properties": [
    { "name": "Speed", "type": "Float", "default": 5.0 }
  ]
}
```

## 12. Editor 和序列化

### 12.1 EditorDocument 数据

建议新增：

```cpp
struct EditorScriptComponentData {
    std::string backend = "csharp";
    std::string type;
    std::string asset_path;
    bool enabled = true;
    std::map<std::string, SerializationValue> properties;
};
```

`EditorEntity` 增加：

```cpp
std::vector<EditorScriptComponentData> scripts;
```

脚本允许多个实例，所以不要用 `bool has_script`。

如果注册了 C++ native component，建议另建：

```cpp
struct EditorNativeComponentData {
    std::string type;
    bool enabled = true;
    std::map<std::string, SerializationValue> properties;
};

std::vector<EditorNativeComponentData> native_components;
```

这样 C++ native component 和 C#/Luau script 在 editor 数据中保持清晰分离。

### 12.2 .lescene schema

建议 schema v3：

```json
{
  "components": {
    "MeshRenderer": {},
    "NativeComponents": [
      {
        "type": "Game.PlayerMotor",
        "enabled": true,
        "properties": {
          "Speed": 5.0
        }
      }
    ],
    "Scripts": [
      {
        "backend": "csharp",
        "type": "Game.PlayerController",
        "asset": "scripts/GameScripts.csproj",
        "enabled": true,
        "properties": {
          "Speed": 6.5,
          "Target": { "entity": "enemy-001" }
        }
      }
    ]
  }
}
```

规则：

- Native C++ components 和 script components 分开保存。
- unknown native component type 保留数据，但 runtime 不创建实例。
- missing script type 保留数据，但 runtime 不创建实例。
- unknown fields 保留原始值，避免 editor round-trip 丢数据。

### 12.3 Inspector

Inspector 新增两个 section：

```text
Native Components
Scripts
```

Native Components：

- 从 native component registry 添加已注册 C++ component。
- 按 native descriptor 绘制字段。
- 未注册 component 显示 missing type 诊断。

Scripts：

- `Add Script` 从 `ScriptRegistry` 中选择 C# 或 Luau 类型。
- 显示 enable checkbox、backend、type、asset path、status。
- 按 `ScriptPropertyDescriptor` 绘制字段。
- 支持 remove、move up、move down、reset field to default。
- missing type 时显示诊断和 remove/replace action。

字段控件映射：

```text
Bool      -> Checkbox
Int       -> DragInt / SliderInt
Float     -> DragFloat / SliderFloat
String    -> InputText
Vec2/3/4  -> DragFloat2/3/4
Color     -> ColorEdit3/4
EntityRef -> entity picker
AssetRef  -> asset picker or drag/drop target
Enum      -> Combo
```

### 12.4 Asset Browser

新增资产类型：

```text
.cs                 ScriptSource
.csproj             ScriptProject
.dll                ScriptAssembly
.luau               ScriptSource
.lescriptmanifest   ScriptManifest
```

Asset Browser 支持：

- C# project build status。
- script manifest preview。
- script type count、property count、diagnostics。
- `.luau` syntax/manifest validation。
- 将 script type 拖到 Inspector 或 Viewport，为目标 entity 添加 `ScriptComponent`。
- scene reference diagnostics 包含 missing script asset、missing type、missing
  field、type mismatch。

## 13. Engine frame 集成

目标顺序：

```text
1. Platform events
2. Input update
3. ToolUI begin and callbacks
4. Application-level C++ callbacks
5. Scene command flush
6. NativeComponentSystem.StartPending
7. ScriptSystem.CreatePendingInstances
8. ScriptSystem.StartPending
9. Fixed tick loop
   - NativeComponentSystem.FixedUpdate
   - ScriptSystem.FixedUpdate
   - PhysicsStepSystem
   - PhysicsContactEventQueue
10. NativeComponentSystem.Update
11. ScriptSystem.Update
12. AnimationSystem
13. NativeComponentSystem.LateUpdate
14. ScriptSystem.LateUpdate
15. TransformSystem
16. PhysicsTransformSyncSystem
17. AudioSyncSystem
18. Camera/Light/Render extraction
19. Overlay callback
20. RenderGraph build and execute
21. Runtime overlay and ToolUI late passes
22. Present and stats finalize
```

迁移时可以先保持现有 `Engine` 大顺序，只把 `Scene::Update` 内部拆成：

```text
Scene::Update
  - command flush
  - native component lifecycle/update
  - ScriptSystem update, if enabled
  - transform update
```

脚本中创建/销毁 entity 或 component 的操作进入 command queue，在安全点 flush，
避免遍历中容器失效。

## 14. 脚本 API 初始范围

第一批 C#/Luau API 不要太大。

### 14.1 Entity

- `Name`
- `Enabled` / `Visible`
- `LayerMask`
- `Parent`
- `Children`
- `FindByName`
- `Destroy`

### 14.2 Transform

- `Position`
- `RotationEuler`
- `Scale`
- `WorldPosition`
- `Translate`
- `Rotate`
- `LookAt`

### 14.3 Time

- `DeltaTime`
- `FixedDeltaTime`
- `TimeSinceStartup`
- `FrameIndex`

### 14.4 Input

- `GetKey`
- `GetKeyDown`
- `GetKeyUp`
- `GetMouseButton`
- `MousePosition`
- action map query, 对接现有 `InputSystem`

### 14.5 Physics

第一版只暴露 high-level API：

- `Raycast`
- `AddForce`
- `SetLinearVelocity`
- collision callbacks

不暴露 Jolt 类型。

### 14.6 Resources

第一版只提供 high-level asset path loading：

- texture reference
- material reference
- audio clip reference, later
- prefab/scene loading, later

## 15. Play Mode 和热重载

Editor 已有 `EditorPlaySession`，脚本系统要与它配合。

进入 Play：

```text
EditorDocument snapshot
  -> SceneRuntimeBridge rebuild runtime Scene
  -> NativeComponentRegistry creates registered native components
  -> ScriptSystem loads project scripts
  -> ScriptSystem creates runtime instances
  -> mode = Play
```

停止 Play：

```text
ScriptSystem destroys runtime instances
  -> native components destroy
  -> unload/release backend runtime scene state
  -> restore EditorDocument snapshot
  -> SceneRuntimeBridge rebuild edit preview scene
  -> mode = Edit
```

Paused：

- 不调用 native `OnUpdate` / script `OnUpdate`。
- 不调用 fixed update。
- Inspector 可查看 runtime component/script status。
- 单步执行后续可加。

## 16. Diagnostics

错误类型：

- backend unavailable
- script project build failed
- manifest missing or invalid
- native component type missing
- script type missing
- property missing
- property type mismatch
- create instance failed
- callback exception
- reload failed
- assembly unload incomplete
- ABI version mismatch

每条 runtime error 至少包含：

```text
scene name
entity name
editor entity id, if available
runtime entity id, if available
component id
component/script type
backend, if script
callback
message
stack trace, if available
suggestion
```

Editor Console、Asset Browser diagnostics 和 runtime log 应消费同一套结构化诊断。

## 17. 测试计划

新增 engine tests：

```text
leisure_component_lifecycle_tests
  - start/enable/update/disable/destroy order
  - disabled before first update
  - destroy before start
  - add component during update
  - remove component during update
  - multiple components on one entity
  - SinglePerEntity policy

leisure_script_property_tests
  - property value serialization
  - default vs override
  - type mismatch diagnostics

leisure_script_registry_tests
  - C# manifest parse
  - Luau manifest parse
  - missing type diagnostics
```

新增 editor tests：

```text
leisure_editor_component_document_tests
  - add/remove/reorder native components
  - add/remove/reorder script components
  - serialize/deserialize NativeComponents and Scripts arrays
  - dirty tracking
  - missing component/script diagnostics

leisure_editor_script_manifest_tests
  - manifest parse
  - property descriptors
  - asset reference indexing
```

C# backend tests 在 option ON 时启用：

```text
leisure_csharp_script_host_tests
  - hostfxr load smoke
  - managed assembly load
  - create Behaviour instance
  - invoke OnUpdate
  - managed exception captured
```

Examples：

```text
examples/native_components
examples/scripting_csharp
examples/scripting_luau, later
```

## 18. 实施路线

### Phase 0: 删除旧脚本 API

- 删除 `SceneScript`。
- 删除 `SceneUpdateScript`。
- 删除 `SceneNode::AddScript`。
- 删除 `SceneNode::scripts_`。
- 删除 `Scene::CreateUpdateScript`。
- 删除或替换 `SceneNode::SetUpdateCallback`。
- 添加 `CallbackComponent` 作为 examples 的临时 lambda helper。
- 全量迁移 examples。

完成标准：

- `SceneNode::Update` 只处理 component lifecycle。
- 代码库无旧脚本 API 使用。
- examples 能编译运行。

### Phase 1: Component lifecycle 重构

- 引入 `ComponentId`。
- 明确 `ComponentMultiplicity`。
- 增加 `OnFixedUpdate` 和 `OnLateUpdate`。
- 引入 `SceneContext`。
- command queue 处理 update 中创建/销毁 component/entity。
- 添加 lifecycle tests。

完成标准：

- C++ 原生 gameplay component 成为稳定开发方式。
- component lifecycle 有单元测试。

### Phase 2: Native component registry

- 添加 C++ component descriptor。
- 支持字段 descriptor。
- 支持 editor 添加 registered native component。
- `.lescene` 保存 `NativeComponents`。

完成标准：

- C++ 组件可以被 editor 添加和保存。
- 未注册 C++ component 仍能从代码添加。

### Phase 3: ScriptComponent 和 ScriptRegistry

- 新增 `ScriptComponent`。
- 新增 `ScriptPropertyValue`、`ScriptPropertyDescriptor`、`ScriptRegistry`。
- `.lescene` 保存 `Scripts` 数组。
- editor Inspector 绘制 script fields。

完成标准：

- 即使 C# backend 未启用，editor 也能保存脚本挂载数据。
- missing type 有诊断。

### Phase 4: Minimal C# backend

- CMake option 接入 .NET hosting。
- 新增 `Leisure.Runtime` managed API。
- 实现 Transform/Entity/Time/Input 最小 ABI。
- 加载 `GameScripts.dll`。
- 支持 `OnStart`、`OnEnable`、`OnUpdate`、`OnDisable`、`OnDestroy`。

完成标准：

- `examples/scripting_csharp` 可以旋转 cube。
- C# exception 被捕获并显示在 log/editor console。

### Phase 5: C# manifest 和 Inspector 字段

- C# attributes 生成 manifest。
- Inspector 读取 descriptor 绘制字段。
- `.lescene` 保存 property overrides。
- Play Mode 创建实例时应用 overrides。

完成标准：

- 用户可以在 editor 中调整 C# exposed fields。
- 保存、关闭、重开后行为一致。

### Phase 6: C# build 和 hot reload

- editor 增加 `Build Scripts`。
- C# 编译到时间戳目录。
- soft reload 保留 serialized properties。
- unload 失败有诊断和降级方案。

完成标准：

- 修改 C# 脚本后能在 Play Mode 中重新编译并重建实例。
- 编译失败不会破坏当前运行中的旧脚本。

### Phase 7: FixedUpdate、physics/input events

- C++ component 和 C# script 都支持 fixed update。
- input action events 进入 event queue。
- physics collision/trigger events 进入 event queue。
- script/native command queue 统一处理 entity/component mutation。

完成标准：

- character/controller 类逻辑可以稳定驱动物理。
- 事件派发不导致迭代中容器失效。

### Phase 8: Luau backend

- vendored Luau source under `third_party/`，或作为明确可选本地依赖。
- `.luau` asset scan 和 manifest。
- sandbox state。
- Transform/Entity 最小 API。

完成标准：

- `examples/scripting_luau` 可运行。
- Luau 无默认文件系统/网络能力。

### Phase 9: 混合 ECS 集成

- `EntityWorld` 接管 entity/component identity。
- `ScriptHostStore` 接管 `ScriptComponent` storage。
- `NativeComponentSystem` / `ScriptLifecycleSystem` / `ScriptUpdateSystem`
  进入 scene system sequence。
- `SceneNode` 成为 facade，脚本使用 `EntityId` handle。

完成标准：

- 与 `docs/HYBRID_ECS_DESIGN.md` 对齐。
- render extraction、physics sync、audio sync、native components 和 scripts 都由系统
  调度。

## 19. 推荐第一批代码改动

最小高价值切片：

1. 删除 `SceneScript` 和 `SceneUpdateScript`。
2. 删除 `SceneNode::scripts_` 和 `SceneNode::AddScript`。
3. 删除 `Scene::CreateUpdateScript`。
4. 添加 `CallbackComponent`。
5. 把 examples 中 `CreateUpdateScript` 改为 `CallbackComponent` 或显式 C++
   component。
6. 把 `examples/gltf_demo` 的 `SceneScript` 派生类改为 `Component`。
7. 添加 `leisure_component_lifecycle_tests`。
8. 更新 `Readme.md` 和 `docs/HYBRID_ECS_DESIGN.md` 中的旧脚本描述。

这个切片会让项目立即进入“脚本也是 component 数据，C++ gameplay 是 native
component”的新方向。后续 C# 后端不需要兼容旧 `SceneScript`，设计会清爽很多。

## 20. 最终 API 体验示例

C++ native gameplay：

```cpp
class Rotator final : public leisure::Component {
public:
    explicit Rotator(float speed) : speed_(speed) {}

protected:
    void OnUpdate(leisure::SceneContext& context, float dt) override {
        auto& transform = context.GetTransform(GetEntityId());
        transform.Rotate(leisure::Vec3(0.0f, speed_ * dt, 0.0f));
    }

private:
    float speed_ = 1.0f;
};

auto node = scene.CreateNode("Cube");
node->AddComponent<Rotator>(1.5f);
```

C++ quick callback：

```cpp
auto controller = scene.CreateNode("Controller");
controller->AddComponent<leisure::CallbackComponent>(
    [](leisure::SceneContext& context, float dt) {
        // Temporary C++ example glue, not serialized as script.
    });
```

C# gameplay:

```csharp
using Leisure;

namespace Game;

public sealed class Rotator : Behaviour {
    [Expose, Range(-360.0f, 360.0f)]
    public float Speed = 90.0f;

    protected override void OnUpdate(float dt) {
        Transform.Rotate(0.0f, Speed * dt, 0.0f);
    }
}
```

`.lescene`:

```json
{
  "components": {
    "Scripts": [
      {
        "backend": "csharp",
        "type": "Game.Rotator",
        "enabled": true,
        "properties": {
          "Speed": 120.0
        }
      }
    ]
  }
}
```

## 21. Decision summary

- `SceneScript`：删除。
- `SceneUpdateScript`：删除。
- `SceneNode::AddScript`：删除。
- `Scene::CreateUpdateScript`：删除。
- `SceneNode::SetUpdateCallback`：建议删除，改用 `CallbackComponent`。
- C++ 直接开发游戏：保留并强化，通过 `Component` / native component registry。
- C#：主 gameplay scripting 后端。
- Luau：后续轻量/sandbox/mod 后端。
- `ScriptComponent`：C#/Luau 的可序列化脚本挂载数据。
- `ScriptSystem`：C#/Luau lifecycle、后端、错误诊断和 reload 入口。

这条路线牺牲早期 API 兼容，换来更统一的 component 模型、更清晰的 C++ native
开发路径，以及更适合 editor、Play Mode、序列化和未来 ECS 的脚本架构。
