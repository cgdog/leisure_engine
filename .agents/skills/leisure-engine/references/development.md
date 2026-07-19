# Development and validation

## Build

```sh
cmake --preset Default
cmake --build --preset Default
```

`Default` selects D3D12 on Windows, Metal on macOS, and Vulkan on Linux.
Use the paired `Default-debug` and `Default-release` configure/build presets
when the configuration must be explicit; they use separate build directories.
Use an explicit `LEISURE_RHI_BACKEND` plus matching `LEISURE_RHI_BACKENDS`
configuration only for backend-specific validation. The Vulkan and D3D12
presets set both values so a fresh Windows build never requests a default
backend that is absent from its compiled-backend list.
Windows/D3D12 is the primary development and validation platform. Defer Linux
and macOS native implementation/regression work until a later platform pass
unless the user explicitly requests it, while keeping source contracts
backend-neutral.
On Windows, the tracked VS Code settings force CMake Tools to load the installed
Visual Studio developer environment for preset configure and build operations,
so launching VS Code normally is sufficient. Ninja builds started directly from
a shell still require a configured compiler environment.

Useful options: `LEISURE_BUILD_EXAMPLES`, `LEISURE_BUILD_TESTS`, `LEISURE_BUILD_BENCHMARKS`, `LEISURE_BUILD_EDITOR`, display smoke options, and RHI window conformance. Use `editor-vulkan-debug` only to ensure engine changes did not break the parked editor baseline.

Compile shaders with `engine/shaders/compile_shaders.sh`. Slang may be
discovered through its CMake package or a complete SDK binary layout; headers,
the runtime, `slangc`, and required compiler plugins must all be present.
Package with `cmake --build build --target package`.
Windows packages install the known Slang runtime/compiler/plugins explicitly
and rely on platform prerequisites for OS, Vulkan-loader, and MSVC-runtime DLLs;
do not copy a recursive dependency scan from the developer machine.

## Validation selection

- Public/core change: focused unit tests plus affected examples.
- Renderer/RenderGraph/RHI change: renderer tests, RHI conformance, and relevant display smoke screenshots.
- Public RHI changes prioritize Windows D3D12 coverage. Run Linux Vulkan and
  macOS Vulkan/Metal native coverage during their later platform pass or when
  explicitly requested; backend-native headers still must not be parsed on
  unsupported platforms.
  Queue/timeline or swapchain changes also require token ownership and window
  conformance coverage.
- Visual feature: build/run its example with fixed-frame options and compare artifacts using `tools/example_smoke_runner.py` and `tools/screenshot_diff.py`.
- `compressed_skybox`, `compressed_texture_quad`, `directional_shadow`, `terrain`, `frustum_culling`, `runtime_overlay`, and `multithreaded_rendering` accept the shared fixed-frame screenshot/performance options. For performance-decay reports, compare `cpu_frame_time_ms` and named CPU scopes at an early and a late fixed frame in an optimized build; the displayed FPS alone is not leak evidence.
- For a controlled multithreaded-rendering comparison, run `multithreaded_rendering --benchmark-ab --benchmark-ab-report=<path>`. The performance example explicitly disables VSync and graphics validation for backend parity. It warms up and samples single-threaded and multithreaded phases at the same 20,000-object stress load, locks controls, changes only `SetMultithreadedRenderingEnabled`, and fails the CLI run if source/visible/submitted/instanced work differs. Evaluate CPU-frame, visibility, command-prepare, command-record, command-wait, and secondary-list data; scene extraction and descriptor/pipeline preparation remain serial and can dominate total FPS.
- Cross-backend FPS evidence must use the same optimized build, adapter, resolution, fixed-frame workload, VSync state, validation state, UI state, and capture timing. Use `gltf_demo --no-vsync` for uncapped backend cost; use default VSync only to validate equal pacing. Prefer GPU pass timings and named CPU scopes over a screenshot frame's total CPU time because the final capture phase includes readback and file encoding.
- Allocator/performance-memory changes require `leisure_memory_tests`, `leisure_performance_stats_tests`, both D3D12/Vulkan builds, and the perf-report schema self-test. Secondary-command changes additionally require the ordered-rendering RHI conformance case on every locally available backend; enable `LEISURE_RHI_CONFORMANCE_DEBUG_VALIDATION=1` when diagnosing D3D12 bundle restrictions.
- Ownership/hot path: shared-pointer allowlist check and benchmarks where relevant.
- Packaging/runtime paths: clean configure and packaging/runtime-asset tests; preserve offline builds.

## Complete feature inventory

Check these categories when assessing coverage: lifecycle/window modes/time; scene hierarchy/components/cameras/lights/picking; input/actions/events/text/gamepad; localization; resources/runtime paths; procedural/custom/model loading; glTF/GLB/OBJ/FBX; textures/HDR/EXR/KTX2/Basis/environment IBL; Slang shader assets/reflection/materials/hot reload; RHI; RenderGraph; forward/Forward+/deferred; render textures; compute; instancing; culling; transparency; shadows; post processing; refraction/scattering; particles; animation/skinning; physics/character control; audio; terrain; ToolUI; overlay/retained runtime UI; serialization; performance/profiling; multithreaded rendering; screenshots/smoke tests; packaging/external-game assets.

## Documentation synchronization checklist

When changing any file under `engine/include`, `engine/src`, or `engine/shaders`:

1. Decide whether the public capability, architecture, feature inventory, example choice, build command, limitation, or validation advice changed.
2. Update the relevant reference in `.agents/skills/leisure-engine/` and its `SKILL.md` routing/description when necessary.
3. Update `Readme.md`, relevant `docs/` material or ADR, example, and CMake/test registration as applicable.
4. State in the final handoff which skill files changed, or explicitly state that they were reviewed and remained accurate.
