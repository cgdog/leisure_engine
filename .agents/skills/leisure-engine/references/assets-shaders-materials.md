# Assets, shaders, and materials

## Resource pipeline

- `ResourceLocator` resolves logical identifiers across ordered mounts and reports detailed failures. For missing endpoints, canonicalize the deepest existing prefix before appending the missing suffix so Windows permissions and symlink escape checks behave consistently.
- `ResourceManager` loads images (including HDR/EXR and KTX2/Basis), procedural meshes, glTF/GLB, OBJ/FBX model resources, and environment sources; normalized cache keys prevent duplicate loads.
- For a responsive loading UI, call `ResourceManager::PrepareModel` on one
  worker: it uses isolated staging storage, performs model/image parsing and
  semantic mip construction, and never touches the destination cache or RHI.
  Move the resulting `PreparedModel` to the ResourceManager owning thread and
  call `CommitPreparedModelStep(&prepared, 1)` once per frame to begin at most
  one new texture upload before the normal `ModelResourceHandle` is published;
  polling/publishing the current ticket does not consume that start budget.
  Vulkan uses a fence-backed
  `IRHITextureUpload` ticket and never waits queue/device idle while polling;
  D3D12/Metal currently complete the same backend-neutral ticket immediately.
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
- `RenderAssetManager` owns GPU-facing texture/model/shader/environment loading, scene instantiation, custom meshes, caches, hot reload, and error diagnostics.
- Repeated instances of one immutable model reuse renderer-owned Material
  handles keyed by model, Shader, source material, and texture-binding policy.
  Preserve that cache when changing instantiation: automatic instancing
  requires shared handles, not merely equal material values.
- `Engine::LoadModel` is the format-neutral convenience path; use advanced model resource/instantiation APIs when customization is needed. See `docs/MODEL_LOADING_ARCHITECTURE.md`.
- Environment loading produces skybox and baked irradiance, prefiltered specular, and BRDF LUT textures.

## Shaders and materials

- Author Slang stages under `engine/shaders/` and compile to backend artifacts with `engine/shaders/compile_shaders.sh`.
- Shader creation artifacts always name a concrete target: SPIR-V for Vulkan,
  MSL source for Metal, or byte-oriented DXIL for D3D12. `Unknown` is an error
  sentinel, never a request for a backend to guess. Slang reflection is the
  single normalized layout source; native backends do not re-reflect artifacts.
- Keep matrix layout explicitly column-major in both `slangc` arguments and
  Slang library sessions. D3D12's baseline compile profile is `sm_6_0` unless a
  separately queried capability and permutation requires a higher profile.
- Shader reflection reuses one process-wide Slang global session and caches
  target/search-path/define-compatible `slang::ISession` objects. Keep module
  names content-qualified so hot reload can load changed source without
  colliding with an earlier module in the shared session; do not return to one
  global/session creation per reflected stage on the startup path.
- `.leshader` assets describe named techniques/passes, stages, render state, variants, reflected properties, and dependencies. Runtime hot reload polls shader assets/stages when enabled.
- `Shader`, `ShaderLayout`, `Material`, and `MaterialInstance` form the high-level API. Set typed scalar/vector/matrix/texture/buffer parameters; let reflection and pipeline variants select compatible layouts.
- glTF imports preserve `alphaMode`, `alphaCutoff`, and `doubleSided` in the
  Material contract. `BLEND` maps to the transparent queue, while `MASK`
  remains depth-writing opaque coverage and uses alpha-tested forward and CSM
  variants. The built-in PBR push layout packs mode plus a normalized 16-bit
  cutoff into `alphaPacked`; use `PackMaterialAlphaState` and its unpack
  helpers instead of adding two more push fields.
- Built-in material paths cover simple color/texturing, PBR/IBL, transparency, scene-color PBR refraction, scattering, skinning, instancing, shadow/depth passes, deferred G-buffer, particles, UI, and post effects. Refraction materials composite their sampled opaque scene snapshot in-shader and therefore stay in the Transparent queue with fixed-function alpha blending disabled.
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
  For custom game stages, call
  `leisure_compile_slang_spirv_assets(...)` for Vulkan and
  `leisure_compile_slang_dxil_assets(...)` for Windows D3D12; both produce
  deterministic adjacent-name artifacts with the engine's column-major and
  backend defines and copy them into the runtime shader directory. D3D12 loads
  a current adjacent `.dxil` before considering the writable runtime compile
  cache. Do not rely on hand-staged build artifacts or force end users to pay
  cold runtime compilation for invariant Release shaders.
- Preserve requested path, resolved path, mounts/search roots, and loader detail in errors.

## Primary examples

Use `model_loading`, `gltf_demo`, `resource_test`, `compressed_textures`, `custom_mesh`, `custom_shader`, `primitives`, `pbr_refraction`, and `pbr_scattering`.
