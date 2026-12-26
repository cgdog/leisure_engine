# Leisure Engine

Leisure Engine is an experimental C++20 rendering and game-engine project. It
supports D3D12, Vulkan, Metal, and browser WebGPU and uses Slang for shader
authoring and reflection behind backend-neutral public rendering APIs.

[Build the WebGPU RHI and examples](#build-the-webgpu-rhi-and-examples) ·
[Live WebGPU examples](https://cgdog.github.io/leisure_engine_examples/) ·
[Native requirements](#native-requirements) · [Native build](#build)

The [published WebGPU examples](https://cgdog.github.io/leisure_engine_examples/)
require a browser with WebGPU and WebAssembly JSPI support, served over HTTPS
or localhost.

On Windows with MSVC, D3D12 can run without the Vulkan loader. Selecting
Vulkan loads the graphics driver's system `vulkan-1.dll` and checks the
required entry points during device initialization.

## Current Features

- Opt-in `EngineConfig::suspend_when_display_off` stops invisible frame work
  on an explicit `IWindow::QuerySessionDisplayState()` Off notification while
  retaining platform events and `Application::OnSuspendedTick`. Windows GLFW
  owns the session notification lifecycle; unknown/unsupported and Dimmed do
  not trigger this gate. The default remains disabled. See
  [session display suspension](docs/SESSION_DISPLAY_SUSPENSION.md) for audio,
  wall-clock deadline, resume and validation boundaries.

- Forward [3D Gaussian Splatting](#3d-gaussian-splatting-3dgs): GraphDeco PLY
  with SH0–3, GPU projection and stable radix sorting, shared Gaussian scene
  components, opaque-depth composition, split views, and offscreen targets.
  Separate examples cover a two-point synthetic test and the full Bonsai
  scene. Both use the same viewer on D3D12, Vulkan, Metal and WebGPU.

- Runtime windowed/borderless-fullscreen switching through `Engine::SetFullscreen` and `Engine::SetWindowMode`, plus generation-observable `Engine::RequestTransparentPresentation` commits that merge with resize before the next image acquire. Native alpha capability is independent from the active committed swapchain mode. Windows/D3D12 retains one alpha-capable DirectComposition chain. Windows/Vulkan keeps an OPAQUE WSI swapchain on a hidden surrogate HWND and publishes its premultiplied readback through DirectComposition, so OPAQUE-only Win32 surfaces still support committed transparent/opaque toggles without placing their native presentation over the main window. Other Vulkan hosts require the exact requested native composite-alpha mode. Lower-level UTF-8 title, content bounds, connected-display/work-area enumeration, border, always-on-top, mouse-passthrough, never-activate overlays, minimized-state, data-driven localized tray commands, user-attention state, and power-state queries remain on `IWindow`. The Windows tray uses the current executable's first embedded icon and falls back to the system application icon only when extraction fails. On Windows, the logical always-on-top preference is separate from the temporary effective topmost lease used by opaque-cover startup handoff. Windows implements the passive-overlay and shell queries; unsupported hosts return explicit failure or `std::nullopt`. Hidden, minimized, or zero-framebuffer windows keep pumping events and may invoke `Application::OnSuspendedTick` while normal simulation and swapchain work pause, so tray/power and startup-lease recovery remain responsive without deadlocking Vulkan restore behind image acquisition.
- CPU scene picking from world rays or camera screen points with stable node-handle results; see `examples/scene_picking`.
- Screenshot output encodes PNG, JPEG, or BMP according to the requested extension. `Engine::RequestScreenshot` accepts UTF-8 paths on every platform; native filesystem streams preserve Chinese and supplementary Unicode filenames on Windows.
- For bursts, call `Engine::RequestFrameCapture(path, optional_optics)` on the engine thread, keep the nonzero ticket and poll `GetFrameCaptureStatus` until `Saved` or `Failed`. Windows D3D12 and Vulkan record the copy in the selected frame, then read it after its submission fence completes and encode on a worker. Legacy screenshot calls retain synchronous behavior. See [capture lifetime and fallbacks](docs/RENDERING_COORDINATE_CONVENTIONS.md#frame-capture-readback).
- Depth-aware Depth of Field post processing with focus distance, focus range, aperture strength, and maximum blur radius controls.
- macOS external `CAMetalLayer` hosting for Metal or MoltenVK, with host-driven `Engine::Tick()` lifecycle and explicit resize notification; see `docs/MACOS_EXTERNAL_SURFACE_HOST.md`.

- Backend-independent RHI interfaces with D3D12, Vulkan, Metal and WebGPU. Native backends support parallel command recording. WebGPU uses an ordered graphics queue for rendering, compute and copies.
- Graphics and compute pipelines.
- Renderer-owned Render Textures consumed through the same `TextureHandle`
  material API as loaded textures.
- A dependency-ordered RenderGraph for shadow, offscreen, scene,
  post-processing, presentation, and custom passes.
- HDR post processing with bloom, vignette, Reinhard/ACES tone mapping, and
  user-provided fragment-shader effects.
- Slang shader compilation and reflection without source-parser fallbacks;
  renderer instances reuse process-shared compiler sessions, and D3D12 prefers
  adjacent packaged DXIL before invoking runtime source compilation. Runtime
  asset targets freshly stage engine SPIR-V as well as Windows DXIL.
- Reflected textures, samplers, uniform buffers, storage buffers, and push constants.
- glTF loading and metallic-roughness PBR rendering, including imported
  OPAQUE/MASK/BLEND, alpha cutoff, and double-sided material state.
- Complete semantic mip generation for ordinary RGBA8 images: sRGB color is
  reduced in linear light, tangent-space normal maps are decoded and
  renormalized, and data maps stay linear. File and embedded glTF/FBX images
  use device-clamped 8x anisotropic sampling; authored KTX2 mip chains remain
  intact.
- CPU property animation for callback-bound float, vector, quaternion, transform, and material values.
- glTF node, skin, and animation loading with CPU skeletal evaluation and GPU
  vertex skinning. Optional loop-boundary blending closes non-seamless authored
  clips before they wrap, while zero duration preserves exact source sampling.
- GPU-baked irradiance, prefiltered environment maps, BRDF LUTs, and optional skybox rendering.
- Directional lights with 1-4 cascade shadow maps, stable texel snapping, per-cascade caster culling, configurable bias, and 3x3 PCF.
  Starting with directional shadows disabled keeps receiver geometry visible using a 1x1 four-layer depth array and a neutral uniform. The full atlas is allocated when casting is enabled.
- Local-light shadows and validation paths for point, spot, and area lights.
- Forward+ local-light culling and deferred geometry/lighting validation paths.
- Screen-space PBR refraction backed by an opaque scene-color snapshot; environment cubemaps remain IBL/reflection inputs rather than transmitted color.
- A backend-independent `ToolUI` layer for development controls, currently implemented internally with Dear ImGui 1.92.6.
- A backend-independent runtime `OverlayUI` layer for HUD drawing, including
  panels, labels, progress bars, safe-area reservation, linear and wrapping
  flow layout helpers, fitted/wrapped text, images, screen/world lines, and
  world-space labels. Retained input fields support UTF-8 editing, caret and
  selection, clipboard shortcuts, plus visible IME preedit/underline state;
  the Windows GLFW host forwards native composition updates while committed
  characters continue through the normal Unicode text callback. The retained
  caret also drives the native text-input rectangle: Windows starts/stops its
  IME with editor focus and keeps the candidate UI beside the rendered field.
  Retained scroll-view text keeps its original layout while each glyph and
  outline quad is clipped to the nested content viewport with matching atlas
  UVs; clipping uses framebuffer pixels after logical-to-DPI conversion.
  Retained wrapped labels share actual UTF-8 line breaks between measurement
  and drawing, cache unchanged text layouts, and retain explicit blank lines.
  Widths and font sizes stay in logical pixels until rendering; overlong words
  break at codepoint boundaries rather than shrinking their font.
- Jolt-backed rigid-body physics and a backend-independent character controller.
- Explicit and automatic GPU instanced rendering with per-instance transforms
  and colors, including compatible buffer-backed material parameters and
  depth-only shadow batches.
- Built-in FPS, frame-time, CPU-time, draw-call, triangle, CPU process/allocation memory, and GPU budget/allocation statistics.
- Tagged general, linear-arena, fixed-block-pool, and `std::pmr` CPU allocator APIs through the Engine-owned `MemorySystem`.
- Height-grid terrain mesh generation and sampling.
- Procedural meshes including cube, quad, sphere, icosphere, capsule, cylinder, and cone.
- Event, keyboard, mouse, and camera-controller systems.
- UTF-8 localization catalogs with ordered language metadata, active/fallback
  lookup, runtime language switching, and numbered text placeholders.
- Backend-independent audio API using miniaudio 0.11.25 internally, with
  WAV/OGG/MP3 playback, streamed music, one-shot sounds, 2D/3D sources,
  listeners, fades, loops, and Master/Music/SFX/UI mixer buses. Mounted audio
  roots preserve Unicode on Windows through the native wide-file API.
- Versioned JSON serialization and save files with tolerant field loading,
  ordered migrations, module-specific versions, checksums, asynchronous I/O,
  temporary-file commits, and `.bak` recovery. A repair write can keep the
  backup intact. Native Unicode paths are preserved when constructing temporary
  and backup filenames.
- Engine-owned runtime path discovery and named `engine://` / `game://`
  resource mounts for stable shader and asset loading independent of the
  process working directory. Runtime-root diagnostics and shader path boundaries
  retain UTF-8, including Chinese and supplementary Unicode installation paths;
  physical file operations keep native filesystem paths.
- Engine-owned `ResourceManager` and `RenderAssetManager` accessors for game
  code that wants to load textures, glTF data, material shaders, skyboxes, and
  uploaded mesh handles without directly creating renderer resources.
- `Application` and `SceneScript` lifecycle hooks for game logic updates,
  including start, enable, update, disable, destroy, and shutdown phases
  alongside the lower-level callback APIs used by rendering examples.
  Engine detaches its borrowed application callback before `OnShutdown` to
  prevent duplicate dispatch; callbacks still contain their own exception
  boundaries under the engine's no-exceptions contract.
- Scene-owned `LightComponent` creation through handle-returning
  `Scene::CreateLight` for ordinary ambient, directional, point, spot, and area
  lights without touching render-frame light containers.
- Engine-level application naming and shutdown requests through
  `EngineConfig::application_name` and `Engine::RequestShutdown`.
- Windows notification-area icons use a separate hidden, no-activate tool
  window for Shell callbacks and context-menu ownership. Right-click menus
  temporarily foreground only that owner, restore the previous foreground
  window before dispatch, and never activate a passive render window.
- Windows desktop-background windows check their Explorer host every 500 ms
  while pumping events, including suspended ticks. Wallpaper changes that
  hide or replace a WorkerW, change its bounds, or cover the render child with
  a shell-owned sibling trigger passive reattachment. Candidate WorkerWs must
  belong to Explorer and cover the desktop icon host. Recovery preserves explicit hides
  and the original normal-window bounds/styles. `TaskbarCreated` schedules
  tray restoration and host recovery through the independent tray owner;
  temporary shell unavailability remains retryable without changing the
  selected desktop mode.
- `IWindow::SetDesktopBackgroundExtent(PrimaryDisplay)` restricts a Windows
  desktop background to the current primary display; select it before entering
  desktop mode. The default still fills the complete shell host. Host recovery
  preserves this selection and follows primary-monitor geometry changes.
- `Engine::SetRenderingPaused` retains the last visible frame while pumping
  events and `OnSuspendedTick` at 50 ms intervals without simulation or GPU
  frame submission. Application-controlled audio voices need their own pause
  or fade policy; resume resets frame time rather than catching up simulation.
- Present/fence-gated owned-window startup through
  `EngineConfig::window_reveal_after_first_present`. `PlatformDefault` creates
  hidden and, on Windows, stages native show/shell work behind an application
  DWM cloak before a fence-complete Present is committed. The explicit
  Windows-only `ExternalOpaqueCover` strategy instead performs a hidden warm-up
  Present, shows and frame-materializes an opaque, undecorated, windowed,
  non-topmost main window without activation, and requires the following tick's fresh full
  render/submit/fence/Present before committing and invoking the one-shot
  handoff callback. Its separate application cover must be created before the
  main HWND and remain opaque, topmost, no-activate, input-blocking, and alive
  until after Engine teardown. At handoff the application atomically replaces
  the cover with a temporary topmost main surface, then calls
  `IWindow::AdoptStartupTopmostLease()`. A Normal window makes one best-effort
  foreground request; if Windows denies it, the event pump keeps the lease
  indefinitely and demotes only after the main/owned root is confirmed
  foreground. `NeverActivate` never requests focus. Explicit hide, desktop
  transition, minimize, shutdown, or persistent logical always-on-top also
  ends/transfers the lease. A desktop transition never saves a lease-only
  native topmost bit into the normal-window style snapshot, and detach verifies
  non-topmost whenever neither logical topmost nor a lease is active. Failed
  Arm rolls back through native hide, hidden readback, compositor flush, and a
  second hidden readback. A verified rollback retains prepared state and
  retries only after another successful warm-up Present; an unverified
  rollback fails startup closed. `IWindow::ArmFirstPresentReveal()` reports
  that distinction through `FirstPresentRevealArmResult`. Failed submit,
  fence, Present, or commit hides/restages the main window. Callback
  failure hides the main only after the cover is verified restored;
  `MainPreserved`/`Failed` terminate startup without another native visibility
  transition. Engine-owned non-Windows windows
  reject this mode, while external surfaces remain host-owned and ignore both
  strategies. These are scheduling
  contracts, not universal compositor guarantees: validate each backend with a
  pre-launch physical desktop capture. External-cover Vulkan swapchains disable
  present clipping only while that effective owned-window strategy is active.
- CMake helper `leisure_copy_runtime_assets` for attaching engine shaders and
  game asset directories to external runtime targets.

Vulkan and D3D12 can be compiled into the same Windows build, while Vulkan and
Metal can be compiled into the same macOS build. Compiled backends are selected
at startup through `EngineConfig::graphics_backend`.

## Build the WebGPU RHI and examples

Emscripten builds the same C++ examples for WebAssembly. Its CMake toolchain
selects `WEBGPU` automatically. The repository includes the
[Emdawnwebgpu port](third_party/emdawnwebgpu/LEISURE.md). The host runs Slang
to generate WGSL and reflection data. A Web build needs neither a native
Dawn library nor a Vulkan SDK.

To edit the port's `webgpu.cpp` in VS Code, run `CMake: Configure` with
CMake Tools as the C/C++ configuration provider. The top-level project exposes
`leisure_emdawnwebgpu_check` for indexing and optional compilation. Native
presets need no Emscripten installation for this check. Web builds use the SDK.
The check is excluded from the default build and never linked into an app.

### Set up the toolchain

Install the [Emscripten SDK](https://emscripten.org/docs/getting_started/downloads.html),
CMake 3.26+, Ninja, Python 3.11+ and a host [Slang compiler](https://github.com/shader-slang/slang/releases).
The tested versions include Emscripten 7.0.5 and Slang 2026.23.1.
Run the following in the SDK directory. Install and activate the SDK once,
then load its environment in each new shell.

```powershell
# Windows PowerShell
.\emsdk.bat install 7.0.5
.\emsdk.bat activate 7.0.5
.\emsdk_env.ps1
```

```sh
# macOS or Linux
./emsdk install 7.0.5
./emsdk activate 7.0.5
source ./emsdk_env.sh
```

Return to the **repository root** in the same shell. Put `slangc` on
`PATH` or pass `"-DLEISURE_SLANGC_EXECUTABLE=/absolute/path/to/slangc"` to
`emcmake cmake`. Keep Web and native build directories separate. Check
for `Platform RHI backends: WEBGPU` in the configure output.

### Build the engine only

Skip this step if you want runnable examples. The example targets build the
engine and shaders as dependencies.

```sh
emcmake cmake -S . -B build/web-rhi -G Ninja -DCMAKE_BUILD_TYPE=Release -DLEISURE_BUILD_EXAMPLES=OFF
cmake --build build/web-rhi --target leisure_engine leisure_web_shaders_engine -j 6
```

The WebGPU RHI is part of `build/web-rhi/lib/libleisure_engine.a`. The shader
target writes WGSL and JSON reflection to `build/web-rhi/web-assets/engine/`.
An executable target supplies the final Wasm link and HTML page.

### Build and run the examples

```sh
emcmake cmake -S . -B build/web -G Ninja -DCMAKE_BUILD_TYPE=Release -DLEISURE_BUILD_EXAMPLES=ON
cmake --build build/web -j 6
python -m http.server 8000 --bind 127.0.0.1 --directory build/web/bin
```

Open the [example catalog](http://127.0.0.1:8000/),
[deferred rendering](http://127.0.0.1:8000/deferred_rendering.html) or
[3DGS synthetic test](http://127.0.0.1:8000/gaussian_splatting_synthetic.html)
in a browser with WebGPU and WebAssembly JSPI. Use localhost or HTTPS.
Opening the HTML from disk will fail. Keep each page's `.html`, `.js`,
`.wasm` and any `.data` file together. Press Ctrl+C to stop the server.

For a faster iteration, replace the full build command with a list of targets.
Only links for built targets will work in the generated catalog.

```sh
cmake --build build/web --target deferred_rendering gaussian_splatting_synthetic -j 6
```

### Publish the Release examples to GitHub Pages

For a local first publish, initialize the sibling output directory once. If
you already created the GitHub repository, clone it to this path instead.
Activate the Emscripten SDK and ensure `slangc`, CMake, Ninja, Git, and Python
are on `PATH`, then run:

```powershell
Set-Location D:\code\leisure
New-Item -ItemType Directory -Force .\leisure_engine_examples
git -C .\leisure_engine_examples init --initial-branch=main
Set-Location .\leisure_engine
python tools\publish_web_examples.py
git -C ..\leisure_engine_examples add -A
git -C ..\leisure_engine_examples commit -m "Publish Release WebGPU examples"
```

The command uses the dedicated `build/web-examples-release` directory, builds
the default WebGPU examples in Release, and syncs the catalog plus each page's
HTML/JS/WASM/data files to the sibling repository root. It preserves `.git`,
README, and other unmanaged repository files, while removing stale files from
previous runs that it tracks in a publish manifest. The optional 160 MiB Bonsai
scene is excluded; review its asset terms before publishing it separately. It
also adds `.gitattributes` to keep `.data` and `.wasm` binary: Git for Windows
must not convert line endings in Emscripten's indexed data packages.

When ready, create an **empty** GitHub repository named
`leisure_engine_examples`, attach it, and push:

```powershell
git -C ..\leisure_engine_examples remote add origin https://github.com/<owner>/leisure_engine_examples.git
git -C ..\leisure_engine_examples push -u origin main
```

Then select **Settings → Pages → Deploy from a branch → `main` → `/ (root)`**.
The site is served at `https://<owner>.github.io/leisure_engine_examples/`.
Repeat the Python command after changing examples; it rebuilds and updates the
existing checkout without replacing its Git metadata.

### Run the full Bonsai scene

The two 3DGS examples have independent executables and pages.

| Example | Scene | Web build |
| --- | --- | --- |
| [Synthetic test](http://127.0.0.1:8000/gaussian_splatting_synthetic.html) | Two overlapping red and blue Gaussians | Always included with examples |
| [Bonsai](http://127.0.0.1:8000/gaussian_splatting_bonsai.html) | 677,588 Gaussians from Mip-NeRF 360 | Enabled by `LEISURE_WEB_BONSAI_FILE` |

To build both pages in the same catalog, run the following from the repository
root. Skip the download if you already have the PLY. Only the Bonsai page
preloads the large model. Review the
[asset terms](examples/gaussian_splatting/README.md#数据来源与再分发)
before sharing the resulting 160 MiB data package.

```sh
python tools/fetch_gaussian_bonsai.py --output artifacts/3dgs/bonsai.ply
emcmake cmake -S . -B build/web -G Ninja -DCMAKE_BUILD_TYPE=Release -DLEISURE_BUILD_EXAMPLES=ON "-DLEISURE_WEB_BONSAI_FILE=artifacts/3dgs/bonsai.ply"
cmake --build build/web --target gaussian_splatting_synthetic gaussian_splatting_bonsai -j 6
python -m http.server 8000 --bind 127.0.0.1 --directory build/web/bin
```

Reuse the running server if port 8000 is already serving `build/web/bin`.
Search for `3DGS` in the [catalog](http://127.0.0.1:8000/) or open
[Bonsai without UI](http://127.0.0.1:8000/gaussian_splatting_bonsai.html?arg=--no-ui).

### Use a discrete GPU on Windows

WebGPU requests `high-performance` by default. [Windows Chromium](https://chromium.googlesource.com/chromium/src/third_party/+/refs/heads/main/blink/renderer/modules/webgpu/gpu.cc)
can ignore this hint and use its existing browser GPU. With the server running,
start a separate Chrome process from a second PowerShell window. The dedicated
profile keeps this launch independent of existing Chrome windows.

```powershell
& "$env:ProgramFiles\Google\Chrome\Application\chrome.exe" "--user-data-dir=$env:LOCALAPPDATA\LeisureEngine\WebPreview" --force-high-performance-gpu http://127.0.0.1:8000/
```

Check the browser console for `RHI device`. The browser may expose only a
vendor and architecture. The [Chromium GPU switch](https://chromium.googlesource.com/chromium/src/+/refs/heads/main/gpu/config/gpu_switches.cc)
applies to this process, including the Bonsai page if opened in the same window.

### Run the WebGPU tests

Install Playwright and Pillow in the Python environment used by CTest.
Chrome or Edge can run the tests. If neither is installed, run
`python -m playwright install chromium`. The runner starts its own loopback server.

```sh
python -m pip install playwright Pillow
emcmake cmake -S . -B build/web -G Ninja -DCMAKE_BUILD_TYPE=Release -DLEISURE_BUILD_EXAMPLES=ON -DLEISURE_BUILD_TESTS=ON -DLEISURE_ENABLE_DISPLAY_SMOKE_TESTS=ON -DLEISURE_DISPLAY_SMOKE_EXAMPLES=all
cmake --build build/web -j 6
ctest --test-dir build/web -L webgpu --output-on-failure
```

Use `"-DLEISURE_WEB_TEST_PYTHON=/absolute/path/to/python"` to select a test
environment explicitly. The RHI conformance and example reports are under
`build/web/test_artifacts/`. On Windows the runner requests a high-performance
GPU for its isolated Chromium process. Compare the reported `power_preference`
and `adapter` to verify which device the browser actually used.
See the [WebGPU guide](docs/WEBGPU_RHI_INTEGRATION_PLAN_ZH.md)
for architecture, individual tests and browser limitations.

## Native requirements

- CMake 3.26 or newer.
- A C++20 compiler.
- Ninja, Make, Visual Studio, or another CMake-supported build tool.
- A standalone Slang installation containing headers, the Slang runtime,
  `slangc`, and the standard compiler plugins. CMake prefers `LEISURE_SLANG_ROOT`
  or `SLANG_ROOT`; the Vulkan SDK's bundled Slang is only a legacy fallback.
- A Vulkan SDK when building the Vulkan backend. Windows builds compile both
  D3D12 and Vulkan by default. Windows D3D12 also needs `dxcompiler.dll` for
  Slang's downstream DXIL compiler; this is a separate DXC runtime dependency,
  not the source of `slangc` or the Slang runtime.

On Windows, point `SLANG_ROOT` at the standalone Slang installation and add
its `bin` directory to `PATH`:

```sh
# PowerShell
$env:SLANG_ROOT = "D:\software\slang"
$env:PATH = "$env:SLANG_ROOT\bin;$env:PATH"
```

For macOS/Linux, use the equivalent environment setup:

```sh
export SLANG_ROOT="/path/to/slang"
export PATH="$SLANG_ROOT/bin:$PATH"
```

Set `VULKAN_SDK` separately when building the Vulkan backend; it is not the
preferred source for Slang:

```powershell
$env:VULKAN_SDK = "C:\VulkanSDK\<version>"
```

All other primary dependencies are vendored under `third_party/`, including the
`stb_vorbis` source used by miniaudio's OGG decoder.

CMake uses the selected standalone Slang package or constructs equivalent
imported targets from its standard binary layout. Pass the root explicitly when
configuring:

```sh
cmake -S . -B build \
  -DLEISURE_SLANG_ROOT=/path/to/slang
```

If the root is selected, stale cached Slang package/compiler paths outside it
are discarded so headers, runtime libraries, plugins, and `slangc` come from
the same SDK. `LEISURE_SLANGC_EXECUTABLE` can override the build-time compiler
when it points inside the selected SDK.
Configuration fails immediately when any required Slang header, runtime,
compiler, or plugin is unavailable. Runtime code does not inspect `VULKAN_SDK`
or launch `slangc`: uncommon dynamic shader variants compile in process through
the packaged Slang libraries.

## Build

From the repository root:

```sh
cmake -S . -B build
cmake --build build --config Debug
```

On Windows, the tracked development preset enables examples and all no-window
tests. The matching test preset is the default repeatable architecture and
D3D12-focused validation entry point:

```sh
cmake --preset dev-windows-d3d12
cmake --build --preset dev-windows-d3d12
ctest --preset test-windows-d3d12
```

Use `cmake --preset editor-compile` followed by
`cmake --build --preset editor-compile` for the parked editor compile gate.
For its Release configuration, use `editor-compile-release` for both commands.

For Windows Release builds and tests, select the dedicated presets:

```sh
cmake --preset release-windows-d3d12
cmake --build --preset release-windows-d3d12
ctest --preset test-windows-d3d12-release
```

On macOS, the Apple Silicon preset explicitly targets `arm64` and enables
examples and no-window tests. It requires Ninja, an Apple toolchain with the
macOS SDK (Xcode or Command Line Tools), Python 3 for the tests, and the Vulkan
and Slang SDKs described above with arm64-compatible libraries. Both Metal and
Vulkan are compiled; the preset is available only on macOS.

```sh
cmake --preset dev-macos-arm64
cmake --build --preset dev-macos-arm64
ctest --preset test-macos-arm64
```

The development preset uses Ninja Multi-Config and defaults to Debug for builds
and tests. Executables and assets are staged under
`build/presets/dev-macos-arm64/bin/Debug`. For macOS ARM64 Release, use:

```sh
cmake --preset release-macos-arm64
cmake --build --preset release-macos-arm64
ctest --preset test-macos-arm64-release
```

Release presets use separate `build/presets/<preset-name>` build trees and
inherit their platform's backend, architecture, example, and test settings.
They select Release at configure time for single-configuration generators and
at build/test time for multi-configuration generators. Runtime outputs are in
`bin/Release` for multi-configuration generators (including the macOS presets),
or directly in `bin` for single-configuration generators such as Ninja.

For a plain build using a multi-configuration generator, build Release with:

```sh
cmake --build build --config Release
```

Ordinary builds compile every RHI supported by the target platform: D3D12 and
Vulkan on Windows, Metal and Vulkan on macOS, and Vulkan on Linux. Runtime
binaries, shaders, and example assets are copied under `build/bin`; a
multi-configuration generator adds the selected configuration directory.
On Windows, the repository VS Code settings make CMake Tools load the installed
Visual Studio developer environment automatically, so VS Code can be launched
normally instead of from a Developer Command Prompt. Command-line Ninja builds
still need a configured compiler environment.

`EngineConfig::graphics_backend` defaults to D3D12 on Windows, Metal on macOS,
Vulkan on Linux and WebGPU in Emscripten builds. Applications can select
another compiled backend before `Engine::Initialize`.

```cpp
leisure::EngineConfig config;
config.graphics_backend = leisure::RHIBackend::Vulkan;
```

`EngineConfig` and `RHIDeviceConfig` both start with
`RHIAdapterPreference::HighPerformance`. They prefer a compatible discrete
GPU and fall back to other available hardware. Set `Default` explicitly
to restore platform selection, or `MinimumPower` to prefer a low-power GPU.

```cpp
leisure::EngineConfig config;
config.graphics_adapter_preference = leisure::RHIAdapterPreference::Default;
```

D3D12 and Vulkan interpret `graphics_adapter_index` as a zero-based index in
the compatible adapters ordered by preference. Metal selects by power class
and falls back to the system device. Metal and browser WebGPU expose just the
selected adapter at index 0. An out-of-range index fails startup.

Examples that use the shared runtime options expose this through the command
line, so the same executable can launch either Windows backend:

```sh
./build/bin/Release/gltf_demo.exe --graphics-backend=d3d12
./build/bin/Release/gltf_demo.exe --graphics-backend=vulkan
./build/bin/Release/gltf_demo.exe --gpu-preference=default
./build/bin/Release/gltf_demo.exe --gpu-preference=high-performance --gpu-index=0
```

Single-configuration generators place the executable directly in `build/bin`.

After editing a Slang shader, rebuild the consuming runtime target. Its asset
dependencies freshly compile engine SPIR-V and, on Windows, DXIL:

```sh
cmake --build build
```

## Editor Preview

The editor is integrated as an optional standalone executable. It is meant as a
usable development preview rather than a finished production editor, so it is
not built by default:

```sh
cmake -S . -B build/editor -DLEISURE_BUILD_EDITOR=ON -DLEISURE_BUILD_EXAMPLES=OFF
cmake --build build/editor --config Debug --target leisure_editor
./build/editor/bin/leisure_editor
```

With a Visual Studio generator, run the editor from
`build/editor/bin/Debug/leisure_editor.exe` instead.

The current editor can create/open projects, save/load `.lescene` files, edit
hierarchy and core components, preview the scene in a render-texture viewport,
use basic picking and transform/camera/light gizmos, scan assets, preview and
validate common asset types, author simple `.lematerial` files, and exercise a
first Play Mode with document snapshot/restore.

See `editor/docs/EDITOR_USER_GUIDE.md` for the practical workflow and
`editor/docs/EDITOR_IMPLEMENTATION_PLAN.md` for implementation notes and known
limitations. Further editor feature work is intentionally deferred while core
engine refactoring continues.

## Using From A Game Project

When a game target consumes the engine with `add_subdirectory` or
`FetchContent`, include the runtime-asset helper and attach engine shaders to
the executable target:

```cmake
include("${leisure_engine_SOURCE_DIR}/cmake/LeisureRuntimeAssets.cmake")

add_executable(leisure_game src/main.cpp)
target_link_libraries(leisure_game PRIVATE leisure_engine)
leisure_copy_runtime_assets(
    leisure_game
    ASSET_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/assets")
```

`leisure_copy_runtime_assets` freshly compiles and attaches the engine's
packaged SPIR-V plus Windows DXIL to the target. It also compiles every
application-owned `.slang` file below `ASSET_ROOT` and stages those artifacts
under `resources/game`; application assets never enter the engine namespace.
Shipping adjacent `.spv` and `.dxil` artifacts keeps Vulkan and D3D12 startup
off the in-process compiler path; Slang source remains available for reflection
and development fallback.

The engine discovers its executable and standard packaged resource roots.
Game code uses logical resource identifiers and never derives paths from
`argv[0]` or the current working directory:

```cpp
leisure::EngineConfig config;
config.application_name = "Leisure Game";

leisure::Engine engine;
const auto initialization = engine.Initialize(config);
if (!initialization) {
    LOG_ERROR("Engine initialization failed: {}", initialization.message);
    return 1;
}

auto* render_assets = engine.GetRenderAssets();

auto model = engine.LoadModel(
    "game://models/concept_kit/outpost.glb");
if (!model) {
    LOG_ERROR("{}", model.error);
}
engine.LoadEnvironmentMap("game://environments/studio.hdr", 512);
auto cube = render_assets->CreateProceduralMesh("cube");
```

Ordinary game code should use `Engine::LoadModel` for format-neutral glTF,
GLB, and FBX loading plus scene instantiation, and prefer
`RenderAssetManager::CreateMaterial` for
shader-backed materials and `RenderAssetManager` for mesh-upload,
texture-registration, advanced model instantiation, and environment-map handles.
`RenderAssetManager::LoadTexture` registers loaded textures automatically, and
the model instantiator registers imported textures before
binding material texture paths. ResourceManager-owned meshes, textures, and
models cross into RenderAssetManager as typed resource handles; temporary
observers stay inside the manager boundary. A `Material` stores a
`ShaderHandle` plus parameter values, while the renderer owns and caches
concrete backend pipeline variants selected from the Shader pass.
`IRenderer` remains public for advanced rendering systems such as RenderGraph
passes, render textures, compute dispatch, post processing, shadow helpers,
and dynamic GPU buffers.

Use `Engine::LoadEnvironmentMap(path, cube_face_size)` when game code wants to
load an HDR/EXR environment, apply IBL textures to the active scene, and create
the standard fullscreen skybox node in one call. Use `Engine::CreateSkybox`
directly when a cube texture handle is already available.

For expensive generated meshes, use a stable cache key and query
`RenderAssetManager::FindMesh(key)` before building the CPU `MeshData`; this
avoids regenerating and reuploading unchanged terrain, water, or debug meshes.

Scene-facing code should use `leisure::Material` for node materials. For a
normal single-camera game, call `Scene::SetActiveCamera(&camera)` once and let
the engine update that camera's aspect ratio and scene render view each frame.
Create ordinary scene lighting with `Scene::CreateLight(...)`, retain its
`SceneNodeHandle`, and resolve the component with `Scene::GetLight(...)` when it
is needed. For immediate one-time configuration, use
`Scene::CreateLightForSetup(...)`. Avoid constructing `AmbientLight`,
`DirectionalLight`, or other frame-data light structs in gameplay code. Those
structs remain renderer-facing data for low-level render systems and
light-culling examples.
For entity-owned per-frame game logic, attach a `SceneScript` or use
`Scene::CreateUpdateScript(...)`. Product-wide lifecycle work belongs in an
`Application::OnUpdate` override or the `ApplicationCallbacks::on_update`
adapter passed to `Engine::Run`.
Use `Scene::SetRenderView`, `Scene::AddRenderView`, or `Scene::ClearRenderViews`
only for custom camera routing such as split screen, render textures, or
manual RenderGraph passes. `FrameParams` and `MaterialParameters` remain
advanced renderer data types for RenderGraph, compute, post-processing, and
other low-level extensions rather than normal gameplay plumbing.
Scene nodes get their Shader from their Material. Low-level pipeline handles
are reserved for explicit RenderGraph, compute, shadow, and post-process work.

Do not include per-camera, per-object, or per-scene values in Shader or pipeline
keys. Camera matrices, object transforms, time, lighting, fog, and similar
frame data are supplied through frame data, push constants, descriptors, or
material parameters. Pipeline caching is for fixed GPU state such as shaders,
vertex layout, topology, raster/depth/blend state, and render-target/depth
formats. `Material::GetRenderState()` owns topology, polygon mode, culling,
depth, blending, and render queue; Shader passes own only programs and semantic
pass roles. The renderer combines Shader variants, Material state, and render
targets into concrete pipeline variants when needed.

Set `EngineConfig::application_name` for the game name reported to the RHI and
call `Engine::RequestShutdown()` from game logic when the main loop should
exit without reaching through the platform window API.
Call `Engine::SetFullscreen(true)` to enter borderless desktop fullscreen and
`Engine::SetFullscreen(false)` to restore the previous windowed bounds.

## Packaging

Generate a self-contained ZIP through the CMake `package` target or CPack:

```sh
cmake --build build --target package
# Equivalent after configuration:
cpack --config build/CPackConfig.cmake -G ZIP
```

The archive is written under `build/`. Its top-level application directory
contains the example executables, Slang compiler plugins, and dynamic libraries
in the same directory. It deliberately omits the build-time `slangc` executable;
runtime fallback compilation stays inside the application process. On Windows
the explicit runtime set includes `dxcompiler.dll`, so DXIL fallback does not
resolve from a developer SDK `PATH`. Engine shaders and example assets remain
under `resources/engine/shaders/` and `resources/game/`.

Windows packages copy only project-owned runtime components explicitly. They
use the Vulkan loader and MSVC runtime supplied by the operating system or the
documented platform prerequisites instead of redistributing arbitrary DLLs
discovered from the build machine.

On macOS the package also contains the Vulkan loader, MoltenVK, and a local ICD
manifest, so it does not rely on `VULKAN_SDK` at runtime.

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
- [`gaussian_splatting_synthetic`](examples/gaussian_splatting/synthetic.cpp)
  tests projection, overlap and asset recreation with two built-in Gaussians.
- [`gaussian_splatting_bonsai`](examples/gaussian_splatting/bonsai.cpp)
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
See the [implementation, tests, and limits](docs/3DGS_IMPLEMENTATION_ZH.md).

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
[data source and redistribution notes](examples/gaussian_splatting/README.md#数据来源与再分发)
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
See the [performance investigation](docs/3DGS_IMPLEMENTATION_ZH.md#性能定位与修复)
and [full example guide](examples/gaussian_splatting/README.md) for fixed-frame
captures, GPU pass reports, tests, other assets, and lifecycle checks.

## UI

Leisure Engine currently has two user-facing UI layers:

- `ToolUI` is for development tools, debug windows, sliders, checkboxes, and
  performance/audio/debug panels.
- `OverlayUI` is a lightweight runtime HUD canvas rendered after the scene or
  post-processing chain and before Tool UI.

Applications use the backend-independent `leisure::ToolUI` interface for tool
widgets. Enable it in `EngineConfig` and build widgets in the tool UI callback:

```cpp
#include <leisure/core/engine.h>
#include <leisure/ui/tool_ui.h>

leisure::EngineConfig config;
config.enable_tool_ui = true;

leisure::Engine engine;
const auto initialization = engine.Initialize(config);
if (!initialization) return 1;

leisure::ApplicationCallbacks application;
application.on_tool_ui = [](leisure::ToolUI& ui) {
    ui.SetNextWindowSize(320.0f, 0.0f);
    if (ui.BeginWindow("Tools")) {
        ui.Text("Leisure Engine");
    }
    ui.EndWindow();
};
engine.Run(application);
```

`ToolUI` currently provides windows, text, separators, checkboxes, buttons, integer/float/angle sliders, color editors, combo boxes, and keyboard/mouse capture queries. The engine owns UI initialization, per-frame setup, command recording, swapchain handling, and shutdown.

For ordered keyboard input, `InputSystem::GetKeyTransitions()` returns this
frame's raw press/release transitions with per-event modifiers. Retained UI
uses these to preserve multiple taps and focus changes within a slow frame.
Repeats and duplicate edges are ignored. Copy the view before dispatching
callbacks that can feed more input. Polling remains available for actions.

Input capture suppresses and cancels gameplay action state without clearing the
raw keyboard/mouse stream used by runtime UI. Edges and modifiers remain
available when capture changes after platform polling, so the first button
release still reaches retained UI. Releasing capture does not replay held
gameplay input; applications polling raw devices must respect capture themselves.

Scene editors can call `UiContext::SetKeyboardArrowsRequireFocus(true)` and
`ClearFocus()` on a world click. Arrow keys then keep moving the selection
while Tab or a controller can put focus back on the toolbar.

Retained input fields use the native plain-text clipboard through public
`IWindow::GetClipboardText` / `SetClipboardText` UTF-8 operations. Engine connects
the callbacks at overlay initialization; an empty or unavailable clipboard does
not erase selected text. Embedded hosts may supply their own clipboard support.

Windows tray icons default to hiding on title-bar close. Set
`TrayIconConfig::hide_window_on_close = false` to route the request through the
normal close callback even while the icon is visible; applications can finish
saving, reject closure on failure, or accept shutdown.

Window size/position and display dimensions are also exposed through
backend-independent methods so reusable overlays do not depend on Dear ImGui
types.

Applications use `leisure::OverlayUI` for game HUD rendering:

```cpp
#include <leisure/core/engine.h>
#include <leisure/ui/overlay_ui.h>

leisure::EngineConfig config;
config.enable_overlay_ui = true;

leisure::Engine engine;
const auto initialization = engine.Initialize(config);
if (!initialization) return 1;

leisure::ApplicationCallbacks application;
application.on_overlay_ui =
    [](leisure::OverlayUI& ui,
       const leisure::RenderFrameData& frame_data) {
         leisure::OverlayPanelStyle panel;
         panel.radius = 8.0f;
         ui.Panel({{24.0f, 24.0f}, {320.0f, 92.0f}}, panel);
         ui.Label({40.0f, 42.0f}, "POWER 84");
         ui.ProgressBar({{40.0f, 70.0f}, {280.0f, 84.0f}}, 0.68f);
    };
engine.Run(application);
```

Runtime overlay size is controlled per draw call through rectangles, text
style sizes, label padding, progress-bar dimensions, line thickness, and
radius values. `OverlayUI::GetDisplaySize()` and `OverlayUI::GetDPIScale()` are
available for application-level layout decisions; `GetDPIScale()` is derived
from the framebuffer/content ratio for HiDPI text measurement and drawing.
There is not yet a single global runtime HUD scale setting.

The runtime overlay batches solid-color primitives and text through the active
font atlas when possible; `Image(TextureHandle, ...)` remains a separate
texture batch.

For rows and columns, use `MeasureLabel`, `MeasureLinearLayout`, and
`LinearLayout` with `OverlayLinearLayoutStyle`. The layout helper supports
horizontal or vertical direction, container padding, item gaps, and
Start/Center/End/Stretch cross-axis alignment.

For shipped multilingual UI, bundle a font under its redistribution license and
set `EngineConfig::ui_font_paths` to UTF-8 **physical** paths. Resolve the font
from `RuntimePaths::GameResourceRoot()` and convert `path.u8string()` to UTF-8
bytes; this setting does not resolve `game://` URIs. Configured paths precede
platform defaults. Both UI loaders preserve Unicode installation directories:
OverlayUI reads a native filesystem path, while ToolUI passes UTF-8 to ImGui's
native Windows file wrapper. Diagnostics also retain UTF-8. Missing fonts keep
the existing platform/default-font fallback; products requiring CJK should
validate their bundled font and audit the loaded path, rather than rely on an
operating-system font being installed or licensed for redistribution. Runtime
OverlayUI retains its one-time loaded-font and fallback diagnostics in Release;
these still obey the severity configured through `SetLogLevel`. ToolUI messages
follow the ordinary compile-time logging policy.

On Windows, Runtime OverlayUI shapes Thai with DirectWrite when a configured
face contains the text. Font measurement and drawing share the resulting glyph
positions. Wrapped labels prefer Thai word boundaries, and retained input
uses the same UTF-8 clusters for caret positions, selection, and deletion.

Dear ImGui, GLFW integration, and Vulkan rendering are private implementation details under `engine/src/ui/`. Examples and engine users should not include `<imgui.h>` or use `ImGui::*`. Replacing the tool UI library should only require another internal `ToolUIBackend` implementation.

Slang compiler and reflection APIs are also implementation details. Slang
headers are included only by engine `.cpp` files; public rendering APIs expose
engine-owned shader layouts, descriptors, and handles.

## Animation

The animation layer is declared in `<leisure/animation/animation.h>`:

- `PropertyAnimator` owns callback-backed keyframe tracks for application and engine properties.
- `SkeletalAnimator` evaluates format-neutral model translation, rotation, and scale channels, including step, linear, and cubic-spline interpolation. `SetPlaybackRange` can isolate one action inside a baked timeline; `SetLoopBlendDuration` smoothly closes a non-seamless range in either playback direction, and persistent node modifiers can suppress root translation or unwanted joint rotation without altering the source asset.
- `GPUSkinningPalette` owns one joint-matrix storage buffer per frame in flight and binds it to `gJointMatrices`. Remove the bindings before cleanup or replacement. The renderer retains retired buffers until the frame-slot fences complete.

`ResourceManager::LoadModel` imports node hierarchies, mesh instances, joints, weights, inverse bind matrices, skins, and animation clips from glTF/GLB/FBX. The built-in PBR and Blinn-Phong vertex shaders apply up to four joint influences when a skinning palette is bound.

`animation_demo` shows a procedural cube driven by CPU property tracks beside an animated glTF fox driven by `SkeletalAnimator` and `GPUSkinningPalette`. Its `ToolUI` panel controls playback, speed, clip selection, seeking, material mode, and camera azimuth.

## Compute Pipelines

Compute shaders use the same Slang reflection and `MaterialParameters` shader
parameter bag as graphics shaders:

```cpp
auto pipeline = render_assets->LoadComputePipeline(shader_path);
auto buffer = renderer->CreateBuffer(
    byte_size, leisure::RHIBufferUsage::Storage, initial_data);

leisure::MaterialParameters parameters;
parameters.SetBuffer("gValues", buffer);
parameters.SetFloat("multiplier", 2.0f);

renderer->DispatchCompute(
    command_buffer, pipeline, group_count_x, 1, 1, parameters);
```

Prefer adding compute work as a pass from `Application::OnRenderGraph` or
`ApplicationCallbacks::on_render_graph`. The RenderGraph declaration is the
only application pre-render path; raw command-buffer callbacks are not part of
the lifecycle API. The renderer inserts its compute memory barrier after
dispatch so following GPU work can consume shader writes.

## Render Textures And RenderGraph

Render textures are created by the renderer and return an ordinary
`TextureHandle`:

```cpp
leisure::RenderTextureDesc desc;
desc.width = 1024;
desc.height = 1024;
desc.format = leisure::RHITextureFormat::R16G16B16A16_SFLOAT;
auto color = renderer->CreateRenderTexture(desc);

leisure::Material material;
material.SetTexture("gTexture", color);
```

Applications add custom passes with `Application::OnRenderGraph` or the small
application callback adapter. Each pass declares texture reads and
color/depth/backbuffer writes, then records work through the
backend-independent renderer:

```cpp
leisure::ApplicationCallbacks application;
application.on_render_graph =
    [&](leisure::RenderGraph& graph,
        const leisure::RenderFrameData&) {
        graph.AddPass(
            "Offscreen",
            [&](leisure::RenderGraphPassBuilder& builder) {
                builder.WriteColor(color);
                builder.WriteDepth(depth);
            },
            [&](const leisure::RenderGraphContext& context) {
                leisure::SceneRenderPassDesc pass;
                pass.color_target = color;
                pass.depth_target = depth;
                pass.SetViewProjection(
                    view_projection, camera_position, time);
                return renderer->RenderScenePass(
                    context.command_buffer,
                    context.image_index, pass);
            });
    };
engine.Run(application);
```

The graph performs stable dependency sorting from declared hazards. Use
`SceneRenderPassDesc::SetViewProjection` or `SetRenderView` when a custom scene
pass needs a camera override. Resource aliasing and asynchronous queues are
intentionally not part of this initial implementation.

## Post Processing

Initialize `PostProcessing` with the renderer; built-in shaders resolve through
the engine resource mount. Keep it alive until rendering stops:

```cpp
leisure::PostProcessing post;
post.Initialize(renderer);
post.Bloom().intensity = 1.0f;
post.Bloom().resolution_scale = 0.5f;  // Optional half-resolution bloom.
post.Vignette().enabled = true;
post.ToneMapping().operator_type =
    leisure::ToneMappingOperator::Aces;
```

The scene and every pre-tone-mapping effect render into linear
`R16G16B16A16_SFLOAT` textures. The built-in order is bloom, custom effects,
vignette, then tone mapping/presentation. Custom fragment shaders receive the
previous stage as `gSource`. Bloom ping-pong targets can render at a lower
resolution through `BloomSettings::resolution_scale`; this keeps the scene and
final composite full resolution while reducing blur-pass cost. Call
`post.Cleanup()` before destroying the renderer.

## Cascaded Directional Shadows

`leisure::CascadedShadowMap` owns a depth texture array, one uniform buffer per frame in flight, and the depth-only shadow pipeline. A typical frame performs:

1. Update directional light, scene transforms, and any camera movement in
   `Application::OnUpdate`, `Scene::CreateUpdateScript(...)`, or scene-node
   scripts.
   Ordinary single-camera scenes can rely on `Scene::SetActiveCamera` for
   aspect-ratio and render-view submission.
2. Call `CascadedShadowMap::Update`.
3. Apply shadow resources to scene materials with `ApplyToMaterial(Material*)`.
4. Call `CascadedShadowMap::AddRenderGraphPasses` from
   `Application::OnRenderGraph`.

Initialize it with the engine's frame count:

```cpp
leisure::CascadedShadowMap shadows;
shadows.Initialize(
    engine.GetDevice(),
    engine.GetRenderer(),
    depth_shader_path,
    {},
    engine.GetFramesInFlight());
```

Call `shadows.Cleanup()` before the engine and renderer are destroyed.

Scene meshes cast directional shadows by default. Use
`MeshRenderer::SetCastsShadow(false)` or
`SetSubmeshCastsShadow(slot, false)` for glass, water, particles, highlights,
and other geometry that should not enter depth passes. The CSM renderer filters
these draws and automatically instances compatible shadow casters. Opaque
casters use the geometry-only depth path; `MaterialAlphaMode::Mask` casters use
the material's base-color alpha and packed cutoff in dedicated regular or
instanced alpha-tested CSM pipelines. Each cascade rejects caster bounds outside
its light-space volume by default. Set
`CascadedShadowConfig::enable_caster_culling` to `false` for capture or A/B
diagnostics. Draws with frustum culling explicitly disabled remain conservative
and are submitted to every active cascade.

## Physics

The public physics API is declared in `<leisure/physics/physics_world.h>`.
Application code works with `PhysicsWorld`, `PhysicsBodyDesc`,
`PhysicsShape`, and `PhysicsCharacterController`; Jolt types remain private
under `engine/src/physics/backend/jolt/`.

Enable physics through `EngineConfig`:

```cpp
leisure::EngineConfig config;
config.enable_physics = true;

leisure::Engine engine;
engine.Initialize(config);

auto* physics = engine.GetPhysicsWorld();
leisure::PhysicsBodyDesc body;
body.shape = leisure::PhysicsShape::Sphere(0.5f);
body.transform.position = {0.0f, 5.0f, 0.0f};
physics->CreateBody(body, scene_node);
```

## Instanced Rendering

`InstanceData` contains an instance transform and color. Create one or more
instance buffers through `IRenderer`, then attach the active buffer to a scene
node:

```cpp
std::vector<leisure::InstanceData> instances(400);
auto buffer = renderer->CreateInstanceBuffer(instances);
node->SetInstanceBuffer(buffer, static_cast<uint32_t>(instances.size()));
```

Dynamic examples use one instance buffer per frame in flight before calling
`UpdateInstanceBuffer`.

Ordinary non-blended scene draws can also be batched automatically when their
resolved pipeline, mesh, submesh, material, and complete parameter blocks are
equal and the vertex layout exposes `gInstanceData`. Buffer parameters are
compared by handle, offset, and range: shared frame/shadow buffers can batch,
while distinct skinning palettes and other per-object buffers remain separate.

## Performance Statistics

Enable the shared performance module and overlay with:

```cpp
leisure::EngineConfig config;
config.enable_performance_stats = true;
```

This automatically enables the `ToolUI` backend and displays FPS, smoothed
frame time, CPU frame time, executed draw calls, rendered triangles, OS process
memory, engine-tracked allocations, and backend GPU memory usage/budget.
Renderer statistics include additional views, instance counts, and shadow
passes. The latest values are available through
`Engine::GetPerformanceStats()`.

All windowed examples enable this overlay. The `events` example is
console-only, so it does not create a `ToolUI` frame.

For platform-event investigations, set
`config.platform_event_diagnostic_threshold_ms = 50.0` to log completed calls
at or above 50 ms. The default disables the new logs; the shared examples opt
in only when `--perf-report` is supplied. Performance snapshots separately
retain window-update and presentation-change intervals. Existing CPU frame
time starts after platform events and must not be used to rule out a stall in
that earlier phase. See [platform event diagnostics](docs/PLATFORM_EVENT_DIAGNOSTICS.md)
for timestamps, costs, hidden-window behavior, and attribution limits.

## Project Layout

```text
engine/include/leisure/        Public engine and RHI APIs
engine/include/leisure/animation/ Public animation API
engine/include/leisure/physics/ Public backend-independent physics API
engine/include/leisure/ui/     Public backend-independent ToolUI and OverlayUI APIs
engine/src/                    Engine implementation
engine/src/physics/backend/jolt/ Private Jolt implementation
engine/src/rhi/backend/vulkan/ Vulkan backend
engine/src/ui/                 ToolUI backend and runtime overlay renderer
engine/shaders/                Slang sources and generated SPIR-V
engine/shaders/post_processing/ Built-in post-process shaders
examples/*/assets/             Example-owned runtime assets and shaders
examples/common/assets/        Runtime assets shared only by examples
examples/                      Validation programs
third_party/                   Vendored dependencies
```

Additional architecture and contributor guidance is documented in `AGENTS.md`.
The current pre-game readiness review is tracked in
`engine/docs/PRE_GAME_ENGINE_REVIEW.md`.

For 3D Gaussian Splatting, see the [implementation overview and Bonsai example](#3d-gaussian-splatting-3dgs),
[current implementation and limits](docs/3DGS_IMPLEMENTATION_ZH.md), and
[original integration plan](docs/3DGS_INTEGRATION_PLAN_ZH.md).

## Known Limitations

- D3D12, Vulkan, and Metal are implemented. Windows/D3D12 is the primary
  development target; Linux and macOS native regression work is deferred to
  later platform passes.
- Jolt is the only implemented physics backend.
- The renderer and resource APIs are still evolving.
- The internal `ToolUI` backends use Dear ImGui with GLFW and the active D3D12,
  Vulkan, or Metal RHI.
- `ToolUI` intentionally exposes a small common widget set rather than every Dear ImGui feature.
- Runtime `OverlayUI` currently exposes draw primitives and HUD helpers, not
  input hit testing, focus, scrolling, clipping, rich text, or a global scale setting.
- Skeletal animation is evaluated on the CPU; skinning itself runs in the vertex shader.
- Compute dispatch is currently exposed through the renderer's material/reflection binding model.
- `PerformanceSnapshot::frame_time_ms` is the EMA-smoothed HUD value;
  `raw_frame_time_ms` is the latest unsmoothed wall-clock delta and is the
  correct input for percentile/outlier reports. Per-pass GPU timestamp queries
  and process/GPU memory snapshots are opt-in through `PerformanceStatsConfig`
  because driver queries can perturb an uncapped workload. D3D12 resolves the
  complete timestamp range once per frame rather than once per query.
- The project-wide CTest suite covers core, asset, RHI, and renderer contracts;
  display-enabled rendering regressions are additionally validated through the examples.
