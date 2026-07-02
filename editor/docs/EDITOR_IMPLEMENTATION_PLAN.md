# Leisure Editor Implementation Plan

Status: 2026-07-02

Implementation progress:

- M1 editor shell is implemented behind `LEISURE_BUILD_EDITOR`.
- `leisure_editor` starts as a standalone executable, creates a default edit
  scene, enables ToolUI, and draws first-pass hierarchy, inspector, viewport,
  console, performance, and menu UI.
- `ToolUI` now has the first editor-oriented generic widgets: menu bars,
  menus, menu items, text input, float inputs, selectables, tree nodes, and
  basic same-line layout, plus backend-neutral drag/drop source and target
  helpers.
- The first M2 slice is implemented: editor scenes now have an
  `EditorDocument`, `.lescene` save/load via `SaveSystem`, and a
  `SceneRuntimeBridge` that rebuilds the runtime `Scene` from document data.
- The second M2 slice is implemented: editor modifications now flow through an
  undo/redo command stack, and basic reparenting is supported through entity
  parent IDs.
- The latest M3 asset-diagnostics slice is implemented: the Asset Browser
  shows current scene asset references and missing-reference counts.
- The latest M4 picking slice is implemented: viewport selection now uses
  editor-side mesh local bounds and ray/AABB tests instead of the earlier
  approximate sphere test.
- The latest M4 glTF-bounds slice is implemented: ResourceManager records
  mesh/model AABBs from glTF POSITION data, and editor picking/frame selection
  use those real model bounds before falling back to the conservative glTF box.
- The latest M4 viewport-navigation slice is implemented: Frame Selection moves
  the editor camera to fit the selected mesh bounds.
- The first M4 translate-gizmo interaction slice is implemented: viewport rays
  can pick X/Y/Z translate axes, drag the selected entity in world space, and
  commit one undoable transform command when the mouse is released.
- The latest M4 translate-gizmo visual slice is implemented: `ToolUI` can draw
  backend-neutral 2D lines/circles, and the Viewport overlays projected
  translate axes and endpoint handles on the render texture image.
- The latest M4 translate-gizmo picking slice is implemented: gizmo hover and
  mouse-down now use screen-space distances against the same projected axis
  segments that the Viewport draws.
- The latest M4 translate-gizmo clipping slice is implemented: projected
  translate axes that extend beyond the Viewport image are clipped to the
  image rect before drawing and hit testing.
- The latest M4 translate-gizmo threshold slice is implemented: clicking a
  translate axis captures it as a pending gizmo action, but transform edits do
  not begin until the mouse moves past a small screen-space threshold.
- The latest M4 viewport item-state slice is implemented: `ToolUI` exposes
  backend-neutral item active/clicked queries, and the Viewport image uses an
  interactive item id so selection, gizmo, and camera drag starts are owned by
  the viewport image instead of raw window hover.
- The latest M5 camera-visualization slice is implemented: the Viewport now
  overlays editor-only scene camera frustum lines and camera origin handles for
  visible CameraComponent entities, with active and selected cameras
  highlighted.
- The latest M5 camera-picking slice is implemented: Viewport clicks can select
  visible CameraComponent entities through the same screen-space frustum lines
  and origin handles used for the camera overlay, with hover highlighting.
- The latest M5 light-visualization slice is implemented: the Viewport now
  overlays editor-only light markers and direction/range hints for visible
  LightComponent entities, and clicks can select those light overlays before
  falling back to mesh picking.
- The latest M5 light-transform slice is implemented: point, spot, and area
  light positions now follow the entity world Transform, so Inspector edits,
  translate gizmo drags, overlays, serialized `light.position`, and runtime
  light submission stay consistent.
- The latest M5 preview-stats slice is implemented: the Performance panel now
  includes editor entity/component counts, runtime bridge node count, and
  physics body count so preview rebuild state is visible while editing.
- The latest M6 editor-interaction slice is implemented: menu shortcuts now
  run through keyboard input when ToolUI is not capturing text.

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

- `editor/` 已接入根 `CMakeLists.txt`，通过 `LEISURE_BUILD_EDITOR=ON`
  构建独立 `leisure_editor`。
- `Engine` 已拥有窗口、RHI、swapchain、renderer、scene、input、event、resource、performance、ToolUI、OverlayUI 等核心子系统。
- `Scene` 和 `SceneNode` 已有层级、Transform、MeshRenderer、LightComponent、CameraComponent、脚本和 draw-call 提交通路。
- `ResourceManager` 和 `RenderAssetManager` 已能加载 glTF、纹理、环境贴图、程序化网格，并能把 CPU 资源注册为 renderer handles。
- `SaveSystem` 和 `SerializationValue` 已提供版本化 JSON 保存、checksum、异步写入和备份恢复能力。
- `RenderTexture` 已用于嵌入式编辑 Viewport 的 color/depth target。
- `ToolUI` 已是后端无关的调试 UI 抽象，并已有菜单、树、输入文本、
  image、drag/drop、focus/hover 查询和 2D line/circle 绘制等第一批编辑器控件。

剩余主要缺口：

- `SceneNode` 没有稳定实体 ID，不能直接作为编辑器文档主键。
- 组件没有反射或通用属性描述，Inspector 需要先从已知组件手写适配。
- 场景已有第一版 `.lescene` 编辑器序列化，但 runtime handles 仍不能保存。
- ToolUI 仍缺少表格、上下文菜单、popup 等更完整的编辑器控件。
- 编辑器视口已有 render texture、输入路由、CPU picking 和第一版可视化
  translate gizmo；gizmo 命中已和屏幕绘制尺寸对齐，仍需要真实 mesh bounds、
  更完整的 gizmo 交互状态和图形化回归验证。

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

项目文件使用 `.leisureproject`，存放在项目根目录。底层使用
`SaveSystem` envelope 保存 schema version、checksum 和 backup；payload 形态为：

```json
{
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

当前实现说明：

- 已实现轻量 `AssetDatabase`，扫描编辑器 `assets/` 根目录并记录规范化相对路径。
- 已支持 `.glb`、`.gltf`、`.png`、`.jpg`、`.jpeg`、`.ktx2`、`.hdr`、`.exr`、`.slang` 和 `.lescene` 的类型分类。
- Asset Browser 已接入固定 ToolUI 面板，支持刷新、搜索、目录树过滤、选择和查看基础元数据。
- `leisure_editor_asset_database_tests` 覆盖扩展名分类、扫描结果、目录父级记录、
  搜索过滤、类型过滤、目录递归/非递归过滤、缺失 asset root 的空库容错和
  非目录 root 的错误报告。
- Asset Browser 选中项现在显示当前文件状态、大小、修改时间、目录和绝对路径，
  用作第一版资产详情/diagnostics。
- Asset Browser 现在会从当前 `EditorDocument` 收集 scene environment、
  glTF mesh 和 albedo texture 引用，显示引用总数、缺失数量、引用来源、
  用途和 resolved absolute path。
- glTF/glb 资产可以从 Asset Browser 创建为文档实体；保存时记录相对路径，不保存 runtime handles。
- Texture 资产可以从 Asset Browser 应用到当前选中的程序化 MeshRenderer，作为 albedo texture 相对路径保存。
- Environment 资产可以从 Asset Browser 应用为 scene-level IBL/skybox 设置，并在 Viewport 面板中调整 intensity、skybox 可见性或清空。
- Scene 资产可以从 Asset Browser 加载，或拖拽到 Viewport 加载；加载动作会复用 Project Workflow 的 dirty Save First / Discard / Cancel 保护。
- `SceneRuntimeBridge` 会把 `mesh.kind == "gltf"` 的实体加载成 runtime glTF 场景实例，并把实例节点挂到对应编辑器实体节点下用于预览。
- glTF MeshRenderer 已支持可选材质覆盖；开启 `override_material` 后会保存 base color、roughness 和 metallic，并在 runtime preview 中写入所有 glTF submesh material。
- Asset Browser 资产行已可拖拽到 Viewport；glTF 会创建实体，Texture 会应用到当前选中程序化 MeshRenderer，Environment 会应用为 scene-level IBL/skybox，Scene 会请求加载对应 `.lescene`。
- 尚未实现缩略图、预览图和更完整的底层 loader 错误详情展示。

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

现有构建选项：

```text
LEISURE_BUILD_EDITOR，默认 OFF
```

根 `CMakeLists.txt`：

- 保持 examples 选项不变。
- 当 `LEISURE_BUILD_EDITOR` 为 ON 时 `add_subdirectory(editor)`。

`editor/CMakeLists.txt`：

- 定义 `leisure_editor` executable。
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

Status: implemented as the initial standalone shell.

交付：

- `LEISURE_BUILD_EDITOR` 选项。
- `leisure_editor` 可执行程序。
- 启动窗口、ToolUI 面板框架、菜单栏、日志面板。
- 默认编辑 scene、编辑相机、基础 directional light。
- 能退出、显示性能统计。

验收：

- `cmake -S . -B build -DLEISURE_BUILD_EDITOR=ON` 成功。
- `cmake --build build --target leisure_editor` 成功。
- 启动后看到场景背景和编辑器面板。

当前实现说明：

- 默认场景暂时包含 `Preview Cube`、`Editor Camera` 和 `Key Light`。
- 场景仍直接由 runtime `Scene` 驱动，M2 会引入
  `EditorDocument` 作为保存源。
- Viewport 仍是 backbuffer 预览说明窗口，render texture 嵌入视口留到
  M4。

### M2: Document、Hierarchy、Inspector

Status: partially implemented, with the document/save/undo path in place.

交付：

- `EditorDocument` 和稳定 entity ID。
- 创建、删除、重命名、reparent。
- Transform inspector。
- 保存和加载 `.lescene`。
- Undo/redo 基础命令栈。
- `SceneRuntimeBridge` 同步到运行时 Scene。

当前实现说明：

- 已实现 `EditorDocument`、稳定 entity ID、默认文档、创建实体、删除实体、
  duplicate subtree、重命名、可见性、Transform 编辑和基础 reparent。
- 已实现 `.lescene` save/load，底层使用 `SaveSystem` envelope、checksum 和
  `.bak` fallback。
- 已实现 `SceneRuntimeBridge`，由 `EditorDocument` 重建 runtime `Scene`。
- Hierarchy 和 Inspector 已改为编辑文档数据，再同步到 runtime scene。
- Create 菜单目前支持 Empty Entity、Cube、Sphere、Plane、Ambient/
  Directional/Point/Spot/Area Light 和 Camera。
- 已实现 snapshot 型 undo/redo 命令栈；创建、复制、删除和 Inspector 修改都
  通过 command stack。
- reparent 可通过 Inspector 中的 `Parent Id` 输入完成，也可在 Hierarchy 中把
  实体拖到另一个实体或 `Scene Root` 上完成。Hierarchy 行使用稳定 `##entity id`
  UI label，避免 duplicate 后的同名实体撞后端 UI ID。
- Inspector 编辑仍采用整场景重建；后续再改增量同步、拖拽 reparent 和连续拖动
  命令合并。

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

当前实现说明：

- M3 的首个切片已完成：`AssetDatabase`、Asset Browser 面板、glTF/glb 资产创建实体、`.lescene` 相对路径保存和 runtime glTF 预览。
- M3 的第二个切片已完成：Create 菜单支持程序化 Cube、Sphere 和 Plane；MeshRenderer Inspector 支持编辑程序化材质的 base color、roughness 和 metallic。
- 程序化材质字段会保存到 `.lescene`，`SceneRuntimeBridge` 会同步到 runtime material，`simple_color` shader 已消费 roughness/metallic 以便编辑时可见。
- M3 的第三个切片已完成：Texture 资产可从 Asset Browser 应用到选中的程序化 MeshRenderer；`albedo_texture_path` 保存到 `.lescene`，runtime bridge 通过 `RenderAssetManager::LoadTexture` 绑定到 simple-color material。
- M3 的第四个切片已完成：Environment 资产可保存为 scene-level `environment` 设置；runtime rebuild 会重置 scene environment 后调用 `Engine::LoadEnvironmentMap` 应用 IBL，并可选择创建 skybox。
- M3 的第五个切片已完成：Asset Browser 扫描时收集资产目录和父目录，面板可通过目录树选择文件夹并递归过滤资产列表。
- M3 的第六个切片已完成：glTF MeshRenderer Inspector 支持开启 Override Material；`override_material`、base color、roughness 和 metallic 会保存到 `.lescene`，runtime bridge 会对所有 glTF submesh material 写入 `baseColorFactor`、`roughnessFactor` 和 `metallicFactor`，并关闭 albedo/metallic-roughness texture flag。
- M3 的第七个切片已完成：`ToolUI` 增加 backend-neutral drag/drop helpers；Asset Browser 资产行可拖拽到 Viewport，glTF drop 创建实体，Texture drop 应用到当前选中程序化 MeshRenderer，Environment drop 应用为 scene-level IBL/skybox。
- M3 的第八个切片已完成：Scene 资产可从 Asset Browser 按钮或 Viewport drop 触发 Load Scene，并复用 M6 的 dirty action guard。
- M3 的第九个切片已完成：runtime rebuild 加载 glTF、albedo texture、
  environment map 和 editor shader 前会报告请求路径、解析路径和
  ResourceManager search paths；缺失文件和 loader/烘焙失败会显示不同日志。
- M3 的第十个切片已完成：AssetDatabase 记录资产 size 和 last-write-time；
  Asset Browser 选中资产时显示文件状态、大小、修改时间、目录和绝对路径。
- M3 的第十一个切片已完成：新增 `EditorAssetReference` 收集当前场景引用的
  environment、glTF 和 albedo texture 资产；Asset Browser 显示引用总数、
  missing 数量、引用来源和用途，并允许选中缺失引用查看 resolved path。
- 缩略图、预览图和完整材质资产系统仍未完成。
- glTF 第一版按外部模型实例保存，不展开为可编辑子实体层级，后续再提供“转换为实体层级”的显式动作。
- 当前 glTF 预览依赖已有 `ResourceManager` 和 PBR shader；加载失败进入编辑器日志，后续还需要把底层 loader 的详细 warn/error 展示到 Asset Browser 或专门的 asset diagnostics 面板。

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

当前实现说明：

- M4 的首个切片已完成：`ToolUI` 支持 backend-neutral `Image(TextureHandle, width, height)` 和 content-region available size 查询；Vulkan/Metal 后端把抽象 renderer texture binding 转换为各自的 ImGui texture id。
- ToolUI late RenderGraph pass 会声明本帧 UI image 使用的 texture reads，避免 viewport color target 在 UI 采样前缺少图依赖。
- Editor Viewport 面板会根据面板内容区域创建或 resize color/depth render textures，RenderGraph 增加 `Editor Viewport` pass，把当前编辑场景从 `editor_camera_` 渲染到 offscreen color target，再在 ToolUI 面板中显示。
- M4 的第二个切片已完成：`ToolUI` 支持当前 window focus、item hover/rect 和 mouse-position 查询；Editor 会记录 viewport image rect、hover 状态和 UV 坐标，并通过 `InputSystem` 驱动 editor camera orbit、pan、zoom 和键盘移动。
- M4 的第三个切片已完成：Viewport 左键点击会从 editor camera 和 viewport UV 生成世界射线，对可见 Mesh 实体做文档侧近似 bounding-sphere CPU picking，并更新 `selected_entity_id_`，使 Hierarchy 和 Inspector 跟随选中。
- M4 的第四个切片已完成：新增 editor-only mesh bounds helper；procedural
  mesh 使用与生成器约定一致的 local AABB，viewport picking 改为把世界射线
  转换到 local space 并执行 ray/AABB 测试。
- M4 的第五个切片已完成：Viewport 面板和 View 菜单提供 `Frame Selection`；
  选中有 mesh bounds 的实体后，会根据 world bounds、当前 viewport aspect 和
  camera FOV 计算 orbit target/distance，让 editor camera 对准并容纳选中对象。
- M4 的第六个切片已完成：新增 editor-only `editor_transform` 与
  `editor_gizmo` helper；Viewport 左键命中选中实体的 X/Y/Z translate 轴后，
  可沿世界轴拖动实体。拖动过程中会刷新 runtime preview，鼠标释放时只压入
  一个 `Translate Gizmo` undo/redo 命令；有 parent 的实体会把 world-space
  轴向移动转换回 parent-local position。
- M4 的第七个切片已完成：`ToolUI` 新增 backend-neutral `DrawLine` 和
  `DrawCircleFilled` 2D 绘制原语；Viewport 会把选中实体的 translate gizmo
  轴线和端点投影到 render texture image 上叠加绘制，并用高亮颜色反馈当前
  hover/drag 轴。
- M4 的第八个切片已完成：translate gizmo 的 hover 和 mouse-down 命中改为
  screen-space 距离测试，复用同一组投影轴线 segment；命中半径现在以像素为
  单位，和绘制出的固定尺寸轴线/端点保持一致。
- M4 的第九个切片已完成：translate gizmo 的轴线端点可先投影到 viewport
  image 外，再用 2D 矩形裁剪回 image bounds；绘制和命中都使用裁剪后的
  screen-space segment，轴线部分出屏时不再整条消失。
- M4 的第十个切片已完成：translate gizmo 增加 screen-space drag threshold；
  mouse-down 命中轴线后先进入 pending 状态，鼠标移动超过阈值后才开始更新
  Transform，释放前没有实际移动则不会进入 undo stack。
- M4 的第十一个切片已完成：`ToolUI` 增加 backend-neutral item active/clicked
  查询；Viewport render texture image 现在通过稳定 item id 注册为可交互
  item，selection、gizmo 和 camera drag 的启动都以该 image item 的
  clicked/active 状态为准，而不再只依赖 window hover 与裸鼠标按键。
- M4 的第十二个切片已完成：ResourceManager 会在 glTF 加载阶段根据 POSITION
  顶点计算 Mesh AABB，并按 active scene 的 mesh instance transform 合并出
  GLTFModel AABB；Viewport picking 和 Frame Selection 对 glTF entity 会优先
  使用该真实模型 bounds，资源不存在或加载失败时才回退到保守 glTF bounds。
- 当前 translate gizmo 仍需要图形化运行验证，以及更完整的交互 polish。

验收：

- 点击 viewport 中 Mesh 对象能同步 hierarchy 和 inspector 选择。
- 拖动 gizmo 能修改 Transform，并产生可撤销命令。
- ToolUI 捕获鼠标时相机不会移动。

### M5: Lights、Camera、Physics Preview

交付：

- LightComponent inspector，支持 directional、point、spot、area 基础字段。
- CameraComponent inspector，支持 FOV、near/far、设为预览相机。
- Physics body 基础预览，如果当前 public API 已足够则接入。
- 运行时性能和 draw stats 面板。

当前实现说明：

- M5 的首个切片已完成：Create 菜单可创建 Ambient、Directional、Point、
  Spot 和 Area Light，LightComponent Inspector 可编辑 type、color、
  intensity，并按 light type 显示 position、direction、range。
- CameraComponent Inspector 目前支持 FOV、near plane、far plane 编辑，并
  提供 `Use As Preview Camera`，可把该 camera entity 的世界位置/方向和
  camera 参数同步到 editor viewport camera。
- M5 的第二个切片已完成：EditorDocument 新增 PhysicsBody 组件，`.lescene`
  会保存 motion、shape、collider 尺寸、mass、friction、restitution、
  gravity factor、CCD 和 sleeping 设置；procedural MeshRenderer 的
  Inspector 可添加/移除并编辑该组件。
- Viewport 面板新增 `Physics Preview` 开关；开启时 `SceneRuntimeBridge`
  会把 PhysicsBody 组件创建为 runtime `PhysicsWorld` bodies，关闭或重建
  scene 时销毁旧 body 并从文档数据恢复编辑态。
- Physics preview 第一版主要面向程序化 mesh。glTF wrapper 由于当前
  `SceneNode::AddChild` 尚未同步 Transform parent，不作为推荐入口。
- M5 的第三个切片已完成：`EditorDocument` 保存 `active_camera` scene
  camera slot，默认指向 `editor-camera`；CameraComponent Inspector 可设置或
  清空 scene camera，Hierarchy 会标记 active scene camera，Viewport 可开启
  `Preview Scene Camera`，用该 camera entity 的世界 Transform 和 camera
  参数锁定预览。锁定时仍可点击选择对象，但 editor orbit/pan/wasd camera
  input 会暂停。
- M5 的第四个切片已完成：CameraComponent Inspector 新增
  `Match To Viewport Camera`，可把当前 viewport/editor camera 的位置、方向、
  FOV、near 和 far 写回选中的 camera entity，并进入 undo/redo command stack；
  如果正在锁定预览该 scene camera，会提示先关闭 `Preview Scene Camera`。
- M5 的第五个切片已完成：Viewport 会把可见 CameraComponent entity 的
  frustum 作为 editor-only overlay 画在 render texture image 上；active
  scene camera 和当前选中 camera 使用强调色，其他 camera 使用低调线框，并通过
  `leisure_editor_camera_visualization_tests` 覆盖 frustum 几何和退化轴兜底。
- M5 的第六个切片已完成：camera frustum overlay 支持 screen-space hover 和
  click selection；点击可见 camera origin handle 或 frustum 线框会优先选中该
  CameraComponent entity，随后才回退到 mesh ray/AABB picking。
- M5 的第七个切片已完成：Viewport 会绘制 LightComponent overlay；
  directional/spot/area 显示方向线，point 显示 range hint，ambient 显示
  origin marker；light overlay 支持 hover 和 click selection。Viewport
  picking 会先检查 camera overlay，再检查 light overlay，最后回退到 mesh
  ray/AABB picking。
- M5 的第八个切片已完成：point/spot/area light 的位置以 entity world
  Transform 为准；Light Position Inspector 会反向写入 Transform，
  translate gizmo 和 reparent 会同步序列化用的 `light.position`，Viewport
  overlay 与 runtime bridge 也使用节点世界位置，避免灯光实体和实际光源分叉。
- M5 的第九个切片已完成：Performance 面板除了 RHI、FPS、frame/CPU time、
  scene draw/triangle 和 UI draw 统计外，还会显示 editor entity 可见数、
  Mesh/Camera/Light/Physics component 数、runtime bridge node 数和 physics
  body 数，方便确认 runtime preview rebuild 和 physics preview 状态。
- scene camera gizmo 的可拖拽交互和图形化运行验证仍未实现。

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

当前实现说明：

- M6 的首个切片已完成：新增 Project 面板，支持编辑 project root 和 scene
  path，并执行 New Project、Open Project、Save Scene As、Load Scene Path。
- 已实现 `.leisureproject` 项目文件。New Project 会创建项目目录、
  `assets/` 子目录、默认 scene，并写入 `.leisureproject`；Open Project
  可读取项目根目录或 `.leisureproject` 文件路径，项目文件缺失时会回退到
  默认项目设置。
- Project root、项目文件中的 `asset_root`、`startup_scene` 和
  `editor.last_open_scene` 会驱动 ResourceManager search paths、
  RenderAssetManager handle cache、Asset Browser 扫描和当前 scene 路径。
- 已实现 Recent Projects 列表，可从 Project 面板重新打开最近项目；列表会
  持久化到用户配置目录的 `editor_settings.json`，启动时自动恢复。
- 已实现第一批编辑器键盘快捷键：Ctrl/Cmd+N、Ctrl/Cmd+O、Ctrl/Cmd+S、
  Ctrl/Cmd+Z、Ctrl/Cmd+Shift+Z、Ctrl/Cmd+Y、Ctrl/Cmd+D、Delete 和 F。
  ToolUI 捕获键盘输入时会跳过这些快捷键，Ctrl/Cmd 按住时也不会触发
  viewport WASD 导航。
- New Scene、Load Scene、New Project、Open Project 和菜单 Exit 会在当前
  scene dirty 时进入 Save First / Discard / Cancel 确认流程。
- OS 窗口关闭按钮现在通过 `Engine::SetCloseRequestCallback` 进入同一套
  dirty Save First / Discard / Cancel 流程；取消时会保留窗口和编辑会话。
- Project 面板现在显示最近一次项目/场景文件操作状态。保存失败、加载失败、
  backup 恢复、项目文件缺失和 dirty action 取消都会同步显示在 Project 面板，
  同时仍写入 Console。
- 新增 `LEISURE_BUILD_TESTS` 选项和
  `leisure_editor_serialization_tests`，覆盖 `.leisureproject` save/load
  roundtrip，以及包含 environment、MeshRenderer、Light、Camera 和
  PhysicsBody 的 `.lescene` roundtrip，并验证 `active_camera` 保存/加载。项目
  路径工具已从 `EditorApp` 抽到 `editor_project`，并覆盖项目根目录归一化、
  项目内相对路径保存和项目外绝对路径保留。
- Dirty action flow 已从 `EditorApp` 抽到 `ProjectActionGuard`，用于管理
  clean document 立即执行、dirty document 挂起、Save First 失败后恢复挂起、
  Discard 执行和 Cancel 清空等纯状态；新增
  `leisure_editor_project_action_tests` 覆盖这些非渲染路径。
- 新增 `leisure_editor_document_tests`，覆盖默认文档实体、创建实体时的
  parent 合法性、reparent 防自引用/防循环/防缺失 parent、删除子树，以及
  duplicate subtree 的 ID 重写和 parent remapping，及 `EditorCommandStack`
  undo/redo 对文档和 selection snapshot 的恢复。文档层现在通过
  `GenerateEntityId()` 创建新实体 ID，并会把无效 parent 输入降级为根实体，
  避免保存源里产生新的悬空 parent。Edit 菜单新增 `Duplicate Selection`，
  会复制选中实体子树并选中新副本。
- `ToolUI` 新增 item-level `BeginDragDropTarget()`。Hierarchy 支持拖拽实体行
  到其他实体或 `Scene Root`，重挂节点通过 `EditorDocument::SetEntityParent`
  和 command stack 执行，非法自引用、缺失 parent 或循环 parent 仍由文档层拒绝。
- 新增 `leisure_editor_asset_database_tests`，覆盖 Asset Browser 依赖的
  extension classification、目录父级记录、搜索/type/directory 过滤，以及缺失
  root 的空库容错和非目录 root 的错误报告。
- Project workflow 已有第一版资源路径错误详情；仍待补齐更细的文件写入失败
  建议、底层资源 loader warn/error 展示，以及更多非渲染核心逻辑测试覆盖。

验收：

- 可以从空目录创建项目并保存默认场景。
- 误删或损坏 scene 文件时能给出清晰错误。
- 非渲染核心逻辑有测试覆盖。

当前测试命令：

```sh
cmake -S . -B build_editor_tests -DLEISURE_BUILD_EDITOR=ON -DLEISURE_BUILD_EXAMPLES=OFF -DLEISURE_BUILD_TESTS=ON
cmake --build build_editor_tests --target leisure_editor leisure_editor_serialization_tests leisure_editor_project_action_tests leisure_editor_document_tests leisure_editor_asset_database_tests leisure_editor_asset_reference_tests leisure_editor_bounds_tests leisure_editor_gizmo_tests leisure_editor_camera_visualization_tests leisure_editor_light_visualization_tests
ctest --test-dir build_editor_tests --output-on-failure -R "leisure_editor_(serialization|project_action|document|asset_database|asset_reference|bounds|gizmo|camera_visualization|light_visualization)_tests"
```

## 11. 需要优先补齐的引擎 API

优先级从高到低：

1. ToolUI 控件扩展。
2. ToolUI image 显示 renderer texture 已有第一版，后续需要补 descriptor
   生命周期细化和更完整的视觉/交互验证。
3. Viewport content rect、hover、focus、mouse position、item active/clicked
   查询已有第一版，后续仍需补更完整的视觉/交互验证。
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
- asset database scan/filter behavior。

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
