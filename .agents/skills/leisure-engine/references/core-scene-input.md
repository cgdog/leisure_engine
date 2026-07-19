# Core, scene, and input

## Runtime and lifecycle

- `EngineConfig` controls windowing, the runtime-selected graphics backend, backend-neutral presentation policy, independent CPU frame-rate limiting, frames in flight, UI, shader hot reload, performance sampling, physics, audio, cascaded shadows, input, runtime paths, memory, and render threading. `graphics_backend` defaults to the target platform's primary backend and can be overridden before `Initialize`; normal platform builds already contain every supported backend. `RenderThreadingConfig` selects worker-assisted visibility preparation and optional secondary graphics recording; zero workers means an automatic hardware-based count, and visibility/recording job counts have independent minimum-work and pass caps.
- Use `Application::OnStart/OnUpdate/OnShutdown` or Engine callbacks. Per-frame order is update, physics, component scripts, immutable render extraction, overlay, RenderGraph, scene/post passes, overlay/ToolUI, present.
- Use `RequestShutdown`, `SetWindowMode` / `SetFullscreen`, close-request interception, PNG/JPEG/BMP screenshots, time/performance accessors, and subsystem getters from `core/engine.h`. Swapchain capture stays in the Engine frame phase, while the internal `tooling/screenshot_writer` owns image encoding and filesystem output; keep codec/file-format details out of lifecycle scheduling. Runtime desktop integration uses `IWindow` for windowed/borderless-fullscreen mode, decoration, always-on-top, mouse passthrough, and transparent-framebuffer queries; transparency is selected at creation. Engine defers framebuffer-triggered swapchain and frame-sync recreation until event polling has returned, before acquiring the next image, so resize/fullscreen callbacks cannot invalidate current-frame pointers. Standalone window/RHI tools create the platform implementation through `CreatePlatformWindow`.
- Runtime paths and logical resource lookup live in `runtime_paths.h`, `resource_locator.h`, and `docs/RUNTIME_RESOURCE_PATH_ARCHITECTURE.md`. Missing resource candidates canonicalize their deepest existing prefix and then append the missing suffix, while existing symlinks are still resolved before mount-boundary validation.
- macOS AppKit/screen-saver hosts can supply an external `CAMetalLayer`, drive frames with `Engine::Tick`, forward input, and notify framebuffer resizing. Follow `docs/MACOS_EXTERNAL_SURFACE_HOST.md`; the host retains the layer and owns AppKit events.

## Scene and components

- `Scene` owns a handle-based node hierarchy. `SceneNode` supplies parent/child transforms, enabled state, components, and render submission.
- Built-ins include `MeshRenderer`, `CameraComponent`, `LightComponent`, native `Component` lifecycle/callback components, audio listener/source integration, and camera/controller helpers.
- The scene extracts immutable `RenderFrameData`; do not retain mutable scene pointers in render-thread work. Current extraction caches stable built-in Camera/Light/MeshRenderer component addresses at attach time, collects lights and draws in one hierarchy traversal, and reuses Engine-owned frame-data vector capacity. Preserve result ordering and immutable consumption when changing that hot path.
- The reviewed multi-world direction is an internal `RuntimeWorld` that owns one Scene, per-world simulation/bindings, and render-extraction state while Engine retains platform/RHI/renderer/resource services. Do not simply rename Scene or let a world own presentation. See `docs/WORLD_ARCHITECTURE_REVIEW.md`; no RuntimeWorld implementation exists yet.
- Frustum culling, multiple cameras/viewports, split screen, local/directional lights, instancing, and world transforms have runnable examples.
- CPU scene picking uses per-node local-space bounding spheres with `Scene::PickRay` or camera-aware `PickScreenPoint`; results contain a stable node handle, distance, and world hit position. See `examples/scene_picking`.

## Input and events

- `InputSystem` supports keyboard, mouse, gamepad, text/composition input, capture state, polling, action maps, typed values, phases, and configurable bindings/deadzones.
- Route window input through the engine. Respect ToolUI/runtime UI capture before gameplay actions.
- `EventBus` provides typed subscribe/publish/unsubscribe flow; application and input events are public.

## Localization and utilities

- `Localization` and `LocalizedText` manage locale-keyed strings used by runtime UI.
- Core utilities include logging, time, transforms/cameras, lock-free queues, layers, tagged memory allocators, performance snapshots, and CPU/GPU pass timing. `MemorySystem` owns a thread-safe tagged `GeneralAllocator` and resettable frame `LinearArena`; the arena resets only after the current frame-slot fence completes. `PoolAllocator` and `TaggedMemoryResource` cover fixed-size and `std::pm` consumers. Performance snapshots include OS process CPU memory plus backend GPU allocator/budget telemetry. `PerformanceStats` smooths wall-clock frame time and derives FPS from that value so both fields remain reciprocal; do not independently smooth instantaneous `1/delta`, which lets a short startup frame create a false FPS decay. Explicit `EngineConfig::frame_rate_limit` / `Engine::SetFrameRateLimit` pacing is independent of `PresentationPolicy`; Windows requests 1 ms timer resolution only while a capped `Engine::Run` is active so high-rate and fractional caps do not quantize to the default scheduler tick.

## Primary examples

Use `examples/input_system`, `events`, `scene_picking`, `frustum_culling`, `split_screen`, `multithreaded_rendering`, and the game examples as patterns.
