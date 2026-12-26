# Engine features

[Leisure Engine](../Readme.md)

## Current features

- Opt-in `EngineConfig::suspend_when_display_off` stops invisible frame work
  on an explicit `IWindow::QuerySessionDisplayState()` Off notification while
  retaining platform events and `Application::OnSuspendedTick`. Windows GLFW
  owns the session notification lifecycle; unknown/unsupported and Dimmed do
  not trigger this gate. The default remains disabled. See
  [session display suspension](SESSION_DISPLAY_SUSPENSION.md) for audio,
  wall-clock deadline, resume and validation boundaries.

- Forward [3D Gaussian Splatting](EXAMPLES.md#3d-gaussian-splatting-3dgs): GraphDeco PLY
  with SH0–3, GPU projection and stable radix sorting, shared Gaussian scene
  components, opaque-depth composition, split views, and offscreen targets.
  Separate examples cover a two-point synthetic test and the full Bonsai
  scene. Both use the same viewer on D3D12, Vulkan, Metal and WebGPU.

- Runtime windowed/borderless-fullscreen switching through `Engine::SetFullscreen` and `Engine::SetWindowMode`, plus generation-observable `Engine::RequestTransparentPresentation` commits that merge with resize before the next image acquire. Native alpha capability is independent from the active committed swapchain mode. Windows/D3D12 retains one alpha-capable DirectComposition chain. Windows/Vulkan keeps an OPAQUE WSI swapchain on a hidden surrogate HWND and publishes its premultiplied readback through DirectComposition, so OPAQUE-only Win32 surfaces still support committed transparent/opaque toggles without placing their native presentation over the main window. Other Vulkan hosts require the exact requested native composite-alpha mode. Lower-level UTF-8 title, content bounds, connected-display/work-area enumeration, border, always-on-top, mouse-passthrough, never-activate overlays, minimized-state, data-driven localized tray commands, user-attention state, and power-state queries remain on `IWindow`. The Windows tray uses the current executable's first embedded icon and falls back to the system application icon only when extraction fails. On Windows, the logical always-on-top preference is separate from the temporary effective topmost lease used by opaque-cover startup handoff. Windows implements the passive-overlay and shell queries; unsupported hosts return explicit failure or `std::nullopt`. Hidden, minimized, or zero-framebuffer windows keep pumping events and may invoke `Application::OnSuspendedTick` while normal simulation and swapchain work pause, so tray/power and startup-lease recovery remain responsive without deadlocking Vulkan restore behind image acquisition.
- CPU scene picking from world rays or camera screen points with stable node-handle results; see `examples/scene_picking`.
- Screenshot output encodes PNG, JPEG, or BMP according to the requested extension. `Engine::RequestScreenshot` accepts UTF-8 paths on every platform; native filesystem streams preserve Chinese and supplementary Unicode filenames on Windows.
- For bursts, call `Engine::RequestFrameCapture(path, optional_optics)` on the engine thread, keep the nonzero ticket and poll `GetFrameCaptureStatus` until `Saved` or `Failed`. Windows D3D12 and Vulkan record the copy in the selected frame, then read it after its submission fence completes and encode on a worker. Legacy screenshot calls retain synchronous behavior. See [capture lifetime and fallbacks](RENDERING_COORDINATE_CONVENTIONS.md#frame-capture-readback).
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
