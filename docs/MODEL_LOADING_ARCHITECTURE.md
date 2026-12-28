# Model Loading Architecture

Status: implemented.

Current implementation status:

- The public CPU representation and animation types use the format-neutral
  `Model*` names.
- `Engine::LoadModel` and `ResourceManager::LoadModel` accept glTF/GLB/FBX.
- Model identifiers, imported texture names and cache keys use UTF-8. The
  Windows file decoders open native Unicode paths, including external image
  and buffer files below a relocated installation directory.
- Scene instantiation creates one synthetic root and reconstructs imported
  local-transform hierarchy.
- ufbx commit `fcc5d6ba444cfd3eb80677dba5e37e493941abe5` is vendored locally.
- A private importer registry performs case-insensitive extension dispatch;
  TinyGLTF and ufbx parsing live behind dedicated ResourceManager importer
  functions rather than in the public `LoadModel` workflow.
- FBX geometry, hierarchy, axis/unit conversion, normals, UV0, tangents,
  submeshes, basic PBR factors, external and embedded material textures, four-weight linear
  skinning data, inverse-bind matrices, and baked animation clips are
  implemented.
- Per-instance material variants beyond the first instance and blend shapes
  remain explicit future extensions.

## 1. Goals

Leisure exposes one model-loading workflow independent of the source file
format:

```cpp
ModelLoadResult model = engine.LoadModel("game://models/character.fbx");
if (!model) {
  LOG_ERROR("{}", model.error);
  return;
}

SceneNode *root = engine.GetScene()->GetNode(model.root);
root->GetTransform().SetLocalPosition({0.0f, 0.0f, 2.0f});
```

The same call loads `.gltf`, `.glb`, and `.fbx`. It parses and caches the
source asset, creates renderer resources, adds a hierarchy to the target
scene, and returns one synthetic root node representing that model instance.

The design deliberately has no compatibility requirement for the existing
glTF-specific public API. `GLTFModel`, `GLTFModelResourceHandle`,
`GLTFSceneInstance`, `LoadGLTF`, and `CreateGLTFSceneInstance` are removed from
the public surface rather than deprecated indefinitely.

## 2. Non-goals

- Model import does not own a Scene or renderer lifetime.
- Loading a model does not configure cameras, lighting, environments, or
  physics.
- File-format libraries do not leak through public headers.
- Runtime loading is not an editor import database or cooked-asset pipeline.
  A cooked format can be added later as another importer.
- The first FBX milestone need not implement every FBX material feature,
  constraint, deformer, or animation interpolation mode.

## 3. Public API

### 3.1 Engine convenience API

`Engine` owns the default workflow because it already owns the active Scene,
ResourceManager, RenderAssetManager, and default engine shaders.

```cpp
struct ModelLoadOptions {
  Scene *scene = nullptr;            // null selects Engine::GetScene()
  SceneNodeHandle parent;            // invalid selects the scene root
  std::string name;                  // empty derives a name from the file
  Mat4 local_transform{1.0f};
  ShaderHandle material_shader = INVALID_SHADER; // default PBR when invalid
  bool load_textures = true;
};

struct ModelLoadResult {
  SceneNodeHandle root;
  ModelResourceHandle resource;
  std::string error;

  explicit operator bool() const { return root.IsValid(); }
};

ModelLoadResult Engine::LoadModel(
    const std::string &resource_identifier,
    const ModelLoadOptions &options = {});
```

Failure is atomic: if parsing, required GPU-resource creation, or hierarchy
creation fails, nodes created by that call are removed and `root` is invalid.
Warnings for optional data are retained on the ModelResource as diagnostics.

### 3.2 Advanced resource API

Tools sometimes need bounds, animation names, dependencies, or validation
without modifying a Scene. They use the format-neutral resource API:

```cpp
ModelResourceHandle ResourceManager::LoadModel(
    const std::string &resource_identifier,
    const ModelImportOptions &options = {});
const ModelResource *ResourceManager::GetModel(ModelResourceHandle) const;
```

`RenderAssetManager::InstantiateModel` is an advanced engine API used by
`Engine::LoadModel`, preview scenes, and tests. Ordinary game code does not
need it.

Long model imports that must keep a loading UI responsive use the explicit
two-phase resource API:

```cpp
// Worker thread. Uses an isolated CPU-only staging manager.
PreparedModel prepared =
    resources.PrepareModel("game://models/character.glb");

// ResourceManager owning thread. At most one new upload begins per frame.
PreparedModelCommitResult commit;
do {
  commit = resources.CommitPreparedModelStep(&prepared, 1);
  RenderLoadingFrame();
} while (commit.status == PreparedModelCommitStatus::InProgress);
```

`PrepareModel` does not mutate the destination manager and does not touch RHI,
renderer, or Scene state. It also builds the complete semantic RGBA8 mip chain
on the worker. A `PreparedModel` is move-only; incremental commit must continue
on the same destination manager. The commit path uses
`BeginRHITextureUpload`; that call owns a staging copy of every subresource when
it returns. Vulkan and D3D12 submit the copy with a fence. A pending copy
reports `InProgress` until a non-blocking poll observes completion. The
D3D12 ticket owns the staging buffer, command list and allocator until then.
Dropping a pending ticket can wait for its copy to finish. Metal returns an
immediate-completion ticket. `CommitPreparedModel` remains the blocking
main-thread convenience form, while `CommitPreparedModelStep` lets a caller
budget new upload starts across frames. The optional third argument caps
in-flight tickets per model and defaults to one. A value of zero for either
limit lets existing tickets finish without starting another upload. Polling
and cache hits do not consume the start budget. The result reports starts for
the current call and the total number of committed textures. Skipped and
out-of-order tickets retain their original material texture indices. Scene
instantiation still happens after commit returns the ordinary
`ModelResourceHandle`.

## 4. Canonical ModelResource

Every importer produces the same immutable, CPU-side representation:

```text
ModelResource
├── nodes[]                 local transform, parent/children, mesh, skin
├── scene_roots[]           roots selected by the imported scene
├── meshes[]                vertices, indices, submeshes, bounds
├── materials[]             engine PBR material description
├── textures[]              ResourceManager texture handles
├── skins[]                 joints and inverse-bind matrices
├── animations[]            format-neutral node animation channels
├── bounds
├── dependencies[]          resolved external files
└── diagnostics[]           warnings and optional-data failures
```

All node references are stable integer indices into `nodes`. Mesh transforms
are never baked into vertices or flattened into world transforms. Coordinate
system and unit conversion happen at the importer boundary, so the canonical
representation always uses Leisure conventions.

Names use `Model*`, not `GLTF*`: `ModelNode`, `ModelSkin`,
`ModelAnimationClip`, `ModelMeshInstance`, and `ModelSubresourceDiagnostic`.
Animation and GPU skinning consume these neutral types.

The ResourceManager owns ModelResource objects. Scene instances contain only
renderer handles and SceneNodeHandles and never own imported CPU data.

## 5. Importer Boundary

Importers are private implementation objects:

```cpp
class IModelImporter {
public:
  virtual ~IModelImporter() = default;
  virtual bool SupportsExtension(std::string_view extension) const = 0;
  virtual std::unique_ptr<ModelResource> Import(
      const ModelImportContext &context,
      const ModelImportOptions &options) = 0;
};
```

`ModelImportContext` provides the ResourceLocator, ResourceManager texture
registration, resolved source path, and diagnostic sink. Importers do not
access Scene, IRenderer, or Engine.

The initial registry contains:

- `GLTFModelImporter` backed by vendored TinyGLTF for `.gltf` and `.glb`.
- `FBXModelImporter` backed by a vendored ufbx release for `.fbx`.

Extension matching is ASCII case-insensitive. Unsupported extensions fail
with an error listing the supported extensions. Importer selection is kept
private so adding formats does not change the user API.

## 6. Scene Instantiation

Every load creates exactly one synthetic model root. Imported scene roots are
children of it:

```text
Scene
└── character                 returned ModelLoadResult::root
    └── imported scene root
        ├── skeleton
        └── body
            └── MeshRenderer
```

Instantiation proceeds transactionally:

1. Resolve the ModelResource and material shader.
2. Upload/cache model textures, meshes, and materials.
3. Create the synthetic root with `options.name` and `local_transform`.
4. Create one SceneNode for every imported node using its local transform.
5. Reconstruct imported parent/child relationships.
6. Attach MeshRenderer components and submesh materials.
7. Attach model animation/skin components where present.
8. Parent the synthetic root when `options.parent` is valid.
9. Commit and return the synthetic root handle.

Scene creation initially registers each node as a root. Attach it to the
synthetic root before decomposing its local transform. If decomposition or
mesh attachment fails, removing the synthetic root also removes that node.
The failed result contains no handles, and existing scene nodes survive retries.

The synthetic root makes transform, visibility, parenting, duplication, and
removal ordinary Scene operations. No `GLTFSceneInstance::SetModelMatrix`
equivalent is needed.

Multiple calls using one ModelResource produce independent Scene hierarchies
while sharing cached CPU and renderer resources.

## 7. Materials and Textures

Importers translate source materials into the engine's PBR material schema.
The default shader is `engine://shaders/pbr.leshader`; callers only pass a
shader for an intentional override.

Texture paths are resolved relative to the model through ResourceLocator.
Embedded textures receive stable cache identifiers derived from the model
resource identifier and source texture index. Color-space intent is part of
the texture cache key.

Missing optional textures generate diagnostics and use material defaults.
Invalid required geometry fails the import.

## 8. FBX Scope

ufbx is vendored as source and license files under `third_party/`; no network
or package-manager step is allowed during configure or build.

Milestone FBX-1 supports:

- binary and ASCII FBX accepted by ufbx;
- hierarchy, names, local transforms, pivots, units, and axis conversion;
- triangulated static meshes;
- positions, normals, UV0, tangents, and vertex colors;
- mesh instances and multiple materials/submeshes;
- base color, metallic, roughness, normal, emissive, and occlusion mappings
  where the source data provides an unambiguous equivalent;
- external texture dependencies and model bounds.

Milestone FBX-2 supports skeletons, skin weights, inverse-bind matrices, and
animation stacks through the same ModelSkin/ModelAnimationClip types used by
glTF. Blend shapes and uncommon FBX constraints are later extensions and must
produce explicit diagnostics when skipped.

## 9. Errors and Diagnostics

`ResourceManager::GetLastError()` remains the low-level failure channel.
`ModelLoadResult::error` snapshots the complete error for the high-level call.
Errors include the requested identifier, resolved path, selected importer,
and the failed phase (`resolve`, `parse`, `upload`, or `instantiate`).

Warnings are structured records with severity, source element, optional
dependency path, and message. Logging is supplementary; callers never need to
parse logs to detect failure.

## 10. Threading and Lifetime

Parsing, image decoding, and mip construction can run asynchronously through
`PrepareModel`. GPU texture creation/submission, destination cache publication,
renderer upload, and Scene mutation remain on their owning thread.
`CommitPreparedModelStep` bounds new starts and in-flight tickets separately. Vulkan staging,
command-buffer and fence lifetime is carried by `IRHITextureUpload`, whose
`Poll` never waits for queue/device idle; abandoning an in-flight ticket waits
before releasing native resources. This is not yet a shared `GPUUploadQueue`,
byte/time budget, cancellation system, priority scheduler, or general
`AssetFuture`. A future `LoadModelAsync` should orchestrate
this same two-phase representation rather than introduce another one.

SceneNodeHandle is the only long-lived Scene reference returned to users.
Removing the root destroys the entire instance. Resource caches remain valid
until ResourceManager teardown or explicit cache eviction.

## 11. Examples and Tests

`examples/model_loading` is the canonical example and loads one glTF and one
FBX through identical `Engine::LoadModel` calls. `gltf_demo` is either removed
or renamed once its unique PBR/environment coverage is moved; no example may
teach `LoadGLTF` or `CreateGLTFSceneInstance`.

`animation_demo` uses ModelResource and format-neutral animation types.

Required automated coverage:

- extension selection and unsupported-format diagnostics;
- case-insensitive `.gltf`, `.glb`, and `.fbx` routing;
- cache identity for equivalent resource identifiers;
- CPU-only preparation without destination-cache or RHI mutation;
- incremental commit, destination-manager ownership, and prepared texture
  handle remapping;
- imported hierarchy and local-transform preservation;
- exactly one returned synthetic root per instance;
- independent instances sharing renderer resources;
- parent option and recursive removal;
- atomic cleanup after upload/instantiation failure;
- glTF and FBX static mesh/material fixtures;
- glTF and FBX skin/animation fixtures when FBX-2 lands.

## 12. Implementation Sequence

1. Rename the public glTF data model to the canonical ModelResource types and
   move TinyGLTF parsing behind GLTFModelImporter.
2. Add ResourceManager::LoadModel/GetModel with importer dispatch and replace
   every engine/editor/example call to LoadGLTF/GetGLTFModel.
3. Replace GLTFSceneInstance with transactional InstantiateModel, synthetic
   root creation, and complete hierarchy reconstruction.
4. Add Engine::LoadModel with the default PBR shader and migrate examples.
5. Remove all glTF-specific public loading and scene-instance symbols.
6. Vendor ufbx and implement FBX-1, tests, assets, and model_loading example.
7. Implement FBX-2 using the existing canonical skin and animation systems.
8. Audit public headers, docs, examples, and tests to ensure format-specific
   concepts remain importer-private.

Each step must leave the normal offline CMake configure path intact. The final
acceptance gate is a clean search showing no glTF-specific loading or instance
API in public headers or examples, plus successful engine tests and example
builds.
