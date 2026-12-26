# Build the WebGPU RHI and examples

[Leisure Engine](../Readme.md) · [Set up the toolchain](#set-up-the-toolchain) · [Build the engine only](#build-the-engine-only) · [Build and run the examples](#build-and-run-the-examples) · [Publish the Release examples to GitHub Pages](#publish-the-release-examples-to-github-pages) · [Run the full Bonsai scene](#run-the-full-bonsai-scene) · [Use a discrete GPU on Windows](#use-a-discrete-gpu-on-windows) · [Run the WebGPU tests](#run-the-webgpu-tests)

Emscripten builds the same C++ examples for WebAssembly. Its CMake toolchain
selects `WEBGPU` automatically. The repository includes the
[Emdawnwebgpu port](https://github.com/cgdog/leisure_engine/blob/main/third_party/emdawnwebgpu/LEISURE.md). The host runs Slang
to generate WGSL and reflection data. A Web build needs neither a native
Dawn library nor a Vulkan SDK.

To edit the port's `webgpu.cpp` in VS Code, run `CMake: Configure` with
CMake Tools as the C/C++ configuration provider. The top-level project exposes
`leisure_emdawnwebgpu_check` for indexing and optional compilation. Native
presets need no Emscripten installation for this check. Web builds use the SDK.
The check is excluded from the default build and never linked into an app.

## Set up the toolchain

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

## Build the engine only

Skip this step if you want runnable examples. The example targets build the
engine and shaders as dependencies.

```sh
emcmake cmake -S . -B build/web-rhi -G Ninja -DCMAKE_BUILD_TYPE=Release -DLEISURE_BUILD_EXAMPLES=OFF
cmake --build build/web-rhi --target leisure_engine leisure_web_shaders_engine -j 6
```

The WebGPU RHI is part of `build/web-rhi/lib/libleisure_engine.a`. The shader
target writes WGSL and JSON reflection to `build/web-rhi/web-assets/engine/`.
An executable target supplies the final Wasm link and HTML page.

## Build and run the examples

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

## Publish the Release examples to GitHub Pages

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

## Run the full Bonsai scene

The two 3DGS examples have independent executables and pages.

| Example | Scene | Web build |
| --- | --- | --- |
| [Synthetic test](http://127.0.0.1:8000/gaussian_splatting_synthetic.html) | Two overlapping red and blue Gaussians | Always included with examples |
| [Bonsai](http://127.0.0.1:8000/gaussian_splatting_bonsai.html) | 677,588 Gaussians from Mip-NeRF 360 | Enabled by `LEISURE_WEB_BONSAI_FILE` |

To build both pages in the same catalog, run the following from the repository
root. Skip the download if you already have the PLY. Only the Bonsai page
preloads the large model. Review the
[asset terms](../examples/gaussian_splatting/README.md#数据来源与再分发)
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

## Use a discrete GPU on Windows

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

## Run the WebGPU tests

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
See the [WebGPU guide](WEBGPU_RHI_INTEGRATION_PLAN_ZH.md)
for architecture, individual tests and browser limitations.
