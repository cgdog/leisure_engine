# Leisure Editor User Guide

This guide documents the current usable editor workflow. It is intentionally
small and practical: build the editor, create or open a project, edit a scene,
author assets, test Play Mode, and diagnose common problems.

The editor is currently a buildable, usable preview inside `leisure_engine`, not
a finished production editor. It is a reasonable place to try scene editing,
asset scans/previews, and Play Mode smoke tests, while larger editor features
are deferred so engine refactoring can continue.

## 1. Build And Run

Configure and build the editor:

```sh
cmake -S . -B build/editor -DLEISURE_BUILD_EDITOR=ON -DLEISURE_BUILD_EXAMPLES=OFF
cmake --build build/editor --config Debug --target leisure_editor
```

Run the editor:

```sh
./build/editor/bin/leisure_editor
```

Visual Studio generators place the Debug executable at
`build/editor/bin/Debug/leisure_editor.exe`.

The editor is a standalone executable. It uses the engine runtime preview path
and backend-neutral `leisure::ToolUI` panels.

For the current non-rendering/editor test pass:

```sh
cmake -S . -B build_editor_tests -DLEISURE_BUILD_EDITOR=ON -DLEISURE_BUILD_EXAMPLES=OFF -DLEISURE_BUILD_TESTS=ON
cmake --build build_editor_tests --target leisure_editor leisure_editor_serialization_tests leisure_editor_project_action_tests leisure_editor_document_tests leisure_editor_play_session_tests leisure_editor_runtime_inspection_tests leisure_editor_log_tests leisure_editor_scene_runtime_bridge_tests leisure_scene_node_hierarchy_tests leisure_editor_asset_database_tests leisure_editor_asset_manifest_tests leisure_editor_asset_import_settings_tests leisure_editor_material_asset_tests leisure_editor_asset_reference_tests leisure_editor_viewport_drop_tests leisure_editor_asset_preview_tests leisure_editor_transform_tests leisure_editor_bounds_tests leisure_editor_gizmo_tests leisure_editor_camera_visualization_tests leisure_editor_light_visualization_tests
ctest --test-dir build_editor_tests --output-on-failure -R "(leisure_editor_(serialization|project_action|document|play_session|runtime_inspection|log|scene_runtime_bridge|asset_database|asset_manifest|asset_import_settings|material_asset|asset_reference|viewport_drop|asset_preview|transform|bounds|gizmo|camera_visualization|light_visualization)_tests|leisure_scene_node_hierarchy_tests)"
```

## 2. Project And Scene Workflow

Use the File menu or Project panel for project and scene operations.

- `New Project` creates a project directory, an `assets/` folder, a default
  scene, and a `.leisureproject` file.
- `Open Project` accepts either the project root or the `.leisureproject` file.
- `New Scene`, `Load Scene`, `Save Scene`, and `Save Scene As` operate on the
  current editor document, not on runtime `SceneNode` objects.
- Scene files are versioned; current saves use `.lescene` schema v2, and schema
  v1 files with legacy `transform.rotation` data are migrated on load.
- Recent projects are stored in the user config `editor_settings.json` and are
  restored on startup. The list stores normalized project roots, moves reopened
  projects to the front, removes duplicates, and keeps a capped MRU history.
  Use `File > Open Recent` to reopen entries quickly; the Project panel can
  forget one recent project or clear the list.
  The settings file uses the same versioned save path as project and scene data.
  If it cannot be loaded, the editor continues with default settings and reports
  the recovery suggestion in Console.
- If the current scene is dirty, New/Open/Load/Exit and OS window close use the
  same Save First / Discard / Cancel confirmation flow.
- If OS window close is requested during Play Mode, the editor first exits Play
  Mode and restores the edit scene; the next close request then uses the normal
  dirty-scene guard if needed.
- If a Material asset draft has unsaved edits, project/scene switching and OS
  window close ask you to save or discard that draft before continuing.

Scene files use `.lescene`. Project files use `.leisureproject`. Asset paths in
saved scene data are normalized relative to the project root. Asset refresh
creates and updates `.leassetmanifest` with stable generated GUIDs and
`.leimportsettings` with cached import settings for scanned assets. Selected
Asset Browser details show both the GUID and editable first-pass import settings.
Scene and material references have not migrated to GUIDs yet.

## 3. Editing A Scene

The Hierarchy panel shows editor document entities. It supports selecting,
creating, duplicating, deleting, and reparenting entities.

- Right-click `Scene Root` to create root entities.
- Right-click an entity row to create children, duplicate, delete, or frame it.
- Drag an entity row onto another entity or `Scene Root` to reparent it.
- Invalid parent changes, self-parenting, and reparent cycles are rejected by
  `EditorDocument`.

The Inspector edits the selected entity in collapsible sections:

- Entity: name, visibility, parent ID, and layer mask.
- Metadata: editor note plus custom string key/value tool metadata.
- Transform: position, rotation, and scale.
- MeshRenderer: procedural or glTF mesh data, material factors, texture path,
  and material asset reference.
- PhysicsBody: shape, mass, friction, restitution, and body options.
- CameraComponent: projection, FOV or orthographic size, near and far planes,
  scene-camera assignment, and viewport matching.
- LightComponent: type, color, intensity, direction, position, range, and
  type-specific settings.

Undo and redo are available through the Edit menu and keyboard shortcuts.
Continuous numeric drags and color edits merge into one undo step per field.
The Help menu shows the current project, scene, document, mode, Material draft,
component counts, active camera, and environment status.

## 4. Viewport Workflow

The Viewport renders the runtime preview into editor-owned render textures and
then displays that texture through ToolUI.

- Select meshes, cameras, and lights by clicking visible scene objects or
  editor overlay handles.
- Use `Frame Selection` from the View menu, viewport controls, context menus,
  or the `F` shortcut to fit the selected object.
- Orbit, pan, zoom, and keyboard camera movement are editor-camera operations.
  When ToolUI is capturing text, viewport keyboard shortcuts are ignored.
- The translate gizmo moves the selected entity on X, Y, or Z. Small accidental
  clicks are ignored until the mouse crosses the drag threshold.
- Camera and light overlays can be picked and dragged. Camera aim handles and
  light direction handles update orientation through undoable commands.
- `Use As Preview Camera` locks the viewport to a scene camera. While locked,
  editor-camera movement is paused but picking remains enabled.
- `Physics Preview` creates runtime physics bodies from document components for
  procedural meshes. Play Mode owns physics stepping while active.

## 5. Asset Browser

The Asset Browser scans the project asset root and indexes known asset types.
Refresh the scan after adding files outside the editor.

Supported first-pass asset workflows:

- glTF/glb assets can create scene entities, replace compatible MeshRenderer
  references, be dragged into the Viewport, and be validated.
- Texture assets can be previewed, validated, applied to selected procedural
  MeshRenderer albedo, dragged into the Viewport, or assigned to a Material
  asset draft.
- Environment assets can be previewed as source images when supported,
  validated, applied to scene environment settings, or dragged into the
  Viewport.
- Scene assets can be loaded from the Asset Browser or dropped on the Viewport.
  Dirty-scene confirmation runs before switching scenes.
- `.lematerial` assets can be created, edited, previewed, validated, applied to
  selected MeshRenderers, dragged into the Viewport, and manually reloaded into
  current-scene references.

Filtering and diagnostics:

- Search, type filters, directory filters, and usage filters can be combined.
- Type filtering supports All Types, Scene, glTF, Texture, Environment,
  Material, Shader, and Shader Source assets. `.leshader` files are high-level
  Shader assets; `.slang` files are individual Shader Source stages.
- Selected Shader assets show their name, stable version, Passes, declared
  properties/keywords, dependency count, automatic reload state, success and
  failure counts, last error, and a manual Reload Shader action.
- Selected Shader Source assets preview and validate the `main` entry through
  the renderer's Slang reflection path, showing stage, push constant size,
  editable property count, texture count, descriptor count, reflected
  property names/types/offsets, texture set/binding pairs, and descriptor
  binding details.
- When a folder is selected, `Include Subfolders` switches between recursive
  folder results and assets directly inside that folder.
- The asset list can be sorted by Type/Path, Path, newest modified time, or
  largest file size.
- `Reset View` restores the default asset list filters and sort while keeping
  the current asset selection.
- Scene reference diagnostics show missing files, outside-root paths, stale or
  unindexed references, type mismatches, and suggested next steps.
- Selected assets show current scene usage counts and source entities.
- Some broken references, such as scene environment and albedo texture paths,
  can be cleared directly from diagnostics through undoable document edits.

Material assets are currently explicit authoring assets. Applying or reloading
a `.lematerial` bakes factors into scene MeshRenderer data. There is no live
file watching or automatic material reload yet.
Selected Material assets show the fixed editable property descriptors for
Name, Base Color, Roughness, Metallic, and Albedo Texture, including schema
keys and numeric ranges where applicable.
Selected Material assets can be duplicated to a unique `.lematerial` file in
the same folder, creating a saved copy that is immediately selected for editing.
When a Material draft has unsaved edits, actions that would use stale on-disk
data, switch the selected asset, or leave the current project/scene ask you to
save or discard the draft first. Viewport asset drops use the same guard.

## 6. Play Mode

Use the Run menu for Play Mode.

- `Play` stores an edit-document snapshot and rebuilds the runtime preview with
  physics enabled.
- `Stop` restores the edit snapshot. Runtime-only changes are not written back
  into the editor document.
- `Pause` and `Resume` toggle engine physics stepping while Play Mode remains
  active.
- `Step Physics` advances one fixed physics step while paused.
- Inspector stays read-only in Play Mode and shows document data beside
  runtime node, component, and physics summaries.
- Scene and asset authoring controls that would mutate the document are disabled
  in Play Mode and show hover tooltips explaining why.
- OS window close exits Play Mode first, then normal close handling can continue
  after the edit scene has been restored.

## 7. Common Diagnostics

When a file operation fails, check the Project panel and Console. Save/load
diagnostics include the target path, parent directory state, backup presence,
and a suggested next action.

User settings failures for `editor_settings.json` are non-fatal: the editor can
continue with default settings, and the diagnostic tells whether to verify the
user config directory, repair the file, or let the editor recreate it.

The Console can search messages, filter Info/Warn/Error entries, clear the
current log buffer, and shows filtered versus stored entry counts.

When a runtime rebuild fails, the editor distinguishes path resolution problems
from loader failures. glTF, albedo texture, environment, Material, and Scene
validation paths show loader or serializer details inline where possible.

The Asset Browser also shows a first asset dependency view for saved Material
assets: Material selections list their albedo Texture dependency, and Texture
selections list Material assets that depend on them.

Import settings for Texture, glTF, and Environment assets can be edited or reset
from the selected asset details. Texture preview/validation uses the sRGB
setting, and Environment validation uses the cube face size. Mipmap and glTF
import flags are recorded and shown in validation summaries, but the scene
runtime loader and future import/conversion pipeline do not consume them yet.

Useful recovery steps:

- If an asset exists on disk but shows as missing or unindexed, refresh the
  Asset Browser scan.
- If an asset is outside the project asset root, move it under the root or
  update the scene reference through Inspector or Asset Browser actions.
- If Material actions are disabled, save or discard the dirty Material draft.
- If `Match To Viewport Camera` is disabled, unlock scene-camera preview first.
- If a scene load reports backup recovery, inspect the recovered `.bak` status
  before continuing to save over it.

## 8. Current Limitations

The editor is currently parked at a usable baseline while engine refactoring
continues. Keep these limits in mind when using it:

- The editor panels are first-pass ToolUI panels, not a full docking layout.
- Asset references are path-based; `.leassetmanifest` is maintained on asset
  refresh and shown in selected asset details, but references have not
  migrated to GUIDs yet.
- Material assets reload only when explicitly requested.
- glTF entities remain external model instances rather than fully expanded
  editable mesh hierarchies.
- Editor-only entity metadata can persist string key/value tool data in
  `.lescene`. The Inspector can edit `Editor Note` and custom metadata keys,
  but this data is not mirrored into runtime `SceneNode` state.
- Physics Preview is intended for procedural mesh validation first.
- Play Mode currently focuses on document snapshot/restore and physics stepping;
  future script, audio, and game-time systems will need their own play-state
  handling.
- Visual regression coverage for the editor UI is still mostly manual.
