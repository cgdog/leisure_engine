# Development and validation

## Build

```sh
cmake --preset Default
cmake --build --preset Default
```

`Default` selects Metal on macOS and Vulkan on Windows and Linux. D3D12 is
rejected during configuration until its backend is implemented.
Use the paired `Default-debug` and `Default-release` configure/build presets
when the configuration must be explicit; they use separate build directories.
Use an explicit `LEISURE_RHI_BACKEND` configuration only for backend-specific
validation.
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
- Public RHI changes require Windows/Linux Vulkan and macOS Vulkan/Metal build
  coverage; backend-native headers must not be parsed on unsupported platforms.
  Queue/timeline or swapchain changes also require token ownership and window
  conformance coverage.
- Visual feature: build/run its example with fixed-frame options and compare artifacts using `tools/example_smoke_runner.py` and `tools/screenshot_diff.py`.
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
