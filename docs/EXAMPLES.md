# Examples and 3D Gaussian Splatting

[Leisure Engine](../Readme.md) · [Examples](#examples) · [3D Gaussian Splatting (3DGS)](#3d-gaussian-splatting-3dgs)

## Examples

Run examples from the repository root:

```sh
./build/bin/primitives
./build/bin/gltf_demo
./build/bin/gaussian_splatting_synthetic
./build/bin/custom_shader
./build/bin/resource_test
./build/bin/directional_shadow
./build/bin/animation_demo
./build/bin/transparency
./build/bin/split_screen
./build/bin/input_system
./build/bin/events
./build/bin/physics_falling
./build/bin/physics_character
./build/bin/instancing
./build/bin/render_texture
./build/bin/post_processing
./build/bin/runtime_overlay
./build/bin/frustum_culling
./build/bin/forward_plus_lights
./build/bin/deferred_rendering
./build/bin/terrain
./build/bin/audio_demo
./build/bin/serialization_demo
```

The main rendering examples are:

- `primitives`: procedural meshes, including Capsule, with Blinn-Phong rendering.
- `gltf_demo`: `DamagedHelmet.glb`, PBR, GPU-baked IBL, and an optional skybox.
- [`gaussian_splatting_synthetic`](https://github.com/cgdog/leisure_engine/blob/main/examples/gaussian_splatting/synthetic.cpp)
  tests projection, overlap and asset recreation with two built-in Gaussians.
- [`gaussian_splatting_bonsai`](https://github.com/cgdog/leisure_engine/blob/main/examples/gaussian_splatting/bonsai.cpp)
  loads the classic Bonsai scene. Both examples share mesh-depth composition,
  split views, offscreen rendering and [viewer controls](#bonsai-example).
- `custom_shader`: user-defined Slang material parameters and reflection.
- `directional_shadow`: directional lighting, compute dispatch, cascaded shadows, and live `ToolUI` controls.
- `animation_demo`: callback-based property animation plus glTF skeletal animation and GPU skinning using `Fox.glb`.
- `transparency`: opaque/transparent ordering and blending.
- `split_screen`: multiple cameras, viewports, and render layers.
- `input_system`: device-independent keyboard/mouse actions.
- `events`: console-only validation of the event bus and typed events.
- `physics_falling`: Jolt rigid bodies rendered with PBR, IBL, and cascaded shadows.
- `physics_character`: capsule character controller on uneven terrain, obstacles, and bridges.
- `instancing`: one instanced draw updating 400 independently transformed cubes.
- `render_texture`: an offscreen scene rendered to color/depth textures, then
  displayed by sampling the color target as a normal material texture.
- `post_processing`: HDR bloom, a custom chromatic effect, vignette, tone
  mapping, effect toggles, and live parameter controls.
- `retained_runtime_ui`: interactive widgets, layout, navigation and text input.
- `runtime_overlay`: runtime HUD drawing with panels, labels, progress bars,
  screen/world lines, and world-space labels.
- `frustum_culling`: scene culling controls and culling-stat feedback.
- `forward_plus_lights`: Forward+ tile light culling, point/spot/area lights,
  local shadows, and live lighting controls.
- `deferred_rendering`: deferred geometry and lighting passes with local lights.
- `terrain`: generated height-grid terrain with a third-person camera. Move
  relative to the view with WASD, jump with Space, and look around with the
  right mouse button held or the arrow keys. Zoom with the wheel or the
  Camera distance slider. The camera moves closer when a hill blocks the view.
- `audio_demo`: streamed OGG BGM, WAV/MP3 one-shots, a moving 3D source,
  listener controls, fades, loops, mixer buses, and the audio debug panel.
- `serialization_demo`: asynchronous safe saves, schema migration, missing
  field defaults, module versions, checksum validation, and `.bak` fallback.

Use the arrow keys in `directional_shadow` to orbit the camera. Its `ToolUI` panel controls shadow enablement, cascade count and visualization, split distribution, distance, bias, light direction, and intensity.

## 3D Gaussian Splatting (3DGS)

### Implementation

The Forward renderer loads trained GraphDeco-style Gaussian PLY assets
(ASCII or binary little-endian, SH degrees 0–3). Rendering uses backend-neutral
Slang shaders and the engine RHI; it does not require CUDA, a trainer, or a
Python runtime. Python is only needed for the optional model download script.

- `RenderAssetManager::LoadGaussianAsset` loads and caches an asset;
  `GaussianSplatComponent` references its shared GPU data from a scene node.
  Node visibility, render layers, translation, rotation, and positive uniform
  scale are supported. Visible instances are sorted together per view.
- GPU compute projects anisotropic covariance into screen-space ellipses,
  evaluates view-dependent SH color, and performs stable depth radix sorting.
  Instanced quads rasterize the ellipses with premultiplied alpha blending.
  Per-bin bitmasks and prefix popcounts accelerate sorting; flat vertex
  varyings avoid repeated storage-buffer reads in the fragment shader.
- RenderGraph owns per-view/frame-slot scratch resources without per-frame
  CPU readback. Split-screen cameras each project and sort their own view;
  `IRenderer::AddGaussianSplatPasses` also supports custom Render Texture paths.

Gaussian scenes can be composed with conventional meshes. The Forward order
is **opaque meshes / skybox → Gaussians → ordinary transparency → post
processing → UI**. Gaussians test the existing opaque depth but do not write
the main depth buffer. Use `GaussianColorMode::EngineLinear` for linear HDR
composition with meshes and bloom. The example defaults to
`ReferenceEncoded`, which blends in the training image's encoded color space
and converts the result back to linear HDR before presentation.

Mesh intersections use Gaussian center depth, so they are approximate;
ordinary transparent geometry is not interleaved with individual Gaussians.
The captured lighting is baked into SH colors: Gaussian assets do not receive
PBR relighting or dynamic shadows, and collision/picking needs explicit
proxies. Depth effects cannot rely on Gaussian depth. Deferred integration,
LOD/compression, tile-based opacity early termination, and native Metal
validation remain pending. D3D12 and Vulkan have been validated on Windows.
See the [implementation, tests, and limits](3DGS_IMPLEMENTATION_ZH.md).

### Synthetic Example

This example runs offline with two built-in Gaussians. Use `--asset` to
exercise PLY import or combine `--proxy`, `--split` and `--offscreen` to
test depth composition and multiple views.

```powershell
cmake --preset release-windows-d3d12
cmake --build --preset release-windows-d3d12 --target gaussian_splatting_synthetic
$synthetic = ".\build\presets\release-windows-d3d12\bin\Release\gaussian_splatting_synthetic.exe"
& $synthetic
& $synthetic --asset=game://gaussian_splatting/two_gaussians.ply
& $synthetic --linear --proxy --split --offscreen
```

### Bonsai Example

`gaussian_splatting_bonsai` displays a public OpenSplat reconstruction of the classic
Mip-NeRF 360 **Bonsai** scene: 677,588 Gaussians with SH3 color. This is a
reconstructed model, not the original paper's checkpoint. Build and launch
the Release example from the repository root on Windows:

```powershell
cmake --preset release-windows-d3d12
cmake --build --preset release-windows-d3d12 --target gaussian_splatting_bonsai
py -3 tools/fetch_gaussian_bonsai.py
$viewer = ".\build\presets\release-windows-d3d12\bin\Release\gaussian_splatting_bonsai.exe"
& $viewer
```

The downloader pins the source revision and SHA256, saves a shared copy in
`.cache/gaussian_splatting/`, and stages existing build outputs. Subsequent
builds validate and copy that cache into the active Debug/Release/preset
resource directory without network access. The external Bonsai model is
excluded from the repository and install packages; consult the example's
[data source and redistribution notes](../examples/gaussian_splatting/README.md#数据来源与再分发)
before distributing it. Builds also work without the downloaded model.

Drag to orbit, scroll to zoom, and use WASD/QE to pan. The tool panel controls
visibility, SH0/SH3, sorting, color mode, split views, and post processing.

| Option | Behavior |
| --- | --- |
| `--fullscreen` | Borderless fullscreen at the display's native resolution |
| `--width=N --height=N` | Window size; defaults to 1200×800 |
| `--linear --proxy` | Linear HDR composition with an opaque cube for depth checks |
| `--post` | Linear color mode with bloom/tone mapping |
| `--split` / `--offscreen` | Two camera views / a 600×400 Render Texture preview |
| `--orbit` / `--walk` | Animated orbit / first-person Jolt character with authored collision proxies |
| `--no-ui --uncapped` | Hide controls and remove presentation synchronization for throughput measurements; permits tearing |
| `--graphics-backend=d3d12` / `--graphics-backend=vulkan` | Select a compiled backend |
| `--gpu-preference=minimum-power` | Explicitly test the low-power adapter instead of the high-performance default |

The viewer inherits the engine's high-performance preference. The panel,
startup log and performance reports show the available GPU identity and render size.
Use Release builds for performance comparisons. On the tested RTX 5070
Laptop GPU, the fixed Bonsai view with SH3 and no UI measured approximately
214 FPS at 1200×800 and 82–83 FPS at 2560×1600 on 2026-11-03; these are local
measurements, not a cross-device guarantee or a direct paper benchmark.
See the [performance investigation](3DGS_IMPLEMENTATION_ZH.md#性能定位与修复)
and [full example guide](../examples/gaussian_splatting/README.md) for fixed-frame
captures, GPU pass reports, tests, other assets, and lifecycle checks.
