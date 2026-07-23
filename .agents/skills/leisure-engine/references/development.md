# Development and validation

## Build

```sh
cmake -S . -B build
cmake --build build --config Debug
```

Plain CMake builds compile all target-platform backends: D3D12 and Vulkan on
Windows, Metal and Vulkan on macOS, and Vulkan on Linux. The CMake configure no
longer selects a default or prunes a supported backend. Set
`EngineConfig::graphics_backend` before `Initialize` to choose at runtime; the
shared examples map `--graphics-backend=<d3d12|vulkan|metal>` into that field.
Runtime shaders and example assets are copied beside the executable for both
single-configuration and multi-configuration generators.
Runtime-asset targets freshly compile and stage engine SPIR-V on every
platform; on Windows they also stage engine DXIL. Opted-in games compile both
backend artifacts for their own Slang sources. Validate a Release startup with a fresh
`TEMP`/`TMP`: invariant packaged stages should produce no `Compiling shader`
messages. Reflection should reuse the process-wide global/session caches. Keep
the native client area painted dark and pump window events between expensive
initialization phases so a cold launch does not present a white, unresponsive
window.
Windows/D3D12 is the primary development and validation platform. Defer Linux
and macOS native implementation/regression work until a later platform pass
unless the user explicitly requests it, while keeping source contracts
backend-neutral.
On Windows, the tracked VS Code settings force CMake Tools to load the installed
Visual Studio developer environment for configure and build operations, so
launching VS Code normally is sufficient. Ninja builds started directly from a
shell still require a configured compiler environment.

Useful options: `LEISURE_BUILD_EXAMPLES`, `LEISURE_BUILD_TESTS`, `LEISURE_BUILD_BENCHMARKS`, `LEISURE_BUILD_EDITOR`, display smoke options, and RHI window conformance. Use a separate plain-CMake editor build directory with `LEISURE_BUILD_EDITOR=ON` to ensure engine changes did not break the parked editor baseline.

For targeted memory diagnostics without instrumenting fetched third-party
targets, configure with `LEISURE_ENABLE_ADDRESS_SANITIZER=ON`. The option
instruments Leisure Engine-owned sources and propagates the required linker
settings to executables that consume the static library. Applications may
independently instrument their own sources; Leisure Aquarium uses
`AQUARIUM_ENABLE_ADDRESS_SANITIZER=ON`. Keep both options off for normal
development and release builds.
For a much faster D3D12-backend-only pass, use
`LEISURE_ENABLE_D3D12_ADDRESS_SANITIZER=ON` instead; it is intended to isolate
CPU-side descriptor, upload, swapchain, and command-recording memory faults
without slowing scene import and renderer preparation.

Compile shaders with `engine/shaders/compile_shaders.sh`. Slang may be
discovered through its CMake package or a complete SDK binary layout; headers,
the runtime, `slangc`, and required compiler plugins must all be present.
Package with `cmake --build build --target package`.
Windows packages install the known Slang runtime/compiler/plugins explicitly
and rely on platform prerequisites for OS, Vulkan-loader, and MSVC-runtime DLLs;
do not copy a recursive dependency scan from the developer machine.

`EngineConfig::enable_graphics_debug_validation` defaults on in Debug and off
when `NDEBUG` is defined. Explicitly enable it in an optimized diagnostic run
when native validation or DRED evidence is required; release games and examples
must not pay validation startup and per-command costs by default.

## Validation selection

- Public/core change: focused unit tests plus affected examples.
- Skeletal-animation sampling change: use a deliberately non-seamless clip to verify the unmodified boundary, forward and reverse loop closure, disabled-blend compatibility, and any node pose modifiers used by the application. For a real asset, also measure the worst rendered frame crossing at its maximum supported playback speed; a static screenshot cannot prove temporal continuity.
- Window-lifecycle or swapchain-suspension change: focused window/frame-scheduler tests plus real minimize/restore, background-input rejection, resume-input, and normal-shutdown runs on every locally available presentation backend. Passive-overlay changes additionally require a Windows foreground-window/focus assertion across initial show, hide/show, bounds changes, and topmost changes; verify negative-coordinate displays, work areas at multiple DPI scales, data-driven tray command dispatch, and deterministic attention/power query fallbacks. A restored title bar alone is insufficient; prove that a post-restore frame and input edge complete without device-loss diagnostics.
- Text-input or composition change: run focused input-system, retained-overlay, and window-contract tests; a committed-Unicode application/save/reload gate; and one manual Windows pass with an installed IME. The manual pass must show inline preedit, a candidate window beside the caret without covering the editor, selection with Enter, exactly one commit, cancel restoration, and native text input stopping after focus leaves the field. Synthetic Unicode injection proves the committed-text path only, not the native candidate interaction.
- Renderer/RenderGraph/RHI change: renderer tests, RHI conformance, and relevant display smoke screenshots.
- Public RHI changes prioritize Windows D3D12 coverage. Run Linux Vulkan and
  macOS Vulkan/Metal native coverage during their later platform pass or when
  explicitly requested; backend-native headers still must not be parsed on
  unsupported platforms.
  Queue/timeline or swapchain changes also require token ownership and window
  conformance coverage.
- Visual feature: build/run its example with fixed-frame options and compare artifacts using `tools/example_smoke_runner.py` and `tools/screenshot_diff.py`.
- `compressed_skybox`, `compressed_texture_quad`, `directional_shadow`, `terrain`, `frustum_culling`, `runtime_overlay`, and `multithreaded_rendering` accept the shared fixed-frame screenshot/performance options. For performance-decay reports, compare `cpu_frame_time_ms` and named CPU scopes at an early and a late fixed frame in an optimized build; the displayed FPS alone is not leak evidence.
- For a controlled multithreaded-rendering comparison, run `multithreaded_rendering --benchmark-ab --benchmark-ab-report=<path>`. The performance example uses `PresentationPolicy::UncappedAllowTearing`, disables graphics validation and automatic instancing, and holds 4,096 independent visible/submitted draws constant. Its symmetric sample order is single-threaded 60 frames, multithreaded 120 frames, then single-threaded 60 frames, with warm-up after every mode change. The CLI fails if source/visible/submitted work differs, any instancing occurs, or either expected path is not used. Evaluate CPU-frame, RenderFrame, visibility, command-prepare, command-record, command-wait, and secondary-list data; scene extraction and descriptor/pipeline preparation remain serial and can dominate total FPS.
- Cross-backend FPS evidence must use the same optimized build, adapter, resolution, fixed-frame workload, `PresentationPolicy`, frame-rate limit, validation state, UI state, and capture timing. Use `gltf_demo --no-vsync` for `UncappedAllowTearing` backend cost; use the default synchronized policy only to validate equal pacing. Prefer GPU pass timings and named CPU scopes over a screenshot frame's total CPU time because the final capture phase includes readback and file encoding.
- Treat a severe `frame_slot.fence_wait` as queue/scheduling evidence, not as
  proof that a RenderGraph pass is slow. The Engine emits a rate-limited
  optimized-build warning after 100 ms with target/completed timeline values
  and submission age. WSI/OS scheduling can create the same wait without a
  synchronization error, so preserve the warning but correlate it with pass
  timings instead of assigning a cause from the wait alone.
  `PerformanceStats` continues to record `frame_slot.fence_wait` when enabled.
  Correlate it with GPU pass timestamps and repeat on an unoccluded machine
  before changing frame-slot count or render quality.
- `PerformancePassTiming` attributes draw calls and triangles to each sequential
  RenderGraph pass. Use these per-pass counters before changing instancing,
  shadow submission, or content batching; a frame total alone cannot distinguish
  main-view work from repeated shadow cascades and fullscreen passes.
- For maximum-throughput evidence, set `frame_rate_limit` to zero and record
  that uncapped state explicitly. Pacing comparisons must still use identical
  60/30/15 limits; do not mix an uncapped development ceiling with a
  synchronized release-tier measurement.
- `PerformanceSnapshot::frame_time_ms` is EMA-smoothed for the HUD;
  percentile and outlier reports must aggregate `raw_frame_time_ms`. Keep
  `PerformanceStatsConfig::enable_gpu_timestamps` and
  `enable_memory_snapshots` disabled for a maximum-throughput run, then enable
  them explicitly in separate diagnostic captures. D3D12 timestamp recording
  must batch one query-range resolve after the RenderGraph, not resolve every
  timestamp individually. Treat driver memory-budget queries as measured work
  and record their CPU scope when enabled.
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
