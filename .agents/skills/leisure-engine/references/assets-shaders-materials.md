# Assets, shaders, and materials

## Resource pipeline

- Gaussian assets use `ResourceManager::PrepareGaussianAsset` / `LoadGaussianPly` for CPU-only strict GraphDeco PLY parsing, then owner-thread `IRenderer::CreateGaussianAsset`; `RenderAssetManager::LoadGaussianAsset` provides synchronous exact-settings caching. Supports ASCII/binary little-endian SH0–3; reject unsupported/list/extra-element schemas, nonfinite values, invalid scales/quaternions and budget overflow. Import basis is orthogonal (reflection allowed); SH retains source-direction basis. GPU storage is immutable and chunked to device limits. Components borrow generational handles; detach CPU snapshots before destruction, GPU storage retires with frame slots. No training dependency or automatic downloads.

- `ResourceLocator` resolves UTF-8 logical identifiers across ordered mounts into native physical paths and reports detailed failures. For missing endpoints, canonicalize the deepest existing prefix before appending the missing suffix so Windows permissions and symlink escape checks behave consistently.
- `ResourceLocator::Describe` emits physical mount/resolved paths as UTF-8, including Chinese and supplementary Unicode. Diagnostics for a missing file must not throw an ANSI conversion exception while trying to describe the original resource failure.
- `ResourceManager` loads images (including HDR/EXR and KTX2/Basis), procedural meshes, glTF/GLB, OBJ/FBX model resources, and environment sources; normalized cache keys prevent duplicate loads.
- Texture, mesh and environment resource cache keys use UTF-8 physical paths; logical identifiers retain forward slashes. Use `PathToUtf8`, `GenericPathToUtf8` and `PathFromUtf8` at those boundaries, and pass UTF-8 to the Windows image/model decoders. The resource-manager tests load an external-texture glTF, a standalone bitmap and an HDR image under Chinese and supplementary Unicode installation roots.
- For a responsive loading UI, call `ResourceManager::PrepareModel` on one
  worker: it uses isolated staging storage, performs model/image parsing and
  semantic mip construction, and never touches the destination cache or RHI.
  Move the resulting `PreparedModel` to the ResourceManager owning thread and
  call `CommitPreparedModelStep(&prepared, 1)` once per frame to begin at most
  one new texture upload before the normal `ModelResourceHandle` is published;
  polling/publishing an existing ticket does not consume that start budget.
  Pass a third argument to opt into more than one in-flight ticket per
  model. Either budget can be zero to poll only. The result reports new
  starts for the current call and cumulative committed textures.
  Vulkan and D3D12 use fence-backed `IRHITextureUpload` tickets. Polling
  checks completion without waiting. D3D12 retains the staging allocation,
  command list and allocator until the copy retires. Releasing a pending
  ticket can wait for its own fence. Metal returns an immediate ticket.
  Keep every step on the same destination manager; renderer/Scene
  instantiation remains on its owning thread. `CommitPreparedModel` is the
  blocking synchronous convenience form, not a frame-budgeted path.
- Ordinary RGBA8 image loads build a complete CPU mip chain through 1x1.
  Average sRGB RGB channels in linear light while keeping alpha linear; use
  `TextureMipSemantic::NormalMap` to decode, average, and renormalize
  tangent-space normals, while data maps use linear averaging. File-backed and
  embedded glTF/FBX images share this semantic path. Runtime samplers default
  to 8x anisotropy, clamped to the selected device capability. KTX2 keeps its
  authored mip chain and uses the same anisotropic sampling policy.
- `RenderAssetManager` owns GPU-facing texture/model/shader/environment loading, scene instantiation, custom meshes, caches, hot reload, and error diagnostics. Ordinary texture registration transfers the upload output from `ResourceManager::Texture` into renderer ownership through `IRenderer::AdoptTexture`; a later CPU cache clear cannot invalidate that GPU object. Use `RenderAssetManager::ClearCaches` for a coordinated project/cache reset rather than manually ordering CPU and renderer cache clears.
- Repeated instances of one immutable model reuse renderer-owned Material
  handles keyed by model, Shader, source material, and texture-binding policy.
  Preserve that cache when changing instantiation: automatic instancing
  requires shared handles, not merely equal material values.
- `Engine::LoadModel` is the format-neutral convenience path; use advanced model resource/instantiation APIs when customization is needed. See `docs/MODEL_LOADING_ARCHITECTURE.md`.
- `InstantiateModel` attaches provisional nodes to the synthetic root before validating local transforms. On failure it removes the complete partial hierarchy and returns an empty result. Keep the repeated zero-scale regression in `leisure_resource_manager_tests` when changing this order.
- Environment loading produces skybox and baked irradiance, prefiltered specular, and BRDF LUT textures.
- Float environment imports use a byte lookup for LDR RGB with the existing 2.2-power transfer. Alpha keeps linear coverage and Radiance HDR/EXR keep their float decoding paths.

## Shaders and materials

- Author engine-owned Slang stages under `engine/shaders/` and compile their
  checked SPIR-V with `engine/shaders/compile_shaders.sh`. Application/example
  stages belong under the owning asset root; shared example-only stages live
  under `examples/common/assets`, never in the engine runtime package.
- Shader creation artifacts always name a concrete target: SPIR-V for Vulkan,
  MSL source for Metal, WGSL for WebGPU, or byte-oriented DXIL for D3D12. `Unknown` is an error
  sentinel, never a request for a backend to guess. Slang reflection is the
  single normalized layout source; native backends do not re-reflect artifacts.
- The native and Web providers share `render/shader_artifact.h`. Web uses the
  host's Slang compiler and `tools/compile_web_shader.py` for WGSL and matching
  `.wgsl.json` reflection. Web currently packages the default `main` variant.
  Check vertex input usage, binding dimensions, sampler slots, filtering and
  transient offsets whenever updating Slang. Keep the virtual roots
  `/resources/engine` and `/resources/game` and the original logical paths.
- Runtime Slang compilation and artifact reads return `ShaderCompilerResult`
  with a stable error category and diagnostic message. Renderer and RHI callers
  must handle failure explicitly; do not reintroduce exception-based compiler
  control flow or silently consume an empty artifact.
- Shader artifact/compiler/IBL string paths are UTF-8 on every host. Convert
  native paths with the internal `core/utf8_path.h` helpers at string API
  boundaries; filesystem probes and C++ file streams retain native paths.
  Slang search/source paths and Vulkan artifact reads must preserve Chinese and
  supplementary Unicode installation, source, include, and cache names.
  `.leshader` resource identifiers use generic UTF-8 path separators. Do not
  convert through Windows' active ANSI code page or bypass the issue by changing
  the working directory. Native Metal/IBL coverage must be reported separately
  from Windows D3D12/Vulkan game startup validation.
- A Metal skinning palette at vertex buffer 8 contains one 64-byte column-major matrix per bone. When declaring it in Slang for Metal, wrap the matrix in a single-field structured-buffer element. This keeps the device address space available during indexed loads. The engine PBR entry is covered by `ShaderCompilerTest.SkinnedPbrVertexPreservesMetalPaletteSlot`; the other backends continue to read the same CPU palette.
- Keep matrix layout explicitly column-major in both build-time `slangc`
  arguments and in-process Slang library sessions. D3D12's baseline compile
  profile is `sm_6_0` unless a separately queried capability and permutation
  requires a higher profile.
- Shader reflection reuses one process-wide Slang global session and caches
  target/search-path/define-compatible `slang::ISession` objects. Reflection
  and runtime compilation replace a cached target session when one of its
  previously read sources/includes changes or disappears, retaining one current
  session per compatible configuration instead of accumulating edit generations.
  Module identity includes actual source/dependency contents and is shared by
  all entry points of that source. A renamed module alone does not clear Slang's
  physical-file cache. Reflection layouts also track source/include contents;
  do not return to a new global/session per stage on the startup path.
- `.leshader` assets describe named techniques/passes, stages, keywords,
  reflected properties, and explicit renderer-produced `frame_inputs`; render
  state belongs to Material/MaterialInstance. Runtime hot reload polls shader
  assets/stages when enabled.
- `Shader`, `ShaderLayout`, `Material`, and `MaterialInstance` form the high-level API. Set typed scalar/vector/matrix/texture/buffer parameters; let reflection and pipeline variants select compatible layouts.
- `Material::transparent_priority` (and the sparse `MaterialInstance`
  override) orders blended layers before the existing stable far-to-near sort:
  lower priorities compose first, then equal-priority draws retain distance and
  submission ordering. Keep ordinary interior transparency at the default
  priority and assign overlay panes a later priority when they must observe the
  interior result.
- glTF imports preserve `alphaMode`, `alphaCutoff`, and `doubleSided` in the
  Material contract. `BLEND` maps to the transparent queue, while `MASK`
  remains depth-writing opaque coverage and uses alpha-tested forward and CSM
  variants. The built-in PBR push layout packs mode plus a normalized 16-bit
  cutoff into `alphaPacked`; use `PackMaterialAlphaState` and its unpack
  helpers instead of adding two more push fields.
- Engine material paths provide error, simple-color, PBR/IBL, skybox, shadow,
  deferred, UI, and post-process infrastructure. Feature demonstrations such as
  Blinn-Phong, refraction, scattering, particles, gizmos, and custom shaders
  are game assets below `examples/`. A `.leshader` that samples the opaque
  color/depth state declares the required `frame_inputs`, for example
  `["scene_color", "scene_depth"]`; renderer behavior must use that semantic
  contract, never a shader-name convention. `scene_color` resolves as
  `gSceneColor`. A transparent Shader may instead declare
  `composited_scene_color`; the same portable binding then samples a transient
  snapshot containing all lower transparent-priority layers. Do not mix
  `scene_color` and `composited_scene_color` within one priority: Renderer
  rejects that ambiguous group. `scene_depth` resolves as `gSceneDepth`, an
  `R32_SFLOAT` opaque-depth snapshot kept separate from the original
  depth-write attachment. Refraction materials stay in the Transparent queue
  with fixed-function alpha blending disabled. When adding a sampled
  render-target format, close every backend's texture-format,
  attachment-format, and byte-size mappings together.
- Read `docs/SHADER_MATERIAL_ARCHITECTURE.md` and ADRs before changing shader/material ownership or contracts.

## Asset/build contract

- Required dependencies are vendored; never add configure-time downloads.
- Slang discovery accepts either its CMake config package or a complete SDK
  binary layout such as the one supplied by the Vulkan SDK.
- Shader manifest fingerprints canonicalize source/dependency line endings to
  LF; compiled artifact hashes remain byte-exact.
- External games use `leisure_copy_runtime_assets(target ASSET_ROOT ...)` to
  copy engine shaders and game assets beside the executable. That contract
  freshly compiles and stages packaged engine SPIR-V on every platform plus
  DXIL on Windows, so Vulkan never consumes stale source-adjacent artifacts.
  It also finds every custom `.slang` stage below `ASSET_ROOT`, produces
  deterministic adjacent-name SPIR-V/DXIL with the engine's column-major and
  backend defines, and stages them only under `resources/game`. Use
  `leisure_attach_runtime_asset_root(...)` when one target owns multiple
  independently namespaced asset roots. Artifact staging copies only outputs
  corresponding to the current source list, so removed shaders cannot leak
  back from a stale intermediate directory. Stage compiled artifacts after
  source copies and refresh their mtimes even when bytes match, because runtime
  freshness checks must not mistake a valid build-owned artifact for stale
  bytecode. D3D12 loads a current adjacent `.dxil` before considering the
  writable runtime compile cache.
- Preserve requested path, resolved path, mounts/search roots, and loader detail in errors.

## Primary examples

Use `model_loading`, `gltf_demo`, `resource_test`, `compressed_textures`, `custom_mesh`, `custom_shader`, `primitives`, `pbr_refraction`, and `pbr_scattering`.
