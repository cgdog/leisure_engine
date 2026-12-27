# Leisure Engine

Leisure Engine is an experimental C++20 rendering and game-engine project. It
supports D3D12, Vulkan, Metal, and browser WebGPU and uses Slang for shader
authoring and reflection behind backend-neutral public rendering APIs.

## Games Powered by Leisure Engine

- **Leisure Aquarium** — In development, built with Leisure Engine. [Steam store and wishlist](https://store.steampowered.com/app/5215330/Leisure_Aquarium/)

## Quick start

- **Windows** — Install the [native requirements](docs/NATIVE_BUILD.md#native-requirements), then run the commands below from the repository root. The development preset builds the examples and the no-window tests.
- **Browser** — [Try the live WebGPU examples](https://cgdog.github.io/leisure_engine_examples/) in a browser with WebGPU and WebAssembly JSPI over HTTPS or localhost. To run your own build, follow the [WebGPU build guide](docs/WEBGPU_BUILD.md).

```sh
cmake --preset dev-windows-d3d12
cmake --build --preset dev-windows-d3d12
ctest --preset test-windows-d3d12
```

On Windows with MSVC, D3D12 runs without the Vulkan loader. Selecting Vulkan
loads the graphics driver's system `vulkan-1.dll` and checks the required
entry points during device initialization.

## Guides

| Task | Guide |
| --- | --- |
| Check supported systems, backends and APIs | [Engine features](docs/FEATURES.md) |
| Configure Slang, build Release, run tests or compile the editor | [Native builds and tests](docs/NATIVE_BUILD.md) |
| Build WebAssembly, run browser tests or publish to GitHub Pages | [WebGPU builds](docs/WEBGPU_BUILD.md) |
| Link a game, stage resources or create a distribution | [Game integration and packaging](docs/GAME_INTEGRATION.md) |
| Run a sample or load a 3D Gaussian scene | [Examples and 3DGS](docs/EXAMPLES.md) |
| Draw a HUD, build interactive panels or configure fonts | [Tool UI and runtime overlays](docs/UI_GUIDE.md) |
| Use compute, RenderGraph, post processing or shadows | [Rendering and compute](docs/RENDERING_GUIDE.md) |
| Animate models, simulate physics, batch instances or profile frames | [Runtime systems](docs/RUNTIME_SYSTEMS.md) |
| Find source files and check current limitations | [Project layout and limitations](docs/PROJECT_LAYOUT.md) |
