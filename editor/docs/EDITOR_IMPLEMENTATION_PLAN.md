# Leisure Editor Implementation Plan

Status: 2026-07-01

本文档描述 `leisure_engine` 编辑器的可落地实现方案。目标是先做出一个能真实创建、编辑、保存、加载场景的独立编辑器程序，再逐步把稳定能力沉淀回引擎公共 API。

## 1. 目标

第一阶段编辑器应解决这些问题：

- 能启动一个独立的 `leisure_editor` 可执行程序。
- 能打开或创建编辑器项目，项目指向一个资产根目录和一个默认场景文件。
- 能创建、选择、重命名、删除、复制、移动场景节点。
- 能编辑节点 Transform、可见性、层级关系，以及基础组件参数。
- 能添加基础渲染对象、相机、灯光和环境贴图。
- 能保存、加载编辑器场景文件，并保证运行时 GPU 句柄不进入存档。
- 能在编辑视图中预览场景，支持编辑相机移动、对象选择和基础变换手柄。
- 能通过现有引擎资源系统加载纹理、glTF、环境贴图和程序化网格。

暂不把第一版目标扩大到这些范围：

- 完整 Prefab 系统。
- 脚本语言或热重载脚本运行时。
- 多人协作编辑。
- 复杂动画曲线编辑器。
- 完整材质图编辑器。
- 非 Vulkan 后端专门适配。
- 生产级资产导入流水线和 GUID 重写工具。

## 2. 当前基础判断

当前仓库状态对编辑器比较有利：

- `editor/` 目录存在，但尚未接入根 `CMakeLists.txt`，`editor/CMakeLists.txt` 为空。
- `Engine` 已拥有窗口、RHI、swapchain、renderer、scene、input、event、resource、performance、ToolUI、OverlayUI 等核心子系统。
- `Scene` 和 `SceneNode` 已有层级、Transform、MeshRenderer、LightComponent、CameraComponent、脚本和 draw-call 提交通路。
- `ResourceManager` 和 `RenderAssetManager` 已能加载 glTF、纹理、环境贴图、程序化网格，并能把 CPU 资源注册为 renderer handles。
- `SaveSystem` 和 `SerializationValue` 已提供版本化 JSON 保存、checksum、异步写入和备份恢复能力。
- `RenderTexture` 路径存在，可作为后续嵌入式编辑视口基础。
- `ToolUI` 已是后端无关的调试 UI 抽象，但目前控件集偏小，不足以支撑完整编辑器。

最大缺口：

- `SceneNode` 没有稳定实体 ID，不能直接作为编辑器文档主键。
- 组件没有反射或通用属性描述，Inspector 需要先从已知组件手写适配。
- 场景没有通用序列化格式，运行时 handles 不能直接保存。
- ToolUI 缺少菜单、树、输入文本、表格、上下文菜单、图片、拖拽、可选择项、子窗口、焦点和 hover 查询等编辑器基础控件。
- 编辑器视口需要输入路由、拾取、手柄和 render texture 展示能力。

因此第一版要采用“编辑器文档模型 + 运行时 Scene 同步”的结构，而不是直接把 `Scene` 当存档数据结构。

## 3. 总体架构

编辑器分成四层：

1. `EditorApp`
   - 拥有 `leisure::Engine` 生命周期。
   - 配置 `EngineConfig`，启用 ToolUI、性能统计、资源搜索路径。
   - 注册 update、ToolUI、RenderGraph 回调。

2. `EditorContext`
   - 当前项目、当前文档、选择集、编辑模式、命令栈、日志、状态栏消息。
   - 持有 `Engine*`、`Scene*`、`ResourceManager*`、`RenderAssetManager*` 的非 owning 指针。

3. `EditorDocument`
   - 纯数据文档，包含稳定 ID、层级、组件数据、资产相对路径和编辑器设置。
   - 不保存 `MeshHandle`、`TextureHandle`、`PipelineHandle`、`SceneNode*` 等运行时对象。

4. `SceneRuntimeBridge`
   - 把 `EditorDocument` 同步到运行时 `Scene`。
   - 维护 `EditorEntityId -> SceneNode*` 映射。
   - 第一版可以对结构变化做整场景重建，对 Transform、name、visible 等高频字段做增量同步。

建议目录：

```text
editor/
  CMakeLists.txt
  docs/
    EDITOR_IMPLEMENTATION_PLAN.md
  include/leisure/editor/
    editor_app.h
    editor_context.h
    editor_document.h
    editor_ids.h
    editor_project.h
    editor_panel.h
    editor_command.h
    scene_runtime_bridge.h
    scene_serializer.h
    asset_database.h
  src/
    main.cpp
    editor_app.cpp
    editor_context.cpp
    editor_document.cpp
    editor_project.cpp
    scene_runtime_bridge.cpp
    scene_serializer.cpp
    asset_database.cpp
    commands/
      create_entity_command.cpp
      delete_entity_command.cpp
      set_property_command.cpp
      reparent_entity_command.cpp
    panels/
      main_menu_panel.cpp
      hierarchy_panel.cpp
      inspector_panel.cpp
      viewport_panel.cpp
      asset_browser_panel.cpp
      console_panel.cpp
      performance_panel.cpp
```

## 4. 编辑器项目与场景格式

### 4.1 Project

项目文件建议使用 `.leisureproject`，存放在项目根目录：

```json
{
  "schema_version": 1,
  "name": "Example Project",
  "asset_root": "assets",
  "startup_scene": "scenes/main.lescene",
  "editor": {
    "last_open_scene": "scenes/main.lescene"
  }
}
```

第一版资产引用使用项目根目录下的规范化相对路径，例如 `assets/models/tree.glb`。等项目开始变大，再增加 asset manifest 和 GUID。

### 4.2 Scene

场景文件建议使用 `.lescene`，底层通过现有 `SaveSystem` 和 `SerializationValue` 保存：

```json
{
  "schema_version": 1,
  "scene": {
    "id": "scene_uuid",
    "name": "Main",
    "environment": {
      "path": "assets/env/quarry_01_1k.exr",
      "intensity": 1.0,
      "cube_face_size": 512,
      "create_skybox": true
    },
    "entities": [
      {
        "id": "entity_uuid",
        "name": "Cube",
        "parent": "",
        "visible": true,
        "layer_mask": 1,
        "transform": {
          "position": [0, 0, 0],
          "rotation_euler": [0, 0, 0],
          "scale": [1, 1, 1]
        },
        "components": [
          {
            "type": "MeshRenderer",
            "mesh": {
              "kind": "procedural",
              "name": "cube",
              "submesh": 0
            },
            "material": {
              "shader": {
                "vertex": "pbr.slang",
                "fragment": "pbr.slang"
              },
              "base_color": [1, 1, 1, 1],
              "metallic": 0.0,
              "roughness": 0.5,
              "textures": {}
            }
          }
        ]
      }
    ]
  }
}
```

规则：

- `id` 必须稳定，重命名和移动不能改变 ID。
- `parent` 为空表示根节点。
- 运行时 handles 不保存，只保存资产路径、程序化资源名和参数。
- 组件 `type` 使用稳定字符串，后续迁移通过 `schema_version` 处理。
- glTF 第一版可以用一个 `GLTFScene` 组件表示外部模型实例，也可以导入时展开为多个实体。建议先保留外部模型实例，减少保存复杂度。

## 5. 核心模块设计

### 5.1 EditorApp

职责：

- 创建 `EngineConfig`：
  - `application_name = "Leisure Editor"`
  - `window_title = "Leisure Editor"`
  - `enable_tool_ui = true`
  - `enable_performance_stats = true`
  - `enable_physics = false`，Play Mode 再启用或单独配置
  - `asset_search_paths` 来自当前项目
- 在 `OnStart` 或初始化阶段创建默认编辑场景、默认相机和基础灯光。
- 每帧更新编辑相机、命令队列、文件监听和 runtime bridge。
- 绘制所有 editor panels。

第一版可以直接把 `EditorApp` 做成普通可执行程序中的应用类，不急于放入引擎公共 API。

### 5.2 EditorContext

建议字段：

- `EditorProject project`
- `EditorDocument document`
- `Selection selection`
- `CommandStack commands`
- `SceneRuntimeBridge runtime_bridge`
- `AssetDatabase assets`
- `EditorCamera editor_camera`
- `EditorMode mode`，取值为 `Edit`、`Play`、`Paused`
- `bool document_dirty`
- `std::vector<EditorLogEntry> log`

上下文只拥有编辑器状态，不拥有引擎核心对象。

### 5.3 EditorDocument

纯数据结构，负责：

- 创建实体、删除实体、调整 parent。
- 存取组件数据。
- 维护 ID 唯一性。
- 提供按 ID 查找、遍历 children、复制子树。
- 标记 dirty revision。

不要在 `EditorDocument` 内加载 GPU 资源。这样文档层可以做纯单元测试。

### 5.4 SceneRuntimeBridge

职责：

- `Rebuild(Scene&, RenderAssetManager&)`：从文档重建运行时 scene。
- `SyncChangedEntities(...)`：同步 Transform、name、visible、layer 等轻量变化。
- `ResolveEntity(SceneNode*)` 和 `ResolveNode(EditorEntityId)`：提供选择映射。
- 统一加载材质、mesh、texture、environment。

第一版策略：

- 新建、删除、reparent、组件类型变化时整场景重建。
- Transform、可见性、灯光数值、材质标量改动时增量更新。
- 每次重建后恢复选择集。

### 5.5 SceneSerializer

职责：

- `Load(path) -> EditorDocument`
- `Save(path, document)`
- 使用 `SaveSystem` 的 schema version、checksum 和 backup 能力。
- 注册场景格式 migration。

第一版 migration 至少预留接口，即使只有 v1。

### 5.6 AssetDatabase

第一版保持轻量：

- 扫描项目 `asset_root`。
- 记录路径、扩展名、文件大小、修改时间。
- 根据扩展名分类：
  - `.glb`、`.gltf`
  - `.png`、`.jpg`、`.jpeg`、`.ktx2`
  - `.hdr`、`.exr`
  - `.slang`
  - `.lescene`
- 提供路径规范化和过滤搜索。
- 导入动作先调用现有 `ResourceManager` 或 `RenderAssetManager`。

后续再增加：

- Asset GUID manifest。
- 缩略图缓存。
- 依赖图。
- 导入设置缓存。

### 5.7 CommandStack

所有会修改文档的 UI 操作都走命令：

- `CreateEntityCommand`
- `DeleteEntityCommand`
- `DuplicateEntityCommand`
- `ReparentEntityCommand`
- `SetTransformCommand`
- `SetComponentPropertyCommand`
- `AddComponentCommand`
- `RemoveComponentCommand`

命令要求：

- `Do(EditorContext&)`
- `Undo(EditorContext&)`
- `GetName()`
- 可合并连续拖拽，例如 Transform slider 拖动期间只形成一个撤销项。

这样第一版就能提供可靠 undo/redo，并且比之后补救更便宜。

### 5.8 Panels

第一版建议固定窗口布局，不先追求完整 docking：

- Main Menu
  - New Project、Open Project、Save Scene、Save Scene As、Undo、Redo、Play、Stop。
- Hierarchy
  - 树状展示实体。
  - 支持选择、重命名、右键创建/删除、拖拽 reparent。
- Inspector
  - 显示当前选择。
  - 编辑 Transform、MeshRenderer、Light、Camera 基础属性。
  - 第一版多选只显示 common fields 或提示 mixed selection。
- Viewport
  - 第一版可直接用主 backbuffer 场景作为背景，ToolUI panel 覆盖在上面。
  - 第二阶段改成 render texture 嵌入 ToolUI image，支持多个视口和游戏预览窗口。
- Asset Browser
  - 目录树、文件列表、搜索、拖拽资产到 viewport 或 inspector。
- Console
  - 展示编辑器日志、资源加载错误、保存错误。
- Performance
  - 复用 `PerformanceStats`。

Panel 使用统一接口：

```text
EditorPanel::Draw(ToolUI& ui, EditorContext& context)
```

不要在 panel 里直接包含 `<imgui.h>`。缺少控件时扩展 `ToolUI` 的后端无关接口。

## 6. ToolUI 扩展计划

编辑器最先需要扩展这些通用控件：

- 菜单：main menu bar、menu、menu item。
- 布局：same line、spacing、child region、available content size。
- 文本输入：input text、input int、input float、drag float、drag float3。
- 树和选择：tree node、selectable、multi-select 基础状态。
- 弹窗：context popup、modal popup。
- 表格或列：用于 asset browser 和 inspector。
- 图片：显示 renderer-owned `TextureHandle` 或专用 `ToolUIImageHandle`。
- 拖拽：begin drag source、accept drag payload。
- 状态查询：item hovered、item active、window focused、mouse position。

落地原则：

- 只有通用控件进入 `engine/include/leisure/ui/tool_ui.h`。
- Dear ImGui 细节继续留在 `engine/src/ui/`。
- 不向 public header 暴露 `ImVec*`、ImGui flags、Vulkan handles 或平台窗口句柄。
- 如果某能力只对编辑器有意义，优先放在 `editor/src/` 的 panel 或 service 内，而不是扩大引擎 public API。

## 7. Viewport、选择和手柄

### 7.1 第一版 Viewport

最小可行方案：

- 场景渲染到 backbuffer。
- ToolUI 绘制 hierarchy、inspector、asset browser 等固定窗口。
- 编辑相机控制只在鼠标不被 ToolUI 捕获时生效。
- 点击选择先做 CPU ray picking。

优点是立刻可运行，不需要先解决 ToolUI 图片显示。

### 7.2 第二阶段 Viewport

更接近正式编辑器的方案：

- 用 `IRenderer::CreateRenderTexture` 创建 editor viewport color/depth。
- 在 `Engine::SetRenderGraphCallback` 中添加视口 scene pass。
- 在 `ViewportPanel` 里用 ToolUI image 显示 render texture。
- viewport resize 时调用 `ResizeRenderTexture`。
- 输入只在 viewport panel hover/focus 时传递给 editor camera、selection 和 gizmo。

需要补齐：

- ToolUI image 对 renderer texture 的展示能力。
- Viewport panel content rect 查询。
- 鼠标坐标从屏幕空间转换到 viewport normalized coordinates。

### 7.3 Picking

第一版 CPU picking：

- 从 editor camera 和鼠标位置生成 ray。
- 对每个可选实体做包围球或 AABB 测试。
- Mesh bounds 可在加载或上传时缓存，程序化 mesh 可直接计算。
- 没有 bounds 的实体只参与 hierarchy 选择，不参与 viewport 点击。

第二阶段 GPU picking：

- 增加 editor-only object-id render pass。
- 每个实体写入 32-bit ID 到 offscreen texture。
- 点击时读取单像素 ID。
- 该路径要保持在编辑器或抽象 RenderGraph 里，不要污染游戏 shader 约定。

### 7.4 Gizmo

建议顺序：

1. 先实现 Transform Inspector 数值编辑。
2. 再实现 viewport 中的平移 gizmo。
3. 再补旋转、缩放、local/world space、snap。

可复用 `examples/common/gizmo_utils.h` 中的线框 mesh 思路，但不要让 editor 依赖 examples。需要时把通用线框生成能力移动到 `editor/src/gizmo/` 或引擎 debug draw API。

## 8. Play Mode

Play Mode 不要直接修改编辑文档。

建议流程：

1. 点击 Play 时保存当前 `EditorDocument` 快照。
2. 从快照构建运行时 scene。
3. 启用 physics、audio、scripts 等运行时更新。
4. Inspector 默认只读，或明确标记为 runtime override。
5. 点击 Stop 时销毁运行时 scene，恢复编辑文档和编辑场景。

第一版可以只实现按钮和模式切换，不启用复杂运行时脚本。等游戏层 API 稳定后再扩展。

## 9. CMake 和构建接入

建议新增选项：

```text
LEISURE_BUILD_EDITOR，默认 OFF
```

根 `CMakeLists.txt`：

- 保持 examples 选项不变。
- 当 `LEISURE_BUILD_EDITOR` 为 ON 时 `add_subdirectory(editor)`。

`editor/CMakeLists.txt`：

- 新增 `leisure_editor` executable。
- 链接 `leisure_engine`。
- 不直接链接或公开 `leisure_imgui`。
- 复用 `leisure_copy_runtime_assets` 拷贝 engine shaders。
- 第一版可把 editor test assets 指向 examples 中已有资产，但文档和 CMake 中要明确它是开发验证用。

验证：

```sh
cmake -S . -B build -DLEISURE_BUILD_EDITOR=ON
cmake --build build --target leisure_editor
./build/bin/leisure_editor
```

## 10. 里程碑

### M1: Editor Shell

交付：

- `LEISURE_BUILD_EDITOR` 选项。
- `leisure_editor` 可执行程序。
- 启动窗口、ToolUI 面板框架、菜单栏、日志面板。
- 默认空 scene、编辑相机、基础 directional light。
- 能退出、显示性能统计。

验收：

- `cmake -S . -B build -DLEISURE_BUILD_EDITOR=ON` 成功。
- `cmake --build build --target leisure_editor` 成功。
- 启动后看到场景背景和编辑器面板。

### M2: Document、Hierarchy、Inspector

交付：

- `EditorDocument` 和稳定 entity ID。
- 创建、删除、重命名、reparent。
- Transform inspector。
- 保存和加载 `.lescene`。
- Undo/redo 基础命令栈。
- `SceneRuntimeBridge` 同步到运行时 Scene。

验收：

- 创建 3 个实体，调整层级和 Transform，保存后重启编辑器能恢复。
- Undo/redo 对创建、删除、Transform 修改有效。
- `.lescene` 中没有 runtime handles。

### M3: Render Components 和 Assets

交付：

- MeshRenderer inspector。
- 创建程序化 cube、sphere、plane。
- 加载 texture、glTF、environment。
- Asset Browser 文件扫描和拖拽创建对象。
- 材质基础参数编辑。

验收：

- 从 asset browser 拖入 glTF 后能在场景中显示。
- 修改材质颜色、roughness、metallic 后即时更新。
- 保存加载后资产引用仍然是相对路径。

### M4: Viewport、Picking、Gizmo

交付：

- render texture viewport panel。
- viewport resize。
- CPU picking。
- 平移 gizmo。
- editor camera orbit/fly controls。

验收：

- 点击 viewport 中对象能同步 hierarchy 和 inspector 选择。
- 拖动 gizmo 能修改 Transform，并产生可撤销命令。
- ToolUI 捕获鼠标时相机不会移动。

### M5: Lights、Camera、Physics Preview

交付：

- LightComponent inspector，支持 directional、point、spot、area 基础字段。
- CameraComponent inspector，支持 FOV、near/far、设为预览相机。
- Physics body 基础预览，如果当前 public API 已足够则接入。
- 运行时性能和 draw stats 面板。

验收：

- 添加不同灯光能影响场景。
- 编辑相机和 scene camera 可以切换预览。
- 如果启用 physics preview，Stop 后文档 Transform 恢复编辑态。

### M6: Project Workflow 和稳定性

交付：

- New/Open Project。
- Recent projects。
- Dirty state、关闭确认。
- 文件保存错误和 backup 恢复提示。
- 基础单元测试。
- 最小使用文档。

验收：

- 可以从空目录创建项目并保存默认场景。
- 误删或损坏 scene 文件时能给出清晰错误。
- 非渲染核心逻辑有测试覆盖。

## 11. 需要优先补齐的引擎 API

优先级从高到低：

1. ToolUI 控件扩展。
2. ToolUI image 显示 renderer texture。
3. Viewport content rect、hover、focus、mouse position 查询。
4. ResourceManager 或 RenderAssetManager 的资源错误信息返回。
5. Mesh bounds 查询或缓存，用于 CPU picking。
6. Material 和 Shader 的可编辑属性描述。
7. SceneNode 或 Component 的可选 editor metadata，谨慎设计，不要把 editor-only 状态混入 runtime hot path。

这些 API 都应保持后端无关，不暴露 Vulkan、Dear ImGui、GLFW 类型。

## 12. 测试和验证策略

非渲染测试优先：

- `EditorDocument` ID 唯一性、层级操作、删除子树。
- `SceneSerializer` save/load roundtrip。
- migration。
- `CommandStack` undo/redo。
- path normalization。
- asset database extension classification。

渲染和交互测试：

- 启动 `leisure_editor`。
- 创建程序化 mesh 后能显示。
- 保存加载后画面一致。
- glTF 拖入场景可见。
- render texture viewport resize 后不崩溃。
- ToolUI 捕获输入时 editor camera 不响应。

如果本地环境无法运行图形程序，提交说明中要明确只完成了 configure/build 或非渲染测试。

## 13. 风险与缓解

- ToolUI 扩展过快导致 public API 变乱。
  - 缓解：只加入编辑器和 examples 都可能复用的通用控件，命名保持后端无关。
- 直接序列化 runtime Scene 造成 handles、指针、生命周期混乱。
  - 缓解：坚持 `EditorDocument` 作为唯一保存源。
- 第一版过早做复杂 docking 和多视口。
  - 缓解：先固定窗口布局，等 document 和保存链路稳定后再改 layout。
- glTF 展开实体会让保存格式复杂。
  - 缓解：第一版把 glTF 当外部模型实例，后续再支持“转为可编辑实体层级”。
- Play Mode 修改编辑场景导致状态污染。
  - 缓解：Play 使用文档快照和独立 runtime scene，Stop 必须恢复。
- Asset 路径跨平台不稳定。
  - 缓解：所有保存路径都相对项目根目录，内部统一正斜杠。

## 14. 推荐实施顺序

1. 先实现 M1，让编辑器能作为真实程序启动。
2. 补 ToolUI 最小控件：菜单、树、input text、drag float3、selectable、popup。
3. 实现 `EditorDocument`、serializer、hierarchy、inspector、undo/redo。
4. 实现 runtime bridge，从文档驱动 Scene。
5. 接入程序化 mesh 和基础材质。
6. 加 Asset Browser 和 glTF/environment。
7. 再做 render texture viewport、picking、gizmo。
8. 最后做 Play Mode、项目流、测试和文档。

这条路径每一步都有可运行结果，不要求一次性改造引擎架构，也能避免把编辑器需求过早泄漏到渲染后端和运行时场景层。
