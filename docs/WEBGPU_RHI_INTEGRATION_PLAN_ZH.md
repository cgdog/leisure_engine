# Leisure Engine WebGPU RHI 接入与本地验证

> 浏览器构建和本地示例已实现。第 5 节保留后续发布建议，当前工程不自动部署站点。

## 1. 运行方式

同一份示例 C++ 源码由不同工具链生成原生程序和浏览器页面。引擎共用 `Engine → Scene → RenderGraph → RHI`，包括 3DGS 的 PLY 读取、投影、球谐求值、GPU 稳定排序和光栅化。无需另外编写脚本版渲染器。

| 构建目标 | 示例选择后端的方式 |
| --- | --- |
| Windows 原生 | 同一原生程序用 `--graphics-backend=d3d12` 或 `vulkan`。 |
| macOS 原生 | 同一原生程序用 `--graphics-backend=metal` 或 `vulkan`。 |
| Linux 原生 | 使用 Vulkan。 |
| 浏览器 | Emscripten 编译同一份 C++ 示例源码，产出 HTML、JS、WASM 和需要的资源。Web 构建默认选择 `RHIBackend::WebGPU`。 |

[平台后端选择](../cmake/LeisureRHIBackends.cmake)决定可编译的后端集合。[示例参数](../examples/common/example_runtime_options.h)设置 `EngineConfig::graphics_backend`。浏览器构建默认 WebGPU，原生程序继续使用所在平台支持的后端。切换原生与网页需要分别构建。

## 2. 工具链与代码边界

- **Emscripten** 编译 C++20 到 Wasm，产生 JS 加载器。少量 JS 处理 Canvas、浏览器事件、启动参数、状态提示和帧调度。游戏逻辑继续使用 C++。[Emscripten WebGPU 接入](https://emscripten.org/docs/porting/multimedia_and_graphics/WebGPU-support.html)
- **Emdawnwebgpu** 是这份实现选择的 C/C++ WebGPU 绑定。编译和链接通过 `--use-port` 使用[仓库内的 port 和许可证](../third_party/emdawnwebgpu/LEISURE.md)，最终调用浏览器的 WebGPU API。[本地 port 文档](https://github.com/google/dawn/blob/main/src/emdawnwebgpu/pkg/README.md#latest-without-automatic-downloading-local-port-from-dawn-release)
- **Dawn Native** 无需链接进浏览器版。以后若希望桌面程序也能直接选择 WebGPU，可独立评估 Dawn Native 或其他原生实现。[Dawn 架构](https://github.com/google/dawn/blob/main/docs/dawn/overview.md)
- **Python** 在开发机运行着色器工具、本地静态服务和可选的自动化测试。浏览器无需安装 Python。Web 构建依赖主机端 `slangc`，不将原生 Slang 运行库打入 Wasm。

| 改动落点 | 职责 |
| --- | --- |
| [RHI 工厂](../engine/src/rhi/rhi_factory.cpp) | 各后端声明构造函数表，设备、交换链、资源、IBL 和上传工单通过同一选择逻辑分派。资源构造失败返回空指针。Vulkan 也直接返回公共 IBL 结果。 |
| [Web 平台窗口](../engine/src/core/platform/web/web_window.cpp) 和 [Engine](../engine/src/core/engine.cpp) | Emscripten GLFW 维护输入、可见性、CSS 尺寸与 DPR。JSPI 在等待下一帧或 GPU Future 时让出浏览器主线程，保留原有 `Engine::Run(Application&)` 生命周期。 |
| [WebGPU 后端](../engine/src/rhi/backend/webgpu/) | 设备与呈现、资源与读回、管线与绑定、命令录制、IBL 烘焙分别实现。WebGPU 原生类型仅供后端和私有 ToolUI 桥使用。 |
| [着色器编译](../cmake/LeisureWebShaders.cmake) 和 [加载](../engine/src/render/web_shader_artifact.cpp) | 通过 [Slang 构建工具](../tools/compile_web_shader.py) 生成 WGSL 和归一化反射。共享 Renderer 按布局建管线，内建顶点索引生成几何的 shader 无需绑定顶点缓冲。 |
| [资源表](../cmake/LeisureExampleAssets.cmake) 和 [Web 配置](../cmake/LeisureWeb.cmake) | 桌面和浏览器共享资源路径。每个独立页面只挂载该目标声明的资源包。保留 `engine://`、`game://`，分别对应虚拟文件系统下的 `/resources/engine` 和 `/resources/game`。 |
| [示例导航和启动模板](../examples/web/) | CMake 从可执行目标生成本地目录，HTML shell 将重复的 `arg` 查询参数传入原有 C++ 入口。 |

## 3. 实现要点与扩展限制

### 帧、队列与资源

1. `Device` 查询适配器实际限制，按支持情况申请浮点过滤、BC、ETC2 和 ASTC。Graphics 队列统一处理渲染、计算和复制。帧槽用提交序号和 `OnSubmittedWorkDone` 驱动时间线 fence。日常轮询为零超时，确需等待时才通过 JSPI 挂起。不要在浏览器主线程忙等。
2. 帧槽可用后再取得当前 Canvas 纹理。交换链使用浏览器首选的 RGBA8/BGRA8 UNORM 与兼容 sRGB view，提交后释放本帧引用。浏览器负责合成，逻辑槽位不缓存实际 Canvas 纹理。读取画面时先编码复制，再异步映射 staging buffer。详见[坐标和呈现约定](RENDERING_COORDINATE_CONVENTIONS.md)。
3. RenderGraph 保留资源用途和子资源状态。WebGPU 按 pass 和 dispatch 的使用范围自动同步。纹理缩放复用完整创建描述，成功后才替换资源，旧分配随帧槽退休。CPU 上传优先用四字节对齐的 `WriteBuffer`，非对齐局部写入需要保留首尾字节，可能引入读回等待。
4. 纹理和采样器沿用逻辑组合绑定。在 Web 的 group 0，槽位 `n` 对应物理槽位 `2n`，组合采样器使用 `2n+1`。group 1 的 binding 0 是动态 uniform，按设备对齐要求打包瞬态参数，每个命令缓冲复用上传页。只读深度使用不可过滤纹理和非过滤采样器。新增着色器须核对反射的维度、可见性、矩阵布局及参数偏移。
5. 3DGS 的 `histogram` 和 `scatter` 使用可生成 WGSL 的原子操作。投影参数通过上述 uniform 传递。WebGPU IBL 在同一队列依次烘焙环境立方体、漫反射、预过滤和 BRDF LUT。无需通过脚本重写算法。[3DGS 实现](3DGS_IMPLEMENTATION_ZH.md)

### 当前边界

- Web 版要求浏览器同时支持 WebGPU 和 WebAssembly JSPI，使用 localhost、回环地址或 HTTPS。浏览器控制刷新、全屏和窗口策略。设备丢失后应重新载入页面，未实现自动重建设备。
- 当前使用单线程。Jolt 可在主线程运行，`multithreaded_rendering` 显示串行回退。WebGPU 后端暂未提供 secondary command buffer、时间戳查询、显存预算或直接线框光栅化。`primitives` 在缺少线框能力时生成线段索引。浏览器不支持边框色采样，边界模式回退为 ClampToEdge。
- ToolUI 复用 ImGui 控件，支持 `"-DLEISURE_WEB_FONT_FILE=<本地 TTF>"`。未配置时使用默认字体，可能缺少中文字形。浏览器可能需用户交互后才播放音频。存档写入页面内 MEMFS，刷新后不会保留。
- Web 仅打包 `main` 默认着色器变体。额外入口或 defines 需先扩展编译清单和加载器。新增示例保持现有 C++ 入口，在资源表中列出所需资产及目标，验证从全新浏览器页启动，避免依赖其他示例预载的文件。

## 4. 验证与构建入口

### 本地 Web 构建

本机验证环境为 Emscripten 7.0.5、Emdawnwebgpu v20261105.214757、Slang 2026.23.1、CMake 4.4、Ninja 1.13 和 Chrome 159。先激活已安装的 Emscripten SDK，确保主机 Python 和 `slangc` 在 PATH 内，也可传入 `"-DLEISURE_SLANGC_EXECUTABLE=<绝对路径>"`。仅构建引擎库和 WGSL 可参考 [Readme](../Readme.md#build-the-engine-only)。在仓库根目录执行以下命令。

```sh
emcmake cmake -S . -B build/web -G Ninja -DCMAKE_BUILD_TYPE=Release -DLEISURE_BUILD_EXAMPLES=ON -DLEISURE_BUILD_TESTS=ON -DLEISURE_ENABLE_DISPLAY_SMOKE_TESTS=ON -DLEISURE_DISPLAY_SMOKE_EXAMPLES=all
cmake --build build/web -j 6
python -m http.server 8000 --bind 127.0.0.1 --directory build/web/bin
```

打开[本地目录](http://127.0.0.1:8000/)、[基础图元](http://127.0.0.1:8000/primitives.html)、[3DGS 合成测试](http://127.0.0.1:8000/gaussian_splatting_synthetic.html)或 [RHI 测试页](http://127.0.0.1:8000/leisure_rhi_conformance_tests.html)。单独调试可只构建 `cmake --build build/web --target primitives gaussian_splatting_synthetic`，此时目录仍列出未构建的其他目标。不要使用 `file://`。

**3DGS 合成测试**　`gaussian_splatting_synthetic` 内建红蓝两个高斯点，不依赖外部数据。可直接打开[两点 PLY](http://127.0.0.1:8000/gaussian_splatting_synthetic.html?arg=--asset=game://gaussian_splatting/two_gaussians.ply)或[离屏后处理](http://127.0.0.1:8000/gaussian_splatting_synthetic.html?arg=--offscreen&arg=--post)。

**3DGS Bonsai**　在同一个构建目录指定本地 PLY，CMake 会单独添加 `gaussian_splatting_bonsai`。没有文件时，可用 `python tools/fetch_gaussian_bonsai.py --output artifacts/3dgs/bonsai.ply` 手动准备。

```sh
emcmake cmake -S . -B build/web -G Ninja -DCMAKE_BUILD_TYPE=Release -DLEISURE_BUILD_EXAMPLES=ON "-DLEISURE_WEB_BONSAI_FILE=artifacts/3dgs/bonsai.ply"
cmake --build build/web --target gaussian_splatting_synthetic gaussian_splatting_bonsai -j 6
```

沿用上面的本地服务，刷新目录页并搜索 `3DGS`，或直接打开 [Bonsai 页面](http://127.0.0.1:8000/gaussian_splatting_bonsai.html)。两个页面有各自的资源包，只有 Bonsai 页面会加载大模型。本地 Bonsai 含 677,588 个高斯，PLY 约 160 MiB，打包后整份载入内存，需设备支持足够大的 storage binding。默认构建不会下载或分发该数据。[数据来源与再分发](../examples/gaussian_splatting/README.md#数据来源与再分发)

### 选择 GPU

`EngineConfig` 和 `RHIDeviceConfig` 默认采用 `HighPerformance`。WebGPU 将 `powerPreference: "high-performance"` 传给浏览器。Windows 上的 Chromium 可能忽略网页请求并沿用浏览器进程选中的 GPU。可按 [Readme 的启动命令](../Readme.md#use-a-discrete-gpu-on-windows) 使用独立的高性能 Chrome 实例。控制台的 `RHI device` 记录实际返回的设备信息，部分浏览器只提供厂商和架构。

Windows 的自动化测试默认给独立 Chromium 进程添加 `--force-high-performance-gpu`。测试报告分别记录启动开关、网页的 `power_preference` 和实际的 `adapter`。用 `--arg=--gpu-preference=default` 测试平台默认选择，或用 `--arg=--gpu-preference=minimum-power` 请求低功耗。两种模式都会省去高性能启动开关。

### 浏览器测试

自动化脚本自带回环 HTTP 服务。安装 Playwright 与 Pillow 后使用本机 Chrome 或 Edge。若未安装浏览器，可执行 `python -m playwright install chromium`。测试虚拟环境可在配置时用 `"-DLEISURE_WEB_TEST_PYTHON=<python 路径>"` 指定。

```sh
python -m pip install playwright Pillow
ctest --test-dir build/web -L webgpu --output-on-failure
python tools/test_web_examples.py --examples primitives gaussian_splatting_synthetic --frames 20 --dpr 1.5
python tools/test_web_examples.py --examples gaussian_splatting_synthetic --arg=--no-ui --arg=--proxy
```

CTest 将报告、日志和截图写到 `build/web/test_artifacts/web_rhi/` 和 `build/web/test_artifacts/web_examples/`。直接运行脚本默认检查已构建的示例，输出到 `artifacts/web-smoke/`。检查项包括资源请求、未捕获错误、实际 Canvas 取图和队列提交、多帧完成及截图色差。纯文本 `events` 使用事件日志验收。硬件测试拒绝软件回退，另加 `--swiftshader` 可单测软件适配器。多帧冒烟测试不能替代视觉基线和交互验证。

比较性能时，固定场景、适配器、浏览器模式、分辨率和 DPR。以下命令使用上面单独构建的 Bonsai 版本。

```sh
python tools/test_web_examples.py --examples gaussian_splatting_bonsai --arg=--no-ui --width 1200 --height 800 --frames 70 --output artifacts/web-bonsai
```

报告的 `first_submit_ms` 从页面导航计到第一次取得 Canvas 纹理后提交命令。请求超过 10 帧时，`submits_per_second` 从第 10 次提交开始计时，上面的命令测量 60 个提交间隔。该值包含浏览器调度和队列等待，不能直接换算成 GPU 耗时或屏幕显示帧率。

### 原生回归

现有原生命令在对应平台执行。先在 Windows 上用同一构建分别运行 D3D12、Vulkan 的 `primitives` 与 3DGS 合成场景，再在 macOS 上验证 Metal 和 Vulkan，Linux 做 Vulkan 构建与基础用例。记录实测状态。仓库已有 Windows 上的 3DGS D3D12/Vulkan 对照结果，Metal 的 3DGS 运行仍需补测。 [现有 preset](../CMakePresets.json) · [3DGS 验证记录](3DGS_IMPLEMENTATION_ZH.md#已验证与待验证)

```powershell
cmake --preset dev-windows-d3d12
cmake --build --preset dev-windows-d3d12 --target primitives gaussian_splatting_synthetic gaussian_splatting_bonsai leisure_rhi_conformance_tests leisure_frame_scheduler_tests leisure_render_graph_tests leisure_shader_reflection_tests leisure_gaussian_tests leisure_gaussian_gpu_tests
ctest --test-dir build/presets/dev-windows-d3d12 -C Debug --output-on-failure -R 'rhi_conformance|frame_scheduler|render_graph|shader_reflection|gaussian'
.\build\presets\dev-windows-d3d12\bin\Debug\gaussian_splatting_synthetic.exe --graphics-backend=d3d12 --no-ui
.\build\presets\dev-windows-d3d12\bin\Debug\gaussian_splatting_synthetic.exe --graphics-backend=vulkan --no-ui
```

macOS 使用 `cmake --preset dev-macos-arm64`、`cmake --build --preset dev-macos-arm64` 和 `ctest --preset test-macos-arm64`。现有 Gaussian GPU 数值用例实例化的是 D3D12/Vulkan，另用 Metal 原生示例核对截图、深度和交互。 [现有 GPU 测试注册](../engine/tests/gaussian_gpu_tests.cpp#L303)

### 本次本地验证记录

| 范围 | Windows Release 实测 |
| --- | --- |
| 示例目录 | 配置 Bonsai 后，Chrome 159 使用 NVIDIA Blackwell 通过 36 个示例，35 个检查 Canvas 提交和截图，`events` 检查事件输出。合成版和 Bonsai 分别校验每次绘制的高斯数量为 2 和 677,588。未提供外部模型时，Web 目录和自动化测试包含 35 个示例。 |
| RHI | WebGPU 离屏用例 21 项通过。时间戳查询、二级命令缓冲两项按能力跳过。 |
| 3DGS | 验证合成数据、两点 PLY、离屏后处理和本地 Bonsai。相同默认相机、1200×800、关闭 UI 时，Bonsai 与 D3D12、Vulkan 截图相比，RGB 各通道的平均绝对误差均小于 1 个 8 位色阶。 |
| 大场景性能 | 同一台机器、无头 Chrome、1200×800、关闭 UI，677,588 点 Bonsai 预热后在 Intel Xe-LPG 上约 14 次提交/秒，在 NVIDIA Blackwell 上约 203 次提交/秒。该数据只作为同机回归参考。普通目录保留轻量默认场景。 |
| 原生回归 | Windows 的 RHI、渲染图、帧调度、着色器、渲染纹理、Gaussian 和示例参数相关 10 个 CTest 目标通过。另核对了 D3D12 与 Vulkan 的运行时 HUD 截图。macOS Metal 和 Linux Vulkan 尚未实机验证。 |

### 共用验收用例

| 用例 | 通过标准 |
| --- | --- |
| RHI conformance | 复用现有用例语义，在浏览器测试宿主执行并等待异步结果。必须覆盖设备、缓冲和纹理上传/读回、bind group、uniform、graphics/compute、深度和帧资源退休。可选能力只按报告的 capability 跳过。 |
| 3DGS 数值 | 复用现有 CPU/GPU 投影、SH 和排序参考值。覆盖相同深度和 255/256/257 点边界，并验证大于一个扫描分块的用例。 |
| 视觉对照 | 原生与 Web 使用同一资产、相机、实际 framebuffer 尺寸、颜色模式和固定时间步，关闭动态 UI。先用非对称标记和两枚重叠高斯识别 UV、矩阵、深度、混合或 sRGB 错误，再建立可审阅的截图容差。 |
| 浏览器生命周期 | 覆盖首次加载、重载、尺寸/DPR 变化、后台页面恢复、慢帧槽、快速退出和设备丢失。确认无主线程卡死、无过期回调访问、无未处理 GPU 验证错误。 |
| 发布包 | 从干净浏览器会话打开 HTTPS 示例，检查首屏资源、错误状态、相机交互和源码入口。验收首页和示例深层链接。记录实际设备 feature/limit、资产体积、首帧时间和基本帧率。 |

测试入口可参考 [RHI 验收计划](RHI_CONFORMANCE_TEST_PLAN.md)、[Gaussian GPU 用例](../engine/tests/gaussian_gpu_tests.cpp) 和 [示例固定帧测试](EXAMPLE_SMOKE_TESTING.md)。上表列的是后续回归及发布验收范围，未实测的平台和线上发布需单独验证。

## 5. Web examples 的组织与部署

### 目录和永久链接

仓库在 `examples/` 保存各平台共用的 C++ 源码，在 `examples/web/` 保存目录和启动模板。当前本地输出采用 `build/web/bin/<目标名>.html`。今后发布时可将已验证的示例整理到独立的 `build/web/site/`，同时把目录页的链接改成下述永久路径。GitHub Pages 和国内镜像使用同一次构建的发布目录。

```text
build/web/site/                         # 部署根目录
├── index.html                          # 示例目录、操作说明、源码链接
└── examples/
    ├── primitives/
    │   ├── index.html
    │   ├── primitives.js
    │   ├── primitives.wasm
    │   └── primitives.data
    ├── gaussian-splatting-synthetic/
    │   ├── index.html
    │   ├── gaussian_splatting_synthetic.js
    │   ├── gaussian_splatting_synthetic.wasm
    │   └── gaussian_splatting_synthetic.data
    └── gaussian-splatting-bonsai/       # 仅在允许分发模型时发布
        ├── index.html
        ├── gaussian_splatting_bonsai.js
        ├── gaussian_splatting_bonsai.wasm
        ├── gaussian_splatting_bonsai.data
        └── assets/                     # 可选，存放发布许可明确的按需资产
```

- 首页列出已发布的示例、启动链接和对应的源码路径。每个示例用稳定目录链接，例如 `https://<owner>.github.io/leisure_engine/examples/gaussian-splatting-synthetic/`。3DGS 默认加载小型场景，较大模型由用户主动选择后下载。 [GitHub Pages 项目站点地址](https://docs.github.com/en/pages/getting-started-with-github-pages/what-is-github-pages)
- 项目站点通常带 `/<仓库名>/` 前缀。首页用 `./examples/gaussian-splatting-synthetic/`，示例页用 `./gaussian_splatting_synthetic.js` 和 `./assets/...`。将 Emscripten 生成的 JS、WASM、可选 `.data` 及其他运行时文件按原文件名一起复制。如覆盖 `Module.locateFile`，以示例页面或加载器的 URL 为基准，保留仓库名前缀。HTML、JS、WASM 与 `.data` 应作为同一版本发布。 [Emscripten 资源定位](https://emscripten.org/docs/api_reference/module.html#Module.locateFile)
- 优先从同一站点提供首屏依赖。大型且允许分发的模型可放到对象存储，跨域加载时检查实际响应的 CORS 配置和目标地区下载表现。资产预算同时检查模型和 `.data`，因为预载内容会计入 `.data`。GitHub Pages 已发布站点上限为 1 GB，每月带宽软限制为 100 GB。现有 Bonsai 继续作为按需验证资产，分发按上文的数据来源说明处理。 [GitHub Pages 用量限制](https://docs.github.com/en/pages/getting-started-with-github-pages/github-pages-limits)

### GitHub Pages 首发流程

1. 在 GitHub 仓库打开 **Settings → Pages → Build and deployment → Source**，选择 **GitHub Actions**。工作流可放在拟新增的 `.github/workflows/deploy-web-examples.yml`，由默认分支推送或 `workflow_dispatch` 触发。PR 可运行同一构建与测试流程。发布 job 仅由允许发布的默认分支触发。 [设置发布来源](https://docs.github.com/en/pages/getting-started-with-github-pages/configuring-a-publishing-source-for-your-github-pages-site)
2. 构建 job 准备固定版本的 Emscripten、主机 `slangc` 和本地 Emdawnwebgpu port，使用第 4 节的 Web 构建命令。在有可用 WebGPU adapter 的环境运行浏览器验收，再将公开示例的运行文件整理到 `build/web/site/`，以此目录的 `index.html` 作为归档顶层入口。将测试报告与浏览器 conformance 页作为独立 CI 产物，公开站点只含示例。 [创建 Pages 站点](https://docs.github.com/en/pages/getting-started-with-github-pages/creating-a-github-pages-site)
3. 构建 job 使用 `contents: read` 检出源码，用 `actions/configure-pages@v5` 配置 Pages，再用 `actions/upload-pages-artifact@v4` 上传 `path: build/web/site`。部署 job 依赖构建 job，使用 `github-pages` 环境，授予 `pages: write`、`id-token: write`，再调用 `actions/deploy-pages@v4`。首次成功后用部署 job 返回的 `page_url` 验证访问，再把示例入口写入项目 README。 [GitHub 官方部署工作流](https://docs.github.com/en/pages/getting-started-with-github-pages/using-custom-workflows-with-github-pages) · [官方 Actions 示例](https://docs.github.com/en/get-started/start-your-journey/deploying-your-website-automatically)
4. 发布前可在本地用 `/<仓库名>/` 路径预览。发布后从一个干净浏览器会话访问首页以及直接分享的 3DGS 链接，刷新子页面，检查 JS、WASM、`.data` 与模型均能加载。确认 `.wasm` 的响应类型为 `application/wasm`。若面向中国大陆观众，用目标用户的网络再测首屏耗时和资源下载。首版按单线程构建，后续启用 WASM pthreads 时将跨源隔离响应头和 `crossOriginIsolated` 加入托管验收。 [Emscripten WASM 部署](https://emscripten.org/docs/compiling/WebAssembly.html) · [Emscripten pthreads](https://emscripten.org/docs/porting/pthreads.html)

### Gitee 与中国大陆镜像

截至 2026-12-14，Gitee 官方帮助中心将 **Gitee Pages 和 Gitee Pages Pro 都标为已下线**。因此可以把 Gitee 用作源码镜像，在仓库简介和 README 中链接实际示例站点。 [Gitee 官方帮助中心](https://gitee.com/help.com/) · [Gitee 官方反馈](https://gitee.com/oschina/git-osc/issues/I9QF16)

| 国内托管选择 | 如何接入同一份发布产物 |
| --- | --- |
| **腾讯云 CloudBase 静态网站托管** | 先在本地或 CI 构建 `build/web/site/`，开通静态网站托管后上传该目录，或使用 `tcb hosting deploy ./build/web/site -e <环境ID>`。需要从 Gitee 自动发布时，可把同一步放进 Gitee Go 流水线。官方快速开始为文件管理列出 50 MB 单文件限制，发布前按选用的上传入口核对 `.wasm` 和 `.data`。 [CloudBase 快速开始](https://docs.cloudbase.net/hosting/quick-start) · [Gitee 流水线部署](https://docs.cloudbase.net/hosting/cli-devops) |
| **阿里云 OSS 静态网站托管** | 将同一发布目录上传到 Bucket，配置 `index.html`，绑定自定义域名并开启 HTTPS。也可只用 OSS 提供按需加载的大型模型。中国内地 Bucket 绑定自定义域名时，按阿里云文档办理域名备案。 [OSS 静态网站部署](https://help.aliyun.com/zh/oos/use-cases/run-oos-to-quickly-deploy-a-static-website-to-oss) · [OSS HTTPS 配置](https://help.aliyun.com/zh/oss/user-guide/access-oss-by-https-protocol) |

建议先用 GitHub Pages 作为公开入口，通过大陆网络的实测决定是否增加镜像。启用镜像时，同步同一提交的 `build/web/site/`，沿用相同的示例路径，并在 README 并列标出访问入口。采用中国内地托管或加速节点时，按选用服务核对域名和 ICP 备案要求。
