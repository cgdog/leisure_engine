# Development and validation

## Browser examples

- Use a separate Emscripten/Ninja tree. See the [WebGPU guide](../../../../docs/WEBGPU_RHI_INTEGRATION_PLAN_ZH.md) for exact commands. The host needs Python and Slang. The WebGPU port is vendored under `third_party/emdawnwebgpu`.
- The port builds `webgpu.cpp` at link time. Top-level CMake exposes the excluded object target `leisure_emdawnwebgpu_check` for IDE indexing and compile checks. Keep `tools/emdawnwebgpu_host` private to the native check. When updating Dawn, build the check in both native and Web trees and compare its host declaration with the SDK. Web targets must use the real Emscripten headers.
- New targets share the C++ source and `cmake/LeisureExampleAssets.cmake`. Check the generated catalog and the target's individual preloads. Run `tools/test_web_examples.py` on loopback with Playwright and Pillow. With Web tests and display smoke enabled, select `LEISURE_DISPLAY_SMOKE_EXAMPLES=all` and run `ctest --test-dir build/web -L webgpu --output-on-failure`. Treat software and hardware results separately.
- Use `--frames 70` for 60 measured Canvas submission intervals after warmup. Compare `submits_per_second` with matching browser, adapter, viewport, DPR and scene. This measures submission pacing including backpressure. GPU timings require a separate timestamp capability.

- For WebGPU builds, follow the [engine-only and example commands](../../../../Readme.md#build-the-webgpu-rhi-and-examples). The Windows smoke runner starts isolated Chromium with `--force-high-performance-gpu` for the default hardware path. Compare each report's `power_preference` with the actual `adapter`. Explicit `--arg=--gpu-preference=default` leaves browser GPU selection alone.
- To publish default Release examples to the sibling GitHub Pages checkout, activate Emscripten and run `python tools/publish_web_examples.py` from the repository root. It builds in `build/web-examples-release`, requires `../leisure_engine_examples` to be its own Git checkout, preserves unmanaged files, and excludes optional Bonsai data by default. See the [publish instructions](../../../../Readme.md#publish-the-release-examples-to-github-pages).

## Gaussian splatting examples

- `gaussian_splatting_synthetic` runs offline with two built-in Gaussians. It also supports `--asset=game://gaussian_splatting/two_gaussians.ply` for the packaged PLY and `--validate-lifecycle` for the built-in fixture. `gaussian_splatting_bonsai` displays the external 677,588-point scene. Both executables accept mounted PLY resources through `--asset=game://...` and share one viewer in [examples/gaussian_splatting](../../../../examples/gaussian_splatting/README.md).
- Web builds always support the synthetic target when examples are enabled. Supply `"-DLEISURE_WEB_BONSAI_FILE=artifacts/3dgs/bonsai.ply"` to include Bonsai in the same `build/web` tree. Serve both pages from `build/web/bin` on loopback port 8000. Preload the large model only in `gaussian_splatting_bonsai.html`.
- The native smoke runner includes the synthetic target by default. Run `tools/example_smoke_runner.py --examples gaussian_splatting_bonsai` with the right `--bin-dir` only after staging the model. Keep downloaded assets out of native packages. Build and run `leisure_gaussian_tests`, `leisure_gaussian_gpu_tests`, graph tests and relevant post/refraction/RT regressions. GPU tests exercise actual D3D12/Vulkan shaders, independent projection/SH references and million-entry stable sorting, including 32-lane word and 256-lane group boundaries. Metal native validation, Deferred and tile/LOD optimization remain follow-up work.
- The Gaussian viewer inherits the engine's `HighPerformance` default. Check the selected GPU in its panel or startup log. The viewer supports `--width=N --height=N`, native `--fullscreen` and opt-in `--uncapped`. Example performance JSON schema 8 records `rhi_device` and actual render dimensions. Profile Release with fixed scene, SH settings and size. Avoid concurrent GPU runs and distinguish selected-GPU gains from shader gains. Reports contain smoothed FPS and the latest GPU pass sample. The final CPU duration includes screenshot capture overhead.
- Run `tools/fetch_gaussian_bonsai.py` explicitly to fetch the pinned revision and verify its SHA256. The script discovers built `gaussian_splatting_bonsai` executables from this project's configured CMake caches under `build/`, including VSCode `build/presets/dev-windows-d3d12/bin/Debug`, other multi-config outputs and single-config `bin`. It reuses verified local assets and stages discovered runtimes without repeated downloads. Use `--output` for an exact destination or a build outside `build/`. An installed package targets its own executable directory. Run `leisure_gaussian_asset_staging_tests` (or `py -3 -B tools/test_fetch_gaussian_bonsai.py`) for offline discovery, cache and integrity regressions.
- In a source checkout, the explicit fetch command also seeds `.cache/gaussian_splatting/<pinned revision>/bonsai.ply`. Only the native `gaussian_splatting_bonsai` target depends on `leisure_bonsai_assets`, which runs `cmake/StageGaussianBonsai.cmake` to validate and copy this optional local cache to the active runtime. This covers new presets and out-of-tree builds without network access or Python. Absent or invalid caches are skipped. Keep the CMake revision and checksum synchronized with the downloader. Installed packages do not include the model and running their downloader does not create a source-repository cache.

## Build

```sh
cmake -S . -B build
cmake --build build --config Debug
```

Dedicated Release configure/build presets are `release-windows-d3d12`,
`release-macos-arm64`, and `editor-compile-release`. Run `cmake --preset <name>`
then `cmake --build --preset <name>`. The engine test presets are
`test-windows-d3d12-release` and `test-macos-arm64-release`. These inherit the
corresponding development settings and use separate
`build/presets/<preset-name>` directories. They set `CMAKE_BUILD_TYPE=Release`
for single-config generators and `configuration=Release` for multi-config
builds/tests; the editor preset still builds only `leisure_editor`.

For macOS Apple Silicon, use `cmake --preset dev-macos-arm64`,
`cmake --build --preset dev-macos-arm64`, and
`ctest --preset test-macos-arm64`. This macOS-only preset sets
`CMAKE_OSX_ARCHITECTURES=arm64`, uses Ninja Multi-Config, and enables examples
and no-window tests with the editor and display gates disabled. Install Ninja,
an Apple toolchain with the macOS SDK, Python 3, and arm64-compatible Vulkan
and Slang SDKs. Debug is the development preset's default build/test
configuration; use the dedicated Release presets above for Release.
Runtime outputs live under `build/presets/<preset-name>/bin/<Config>`.
Preset parsing on another host does not validate macOS compilation or native
Metal/Vulkan behavior; run the commands on a Mac for that evidence.

Plain CMake builds compile all target-platform backends: D3D12 and Vulkan on
Windows, Metal and Vulkan on macOS, Vulkan on Linux and WebGPU on Emscripten. The CMake configure no
longer selects a default or prunes a supported backend. Set
`EngineConfig::graphics_backend` before `Initialize` to choose at runtime; the
shared examples map `--graphics-backend=<d3d12|vulkan|metal|webgpu>` into that field.
Runtime shaders and example assets are copied beside the executable for both
single-configuration and multi-configuration generators.
Windows MSVC consumers of the static engine inherit `/DELAYLOAD:vulkan-1.dll`
and `delayimp`. A D3D12 application can start without a Vulkan installation.
Vulkan device initialization loads the driver's system loader and checks its
required entry points before use. Packaging checks should examine the normal
and delay-load import tables separately. With native conformance enabled, run
`leisure_optional_vulkan_loader` to exercise the missing-loader path and
initialize a real D3D12 device before loading Vulkan. The companion test
`leisure_missing_vulkan_runtime` supplies a missing-runtime result at the
private loader boundary and verifies that the production Vulkan device
returns failure, then initializes a real D3D12 device in the same process.
The `leisure_engine` target is compiled without C++ RTTI or exception handling
on every supported compiler; `src/core/build_contract.cpp` makes the build fail
if compiler feature macros show either facility was re-enabled. Use `TypeToken` for engine-owned runtime type
identity and `IRHIObject::GetBackend` plus `RHIBackendCast` for validated RHI
backend access. The cast validates both backend and concrete implementation
tokens, so test doubles that emulate a backend cannot be treated as native
objects. Recoverable I/O, parsing, compiler, and backend failures return
explicit status/result objects; reserve `detail::FailFast` for violated engine
invariants and unrecoverable allocation failure. Parse untrusted JSON with
exceptions disabled and validate member types and numeric ranges before
conversion. Application callbacks invoked by Engine must not throw across the
engine boundary.
Runtime-asset targets freshly compile and stage engine SPIR-V on every
platform; on Windows they also stage engine DXIL. Opted-in games compile both
backend artifacts for their own Slang sources. Validate a Release startup with a fresh
`TEMP`/`TMP`: invariant packaged stages should produce no `Compiling shader`
messages. Reflection should reuse the process-wide global/session caches. Keep
the native client area painted dark and pump window events between expensive
initialization phases so a cold launch does not present a white, unresponsive
window. For an alpha-composited owned window, native painting cannot initialize
swapchain content. Use `window_reveal_after_first_present` only after physical
capture validates the selected strategy. `PlatformDefault` applies deferred
Windows shell work while app-cloaked and commits a fence-complete Present.
Windows-only `ExternalOpaqueCover` instead requires an application-owned,
pre-main, opaque, topmost, no-activate, input-blocking fixed cover and an
opaque, undecorated, windowed, non-topmost main window: one hidden warm-up
Present, no-activate Arm/show, the following tick's fresh full
render/submit/fence/Present, then commit and handoff. Handoff atomically
publishes a temporary topmost main surface while hiding the cover and calls
`IWindow::AdoptStartupTopmostLease`; do not unconditionally demote when a
foreground request is denied. The Windows event pump retains that lease with
no timeout, never repeats the single Normal-policy focus request, and demotes
only after confirmed main/owned-root foreground or an explicit lifecycle
release. `NeverActivate` never requests focus. Demotion must flush, verify,
and re-promote on failure. The cover must remain input-blocking and alive
beyond Engine teardown. Submit/fence/Present/commit failures hide or restage
the main window. Arm failures may retry only after hide/readback/flush/readback
physically verifies rollback; prepared state stays live until a successful
retry or a compositor-verified Cancel. An unverified rollback is fatal.
Handoff failures return an explicit `CoverRestored`,
`MainPreserved`, or `Failed` recovery result; only verified cover restoration
allows Engine to hide the main window, while the latter two terminate without
another visibility transition. This ordering still does not by itself prove
compositor output or a final-size frame after later shell changes. Engine-owned
non-Windows windows reject ExternalOpaqueCover; external surfaces remain
host-owned and ignore it.
Windows/D3D12 is the primary development and validation platform. Defer Linux
and macOS native implementation/regression work until a later platform pass
unless the user explicitly requests it, while keeping source contracts
backend-neutral.
For bounded startup-presentation diagnosis, Leisure Aquarium's private
`--startup-presentation-trace <path>` switch writes a flushed same-process QPC
timeline. It is opt-in and records Vulkan Present serial/result/composite-alpha
and swapchain generation together with ExternalOpaqueCover Arm/handoff native
snapshots and the Finalize desktop-presentation transition. Keep this evidence
channel behavior-neutral and remove it when the startup investigation closes.
On Windows, the tracked VS Code settings force CMake Tools to load the installed
Visual Studio developer environment for configure and build operations, so
launching VS Code normally is sufficient. Ninja builds started directly from a
shell still require a configured compiler environment.

Useful options: `LEISURE_BUILD_EXAMPLES`, `LEISURE_BUILD_TESTS`, `LEISURE_BUILD_BENCHMARKS`, `LEISURE_BUILD_EDITOR`, display smoke options, and RHI window conformance. Use a separate plain-CMake editor build directory with `LEISURE_BUILD_EDITOR=ON` to ensure engine changes did not break the parked editor baseline.

For external games that enable engine tests through `add_subdirectory`, engine
summary-check scripts resolve from `LEISURE_ENGINE_ROOT_DIR`, not the host
game's `CMAKE_SOURCE_DIR`. Test producers and checks share artifacts under
`${CMAKE_BINARY_DIR}/test_artifacts` in that host build.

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

Compile shaders with `engine/shaders/compile_shaders.sh`. Prefer a standalone
Slang SDK selected through `SLANG_ROOT` or `LEISURE_SLANG_ROOT`; CMake and the
script use the Vulkan SDK's bundled compiler only as a legacy fallback. An
explicit root refreshes stale cached package/compiler paths. Headers, runtime,
`slangc`, and required compiler plugins must all be present.
That script owns only engine runtime shaders. Example/application shaders stay
under their asset roots and are compiled by `leisure_example_assets` or
`leisure_copy_runtime_assets`; do not add their sources or generated artifacts
to `engine/shaders`. RHI conformance shaders live under
`engine/tests/assets/shaders` and have an independent artifact manifest.
Package with `cmake --build build --target package`.
Windows packages install `slang.dll`, `slang-compiler.dll`, the known Slang
compiler plugins, and `dxcompiler.dll` explicitly. They omit the build-time
`slangc` executable. Dynamic fallback uses the process-shared Slang library
session, and Slang delegates in-process DXIL generation to DXC, so neither layer
may rely on a developer Vulkan SDK `PATH`. OS, Vulkan-loader, and MSVC-runtime
DLLs remain platform/installer prerequisites; do not copy a recursive dependency
scan from the developer machine.

`EngineConfig::enable_graphics_debug_validation` defaults on in Debug and off
when `NDEBUG` is defined. Explicitly enable it in an optimized diagnostic run
when native validation or DRED evidence is required; release games and examples
must not pay validation startup and per-command costs by default.

## Validation selection

- The architecture checker explicitly permits `scene -> math`: the public
  GaussianSplatComponent tint uses the engine Vec4 value type. Math remains a
  leaf module; this does not permit native/RHI implementation dependencies in
  scene or broaden any other public edge.

- Public/core change: focused unit tests plus affected examples.
- Audio path changes: `leisure_audio_system_tests` loads a generated silent WAV from a mounted directory containing Chinese, spaces and a supplementary Unicode character, in decoded and streaming modes with `play_on_create=false`; it never plays audio. It also checks a missing-file failure does not throw. No-device hosts explicitly skip the native load gate. Run `leisure_resource_locator_tests` for Unicode diagnostic formatting and repeat packaged startup with the same Unicode user directory used by the failure case; an ASCII-only run does not validate this path.
- Input-capture changes: run `leisure_input_event_tests` and `leisure_retained_overlay_ui_tests`. Exercise the real scheduler order (platform edges, capture update, action evaluation, retained UI) with a button release on the frame UI capture becomes active, keyboard modifiers on both capture transitions, and a held gameplay input across capture release. Raw input must survive while actions cancel and do not replay; synthetic UI-only pointer tests cannot expose an earlier InputSystem edge reset.
- Clipboard changes: run retained UI fallback/callback tests including empty paste with a selected bound value, then replacement by Chinese/spaces/supplementary Unicode and copy-back. `WindowClipboardContractTest` and the external-surface test verify unavailable access without touching the system clipboard. Complete a real application copy/paste pass to prove Engine callback wiring and the OS bridge; do not silently overwrite the user's clipboard in routine native tests.
- Screenshot path changes: run `leisure_screenshot_writer_tests`, including `AllFormatsPreserveUnicodeDirectoriesAndFilenames`, then a packaged application capture with a UTF-8 path containing Chinese text, spaces and supplementary Unicode. Codec tests cover PNG/JPEG/BMP native file creation; a game CLI test additionally checks wide Windows arguments and UTF-8-to-filesystem conversion. Do not treat ASCII-only captures as evidence for Unicode paths.
- For capture changes run `leisure_screenshot_writer_tests`, `leisure_frame_scheduler_tests` and the RHI conformance suite. Exercise `*RecordedFrame*` on D3D12 and Vulkan with an overwritten source and reverse result order. Run `leisure_rhi_window_conformance --backend all --width 641 --height 359` on an interactive Windows desktop and compare same-image synchronous and recorded bytes. Check resize, shutdown, delayed fences, read/write failure, atomic publication, and overlapping filenames. Inspect staged vs. fallback logs, map/write timing and frame-slot and present waits separately. A fast capture callback alone cannot establish steady frame pacing.
- Explicit render-pause changes: use a real `Application`/`Engine` display smoke to render first, set `SetRenderingPaused(true)`, and count several `OnSuspendedTick` calls with no `OnUpdate` or `OnRenderGraph` calls while the native window stays visible; then resume and verify a rendered frame, small delta, and clean shutdown on D3D12 and Vulkan. Inspect the scheduler boundary to verify GPU acquire/submit/Present are skipped, and check audio voices independently. The Desktop Clouds consumer supplies `tests/render_pause_smoke.cpp` for this flow; keeping a static frame visible is different from hiding the window or setting 5/15 FPS.
- Primary-display desktop coverage: include `WindowDesktopRecoveryNativeTest.PrimaryDisplayCoverageRepairsGeometryAndPreservesExplicitHide` with the desktop-host recovery group. It compares the actual render HWND screen rectangle to the native primary monitor, damages only that child's geometry, and verifies the production repair preserves hidden intent and normal bounds. Repeat with a left/above secondary display and mixed DPI when available; a single-display pass cannot prove those configurations.
- Silent tray loss: `WindowTrayOwnerNativeTest.RefreshRepublishesOnlyItsOwnIconAfterSilentShellRemoval` deletes only the test's own Shell icon, then uses the production refresh to re-add it without a TaskbarCreated broadcast. Verify the independent owner remains hidden and foreground unchanged; never remove another application's icon.
- Tray close policy: `WindowTrayOwnerNativeTest.ClosePolicyPreservesLegacyHideAndAllowsSaveVeto` sends close only to its own small NeverActivate window. With `hide_window_on_close=false`, rejection must keep the window visible and ShouldClose false, and acceptance must set ShouldClose; the default true policy must hide without invoking the application callback. Then verify a real product's failed-save close/retry/exit flow, since hide-to-tray leaves a process alive and cannot prove successful shutdown.
- Skeletal-animation sampling change: use a deliberately non-seamless clip to verify the unmodified boundary, forward and reverse loop closure, disabled-blend compatibility, and any node pose modifiers used by the application. For a real asset, also measure the worst rendered frame crossing at its maximum supported playback speed; a static screenshot cannot prove temporal continuity.
- Window-lifecycle or swapchain-suspension change: focused window/frame-scheduler tests plus real minimize/restore, background-input rejection, resume-input, and normal-shutdown runs on every locally available presentation backend. Passive-overlay changes additionally require a Windows foreground-window/focus assertion across initial show, hide/show, bounds changes, topmost changes, and notification-area context-menu dispatch. Verify that the hidden independent tray owner—not the render HWND—owns the Shell icon and right-click branch, and that the prior foreground root is restored before command dispatch. A non-interactive native gate may set `LEISURE_TEST_WINDOWS_TRAY_MENU_COMMAND_ID` to an enabled menu id to inject only `TrackPopupMenu`'s selected-command result; it must still send `WM_RBUTTONUP` to the real tray owner, build the production menu, enter the production callback, and remove the variable immediately afterward. Also verify negative-coordinate displays, work areas at multiple DPI scales, data-driven tray command dispatch, and deterministic attention/power query fallbacks. A restored title bar alone is insufficient; prove that a post-restore frame and input edge complete without device-loss diagnostics.
- Desktop-host recovery changes: run `leisure_window_native_handle_tests --gtest_filter=WindowDesktopRecoveryNativeTest.*` on Windows. The native gates move only their own render HWND into a test-owned hidden parent, then use the production event pump to verify reattachment, explicit-hide preservation, normal-window snapshot restoration, and foreground stability. Separate geometry and child z-order faults verify both checks; a `TaskbarCreated` message to the independent tray owner must defer work until `Update`. Do not hide or destroy an actual Explorer host in automated tests. Also validate a real wallpaper transition and post-recovery rendering on the locally available D3D12/Vulkan product backends; native HWND assertions alone do not prove compositor output.
- Transparent-presentation or swapchain-alpha change: on every locally available backend, verify logical transparent/opaque and decorated/borderless combinations in both toggle orders, resize while transparent, committed generation/state, persistence after restart, and normal shutdown. Place a high-contrast opaque underlay behind the real top-level product window and capture desktop output: every alpha-zero client region must show that underlay with no white or black rectangle, while partial alpha remains blended. An internal swapchain screenshot, PNG alpha histogram, native mode bit, or successful API return is not physical composition proof. For Windows/Vulkan record the surface composite-alpha mask, software-bridge selection, hidden WSI surrogate creation, main-HWND no-redirection style, and swapchain generation; compare optimized performance against the same adapter, resolution, frame policy, and workload because per-frame readback is resolution-sensitive.
- Present/fence-gated startup change: in addition to policy and window-lifecycle tests, validate each locally available presentation backend with Windows Graphics Capture or Desktop Duplication. Start monitor capture and freeze a bounded desktop-noise mask before creating the product process; WGC may deliver sparse frames while an unchanged desktop is idle, so reject pool/readback loss but do not add a cadence beacon that can change MPO/independent-flip behavior. For PlatformDefault assert the staged HWND carries `DWM_CLOAKED_APP`, never becomes foreground/hit-testable, and cancel hides it before clearing the cloak. For ExternalOpaqueCover assert the cover is the first fixed top-level HWND, opaque/no-activate/input-blocking; the main Arm/Commit do not take foreground for both Normal and NeverActivate; a fresh post-Arm render is presented before handoff; and pre-handoff failure/teardown keeps or restores the cover while hiding the main window. At handoff, assert that cover rollback is verified before `CoverRestored`, or that visible/uncloaked/topmost leased main ownership, exact client bounds, root-center ownership, and a compositor flush are all verified before `MainPreserved`; `Failed` must not trigger another Engine visibility transition. Exercise both foreground-granted and foreground-denied handoffs: denied Normal and all NeverActivate paths must retain effective `WS_EX_TOPMOST` while logical `IsAlwaysOnTop()` remains false, event-only suspended ticks must maintain it without another focus request, and confirmed main/owned-root foreground must perform a compositor-flushed verified demotion. Also cover hide, minimize, desktop transition, shutdown, persistent logical topmost transfer, and failed-demotion re-promotion. Judge the first near-full target-client desktop-output change, not `IsWindowVisible`, a GDI client copy, or an internal swapchain screenshot; classify its full client area including masked pixels. Record timestamp, changed bounding box, opacity/loading-content metrics, and the captured frame. A security prompt, dimming layer, unrelated full-client desktop update, monitor mismatch, or other system overlay invalidates the physical-output sample rather than proving a pass.
- Text-input or composition change: run focused input-system, retained-overlay, and window-contract tests; a committed-Unicode application/save/reload gate; and one manual Windows pass with an installed IME. The manual pass must show inline preedit, a candidate window beside the caret without covering the editor, selection with Enter, exactly one commit, cancel restoration, and native text input stopping after focus leaves the field. Synthetic Unicode injection proves the committed-text path only, not the native candidate interaction.
- Renderer/RenderGraph/RHI change: renderer tests, RHI conformance, and relevant display smoke screenshots.
- Public RHI changes prioritize Windows D3D12 coverage. Run Linux Vulkan and
  macOS Vulkan/Metal native coverage during their later platform pass or when
  explicitly requested; backend-native headers still must not be parsed on
  unsupported platforms.
  Queue/timeline or swapchain changes also require token ownership and window
  conformance coverage.
- Visual feature: build/run its example with fixed-frame options and compare artifacts using `tools/example_smoke_runner.py` and `tools/screenshot_diff.py`.
- For `terrain`, verify WASD immediately on startup and after rotating by 45° and 90°. W should follow the horizontal view direction and D should strafe right. Check that dragging or scrolling on a tool panel leaves the view still and right-dragging in the scene restores keyboard control. Near (x, z) = (-16, -22), set distance to 24, look down 12° and face diagonally toward +X and +Z. The camera should clear the ridge and return to 24 when turned away.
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
- The opt-in GPU frame trace records CPU submit and fence-wait brackets with two GPU markers from the same main command buffer. Use generation and fence value together as the frame identity. The game enables this with `--correlate-gpu-clock --startup-presentation-trace <path>`. On Windows D3D12 and Vulkan, correlate valid samples to QPC and inspect calibration error and host-call duration. Compare with a non-instrumented run before making scheduling claims. See `docs/PLATFORM_EVENT_DIAGNOSTICS.md`.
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
- UTF-8/native path-boundary changes require `leisure_utf8_path_tests`, existing `leisure_runtime_paths_tests`, and the relevant resource/shader tests. Include a real Unicode installation root, because early runtime-root logging, artifact/reflection lookup, shader search paths, and backend handoffs can fail before a correctly configured font is loaded. Unit path round trips alone do not establish successful rendering; retain each failed package unchanged and create a fresh package for the complete backend validation.
- UI font paths: stage an unmodified, licensed CJK font under an installation path containing Chinese, spaces, and a supplementary Unicode character; launch from a different working directory. Verify the exact bundled `Runtime Overlay UI font loaded` / `ToolUI font loaded` UTF-8 path and rendered CJK text on available D3D12/Vulkan backends. Keep missing-path fallback coverage separate. A Unicode screenshot/save path alone does not test the font's physical path, and Windows coverage does not establish a native Metal run. See `systems.md` for the public UTF-8 path contract.
- Runtime OverlayUI's one-time font diagnostics are retained in Release and obey runtime log severity. ToolUI's messages still require compile-time logging enabled. Do not count a product's pre-initialization configured-font message as successful engine loading evidence.
- Retained text clipping: `leisure_retained_overlay_ui_tests --gtest_filter=OverlayClipGeometryTest.*` covers partial top/bottom glyphs and outline offsets, fully scrolled-out/zero-area quads, nested clips, unchanged text anchors, and DPI 1.5/2 framebuffer-space clipping with atlas UV preservation. Also inspect a real scrolling multiline panel on available D3D12/Vulkan backends; CPU geometry tests do not establish native Metal output.

## Complete feature inventory

Check these categories when assessing coverage: lifecycle/window modes/time; scene hierarchy/components/cameras/lights/picking; input/actions/events/text/gamepad; localization; resources/runtime paths; procedural/custom/model loading; glTF/GLB/OBJ/FBX; textures/HDR/EXR/KTX2/Basis/environment IBL; Slang shader assets/reflection/materials/hot reload; RHI; RenderGraph; forward/Forward+/deferred; render textures; compute; instancing; culling; transparency; shadows; post processing; refraction/scattering; particles; animation/skinning; physics/character control; audio; terrain; ToolUI; overlay/retained runtime UI; serialization; performance/profiling; multithreaded rendering; screenshots/smoke tests; packaging/external-game assets.

## Documentation synchronization checklist

When changing any file under `engine/include`, `engine/src`, or `engine/shaders`:

1. Decide whether the public capability, architecture, feature inventory, example choice, build command, limitation, or validation advice changed.
2. Update the relevant reference in `.agents/skills/leisure-engine/` and its `SKILL.md` routing/description when necessary.
3. Update `Readme.md`, relevant `docs/` material or ADR, example, and CMake/test registration as applicable.
4. State in the final handoff which skill files changed, or explicitly state that they were reviewed and remained accurate.

- Shared example `--perf-report` also opts into 50ms sparse platform-event diagnostics; ordinary example options preserve the caller/default threshold. Validate normal/hidden Update, presentation failure and pause ordering, per-invocation cached scope publication, default-disabled/runtime-level logging and monotonic/UTC independence. Do not infer no long stalls from a short run or log absence with a higher runtime severity. See `docs/PLATFORM_EVENT_DIAGNOSTICS.md`.
- Minimize immediately after staging the final burst exposure, leave the surface inactive past the normal application timeout, and restore. Verify completion and one-shot review. Exercise path spelling aliases. On Windows rejected worker submissions must fail their ticket.
- When changing the Win32 Vulkan alpha bridge, compare the private trace `vulkan.present_timing` for copy submission, native WSI, and queuing versus `vulkan.windows_alpha.upload` for actual D3D11/DirectComposition work. Trace upload throughput and frame times separately. Verify the first visible image, ordinary frames, resize, resume, near-camera optical captures and shutdown. Private desktop numbers can be affected by graphics scheduling and do not establish foreground results.
