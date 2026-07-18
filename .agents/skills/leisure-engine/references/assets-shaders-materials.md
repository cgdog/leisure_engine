# Assets, shaders, and materials

## Resource pipeline

- `ResourceLocator` resolves logical identifiers across ordered mounts and reports detailed failures. For missing endpoints, canonicalize the deepest existing prefix before appending the missing suffix so Windows permissions and symlink escape checks behave consistently.
- `ResourceManager` loads images (including HDR/EXR and KTX2/Basis), procedural meshes, glTF/GLB, OBJ/FBX model resources, and environment sources; normalized cache keys prevent duplicate loads.
- `RenderAssetManager` owns GPU-facing texture/model/shader/environment loading, scene instantiation, custom meshes, caches, hot reload, and error diagnostics.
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
- `.leshader` assets describe named techniques/passes, stages, render state, variants, reflected properties, and dependencies. Runtime hot reload polls shader assets/stages when enabled.
- `Shader`, `ShaderLayout`, `Material`, and `MaterialInstance` form the high-level API. Set typed scalar/vector/matrix/texture/buffer parameters; let reflection and pipeline variants select compatible layouts.
- Built-in material paths cover simple color/texturing, PBR/IBL, transparency, scene-color PBR refraction, scattering, skinning, instancing, shadow/depth passes, deferred G-buffer, particles, UI, and post effects. Refraction materials composite their sampled opaque scene snapshot in-shader and therefore stay in the Transparent queue with fixed-function alpha blending disabled.
- Read `docs/SHADER_MATERIAL_ARCHITECTURE.md` and ADRs before changing shader/material ownership or contracts.

## Asset/build contract

- Required dependencies are vendored; never add configure-time downloads.
- Slang discovery accepts either its CMake config package or a complete SDK
  binary layout such as the one supplied by the Vulkan SDK.
- Shader manifest fingerprints canonicalize source/dependency line endings to
  LF; compiled artifact hashes remain byte-exact.
- External games use `leisure_copy_runtime_assets(target ASSET_ROOT ...)` to copy engine shaders and game assets beside the executable.
- Preserve requested path, resolved path, mounts/search roots, and loader detail in errors.

## Primary examples

Use `model_loading`, `gltf_demo`, `resource_test`, `compressed_textures`, `custom_mesh`, `custom_shader`, `primitives`, `pbr_refraction`, and `pbr_scattering`.
