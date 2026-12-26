# Native builds and tests

[Leisure Engine](../Readme.md) · [Native requirements](#native-requirements) · [Build](#build) · [Editor Preview](#editor-preview)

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
