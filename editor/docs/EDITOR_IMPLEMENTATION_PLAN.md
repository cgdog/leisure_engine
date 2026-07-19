# Leisure Editor Implementation Plan

Status: 2026-07-03

Implementation progress:

- Editor work is intentionally parked at a buildable, usable preview baseline:
  `LEISURE_BUILD_EDITOR=ON` builds `leisure_editor`, the executable can be
  launched from the configured build directory, and the documented project/scene/asset
  workflows are ready for smoke testing while engine refactoring continues.
- M1 editor shell is implemented behind `LEISURE_BUILD_EDITOR`.
- `leisure_editor` starts as a standalone executable, creates a default edit
  scene, enables ToolUI, and draws first-pass hierarchy, inspector, viewport,
  console, performance, and menu UI.
- `ToolUI` now has the first editor-oriented generic widgets: menu bars,
  menus, menu items, text/int/float inputs, selectables, tree nodes, and
  tables/child regions/collapsible headers, plus basic same-line layout,
  backend-neutral drag/drop source/target, and context/modal popup helpers.
- The first M2 slice is implemented: editor scenes now have an
  `EditorDocument`, `.lescene` save/load via `SaveSystem`, and a
  `SceneRuntimeBridge` that rebuilds the runtime `Scene` from document data.
- The second M2 slice is implemented: editor modifications now flow through an
  undo/redo command stack, and basic reparenting is supported through entity
  parent IDs.
- The latest M3 asset-diagnostics slice is implemented: the Asset Browser
  shows current scene asset references, issue counts, reference status, and
  diagnostics including paths that escape the asset root. Scene references are
  now also resolved against the current `AssetDatabase` scan so stale scans and
  type mismatches are visible. Selected assets also show current scene usage,
  including referencing source entities/usages and reference issue counts, and
  the scanned asset list can be filtered by all/used/unused/assets with
  reference issues. Entity-backed references keep their source entity IDs so
  Asset Browser diagnostics can jump directly to the referencing entity. The
  scene reference list can also be filtered by issue type, and issue details
  include actionable suggestions. Environment and albedo texture references can
  be cleared directly from diagnostics when editing. The Asset Browser also
  shows a scene-level diagnostics summary for total references, total issues,
  missing files, outside-root paths, stale/unindexed files, and type mismatches,
  and can batch-clear broken clearable references for the active reference
  filter through one undoable edit.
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
- The latest M5 camera-gizmo drag slice is implemented: dragging a visible
  camera origin handle moves that CameraComponent entity on the editor camera
  view plane, syncs the runtime preview, and commits a single undo command on
  mouse release.
- The latest M5 camera-aim-gizmo slice is implemented: dragging the frustum
  aim handle rotates a CameraComponent entity toward the dragged world point,
  refreshes the runtime preview, and commits one undo command on mouse release.
- The latest M5 camera-projection slice is implemented: CameraComponent
  authoring now supports Perspective and Orthographic projection, persists
  orthographic size, syncs it into runtime CameraComponent config, and draws
  orthographic camera overlays as view boxes.
- The latest M5 light-visualization slice is implemented: the Viewport now
  overlays editor-only light markers and direction/range hints for visible
  LightComponent entities, and clicks can select those light overlays before
  falling back to mesh picking.
- The latest M5 light-transform slice is implemented: point, spot, and area
  light positions now follow the entity world Transform, so Inspector edits,
  translate gizmo drags, overlays, serialized `light.position`, and runtime
  light submission stay consistent.
- The latest M5 light-gizmo drag slice is implemented: dragging a visible
  point/spot/area light origin marker moves that LightComponent entity on the
  editor camera view plane, refreshes the runtime preview, and commits one
  undo command on mouse release.
- The latest M5 light-direction-gizmo slice is implemented: dragging the
  direction handle on directional, spot, or area light overlays updates the
  light direction, refreshes the runtime preview, and commits one undo command
  on mouse release.
- The latest M5 preview-stats slice is implemented: the Performance panel now
  includes editor entity/component counts, runtime bridge node count, and
  physics body count so preview rebuild state is visible while editing.
- The latest M6 editor-interaction slice is implemented: menu shortcuts now
  run through keyboard input when ToolUI is not capturing text.
- The latest M6 hierarchy-context slice is implemented: `ToolUI` exposes
  backend-neutral context-popup helpers, and the Hierarchy panel has
  right-click menus for Scene Root and entity rows using the same create,
  duplicate, delete, and frame-selection command paths as menus/shortcuts.
- The latest M6 dirty-action-modal slice is implemented: `ToolUI` exposes a
  backend-neutral modal popup path, and pending dirty scene actions are now
  resolved through a global Save First / Discard / Cancel modal instead of
  relying on the Project panel being visible.
- The latest M6 inspector-section slice is implemented: `ToolUI` exposes a
  backend-neutral collapsible header API, and the edit-mode Inspector groups
  Entity, Transform, MeshRenderer, PhysicsBody, CameraComponent, and
  LightComponent fields into collapsible sections.
- The latest M6 layer-mask inspector slice is implemented: `ToolUI` exposes a
  backend-neutral integer input API, `EditorDocument` has a layer-mask setter,
  and the edit-mode Inspector can change selected entity layer masks through
  the incremental runtime basics sync path.
- The latest M6 component-editing slice is implemented: `EditorDocument`
  exposes Mesh/PhysicsBody/Camera/Light component add/remove and whole-component
  setter helpers, and edit-mode Inspector can add/remove those components and
  write their known fields through the document boundary. The Create menu uses
  the add-component helpers for procedural meshes, lights, and cameras; Asset
  Browser glTF creation/replacement, albedo texture application/clearing, and
  the light direction gizmo also use component helpers for document writes.
- The latest M6 inspector-drag-control slice is implemented: `ToolUI` exposes
  backend-neutral `DragFloat` and `DragFloat3`, and the Inspector/Asset Browser
  now uses them for high-frequency numeric editing of Transform, material,
  physics, camera, light, and environment fields while preserving the existing
  clamp, undo, and runtime-sync paths.
- The latest M6 inspector-drag-undo slice is implemented: Inspector drag/color
  edits for material factors, PhysicsBody numeric settings, Camera parameters,
  Light color/intensity/position/direction/range, and Environment intensity now
  use stable command-stack merge keys so a continuous drag becomes one undo
  step per edited field.
- The latest M6 disabled-control slice is implemented: `ToolUI` exposes
  backend-neutral disabled scopes, and the editor uses them to keep unavailable
  Play Mode, dirty Material, and scene-camera-lock actions visible but
  non-interactive while retaining the existing explanatory status text.
- The latest M6 tooltip-control slice is implemented: `ToolUI` exposes a
  backend-neutral item tooltip helper, and disabled editor controls now surface
  concise hover reasons for Play Mode locks, dirty Material guards, and scene
  camera preview constraints.
- The latest M6 editor-user-guide slice is implemented:
  `editor/docs/EDITOR_USER_GUIDE.md` documents build/run/test commands,
  project and scene workflow, viewport interactions, asset and Material asset
  authoring, Play Mode behavior, diagnostics, and current limitations.
- The latest M6 transform-test slice is implemented:
  `leisure_editor_transform_tests` covers editor transform matrix composition,
  parent/world-local position conversion, camera-to-local transform conversion,
  and viewport picking-ray construction without requiring a graphics runtime.
- The latest M6 console-log slice is implemented: the editor Console uses a
  small `EditorLogBuffer` helper with unit-tested capacity and filtering, and
  the Console panel can search, filter Info/Warn/Error entries, clear logs, and
  show filtered entry counts.
- The latest M6 recent-projects slice is implemented: recent project path
  normalization, settings serialization, and MRU updates live in
  `editor_project`; `.leisureproject` entries collapse to their project roots,
  duplicate entries move to the front, and user config roundtrip/capped-list
  behavior is covered by serialization tests. File > Open Recent and the
  Project panel can open, forget, or clear recent project entries.
- The latest M6 help-status slice is implemented: Help now shows a current
  editor status summary built by a small `editor_status` helper instead of
  hard-coded milestone text; `leisure_editor_play_session_tests` covers the
  project, scene, dirty document, dirty Material draft, mode, entity/component,
  active-camera, and environment summary data.
- The latest M6 close-policy slice is implemented: OS window close routing now
  uses a small `DecideEditorCloseAction` helper so Play Mode stop, pending
  Save First modal display, dirty Material draft protection, dirty Exit request,
  and clean close priorities are covered by
  `leisure_editor_project_action_tests`.
- The latest M6 material-draft-action slice is implemented: Material asset
  dirty-draft gates for apply, albedo selection, save/discard, reload
  references, validation, and new-material creation now share
  `DecideMaterialAssetDraftAction`; project/scene actions, pending Save First
  confirmation, and OS close also block while a Material draft is dirty.
  `leisure_editor_material_asset_tests` covers the action/message helper.
- The latest M6 scene-migration slice is implemented: `.lescene` saves now use
  scene schema v2, and `SceneSerializer` registers a v1-to-v2 migration that
  maps legacy `transform.rotation` arrays to the current `rotation_euler`
  field before document loading. `leisure_editor_serialization_tests` covers
  successful legacy rotation migration and malformed legacy payload diagnostics.
- The first Play Mode slice is implemented: Run > Play stores an
  `EditorDocument` snapshot, rebuilds the runtime scene with physics enabled,
  locks editor document mutation paths, and Run > Stop restores the edit
  snapshot.
- The latest Play Mode pause/step slice is implemented: Run > Pause/Resume
  toggles Engine physics stepping while staying in Play Mode, and Run > Step
  Physics advances one fixed physics step while paused.
- The latest Play Mode runtime-inspector slice is implemented: Play/Paused
  Inspector remains read-only but now shows the selected entity's document
  Transform next to its runtime `SceneNode` local/world Transform, plus runtime
  MeshRenderer, CameraComponent, and LightComponent summaries when present.
- The latest runtime-hierarchy slice is implemented: `SceneNode::AddChild`
  syncs the child `Transform` parent and `RemoveChild` clears it, so runtime
  child nodes inherit parent world transforms consistently.
- The latest runtime-sync slice is implemented: `SceneRuntimeBridge` can
  incrementally sync name, visibility, layer, Transform, parent changes, and
  Camera/Light component parameters for an existing runtime node. It also
  incrementally syncs pure MeshRenderer material factors for procedural
  materials and active glTF material overrides. Inspector component field
  edits, Asset Browser MeshRenderer asset operations, albedo-reference clears,
  and the light direction gizmo now write through `EditorDocument` component
  helpers before choosing incremental sync or rebuild. Create-menu procedural
  MeshRenderer, LightComponent, and CameraComponent creation also uses the same
  document component boundary. Inspector basic fields, Parent Id reparenting,
  Hierarchy drag/drop reparenting, camera/light fields, material factor fields,
  and translate-gizmo drags use the incremental path where safe;
  create/delete/duplicate, resource, and physics parameter edits still rebuild.
- The latest editor-metadata slice is implemented: `EditorEntity` has a
  string key/value `editor_metadata` map for editor-only per-entity data,
  `EditorDocument` exposes dirty-tracked set/clear helpers, and `.lescene`
  roundtrip persists it under `editor_metadata` without adding runtime
  `SceneNode` state. `leisure_editor_document_tests` and
  `leisure_editor_serialization_tests` cover the metadata behavior.
- The latest metadata-inspector slice is implemented: the edit-mode Inspector
  has a `Metadata` section with the common `Editor Note` field backed by
  `editor_metadata["editor.note"]`, plus add/edit/remove controls for custom
  string key/value metadata. Edits use editor-only document snapshots and
  command-stack merge keys, so they undo/redo and persist without runtime sync
  or scene rebuild.
- The latest undo/redo interaction slice is implemented: `EditorCommandStack`
  can coalesce consecutive commands with the same merge key, and the Transform
  Inspector uses that path for Position, Rotation, and Scale numeric edits so
  repeated value changes become one undo step until another command intervenes.
- The latest M6 file-diagnostics slice is implemented: project and scene
  save/load failures now include target path, parent path state, backup
  presence, and an actionable suggestion before they are shown in Project panel
  status and Console logs.
- The latest M6 resource-loader-diagnostics slice is implemented:
  `ResourceManager` exposes the most recent loader error, and editor runtime
  rebuild failures for invalid glTF/albedo resources include that loader detail
  alongside requested/resolved path diagnostics.
- The latest M3 asset-preview slice is implemented: selecting a Texture or
  Environment asset in Asset Browser loads a cached renderer texture handle and
  displays a fitted ToolUI image preview of the 2D source image; selecting a
  glTF asset loads model metadata and displays a first-pass bounds wireframe
  preview with resource counts. Loader failure details are reported inline when
  a preview cannot be created.
- The latest M3 asset-validation slice is implemented: selected Texture,
  glTF, Environment, Material, and Scene assets can be manually validated from Asset
  Browser; successful validation shows resource summaries, and failures show
  loader or serializer details without requiring a runtime scene rebuild or
  scene switch.
- The latest M3 material-asset slice is implemented: `.lematerial` files are
  indexed by `AssetDatabase`, use a SaveSystem-backed `EditorMaterialAsset`
  serializer for base color, roughness, metallic, and optional albedo texture
  path, can be previewed/validated in Asset Browser, and can be applied to the
  selected MeshRenderer as baked material factors. Source reference tracking is
  now implemented; live material reload and material graph editing remain
  future work.
- The latest M3 asset-manifest slice is implemented: `EditorAssetManifest`
  provides the first `.leassetmanifest` data layer for stable generated GUIDs
  per scanned asset path. It preserves existing GUIDs across rescans, removes
  missing asset entries, and roundtrips through `SaveSystem`. Asset Browser
  refresh now loads, reconciles, and saves this manifest, and selected asset
  details show the GUID; scene/material references remain path-based until a
  later reference migration slice.
- The latest M3 material-reference slice is implemented: MeshRenderer now
  stores the source `material_asset_path` for applied material assets, persists
  it in `.lescene`, shows it in Inspector, clears it when material factors are
  manually edited, and includes Material references in Asset Browser usage,
  diagnostics, filtering, source navigation, and clear/batch-clear flows.
  Material assets are still applied as baked factors rather than live-reloaded
  renderer materials.
- The latest M3 asset-sort slice is implemented: Asset Browser can sort the
  filtered asset list by Type/Path, Path, newest modified time, or largest file
  size, with the ordering backed by unit-tested `AssetDatabase` helpers.
- The latest M3 asset-type-filter UI slice is implemented: Asset Browser now
  exposes the existing asset type filter in the panel, so search, type,
  directory, usage, and sort controls can be combined directly.
- The latest M3 asset-directory-recursion slice is implemented: when a folder
  is selected, Asset Browser exposes an `Include Subfolders` toggle so the same
  directory filter can show recursive results or only assets directly in the
  selected folder.
- The latest M3 asset-reset-view slice is implemented: Asset Browser shows a
  `Reset View` action whenever search, type, directory recursion, usage, or
  sort state differs from the default, restoring the asset list without
  changing the selected asset.
- The latest M3 material-reference action slice is implemented: Inspector
  Material Asset references can jump-select the source asset in Asset Browser
  and manually reload the referenced `.lematerial` file through an undoable
  scene edit. The shared `ApplyMaterialAssetToMesh` helper now centralizes and
  tests procedural/glTF apply semantics.
- The latest M3 material-authoring slice is implemented: Inspector can save
  the selected MeshRenderer's current material factors as a new `.lematerial`
  under the project asset root's `materials/` folder, assign a unique safe
  filename, record the new `material_asset_path` through an undoable scene
  edit, refresh the asset scan, and select the saved asset in Asset Browser.
- The latest M3 material-asset editing slice is implemented: Asset Browser can
  edit a selected `.lematerial` asset's name, base color, roughness, metallic,
  and albedo texture path in the preview panel, track unsaved changes, save the
  asset file in place, refresh asset metadata, and discard local edits by
  reloading the preview.
- The latest M3 material-reference reload slice is implemented: Asset Browser
  can manually reload a selected `.lematerial` into every current-scene
  MeshRenderer whose `material_asset_path` references it, using one undoable
  document edit and the shared procedural/glTF material apply semantics. This
  is explicit scene-reference sync, not automatic file watching/live reload.
- The latest M3 material-texture drag slice is implemented: the Material asset
  preview/editor accepts Texture asset drag/drop on its albedo texture field,
  fills the material draft's `albedo_texture_path`, marks the asset dirty, and
  leaves saving/reloading to the existing Material asset actions.
- The latest M3 material-albedo preview slice is implemented: Material asset
  preview loads the current albedo texture path through `RenderAssetManager`,
  displays a fitted texture image and dimensions when available, and reports
  loader detail inline when the albedo preview cannot be created.
- The latest M3 material-validation-albedo slice is implemented: Material
  asset validation now loads the referenced albedo texture when present,
  reports texture dimensions/channels on success, and marks validation invalid
  with loader detail when the referenced albedo cannot be loaded.
- The latest M3 material-albedo reference action slice is implemented:
  Material asset preview/editor can clear the albedo texture draft directly and
  can jump-select the referenced Texture asset in Asset Browser when the
  Material draft has no unsaved edits.
- The latest M3 material-creation slice is implemented: Asset Browser can
  create a default `.lematerial` asset directly, placing it in the selected
  asset folder or `materials/` when no folder is selected, using the shared
  unique material filename helper, refreshing the scan, and selecting the new
  Material asset for immediate editing.
- The latest M3 texture-to-material slice is implemented: selected Texture
  assets can create a new `.lematerial` under `materials/` with the texture
  path prefilled as albedo, a material name derived from the texture filename,
  shared unique filename handling, asset scan refresh, and automatic selection
  of the new Material asset for further editing or application.
- The latest M3 material-save-sync slice is implemented: dirty Material asset
  previews can use `Save and Reload Scene References` to save the `.lematerial`
  file and then explicitly reapply it to current-scene MeshRenderers that
  reference the asset. This keeps material references baked/explicit while
  removing the two-click save-then-reload workflow.
- The latest M3 material-save-apply slice is implemented: dirty Material asset
  previews can use `Save and Apply to Selection` to persist the `.lematerial`
  draft and then apply the saved asset to the selected MeshRenderer. The normal
  `Apply Material to Selection` action now asks users to save or discard dirty
  material edits first, avoiding stale on-disk material application.
- The latest M3 material-save-validate slice is implemented: dirty Material
  asset previews can use `Save and Validate Material` from the Validation area
  to persist the `.lematerial` draft before running material/albedo validation.
  The normal validation action is hidden behind a save/discard prompt while the
  selected Material draft is dirty, avoiding stale on-disk validation results.
- The latest M3 material-dirty-selection-guard slice is implemented: asset
  table selection, Scene Reference selection, and programmatic
  `SelectAssetInBrowser` jumps now refuse to switch away from a dirty selected
  Material asset draft until the user saves or discards it, preventing silent
  loss of unsaved `.lematerial` edits.
- The latest M3 material-dirty-refresh-guard slice is implemented: the Asset
  Browser manual `Refresh` action now refuses to rescan and reset previews
  while the selected Material asset draft is dirty, preserving unsaved
  `.lematerial` edits until the user saves or discards them. Internal refreshes
  after successful save/create flows still run normally.
- The latest M3 material-dirty-menu-refresh slice is implemented: the main
  menu `Assets > Refresh Assets` command now reuses the same dirty Material
  guard as the Asset Browser toolbar `Refresh`, so menu-driven rescans also
  cannot silently discard unsaved `.lematerial` edits.
- The latest M3 asset-preview-cache slice is implemented: Asset Browser
  selected-asset previews now use a small file-stamped in-memory cache for
  Texture, Environment, glTF, and Material preview load results. The cache keeps
  successful preview metadata and loader failures, reuses renderer texture
  handles where applicable, and invalidates entries when the asset scan reports
  changed size or modified time.
- The latest M3 asset-preview-cache-invalidation slice is implemented: every
  editor path that writes a `.lematerial` file now explicitly invalidates that
  Material asset preview cache entry before refreshing assets, preventing stale
  previews when a save happens within the same filesystem timestamp granularity
  or preserves file size.
- The latest M3 asset-preview-cache-project slice is implemented: changing the
  current project or asset root now clears the selected-asset preview cache
  together with the ResourceManager and RenderAssetManager caches, so identical
  relative paths across projects cannot reuse old preview handles or metadata.
- The latest M3 asset-preview-cache-refresh slice is implemented: a successful
  Asset Browser or main-menu asset refresh now clears the selected-asset
  preview cache before resetting preview state, so manual refreshes force
  previews to reload even when the filesystem reports unchanged size and
  timestamp.
- The latest M3 scene-asset-preview slice is implemented: selecting a
  `.lescene` asset in Asset Browser now loads the scene document for preview
  only, without switching the current edit scene, and shows scene name,
  entity/visibility counts, Mesh/Camera/Light/PhysicsBody counts, active
  camera, environment status, and backup recovery status.
- The latest M3 glTF-replacement slice is implemented: selected glTF assets
  can be applied to the currently selected MeshRenderer from Asset Browser,
  preserving the entity, Transform, hierarchy, and undo/redo flow while
  replacing the model reference.
- The latest M3 asset-table slice is implemented: `ToolUI` exposes a
  backend-neutral table API, and Asset Browser renders the scanned asset list
  as Type/Path/Size/Issues columns while preserving selection and drag/drop.
- The latest M3 asset-scroll slice is implemented: `ToolUI` exposes a
  backend-neutral child-region API, and Asset Browser keeps the asset table and
  Scene References list in bounded scrollable regions.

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
- ToolUI 已有第一版表格、child region、context menu 和 modal popup
  backend-neutral API；更完整的编辑器控件仍待补齐。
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

第一版资产引用使用项目根目录下的规范化相对路径，例如 `assets/models/tree.glb`。
`EditorAssetManifest` 已提供 `.leassetmanifest` 数据层，Asset Browser 刷新会
根据扫描结果加载、对账并保存稳定生成的 GUID，选中资产详情会显示该 GUID；
场景和材质引用迁移到 GUID 仍留到后续显式迁移切片。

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
  - 当前项目资产目录原子替换 `game` resource mount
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
- `SyncEntityBasics(...)`：同步 Transform、name、visible、layer 等轻量变化。
- `SyncEntityParent(...)`：在不替换 runtime node 的前提下同步已有实体的
  parent 关系，移动到其他父节点或 scene root，并刷新子树 Transform 派生状态。
- `SyncEntityCamera(...)` / `SyncEntityLight(...)`：同步已有 runtime node 上的
  CameraComponent 和 LightComponent 参数。
- `SyncEntityMeshMaterial(...)`：同步已有 runtime material 上的纯数值材质参数；
  程序化材质更新 `baseColor`、`roughnessFactor` 和 `metallicFactor`，已启用
  glTF override 的材质更新 `baseColorFactor`、`roughnessFactor`、
  `metallicFactor` 并保持纹理 flag 关闭。
- `ResolveEntity(SceneNode*)` 和 `ResolveNode(EditorEntityId)`：提供选择映射。
- 统一加载材质、mesh、texture、environment。

当前策略：

- 新建、删除、duplicate、组件类型变化时整场景重建。
- Transform、name、visible、layer、parent/reparent、Camera、Light 和纯材质
  数值参数改动时增量更新；mesh 资源、texture 绑定、glTF override 开关、
  asset、scene-level environment 和 physics 等资源或生命周期相关改动仍
  整场景重建。
- 高频 Inspector 数值/颜色编辑使用 command-stack merge key 合并连续拖拽；
  Transform、材质因子、PhysicsBody 数值、Camera 参数、Light 参数和 Environment
  intensity 已接入。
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
- Asset Browser 已接入固定 ToolUI 面板，支持刷新、搜索、类型过滤、
  目录树过滤、递归/非递归目录切换、选择和查看基础元数据。
- Asset Browser 资产列表现在使用 ToolUI 表格显示 Type、Path、Size 和
  reference issue 数量，同时保留选择和 drag/drop payload。
- Asset Browser 的资产表格和 Scene References 列表现在使用 ToolUI child
  region 形成独立滚动区，长列表不会继续撑大整个面板内容。
- `leisure_editor_asset_database_tests` 覆盖扩展名分类、扫描结果、目录父级记录、
  搜索过滤、类型过滤、目录递归/非递归过滤、缺失 asset root 的空库容错和
  非目录 root 的错误报告。
- Asset Browser 选中项现在显示当前文件状态、大小、修改时间、目录和绝对路径，
  用作第一版资产详情/diagnostics。
- Asset Browser 现在会从当前 `EditorDocument` 收集 scene environment、
  glTF mesh 和 albedo texture 引用，显示引用总数、问题数量、引用来源、
  用途、状态、diagnostic 和 resolved absolute path。引用状态区分
  `available`、`missing` 和 `outside asset root`，其中外逃路径会被标记为
  项目资产边界问题，即使目标文件在磁盘上存在。
- Asset Browser 会把 scene references 再和当前 `AssetDatabase` scan 结果匹配，
  显示 index 状态、index diagnostic 和 indexed type。文件存在但未被当前扫描
  收录、或文档引用类型与扫描类型不一致时都会计入 reference issue。
- Asset Browser 选中单个资产时会显示当前 scene usage：引用数量、问题数量，
  以及每个引用的 source、usage、文件状态和 index 状态。这是第一版轻量
  dependency/usage 反查，帮助判断资产是否未使用或被错误类型引用。
- Asset Browser 刷新现在会构建第一版资产依赖图：已保存的 Material asset 会
  解析其 albedo texture 依赖。选中 Material 时显示依赖 Texture 的状态和索引
  诊断，选中 Texture 时显示依赖它的 Material asset，并可在两者之间跳转。
- Asset Browser 资产列表现在可以在现有搜索和目录过滤基础上继续按
  `All`、`Used`、`Unused`、`Issues` 过滤当前场景使用状态，便于直接找出
  未使用资产或有引用问题的资产。
- Asset references 会保存来源实体 ID；Asset Browser 的 usage 明细和单个
  reference 详情可以直接选择对应 source entity，scene-level environment
  引用则继续显示为无实体来源。
- Asset Browser 的 scene reference 列表现在支持 `All`、`Issues`、`Missing`、
  `Outside Root`、`Not Indexed` 和 `Type Mismatch` 过滤，便于从当前场景引用
  维度直接定位不同类型的问题。
- Asset reference diagnostics 会为缺失文件、逃出 asset root、AssetDatabase
  未索引和类型不匹配生成简短处理建议；Asset Browser 的 usage 明细、单个
  reference 详情和 Scene References 列表都会显示这些建议。
- Asset Browser 的 reference diagnostics 对 scene environment 和 albedo
  texture 引用提供 `Clear ... Reference` 操作；清理动作走命令栈、可 undo/redo，
  并触发 runtime preview 重建。glTF model 引用暂不提供直接清空，避免留下半失效
  MeshRenderer。
- Asset Browser 的 Diagnostics 摘要会按当前场景引用汇总 total references、
  total issues、missing、outside root、not indexed 和 type mismatch 数量，
  帮助不切换 filter 时快速判断资产问题分布。
- Asset Browser 对当前 Scene References filter 下的 broken clearable
  references 提供批量清理动作；当前只覆盖 missing/outside-root 的 scene
  environment、Material asset 和 albedo texture 引用，避免把可能只是 stale scan 的
  not-indexed 引用一键删除。批量清理走单次 command-stack 记录，可 undo/redo。
- glTF/glb 资产可以从 Asset Browser 创建为文档实体；保存时记录相对路径，不保存 runtime handles。
- Texture 资产可以从 Asset Browser 应用到当前选中的程序化 MeshRenderer，作为 albedo texture 相对路径保存。
- Environment 资产可以从 Asset Browser 应用为 scene-level IBL/skybox 设置，并在 Viewport 面板中调整 intensity、skybox 可见性或清空。
- Scene 资产可以从 Asset Browser 加载，或拖拽到 Viewport 加载；加载动作会复用 Project Workflow 的 dirty Save First / Discard / Cancel 保护。
- `SceneRuntimeBridge` 会把 `mesh.kind == "gltf"` 的实体加载成 runtime glTF 场景实例，并把实例节点挂到对应编辑器实体节点下用于预览。
- glTF MeshRenderer 已支持可选材质覆盖；开启 `override_material` 后会保存 base color、roughness 和 metallic，并在 runtime preview 中写入所有 glTF submesh material。
- Asset Browser 资产行已可拖拽到 Viewport；glTF 会创建实体，Texture 会应用到当前选中程序化 MeshRenderer，Environment 会应用为 scene-level IBL/skybox，Scene 会请求加载对应 `.lescene`。
- Texture、glTF、Environment、Material 和 Scene 资产选中后可手动校验并显示
  loader 或 serializer detail；Texture、Environment、glTF 和 Material 资产已有
  第一版选中预览。完整缩略图缓存、glTF 离屏材质预览图、材质 live reference
  和完整材质资产系统仍未完成。
- `EditorAssetManifest` 已提供第一版 `.leassetmanifest` 数据模型；它可以根据
  当前 AssetDatabase 扫描结果为资产路径分配稳定 GUID、保留已有 GUID、移除
  已消失资产，并通过 `SaveSystem` 保存/加载。Asset Browser 刷新已接入
  manifest 同步，选中资产详情会显示 GUID。当前 scene/material 引用仍按路径
  保存，GUID 引用迁移留到后续切片。
- `EditorAssetImportSettingsCache` 已提供第一版 `.leimportsettings` 数据模型；
  Asset Browser 刷新会根据当前扫描结果加载、对账并保存 Texture、glTF 和
  Environment 的导入设置。选中资产详情可以直接编辑 Texture 的 sRGB/mipmap、
  glTF 的 scale/material/animation/collider 选项、Environment 的 cubemap
  face size，并支持重置默认值。Asset Browser 的 Texture 预览/校验会使用
  sRGB 设置，Environment 校验 bake 会使用 cube face size；mipmap 和 glTF
  导入选项目前仍作为缓存 metadata 和校验摘要展示，不驱动实际导入/转换。
  Scene runtime loader 行为暂不改变。

后续再增加：

- 缩略图缓存。
- 更完整的跨资产依赖图（例如 scene 文件、glTF 内部纹理/材质、shader/material graph）。
- 真正把导入设置应用到资产导入/转换流程，并为常用资产类型补充更完整的
  preset / validation，包括 mipmap 生成和 glTF import flags 的真实处理。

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
  当前 snapshot 命令栈已提供 `PushOrMerge`，用 merge key 合并连续命令；Transform
  Inspector 的 Position/Rotation/Scale，以及材质因子、PhysicsBody 数值、
  Camera 参数、Light 参数和 Environment intensity 等高频 Inspector 字段已接入。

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
- 树和选择：tree node、collapsing header、selectable、multi-select 基础状态。
- 弹窗：context popup、modal popup。
- 表格或列：用于 asset browser 和 inspector。
- 图片：显示 renderer-owned `TextureHandle` 或专用 `ToolUIImageHandle`。
- 拖拽：begin drag source、accept drag payload。
- 状态查询：item hovered、item active、window focused、mouse position。

已实现：main menu/menu item、text/input text/input int/input float、drag
float/drag float3、disabled scope、item tooltip、selectable/tree、context
popup、modal popup、table、child region、collapsing header、renderer texture image、
drag/drop、item/window 状态查询和基础 2D 绘制原语。更完整的
Inspector/property 控件仍待补齐。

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

当前实现说明：

- 新增 `EditorPlaySession`，负责保存进入 Play 前的 `EditorStateSnapshot`
  并在 Stop 时恢复 `EditorDocument` 和 selection。
- Main Menu 新增 `Run` 菜单，提供 `Play` 和 `Stop`。OS 窗口关闭请求如果
  发生在 Play Mode，会先 Stop 并恢复编辑场景，再由下一次关闭请求继续走
  dirty scene guard。
- Play Mode 下 `SceneRuntimeBridge` 会传入 `PhysicsWorld`，即使 Viewport 的
  `Physics Preview` 开关关闭，也会为 `PhysicsBody` 组件创建 runtime physics
  bodies。
- Main Menu 的 `Run` 菜单新增 `Pause`、`Resume` 和 `Step Physics`。暂停时
  `Engine::SetPhysicsPaused(true)` 会停止每帧 `PhysicsWorld::Update`；单步会
  通过 `Engine::StepPhysicsOnce()` 执行一个 `config.physics.fixed_time_step`
  的固定步长。
- Play Mode 下 Inspector 显示只读摘要；Project/Scene 文件动作、Create 菜单、
  Undo/Redo、Duplicate/Delete、Hierarchy reparent、Asset authoring actions、
  Viewport drop、environment editing 和 translate gizmo 都被禁用或由
  `EnsureEditMode` 拦截。
- Play/Paused Inspector 会显示选中实体的保存源 Transform，以及通过
  `SceneRuntimeBridge::ResolveNode` 抓取到的 runtime `SceneNode` local/world
  Transform。这让 physics Play、Pause 和 Step Physics 的运行态位移可以被观察，
  但不会写回 `EditorDocument`。
- Play/Paused Inspector 还会只读显示 runtime component 摘要：递归统计
  MeshRenderer/submesh/material/instance 数，显示选中 runtime node 上的
  CameraComponent 投影和裁剪参数，以及 LightComponent 类型、颜色、强度、
  位置/方向、range 和 shadow 状态；带 PhysicsBody 的实体还会显示 runtime
  physics body handle、valid 状态、body transform 和 linear velocity。
- Play Mode 第一版仍复用当前 preview scene，没有独立 game viewport、脚本
  runtime、audio state reset、完整 game time pause，以及可编辑的运行态组件
  override Inspector。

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
cmake -S . -B build/editor -DLEISURE_BUILD_EDITOR=ON -DLEISURE_BUILD_EXAMPLES=OFF
cmake --build build/editor --config Debug --target leisure_editor
./build/editor/bin/leisure_editor
```

当前收尾策略：editor 已进入根 CMake 编译体系，但默认仍为 OFF，避免普通引擎
重构构建被 editor 目标拖慢或引入额外 UI 面。需要体验 editor 时使用独立
build 目录并显式打开 `LEISURE_BUILD_EDITOR=ON`。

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

- 普通 `cmake -S . -B <build-dir> -DLEISURE_BUILD_EDITOR=ON` 配置成功。
- `cmake --build <build-dir> --config Debug --target leisure_editor` 成功。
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
- Inspector 的 name、visible、Transform、CameraComponent、LightComponent
  和纯 MeshRenderer 材质数值参数已使用 `SceneRuntimeBridge` 增量同步；
  MeshRenderer/PhysicsBody/Camera/Light 组件字段编辑先通过
  `EditorDocument::Set*Component` 写回文档，再按字段类型选择增量同步或重建；
  Create 菜单的程序化 MeshRenderer、LightComponent 和 CameraComponent 创建
  通过 `EditorDocument::Add*Component` 写入组件；Asset Browser 的 glTF
  创建/替换、albedo texture 应用/清理，以及 light direction gizmo 也复用
  这些组件 helper；
  `Parent Id` 与 Hierarchy drag/drop reparent 会移动已有 runtime node，
  Physics Preview 开启时 Transform/reparent 同步也会更新对应 runtime physics
  body transform。mesh 资源、texture 绑定、glTF override 开关、MeshRenderer/
  Camera/Light 组件增删、PhysicsBody 参数和场景级设置仍采用整场景重建。拖拽
  gizmo 的连续位移也复用基础同步路径并在释放时提交单个命令；Transform
  Inspector 的 Position/Rotation/Scale 连续数值变化会通过 merge key 合并为
  单个 undo 项。
- `EditorEntity` 已有 editor-only string metadata map，通过
  `EditorDocument::SetEntityEditorMetadata` / `ClearEntityEditorMetadata`
  修改并随 `.lescene` 保存加载；它用于工具状态和注释类数据，不同步到
  runtime `SceneNode`。Inspector 的 `Metadata` 区域暴露 `Editor Note`
  字段，写入 `editor_metadata["editor.note"]`，并支持新增、编辑和移除
  自定义 string key/value metadata；这些编辑通过不触发 runtime rebuild 的
  editor-only command stack edit 支持 undo/redo。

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
- 程序化材质字段会保存到 `.lescene`，`SceneRuntimeBridge` 会在重建时写入
  runtime material，并在 Inspector 调整 base color、roughness 或 metallic
  时增量同步已有 runtime material；`simple_color` shader 已消费
  roughness/metallic 以便编辑时可见。
- M3 的第三个切片已完成：Texture 资产可从 Asset Browser 应用到选中的程序化 MeshRenderer；`albedo_texture_path` 保存到 `.lescene`，runtime bridge 通过 `RenderAssetManager::LoadTexture` 绑定到 simple-color material。
- M3 的第四个切片已完成：Environment 资产可保存为 scene-level `environment` 设置；runtime rebuild 会重置 scene environment 后调用 `Engine::LoadEnvironmentMap` 应用 IBL，并可选择创建 skybox。
- M3 的第五个切片已完成：Asset Browser 扫描时收集资产目录和父目录，面板可通过目录树选择文件夹并过滤资产列表。
- M3 的第六个切片已完成：glTF MeshRenderer Inspector 支持开启 Override
  Material；`override_material`、base color、roughness 和 metallic 会保存到
  `.lescene`，runtime bridge 会在重建和 Inspector 数值调整时对所有 glTF
  submesh material 写入 `baseColorFactor`、`roughnessFactor` 和
  `metallicFactor`，并关闭 albedo/metallic-roughness texture flag。
- M3 的第七个切片已完成：`ToolUI` 增加 backend-neutral drag/drop helpers；Asset Browser 资产行可拖拽到 Viewport，glTF drop 创建实体，Texture drop 应用到当前选中程序化 MeshRenderer，Environment drop 应用为 scene-level IBL/skybox。
- M3 的第八个切片已完成：Scene 资产可从 Asset Browser 按钮或 Viewport drop 触发 Load Scene，并复用 M6 的 dirty action guard。
- M3 的第九个切片已完成：runtime rebuild 加载 glTF、albedo texture、
  environment map 和 editor shader 前会报告请求路径、解析路径和
  ResourceLocator mount 信息；缺失文件和 loader/烘焙失败会显示不同日志。
- M3 的第十个切片已完成：AssetDatabase 记录资产 size 和 last-write-time；
  Asset Browser 选中资产时显示文件状态、大小、修改时间、目录和绝对路径。
- M3 的第十一个切片已完成：新增 `EditorAssetReference` 收集当前场景引用的
  environment、glTF 和 albedo texture 资产；Asset Browser 显示引用总数、
  issue 数量、引用来源、用途、状态和 diagnostic，并允许选中有问题引用查看
  resolved path。引用诊断会把缺失文件和逃出 asset root 的路径分开显示。
- M3 的第十二个切片已完成：scene asset references 会解析到当前
  `AssetDatabase` scan，记录 `indexed`、`not indexed` 和 `type mismatch`
  状态；Asset Browser 引用列表和详情会显示 index diagnostic，让扫描过期、
  支持扩展名遗漏或引用类型错误更容易定位。
- M3 的第十三个切片已完成：Asset Browser 的选中资产详情现在会反查当前场景
  对该资产的使用情况，显示引用数、issue 数和 source/usage 明细，形成第一版
  lightweight dependency/usage view。
- M3 的 asset-dependency 切片已完成：`BuildAssetDependencyGraph` 会在资产刷新后
  读取已保存 Material asset 的 albedo texture path，生成 Material -> Texture
  依赖边，并复用 reference status/index diagnostics。Asset Browser 选中
  Material 时显示依赖项，选中 Texture 时显示依赖它的 Material asset，并提供
  资产间跳转。
- M3 的 asset-import-settings 切片已完成：新增
  `EditorAssetImportSettingsCache` 和 `.leimportsettings` 文件，资产刷新时会
  加载、对账、保存 Texture/glTF/Environment 的第一版导入设置，并在
  Asset Browser 选中资产详情中提供编辑和重置默认值入口。Texture sRGB 设置
  已用于 Asset Browser 预览/校验加载，Environment cube face size 已用于手动
  校验 bake；mipmap 和 glTF import flags 仍只作为缓存 metadata/校验摘要，
  不驱动 scene runtime loader。
- M3 的第十四个切片已完成：Asset Browser 资产列表支持基于当前场景引用的
  `All`、`Used`、`Unused`、`Issues` usage filter，可和搜索、目录过滤组合使用。
- M3 的第十五个切片已完成：asset references 记录来源实体 ID，Asset Browser
  可从 usage/reference diagnostics 直接跳转选中引用该资产的 source entity。
- M3 的第十六个切片已完成：Asset Browser 的 Scene References 区域支持按
  `All`、`Issues`、`Missing`、`Outside Root`、`Not Indexed` 和
  `Type Mismatch` 过滤当前场景引用。
- M3 的第十七个切片已完成：asset reference diagnostics 会为 missing、
  outside-root、not-indexed 和 type-mismatch 问题生成 actionable suggestion，
  并在 Asset Browser 相关详情中显示。
- M3 的第十八个切片已完成：Asset Browser diagnostics 可以直接清理 scene
  environment 引用和 MeshRenderer albedo texture 引用；glTF model 引用不直接
  清空，避免留下半失效 MeshRenderer，可通过选中 glTF 资产后显式替换。
- M3 的第十九个切片已完成：Asset Browser 选中 Texture 资产时会通过
  `RenderAssetManager::LoadTexture` 创建并缓存预览 handle，按纹理原始尺寸在
  ToolUI 中等比显示；预览加载失败会显示 `ResourceManager::GetLastError()` 的
  底层 loader detail。
- M3 的第二十个切片已完成：Asset Browser 选中 Texture、glTF、Environment、
  Material 或 Scene 资产后可点击 `Validate Asset` 主动调用对应 loader 或
  serializer；成功时显示纹理尺寸、glTF mesh/material/texture/node/animation
  数量、小尺寸 environment validation bake 产物摘要、material factor 摘要，
  或 scene entity/environment/active camera 摘要；失败时显示 `GetLastError()`
  loader detail 或 serializer 文件诊断。
- M3 的第二十一个切片已完成：Asset Browser 选中 glTF 资产时可以
  `Apply glTF to Selection`，将当前选中实体的 MeshRenderer 切换到该 glTF
  模型引用，保留实体 ID、Transform、层级和 glTF 材质覆盖状态，清理
  procedural-only 的 albedo texture 引用，并通过命令栈支持 undo/redo。
- M3 的第二十二个切片已完成：`ToolUI` 新增 backend-neutral table API；
  Asset Browser 的资产列表改为 Type/Path/Size/Issues 表格，Path 列仍负责
  selection 和 asset drag/drop。
- M3 的第二十三个切片已完成：`ToolUI` 新增 backend-neutral child region
  API；Asset Browser 的资产表格和 Scene References 列表被限制在独立滚动区域。
- M3 的第二十四个切片已完成：Asset Browser 新增 scene reference
  Diagnostics 摘要，基于 `asset_reference` 数据层统计 total references、
  total issues、missing、outside root、not indexed 和 type mismatch 数量。
- M3 的第二十五个切片已完成：Asset Browser 可以按当前 Scene References
  filter 批量清理 broken 且可直接清理的引用；missing/outside-root 的 scene
  environment 和 MeshRenderer albedo texture 引用会作为一次 undoable 文档编辑
  清理，catalog-only 的 not-indexed/type-mismatch 问题不会被批量删除。
- M3 的第二十六个切片已完成：Asset Browser 的 Preview 区域现在也能显示
  Environment 资产的 2D equirectangular source image，复用 Texture 资产的
  renderer texture handle 缓存和尺寸适配路径；失败时继续显示
  `ResourceManager::GetLastError()`。
- M3 的第二十七个切片已完成：`ToolUI` 新增 backend-neutral `Canvas` 画布
  item，Asset Browser 选中模型资产时会通过 `ResourceManager::LoadModel`
  读取模型 metadata 和 AABB，在 Preview 区域显示第一版 bounds wireframe，并列出
  mesh instance、material、texture、node、animation 和 bounds 尺寸信息；失败时显示
  `ResourceManager::GetLastError()`。
- M3 的第二十八个切片已完成：新增 `.lematerial` 材质资产首片；
  `AssetDatabase` 会扫描并分类 Material 资产，`EditorMaterialAssetSerializer`
  使用 `SaveSystem` 保存/加载 name、base color、roughness、metallic 和可选
  albedo texture path；Asset Browser 可预览和校验材质资产，并可将其应用到当前
  MeshRenderer。程序化 mesh 会复制材质因子和 albedo texture path，glTF mesh 会
  启用 material override 并复制材质因子；材质资产 live reload、material graph
  和完整材质编辑器仍是后续工作。
- M3 的第二十九个切片已完成：MeshRenderer 会保存应用材质资产时的
  `material_asset_path`，`.lescene` roundtrip 会保留该引用；Inspector 会显示并
  可清除这个 Material Asset 引用，手动编辑 base color、roughness、metallic 或
  albedo texture 时会清空引用，避免暗示仍然 live-linked；Asset Browser 的
  usage/reference diagnostics、Used/Unused/Issues 过滤、source navigation、
  clear reference 和批量清理 broken references 均已覆盖 Material 资产引用。
  当前 Material 仍是 baked factors，不做 live reload。
- M3 的第三十个切片已完成：Inspector 的 Material Asset 引用新增
  `Select Material Asset` 和 `Reload Material Asset` 操作；前者会打开/聚焦 Asset
  Browser 并选中源资产，后者会从 `material_asset_path` 重新读取 `.lematerial`，
  作为一次 undoable scene edit 覆盖当前 MeshRenderer 的 baked material factors。
  新增 `ApplyMaterialAssetToMesh` helper 统一程序化 mesh 和 glTF override 的应用
  语义，并有单元测试覆盖。
- M3 的第三十一个切片已完成：Inspector 可将当前选中 MeshRenderer 的材质因子
  保存为项目 asset root 下 `materials/` 目录中的新 `.lematerial` 文件；保存时会
  生成安全且不覆盖已有文件的文件名，成功后通过 undoable scene edit 写回
  `material_asset_path`，刷新 AssetDatabase，并在 Asset Browser 中选中新资产。
  新增 `MaterialAssetFromMesh` 与 `BuildMaterialAssetFileName` helper 并纳入材质
  资产单测。
- M3 的第三十二个切片已完成：Asset Browser 选中 `.lematerial` 时可在 Preview
  区域直接编辑 name、base color、roughness、metallic 和 albedo texture path；
  修改会标记 unsaved changes，`Save Material Changes` 会原地保存资产文件并刷新
  扫描元数据，`Discard Material Changes` 会丢弃本地草稿并重新读取文件。材质资产
  测试补充了覆盖已有 `.lematerial` 文件并重新加载更新内容的用例。
- M3 的第三十三个切片已完成：Asset Browser 选中 `.lematerial` 时可执行
  `Reload Scene References`，将该材质资产重新应用到当前场景所有
  `material_asset_path` 指向它的 MeshRenderer。该操作走一次 undoable document
  edit，并复用 `ApplyMaterialAssetToDocumentMeshes` helper 统一程序化 mesh 和
  glTF override 行为；这仍是显式同步，不是自动文件监听/live reload。
- M3 的第三十四个切片已完成：Material asset 的 Preview/编辑区可在
  `Albedo Texture` 字段上接收 Texture 资产拖拽，自动填入相对路径并标记
  unsaved changes；保存和重载场景引用继续复用已有 `Save Material Changes` 与
  `Reload Scene References` 动作。
- M3 的第三十五个切片已完成：Material asset Preview 会通过
  `RenderAssetManager::LoadTexture` 加载当前 albedo texture path，显示适配后的
  贴图预览和尺寸；加载失败时在 Preview 内显示 `ResourceManager` loader detail，
  且失败状态按路径缓存，避免每帧重复加载同一失败资源。
- M3 的第三十六个切片已完成：Material asset 手动校验现在会在材质文件加载
  成功后继续加载引用的 albedo texture；贴图成功时显示尺寸和通道数，贴图缺失或
  loader 失败时将该材质资产判为 Invalid，并显示 `ResourceManager` loader detail。
- M3 的第三十七个切片已完成：Material asset Preview/编辑区可直接
  `Clear Albedo Texture` 清空材质草稿中的贴图引用并标记 unsaved changes；
  草稿干净时可通过 `Select Albedo Texture Asset` 跳转到引用的 Texture 资产，
  避免跳转过程中丢弃未保存的材质编辑。
- M3 的第三十八个切片已完成：Asset Browser 顶部新增 `New Material`，
  可直接创建默认 `.lematerial`；选中文件夹时创建到该文件夹，否则默认创建到
  `materials/`。新建动作复用材质资产的唯一文件名 helper，保存后刷新扫描并
  选中新材质，方便继续在 Preview/编辑区调整和应用。
- M3 的第三十九个切片已完成：Asset Browser 选中 Texture 资产时可直接
  `Create Material From Texture`，在 `materials/` 下创建一个新的 `.lematerial`；
  新材质会从 Texture 文件名推导名称、预填 `albedo_texture_path`，复用唯一文件名
  helper，保存后刷新扫描并选中新材质，方便继续编辑或应用到 MeshRenderer。
- M3 的第四十个切片已完成：Material asset Preview/编辑区在有未保存改动时
  新增 `Save and Reload Scene References`，会先保存 `.lematerial`，成功后再显式
  重载当前场景中引用该材质资产的 MeshRenderer。材质引用仍保持 baked/explicit
  语义，但保存后同步场景引用不再需要手动点两次。
- M3 的第四十一个切片已完成：Material asset Preview/编辑区在有未保存改动时
  新增 `Save and Apply to Selection`，会先保存 `.lematerial`，成功后再把保存后的
  材质资产应用到当前选中的 MeshRenderer。普通 `Apply Material to Selection`
  会在材质草稿 dirty 时提示先保存或丢弃，避免把磁盘上的旧材质应用到场景。
- M3 的第四十二个切片已完成：Asset Browser 的 Validation 区域在选中 dirty
  Material asset 时新增 `Save and Validate Material`，会先保存 `.lematerial`
  草稿，成功后再运行材质和 albedo texture 校验。普通 `Validate Asset` 在 dirty
  材质草稿下会被保存/丢弃提示挡住，避免显示或执行基于旧磁盘文件的校验。
- M3 的第四十三个切片已完成：Asset Browser 资产表选择、Scene References
  选择和代码侧 `SelectAssetInBrowser` 跳转现在会在当前选中的 Material asset
  草稿 dirty 时拒绝切换，并提示先保存或丢弃，避免静默丢失未保存的
  `.lematerial` 编辑。
- M3 的第四十四个切片已完成：Asset Browser 顶部手动 `Refresh` 现在会在当前
  选中的 Material asset 草稿 dirty 时拒绝重新扫描和重置 Preview，并提示先保存
  或丢弃，避免刷新资产列表时丢失未保存的 `.lematerial` 编辑。保存/创建成功后的
  内部刷新仍保持原有行为。
- M3 的第四十五个切片已完成：主菜单 `Assets > Refresh Assets` 现在复用与
  Asset Browser 顶部 `Refresh` 相同的 dirty Material guard，因此从菜单触发资产
  重新扫描也不会静默丢弃未保存的 `.lematerial` 编辑。
- M3 的第四十六个切片已完成：Asset Browser 选中资产预览新增轻量内存
  preview cache，按相对路径、类型、文件大小和修改时间缓存 Texture、
  Environment、glTF 和 Material 的预览加载结果。成功 metadata、renderer
  texture handle 和 loader failure 都会被复用；资产重新扫描后 size/mtime 变化会
  让旧缓存自动失效。
- M3 的第四十七个切片已完成：所有会写入 `.lematerial` 文件的编辑器路径现在会在
  写入成功后、刷新资产前显式失效对应 Material 预览缓存，避免同一秒内保存或文件
  大小不变时继续复用旧的材质预览。
- M3 的第四十八个切片已完成：切换当前项目或 asset root 时会和
  `ResourceManager`、`RenderAssetManager` 一起清空选中资产 preview cache，避免
  不同项目中相同相对路径的资产复用旧项目的预览 handle 或 metadata。
- M3 的第四十九个切片已完成：Asset Browser 顶部 `Refresh` 和主菜单
  `Assets > Refresh Assets` 在资产扫描成功后会清空选中资产 preview cache，再重置
  preview/validation 状态，因此手动刷新会强制重新读取预览，即使文件系统报告的
  size/mtime 没有变化。
- M3 的第五十个切片已完成：选中 `.lescene` 资产时，Asset Browser 会只读加载
  场景文档作为 Preview，不切换当前编辑场景，并显示 scene 名称、实体/可见实体
  数、Mesh/Camera/Light/PhysicsBody 组件数、active camera、environment 状态和
  backup recovery 状态。
- M3 的第五十一个切片已完成：Asset Browser 资产列表支持排序模式，可在
  `Type/Path`、`Path`、`Newest` 和 `Largest` 之间切换；排序应用在搜索、目录和
  usage 过滤之后，底层 `SortAssetRecords` helper 已由
  `leisure_editor_asset_database_tests` 覆盖。
- M3 的第五十二个切片已完成：Asset Browser 面板暴露资产类型过滤，可在
  `All Types`、Scene、glTF、Texture、Environment、Material 和 Shader 之间切换；
  该类型过滤会与搜索、目录、usage filter 和排序组合使用，底层组合过滤路径已有
  `leisure_editor_asset_database_tests` 覆盖。
- M3 的第五十三个切片已完成：Asset Browser 选中文件夹时新增
  `Include Subfolders` 开关；开启时目录过滤递归显示子目录资产，关闭时只显示当前
  目录中的资产。该 UI 复用 `AssetDatabase::Filter` 已覆盖的
  `include_subdirectories` 路径。
- M3 的第五十四个切片已完成：Asset Browser 在当前搜索、类型、目录、递归、
  usage 或排序状态偏离默认视图时显示 `Reset View`；点击后清空搜索和目录、
  恢复 `All Types`、递归目录、`All` usage filter 和 `Type/Path` 排序，但保留
  当前选中的资产详情。
- M3 的第五十五个切片已完成：Asset Browser 选中 Material asset 时新增
  `Duplicate Material`，会从磁盘加载当前 `.lematerial`、把材质名派生为
  `Copy`、在同目录生成不覆盖已有文件的唯一 `.lematerial`，刷新资产扫描并选中
  新资产。该动作在 Play Mode 下禁用，并在当前 Material 草稿 dirty 时提示先保存
  或丢弃，避免复制旧磁盘内容造成误解。
- M3 的第五十六个切片已完成：`IRenderer` 暴露 backend-agnostic
  `ReflectShaderLayout`，Asset Browser 选中 Shader asset 时会用 Slang
  reflection 预览 `main` entry 的 stage、push constant size、可编辑 property
  数、texture 数和 descriptor 数；Validation 也会走同一路径校验 `main`
  entry。编辑器不引入 Slang API，也不解析 shader 源码文本。
- M3 的第五十七个切片已完成：Shader asset Preview 会显示 Slang reflection
  得到的 property 名称、类型、offset、size，texture 名称、set/binding，以及
  descriptor 名称、类型、维度、set/binding/count；Validation detail 也会摘要列出
  关键 property/texture 名称。相关格式化和缓存路径由
  `leisure_editor_asset_preview_tests` 覆盖。
- M3 的第五十八个切片已完成：Material asset 的固定可编辑字段现在有
  backend-neutral property descriptor，覆盖 Name、Base Color、Roughness、
  Metallic 和 Albedo Texture 的显示标签、保存 key、类型与数值范围；Asset
  Browser 的 Material Preview 会列出这些描述，相关 helper 由
  `leisure_editor_material_asset_tests` 覆盖。
- M3 的第五十九个切片已完成：Viewport asset drop 的资产类型到动作映射抽成
  `editor_viewport_drop` helper，覆盖 glTF 创建实体、Texture 应用到选中对象、
  Material 应用到选中 MeshRenderer、Environment 应用到场景，以及 Scene
  加载；`DropAssetOnViewport` 现在在切换选中资产或执行 drop 动作前复用 dirty
  Material 草稿 guard，避免未保存 `.lematerial` 编辑被视口拖放绕过。相关映射由
  `leisure_editor_viewport_drop_tests` 覆盖。
- Texture、Environment、glTF、Scene、Material 和 Shader 资产已有第一版选中预览，
  Texture/glTF/Environment/Scene、Material 和 Shader 也已有第一版手动校验；
  持久化缩略图磁盘缓存、glTF 离屏材质
  预览图和完整 live reload/material graph 仍未完成。
- glTF 第一版按外部模型实例保存，不展开为可编辑子实体层级，后续再提供“转换为实体层级”的显式动作。
- 当前 glTF 选中预览先使用 `ResourceManager` 读取 CPU 侧 metadata 和 bounds；
  真正带材质、灯光、相机和动画姿态的离屏缩略图后续再做。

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
  ModelResource AABB；Viewport picking 和 Frame Selection 对模型 entity 会优先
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
- CameraComponent Inspector 目前支持 Perspective/Orthographic projection、
  FOV、orthographic size、near plane、far plane 编辑，并提供
  `Use As Preview Camera`，可把该 camera entity 的世界位置/方向和 camera
  参数同步到 editor viewport camera。
- M5 的第二个切片已完成：EditorDocument 新增 PhysicsBody 组件，`.lescene`
  会保存 motion、shape、collider 尺寸、mass、friction、restitution、
  gravity factor、CCD 和 sleeping 设置；procedural MeshRenderer 的
  Inspector 可添加/移除并编辑该组件。
- Viewport 面板新增 `Physics Preview` 开关；开启时 `SceneRuntimeBridge`
  会把 PhysicsBody 组件创建为 runtime `PhysicsWorld` bodies，关闭或重建
  scene 时销毁旧 body 并从文档数据恢复编辑态。`SceneRuntimeBridge` 现在会
  维护 editor entity 到 runtime `PhysicsBodyHandle` 的映射，供 Play/Paused
  Inspector 观察 body 状态。Transform 增量同步会递归刷新子树中已有 runtime
  physics body 的 transform，避免单纯移动实体时重建整场景。
- `SceneNode::AddChild` 现在会同步 runtime Transform parent，`RemoveChild`
  会清理 parent，`DetachChild` / `Scene::DetachNode` 支持保留 ownership 的
  runtime reparent。`leisure_scene_node_hierarchy_tests` 覆盖 AddChild、
  RemoveChild、Detach 和 reparent 的 world transform 行为。Physics preview
  第一版仍主要面向程序化 mesh；glTF physics 后续需要显式碰撞形状、子网格
  策略和更细的 authoring UX。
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
- M5 的第七个切片已完成：camera origin handle 支持拖拽；拖拽会把相机实体沿
  editor camera view plane 移动，实时同步 runtime preview，并在鼠标释放时写入
  一个 `Move Camera Gizmo` undo/redo command。frustum 线框点击仍只负责选中。
- M5 的第八个切片已完成：Viewport 会绘制 LightComponent overlay；
  directional/spot/area 显示方向线，point 显示 range hint，ambient 显示
  origin marker；light overlay 支持 hover 和 click selection。Viewport
  picking 会先检查 camera overlay，再检查 light overlay，最后回退到 mesh
  ray/AABB picking。
- M5 的第九个切片已完成：point/spot/area light 的位置以 entity world
  Transform 为准；Light Position Inspector 会反向写入 Transform，
  translate gizmo 和 reparent 会同步序列化用的 `light.position`，Viewport
  overlay 与 runtime bridge 也使用节点世界位置，避免灯光实体和实际光源分叉。
- M5 的第十个切片已完成：Performance 面板除了 RHI、FPS、frame/CPU time、
  scene draw/triangle 和 UI draw 统计外，还会显示 editor entity 可见数、
  Mesh/Camera/Light/Physics component 数、runtime bridge node 数和 physics
  body 数，方便确认 runtime preview rebuild 和 physics preview 状态。
- M5 的第十一个切片已完成：point、spot 和 area light 的 origin marker 支持
  view-plane 拖拽；拖动过程中会更新 entity Transform、同步 runtime preview，
  并在鼠标释放时提交一个 `Move Light Gizmo` undo/redo command。directional
  和 ambient light 的 overlay 仍只用于选择，避免把非位置光源误当作位置灯编辑。
- M5 的第十二个切片已完成：directional、spot 和 area light 的方向线末端
  现在作为 direction handle 绘制并可拖拽；拖动时会更新 `light.direction`、
  同步 runtime LightComponent，并在鼠标释放时提交一个 `Aim Light Gizmo`
  undo/redo command。靠近方向线中段仍只负责选择，不会误触发方向编辑。
- M5 的第十三个切片已完成：camera frustum 的远平面中心现在绘制为 aim
  handle；拖拽它会旋转对应 CameraComponent entity 朝向拖动后的世界点，
  同步 runtime preview，并在鼠标释放时提交一个 `Aim Camera Gizmo`
  undo/redo command。frustum 线框本身仍只负责选择。
- M5 的第十四个切片已完成：CameraComponent authoring 支持
  Perspective/Orthographic projection；`.lescene` 保存 projection 和
  orthographic size，Inspector 可切换投影并编辑对应字段，runtime bridge 会把
  它们同步到 `CameraComponent::Config`，Viewport camera overlay 会为正交相机
  绘制 near/far 盒体。
- scene camera gizmo 目前支持 origin handle 移动和 aim handle 旋转；更完整的
  frustum 线框拖拽 polish 和图形化运行验证仍未实现。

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
- 最小使用文档：`editor/docs/EDITOR_USER_GUIDE.md`。

当前实现说明：

- M6 的首个切片已完成：新增 Project 面板，支持编辑 project root 和 scene
  path，并执行 New Project、Open Project、Save Scene As、Load Scene Path。
- 已实现 `.leisureproject` 项目文件。New Project 会创建项目目录、
  `assets/` 子目录、默认 scene，并写入 `.leisureproject`；Open Project
  可读取项目根目录或 `.leisureproject` 文件路径，项目文件缺失时会回退到
  默认项目设置。
- Project root、项目文件中的 `asset_root`、`startup_scene` 和
  `editor.last_open_scene` 会驱动 `game` resource mount、
  RenderAssetManager handle cache、Asset Browser 扫描和当前 scene 路径。
- 已实现 Recent Projects 列表，可从 File 菜单或 Project 面板重新打开最近项目；
  Project 面板可 Forget 单个项目或 Clear 全部最近项目；列表会持久化到用户配置
  目录的 `editor_settings.json`，启动时自动恢复。
- 已实现第一批编辑器键盘快捷键：Ctrl/Cmd+N、Ctrl/Cmd+O、Ctrl/Cmd+S、
  Ctrl/Cmd+Z、Ctrl/Cmd+Shift+Z、Ctrl/Cmd+Y、Ctrl/Cmd+D、Delete 和 F。
  ToolUI 捕获键盘输入时会跳过这些快捷键，Ctrl/Cmd 按住时也不会触发
  viewport WASD 导航。
- New Scene、Load Scene、New Project、Open Project 和菜单 Exit 会在当前
  scene dirty 时进入全局 Save First / Discard / Cancel 模态确认流程。
- OS 窗口关闭按钮现在通过 `Engine::SetCloseRequestCallback` 进入同一套
  dirty Save First / Discard / Cancel modal 流程；取消时会保留窗口和编辑会话。
- Project 面板现在显示最近一次项目/场景文件操作状态。保存失败、加载失败、
  backup 恢复、项目文件缺失和 dirty action 取消都会同步显示在 Project 面板，
  同时仍写入 Console。
- Project 和 Scene serializer 现在会在保存/加载失败时生成统一的文件操作诊断：
  包含目标路径、目标类型、父目录状态、`.bak` 是否存在，以及针对 save/load 的
  下一步建议。Project panel 和 Console 会直接显示这段增强后的错误。
- `ResourceManager` 现在记录最近一次资源 loader 失败详情；`SceneRuntimeBridge`
  在 glTF 或 albedo texture 文件存在但 loader 失败时，会把 `Loader detail`
  附加到 runtime rebuild 错误里。这样诊断能区分路径解析成功但文件内容或格式
  无效的情况。
- Inspector 编辑态现在使用 `ToolUI::CollapsingHeader` 把 Entity、Transform、
  MeshRenderer、PhysicsBody、CameraComponent 和 LightComponent 分成可折叠区块；
  组件字段写入通过 `EditorDocument::Set*Component` helper 进入文档层，然后
  继续走原有 undo/redo、增量 sync 或 rebuild 路径。
- Entity Inspector 现在可编辑 `layer_mask`；该字段通过
  `EditorDocument::SetEntityLayerMask` 进入命令栈，并通过
  `SceneRuntimeBridge::SyncEntityBasics` 增量同步到已有 runtime `SceneNode`。
- Inspector 现在可以对当前选中实体添加/移除 MeshRenderer、PhysicsBody、
  CameraComponent 和 LightComponent；删除 active scene camera 组件会清空
  `active_camera`，组件增删仍通过命令栈并重建 runtime preview。
- M6 的第八个切片已完成：`ToolUI` 新增 backend-neutral `DragFloat` 和
  `DragFloat3`；Inspector 与 Material asset Preview/编辑区把 Transform、
  材质因子、PhysicsBody、Camera、Light 和 Environment intensity 等连续数值
  字段改为拖拽编辑，仍保留原有 clamp、undo/redo、增量 runtime sync 或重建路径。
- M6 的第九个切片已完成：Inspector 的连续拖拽/颜色字段现在复用
  `EditorCommandStack::PushOrMerge`，为 MeshRenderer 材质因子、PhysicsBody
  数值、Camera 参数、Light color/intensity/position/direction/range 和
  Environment intensity 提供稳定 merge key，使一次连续拖动只形成一个 undo
  step；非连续结构变化和显式按钮操作仍保持独立 undo step。
- M6 的第十个切片已完成：`ToolUI` 新增 backend-neutral disabled scope；
  Asset Browser 的 Play Mode 资产 authoring 动作、Material dirty 时的
  apply/reload/select 动作、scene camera 锁定时的 `Match To Viewport Camera`，
  以及 Play Mode 下的 Physics Preview 和 Environment 编辑控件都会保持显示但
  置灰，原有状态说明文字继续保留。
- M6 的第十一个切片已完成：`ToolUI` 新增 backend-neutral item tooltip；
  Play Mode 置灰的资产/场景编辑动作、Material dirty/clean 导致不可用的
  apply/reload/save/discard 动作，以及 scene camera preview 锁定时不可用的
  camera match 动作会在 hover 时显示简短原因。
- M6 的第十二个切片已完成：新增 `editor/docs/EDITOR_USER_GUIDE.md` 作为
  当前编辑器最小使用文档，覆盖 build/run/test 命令、Project/Scene 工作流、
  Hierarchy/Inspector/Viewport 操作、Asset Browser 与 Material asset authoring、
  Play Mode、诊断入口和当前限制。
- M6 的第十三个切片已完成：新增 `leisure_editor_transform_tests`，独立覆盖
  `editor_transform` 的 local/world 矩阵组合、父级 world-to-local 位置转换、
  scene camera 匹配到本地 Transform、以及 viewport picking ray 构建。这是
  不依赖图形运行时的编辑器交互基础测试。
- M6 的第十四个切片已完成：新增 editor-only `EditorLogBuffer` 和
  `leisure_editor_log_tests`，覆盖 Console 日志容量裁剪、清空、等级过滤和
  大小写无关搜索。Console 面板现在提供 Search、Info/Warn/Error 等级开关、
  Clear，以及 filtered/total 计数和滚动日志区域。
- M6 的第十五个切片已完成：Recent Projects 的归一化、去重、置顶和容量裁剪
  逻辑从 `EditorApp` 抽到 `editor_project` helper；settings 读取和打开/创建
  项目后的 MRU 更新复用同一套规则，`.leisureproject` 文件路径会归一为项目根。
  `leisure_editor_serialization_tests` 覆盖 list normalization 和 add-to-front
  trimming 行为。
- M6 的第十六个切片已完成：新增 `EditorSettingsSerializer`，把
  `editor_settings.json` 的 recent project payload、SaveSystem schema 和
  roundtrip 从 `EditorApp` 抽到 `editor_project`；`EditorApp` 只负责定位用户配置
  路径和显示错误。`leisure_editor_serialization_tests` 覆盖 settings save/load、
  recent project 归一化、以及 invalid payload/null output 错误。
- M6 的第十七个切片已完成：新增 `BuildEditorSettingsFileOperationDiagnostic`，
  让 `editor_settings.json` 的保存、加载和 payload 校验失败也带上目标路径、父目录
  状态、备份状态和 settings 专用恢复建议。底层 project/scene/material 文件诊断仍
  保持原有文案，`leisure_editor_serialization_tests` 覆盖 settings 缺失文件、
  目录目标和非法 payload 的诊断输出。
- M6 的第十八个切片已完成：File 菜单新增 New/Open Project、Open Recent、
  Load Scene Path 和 Save Scene As 入口，常用项目/场景文件动作不再依赖 Project
  面板可见；Project 面板的 Recent Projects 支持 Forget 单项和 Clear 全部。
  新增 `RemoveRecentProjectPath` helper，`leisure_editor_serialization_tests`
  覆盖按归一化项目根移除 recent entry 的行为。
- M6 的第十九个切片已完成：新增 `editor_status` helper，Help 菜单显示当前
  project、scene、mode、document dirty 状态、entity/component 计数、
  active camera、environment 状态和 dirty Material draft 路径，替换旧的硬编码
  M2 文案。`leisure_editor_play_session_tests` 覆盖状态摘要、dirty Material
  draft 显示和无文档 fallback。
- M6 的第二十个切片已完成：OS window close 的优先级从 `EditorApp` callback
  抽成 `DecideEditorCloseAction`：Play Mode 先 Stop，已有 pending Save First
  modal 时只重新显示项目面板，dirty Material draft 会先阻止关闭，之后才是
  dirty document 发起 Exit guard，clean document 允许关闭。
  `leisure_editor_project_action_tests` 覆盖这些关闭决策。
- M6 的第二十一个切片已完成：Material asset dirty draft 的动作门禁从
  Asset Browser/Preview UI 分支抽成 `DecideMaterialAssetDraftAction`，统一
  apply to selection、select albedo、save/discard、reload references、
  validate 和 create new material 的启用状态、tooltip 与 inline 提示。
  New/Open Project、New/Load Scene、Exit、pending Save First 确认和 OS close
  也会优先提示保存或丢弃 dirty Material draft，避免切换项目/场景时丢失
  `.lematerial` 草稿。`leisure_editor_material_asset_tests` 覆盖 clean、dirty、
  save-only、Play Mode + dirty 优先级和 dirty draft message helper。
- 新增 `LEISURE_BUILD_TESTS` 选项和
  `leisure_editor_serialization_tests`，覆盖 `.leisureproject` save/load
  roundtrip，以及包含 environment、MeshRenderer、Light、Camera 和
  PhysicsBody 的 `.lescene` roundtrip，并验证 `active_camera` 保存/加载。
  `.lescene` 当前写出 schema v2，`SceneSerializer` 会把 schema v1 的旧
  `transform.rotation` 字段迁移为 `rotation_euler`，并测试 malformed legacy
  payload 的诊断。项目路径工具已从 `EditorApp` 抽到 `editor_project`，并覆盖
  项目根目录归一化、项目内相对路径保存、项目外绝对路径保留、
  `editor_settings.json` roundtrip，settings 诊断，以及 Recent Projects
  归一化、MRU 裁剪和移除行为。
- Dirty action flow 已从 `EditorApp` 抽到 `ProjectActionGuard`，用于管理
  clean document 立即执行、dirty document 挂起、Save First 失败后恢复挂起、
  Discard 执行和 Cancel 清空等纯状态；新增
  `leisure_editor_project_action_tests` 覆盖这些非渲染路径。UI 层现在通过
  全局 ToolUI modal 呈现这三个选择，所以确认流程不依赖 Project 面板可见性。
  OS window close 通过 `DecideEditorCloseAction` 固化 Play Mode、pending
  modal、dirty Material draft、dirty Exit 和 clean close 的优先级，并由
  project action tests 覆盖。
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
- `ToolUI` 新增 backend-neutral context popup API。Hierarchy 的 `Scene Root`
  和实体行支持右键菜单；创建根实体/子实体、Duplicate、Delete 和 Frame
  Selection 复用主菜单、快捷键和 command stack 的同一套编辑路径。
- 新增 `leisure_editor_asset_database_tests`，覆盖 Asset Browser 依赖的
  extension classification、目录父级记录、搜索/type/directory 过滤，以及缺失
  root 的空库容错和非目录 root 的错误报告。
- 新增 `leisure_editor_asset_manifest_tests`，覆盖 `.leassetmanifest` 的 GUID
  分配、rescan 保留、missing asset 清理、SaveSystem roundtrip、刷新式磁盘
  同步和非法 payload 再生成诊断。
- 新增 `leisure_editor_asset_import_settings_tests`，覆盖 `.leimportsettings`
  默认设置、保留已编辑设置、missing asset 清理、SaveSystem roundtrip、刷新式
  磁盘同步、有效设置 fallback、重置默认值和非法 payload 再生成诊断。
- `leisure_editor_asset_reference_tests` 还覆盖第一版 asset dependency graph：
  Material -> Texture 依赖边、依赖/被依赖查询和缺失 texture 依赖问题计数。
- Project workflow 已有第一版资源路径错误详情、保存/加载文件操作诊断、
  glTF/albedo rebuild loader detail，以及 Asset Browser 选中资产手动
  validation loader/serializer detail 展示；Asset Browser 已有 scene reference
  diagnostics 摘要；Console 日志过滤、Recent Projects MRU 规则和 Help 状态摘要
  已有第一版测试覆盖；Material asset dirty draft action gating、message
  helper 和关闭优先级也已有纯逻辑测试覆盖；仍待补齐更多非渲染核心逻辑测试覆盖。

验收：

- 可以从空目录创建项目并保存默认场景。
- 误删或损坏 scene 文件时能给出清晰错误。
- 非渲染核心逻辑有测试覆盖。

当前测试命令：

```sh
cmake -S . -B build_editor_tests -DLEISURE_BUILD_EDITOR=ON -DLEISURE_BUILD_EXAMPLES=OFF -DLEISURE_BUILD_TESTS=ON
cmake --build build_editor_tests --target leisure_editor leisure_editor_serialization_tests leisure_editor_project_action_tests leisure_editor_document_tests leisure_editor_play_session_tests leisure_editor_runtime_inspection_tests leisure_editor_log_tests leisure_editor_scene_runtime_bridge_tests leisure_scene_node_hierarchy_tests leisure_editor_asset_database_tests leisure_editor_asset_manifest_tests leisure_editor_asset_import_settings_tests leisure_editor_material_asset_tests leisure_editor_asset_reference_tests leisure_editor_viewport_drop_tests leisure_editor_asset_preview_tests leisure_editor_transform_tests leisure_editor_bounds_tests leisure_editor_gizmo_tests leisure_editor_camera_visualization_tests leisure_editor_light_visualization_tests
ctest --test-dir build_editor_tests --output-on-failure -R "(leisure_editor_(serialization|project_action|document|play_session|runtime_inspection|log|scene_runtime_bridge|asset_database|asset_manifest|asset_import_settings|material_asset|asset_reference|viewport_drop|asset_preview|transform|bounds|gizmo|camera_visualization|light_visualization)_tests|leisure_scene_node_hierarchy_tests)"
```

## 11. 需要优先补齐的引擎 API

优先级从高到低：

1. ToolUI 控件扩展：更完整的 Inspector/property 控件和面板布局能力。
2. ToolUI image 显示 renderer texture 已有第一版，后续需要补 descriptor
   生命周期细化和更完整的视觉/交互验证。
3. Viewport content rect、hover、focus、mouse position、item active/clicked
   查询已有第一版，后续仍需补更完整的视觉/交互验证。
4. ResourceManager 或 RenderAssetManager 的资源错误信息返回。
5. Mesh bounds 查询或缓存，用于 CPU picking。
6. Material 和 Shader 的可编辑属性描述已有第一版；后续在 material graph
   或自定义 shader material 引入时扩展为可驱动的属性绑定 schema。
7. EditorDocument entity metadata 已有 string key/value 存储和 Inspector
   编辑入口；SceneNode 或 Component 的 runtime/editor metadata 仍需谨慎设计，
   不要把 editor-only 状态混入 runtime hot path。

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
