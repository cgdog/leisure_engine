# Leisure Engine WebGPU RHI 接入方案

> 2026-12-14 · 实施计划。文中标注为拟新增的目录、选项和产物将在对应里程碑落地。

## 1. 交付目标

让同一份 `examples` C++ 源码生成原生程序和可直接打开的网页示例。浏览器版沿用引擎的 `Engine → Scene → RenderGraph → RHI`，首批发布 `primitives` 和 `gaussian_splatting`。网页上的 3DGS 使用引擎自己的 PLY 加载、GPU 投影、稳定排序和光栅化。首版验收包括相机交互、窗口缩放、正常卸载和固定相机画面对照。

| 构建目标 | 示例选择后端的方式 |
| --- | --- |
| Windows 原生 | 同一原生程序用 `--graphics-backend=d3d12` 或 `vulkan`。 |
| macOS 原生 | 同一原生程序用 `--graphics-backend=metal` 或 `vulkan`。 |
| Linux 原生 | 使用 Vulkan。 |
| 浏览器 | Emscripten 编译同一份 C++ 示例源码，产出 HTML、JS、WASM 和需要的资源。Web 构建默认选择 `RHIBackend::WebGPU`。 |

首版以浏览器 WebGPU core 能力、单 GPU 队列、单线程和前向渲染为基线。桌面 ToolUI、Jolt 行走模式、GPU 时间戳、原生截图、后台渲染线程以及其他示例按实际依赖逐步加入 Web 构建。原生后端继续按当前平台构建契约和能力运行。所有目标共用示例场景和更新逻辑，启动与呈现由各自的宿主负责。 [当前平台后端选择](../cmake/LeisureRHIBackends.cmake#L3) · [示例后端参数](../examples/common/example_runtime_options.h#L84)

## 2. 依赖与代码边界

- **Emscripten** 将 C++20 引擎及示例编译成 WASM，并生成 JS 启动代码。HTML 提供 Canvas。手写 JS 可用于加载进度、页内控件和诊断展示。游戏逻辑与渲染继续使用 C++，着色器主要使用 Slang，浏览器端提交 WGSL。 [Emscripten 的 WebGPU 接入文档](https://emscripten.org/docs/porting/multimedia_and_graphics/WebGPU-support.html)
- **Emdawnwebgpu** 是浏览器构建使用的绑定，将 C++ 的 `webgpu.h` 调用转给浏览器 WebGPU API。建议固定 Emscripten 和 Emdawnwebgpu 版本，将 Emdawnwebgpu 本地 port 与许可证放入 `third_party/`，通过 `--use-port=<本地路径>/emdawnwebgpu.port.py` 接入目标的编译和最终链接。仓库离线构建规则要求依赖预先就位。 [本地 port 文档](https://github.com/google/dawn/blob/main/src/emdawnwebgpu/pkg/README.md#latest-without-automatic-downloading-local-port-from-dawn-release) · [仓库构建约定](../AGENTS.md#build-and-run)
- **Dawn Native** 仅在将来需要桌面程序也提供 `--graphics-backend=webgpu` 时考虑。它在本机实现 WebGPU，并将命令映射到 D3D12、Vulkan 或 Metal 等 API。首版 Web 构建接入 Emdawnwebgpu，现有桌面后端沿用其直接调用路径。 [Dawn Native 架构](https://github.com/google/dawn/blob/main/docs/dawn/overview.md)

| 负责层 | 首轮落点 |
| --- | --- |
| 构建 | 根 `CMakeLists.txt`、`cmake/LeisureRHIBackends.cmake`、`cmake/LeisureSlang.cmake`、`cmake/LeisureRuntimeAssets.cmake`、`engine/CMakeLists.txt` 和 `examples/CMakeLists.txt`。 |
| Web 平台宿主 | 在 `engine/src/core/platform/` 内实现 Canvas 窗口和浏览器生命周期。沿用 `IWindow → WindowNativeHandle → RHINativeSurface` 链路，Web 类型细节留在平台层与 RHI 私有实现。 |
| WebGPU RHI | 在公共枚举增加 `RHIBackend::WebGPU`，在现有 RHI 工厂注册后端，新增私有目录 `engine/src/rhi/backend/webgpu/`。在此目录使用 `webgpu.h`。 |
| 示例 | `examples/common/` 集中桌面与 Web 的启动差异，两个初始示例继续各自共享一份 C++ 源码和场景资产。 |

## 3. 分阶段实施

### M0 · 建立 Web 构建和着色器探针

1. 在原生平台判断之前增加 `EMSCRIPTEN` 分支，Web 目标只启用 WebGPU。隔离桌面 GLFW、原生 Slang 运行库、桌面 ToolUI、编辑器、桌面测试及安装打包规则。按需调整物理、音频等模块的源文件和链接依赖。当前 `EngineConfig::enable_*` 只控制运行时初始化，构建依赖仍需由 CMake 处理。用 Web 示例清单逐个接入 `examples/` 的子目标。 [后端选择](../cmake/LeisureRHIBackends.cmake) · [引擎构建](../engine/CMakeLists.txt) · [示例构建入口](../examples/CMakeLists.txt)
2. 复用 `LEISURE_SLANGC_EXECUTABLE` 指向开发机可执行的 `slangc`。为 Web 构建拆出只发现主机工具和离线生成产物的路径，后续 WGSL 和反射写入构建目录。为本地绑定约定拟新增的 `LEISURE_EMDAWNWEBGPU_PORT`，用明确的路径选定 port。记录工具版本和来源，验证工具及依赖准备好后能离线配置和构建。 [Slang 配置](../cmake/LeisureSlang.cmake) · [资源构建 helper](../cmake/LeisureRuntimeAssets.cmake)
3. 复现下面两条现有 shader 阻塞，作为 M3 的输入。在可用 GPU 的浏览器里跑最小设备创建、Canvas 清屏和错误输出，以验证 Web 工具链贯通。

**已观察到的 WGSL 基线**

- 本机 Slang `2026.23.1` 对 8 个 3DGS shader 执行 `-target wgsl -entry main` 后，6 个输出 WGSL。其中 5 个使用 `immediate_address_space`。`project.slang` 的参数块约 256 字节，超过 WebGPU 规范的 64 字节 `maxImmediateSize` 基准。Web 版统一通过显式 uniform 绑定传这类数据。 [投影参数](../engine/shaders/gaussian_splatting/project.slang#L7) · [WebGPU limits](https://www.w3.org/TR/webgpu/#limits)
- `histogram.slang` 的 `InterlockedAdd` 和 `scatter.slang` 的 `InterlockedOr` 报 `E36107`。WGSL 具有 `atomicAdd` 和 `atomicOr`，需要将两个内核改为 Slang 可生成的 WGSL 原子写法，或者只给这两个内核提供 WGSL 变体。使用相同的参数契约和稳定排序算法。着色器输出目前只经过离线生成检查。 [Histogram](../engine/shaders/gaussian_splatting/histogram.slang#L12) · [Scatter](../engine/shaders/gaussian_splatting/scatter.slang#L20) · [Slang WGSL 说明](https://docs.shader-slang.org/en/stable/external/slang/docs/user-guide/a2-03-wgsl-target-specific.html) · [WGSL 原子操作](https://www.w3.org/TR/WGSL/#atomic-builtin-functions)

**退出条件**　独立的 Web 构建能生成并运行清屏页。Canvas 缺失、WebGPU 不可用或设备申请失败能显示明确原因。Windows 原生配置仍能构建。归档使用的工具版本和 shader 探针结果。

### M1 · 接入浏览器生命周期和 Canvas

1. 提供持久的 Web 宿主对象，持有 `Engine`、`Application` 和平台上下文。将现有 `InitializeGraphics` 中同步创建设备的入口与浏览器异步申请 adapter/device 的过程解开，通过后端私有上下文交接已就绪的设备。设备和初始资源就绪后进入运行状态。桌面宿主继续调用 `Engine::Run(Application&)`，Web 宿主由 `requestAnimationFrame` 驱动 `Engine::Tick(Application&)`。用应用启动与销毁钩子收拢示例对象寿命。 [Application](../engine/include/leisure/core/application.h) · [图形初始化](../engine/src/core/engine.cpp#L1480) · [既有宿主先例](MACOS_EXTERNAL_SURFACE_HOST.md)
2. 在窗口工厂接入 Web Canvas。区分 CSS 尺寸和 framebuffer 像素尺寸，按 DPR 更新像素大小，并把指针、滚轮、键盘和失焦事件送入现有输入系统。零尺寸或页面隐藏时暂停绘制，恢复时按当前尺寸重配，并重置或限制首帧时间步长。
3. 在 Engine 帧调度中区分“继续但本次无帧”“正常退出”和“错误”。当前 `WaitForFrameSlot` 会以 `UINT64_MAX` 阻塞等待，Web 必须在取 Canvas 图像和录制之前判断帧槽是否可用。`CreateSyncObjects` 当前从 `GetImageCount()` 决定帧槽数量。首轮可由 Web swapchain 报告一个逻辑槽位，使用固定索引 `0`，每个可呈现帧都重新取得 Canvas 纹理。忙时保留会话并让出浏览器事件循环。同步审查 resize、首次呈现、读回和退出路径中的阻塞等待。 [帧槽等待](../engine/src/core/engine.cpp#L424) · [帧槽分配](../engine/src/core/engine.cpp#L1705)
4. resize 在帧边界生效，停止或重配期间禁止新帧使用上一代资源。退出先停止调度，再异步等待已提交的 GPU 工作，最后执行一次应用清理和引擎销毁。设备丢失进入失败状态，停止帧循环并给出重试或刷新入口。异步回调通过安全的会话上下文或代次校验丢弃过期结果。

**退出条件**　用清屏探针验证尺寸、DPR 变化、零尺寸恢复和页面前后台切换。用帧调度测试模拟繁忙帧槽，确认调度能继续且页面能响应输入。应用启动和清理回调各执行一次，已退出会话的回调不会触碰新会话。

### M2 · 打通首版 RHI 和图形示例

给 `RHIShaderArtifact` 增加 `WGSL` 目标。离线产物包含 WGSL 和归一化反射，标明目标、stage、entry point、编译器版本、defines、源及依赖身份。缓存键区分变体。反射记录实际绑定、可见阶段、uniform 和结构体布局，明确瞬态数据的逻辑字段如何映射到这份 WGSL 的物理绑定与偏移。将运行时 Slang 路径与 Web 路径分开编译。WASM 从离线产物加载，错误报告包含 shader 名称、entry point 及缺失项。先覆盖 `primitives` 和 Renderer 启动依赖的 `error.leshader`、fullscreen、present 及 depth snapshot。为这个最小集合准备所需的 uniform 变体，3DGS shader 在 M3 加入。 [Shader artifact 契约](../engine/include/leisure/rhi/rhi_shader.h) · [Renderer 启动](../engine/src/render/renderer_impl.cpp#L1936) · [现有离线清单](SHADER_ARTIFACT_MANIFEST.md)

| 实现项 | 接入规则与最小测试 |
| --- | --- |
| 设备、队列和 fence | 查询 adapter 与 device 的实际 feature/limit。首版由 Graphics 队列承担 graphics、compute、copy，能力字段反映支持情况。用已成功提交的序号与 `onSubmittedWorkDone` 推进完成水位。队列顺序可满足已提交的依赖，其他等待按契约延期或报错。失败或设备丢失时结束该会话，保留真实完成状态。验证在途资源和帧槽仅在对应完成后退休。 |
| Buffer、texture 和 sampler | 显式映射引擎格式和用途，区分上传、GPU 使用和读回。测试从 GPU 缓冲区复制到 staging，提交后异步 `mapAsync`，等待映射成功再比较数据。Web 读回调用者通过异步路径收结果。Renderer 启动会建二维纹理、fallback cubemap 和内置管线，将这些依赖与示例一起纳入最小资源集。验证非对称纹理、颜色附件和深度。 |
| Pipeline、bind group 和瞬态数据 | 使用离线反射生成布局，将逻辑 `CombinedImageSampler` 映射到独立的 texture/sampler binding。按现有 RHI 写入语义收集描述，再生成 WebGPU bind group。`SetTransientShaderData` 使用按 `minUniformBufferOffsetAlignment` 对齐的帧内 uniform 缓冲与动态偏移。验证相邻 draw/dispatch 参数隔离、不同纹理/采样器编号和非对称矩阵。 |
| RenderGraph 与 pass | 保留逻辑资源状态，按 WebGPU usage scope 和编码规则安排 render/compute/copy 边界。验证 compute 写入后由后续 pass 和顶点阶段读取、同一资源按用途转场，以及只读深度。对 `depthReadOnly` 的 WebGPU 附件省略对应的 depth load/store 参数，保留深度比较。 |
| Swapchain 与呈现 | 每帧在可用槽位取得 Canvas 当前纹理，按现有 acquire、submit、present token 契约跟踪所有权，提交后由浏览器合成。Canvas 图像的使用限于其有效帧，失败路径也要释放逻辑 token。用首选 Canvas 格式与兼容 sRGB view 对齐引擎的单次显示编码规则。验证 resize 后首帧、非对称图案、线性颜色和深度遮挡。 |

入口集中在 [RHI 工厂](../engine/src/rhi/rhi_factory.cpp)、[公共 RHI 契约](ARCHITECTURE_DECISIONS/0004-rhi-backend-contract.md) 和 [呈现色彩约定](RENDERING_COORDINATE_CONVENTIONS.md#6-呈现色彩空间与帧节奏)。 [WebGPU render pass 规范](https://www.w3.org/TR/webgpu/#render-pass-depth-stencil-attachments)

为 Web 提供显式虚拟运行时根，绕过 `RuntimePaths::Discover()` 对原生可执行文件的查找。将首批 shader 和小资产预载到 `/resources/engine`、`/resources/game`，继续使用现有 `engine://`、`game://` URI，缓存与日志使用可写虚拟目录。大资产在页面启动后异步下载，完成后放入虚拟文件系统，再调用现有加载器。二进制和资源清单随同一构建发布。 [RuntimePaths](../engine/src/core/runtime_paths.cpp#L107) · [Emscripten 文件打包](https://emscripten.org/docs/porting/files/packaging_files.html)

增加拟新增的浏览器测试目标 `leisure_webgpu_conformance`，由 Web 配置下的 `LEISURE_BUILD_TESTS=ON` 启用。测试页面以异步方式执行，用结构化结果记录通过、失败、按 capability 跳过、测试环境无可用设备四种情况。现有原生测试可执行程序继续由原生配置构建。

**退出条件**　浏览器中通过 RHI 绘制三角形，再跑通现有 `primitives`。在测试页复跑 M1 的帧槽和生命周期用例，验证真实提交、compute 写入及异步读回。当前轮需打包的内置 shader 均已生成离线反射，并在浏览器成功创建 pipeline。

### M3 · 复用 3DGS 示例并发布网页

1. 扩展 M2 的离线产物清单，完成 M0 的 3DGS uniform 和两个原子内核适配。在真实浏览器验证 shader module 和 pipeline 创建，收集 GPU 验证错误。保持 3DGS 的 GPU 投影、八轮稳定 radix 排序、预乘混合及颜色转换。合成场景也会初始化完整的 Gaussian 管线。检查 device 的 256 线程工作组、顶点 storage buffer、`maxStorageBufferBindingSize` 等限制，沿用工程已有的分块和每视图预算。 [Gaussian 管线初始化](../engine/src/render/gaussian_splat_renderer.cpp#L83) · [每视图预算](../engine/src/render/gaussian_splat_renderer.cpp#L321) · [3DGS 实现契约](3DGS_IMPLEMENTATION_ZH.md)
2. 将 `gaussian_splatting.cpp` 中相机、后处理和回调捕获的状态交给持久 `Application`。场景构建、输入与更新供两个宿主共用，参数通过同一配置解释。Web 初始使用 `--synthetic` 等价配置，随后验证 `two_gaussians.ply`，再将有明确分发许可的小型真实场景设为发布页默认资产。首屏资产预算按实测定。现有 Bonsai 有 677,588 个高斯，下载体积约 160 MiB，原始场景的数据权利需按仓库说明核对。 [示例入口](../examples/gaussian_splatting/gaussian_splatting.cpp#L88) · [Bonsai 数据与再分发](../examples/gaussian_splatting/README.md#数据来源与再分发)
3. 按[第 5 节的静态站点结构](#5-web-examples-的组织与部署)发布示例，提供相机操作、重置视角、加载进度和设备/资产失败信息。将两个网页示例与其源码入口连接起来。构建和验证说明记录实际测过的浏览器、设备和功能。后续示例按其实际使用的 RHI 与平台特性加入 Web 清单。

**退出条件**　从 HTTPS 打开 3DGS 页面可交互，固定相机下可与原生构建对照。GPU 投影、重复深度的稳定排序、`--proxy` 等价场景的只读深度、合成场景和至少一个有明确分发许可的小型真实场景通过验收。

## 4. 验证与构建入口

### Web 构建目标接口

下面是 M3 落地后的验收命令。`LEISURE_EMDAWNWEBGPU_PORT` 和 `leisure_webgpu_conformance` 为拟新增接口，路径替换成本机实际文件。单配置 Web 构建将 HTML、JS、WASM 和资源输出到 `build/web/bin/`。

```sh
emcmake cmake -S . -B build/web -G Ninja -DCMAKE_BUILD_TYPE=Release -DLEISURE_BUILD_EXAMPLES=ON -DLEISURE_BUILD_TESTS=ON -DLEISURE_SLANGC_EXECUTABLE=/path/to/host/slangc -DLEISURE_EMDAWNWEBGPU_PORT=/path/to/emdawnwebgpu.port.py
cmake --build build/web --target primitives gaussian_splatting leisure_webgpu_conformance
```

用本地静态服务打开 `http://localhost:8000/leisure_webgpu_conformance.html` 检查测试汇总，再访问 `/primitives.html` 和 `/gaussian_splatting.html` 进行交互验证。本地可使用 `python -m http.server 8000 --directory build/web/bin`，公开环境使用 HTTPS。Python 只作为这里的预览工具。 [WebGPU 规范](https://www.w3.org/TR/webgpu/)

### 原生回归

现有原生命令在对应平台执行。先在 Windows 上用同一构建分别运行 D3D12、Vulkan 的 `primitives` 与 3DGS 合成场景，再在 macOS 上验证 Metal 和 Vulkan，Linux 做 Vulkan 构建与基础用例。记录实测状态。仓库已有 Windows 上的 3DGS D3D12/Vulkan 对照结果，Metal 的 3DGS 运行仍需补测。 [现有 preset](../CMakePresets.json) · [3DGS 验证记录](3DGS_IMPLEMENTATION_ZH.md#已验证与待验证)

```powershell
cmake --preset dev-windows-d3d12
cmake --build --preset dev-windows-d3d12 --target primitives gaussian_splatting leisure_rhi_conformance_tests leisure_frame_scheduler_tests leisure_render_graph_tests leisure_shader_reflection_tests leisure_gaussian_tests leisure_gaussian_gpu_tests
ctest --test-dir build/presets/dev-windows-d3d12 -C Debug --output-on-failure -R 'rhi_conformance|frame_scheduler|render_graph|shader_reflection|gaussian'
.\build\presets\dev-windows-d3d12\bin\Debug\gaussian_splatting.exe --graphics-backend=d3d12 --synthetic --no-ui
.\build\presets\dev-windows-d3d12\bin\Debug\gaussian_splatting.exe --graphics-backend=vulkan --synthetic --no-ui
```

macOS 使用 `cmake --preset dev-macos-arm64`、`cmake --build --preset dev-macos-arm64` 和 `ctest --preset test-macos-arm64`。现有 Gaussian GPU 数值用例实例化的是 D3D12/Vulkan，另用 Metal 原生示例核对截图、深度和交互。 [现有 GPU 测试注册](../engine/tests/gaussian_gpu_tests.cpp#L303)

### 共用验收用例

| 用例 | 通过标准 |
| --- | --- |
| RHI conformance | 复用现有用例语义，在浏览器测试宿主执行并等待异步结果。必须覆盖设备、缓冲和纹理上传/读回、bind group、uniform、graphics/compute、深度和帧资源退休。可选能力只按报告的 capability 跳过。 |
| 3DGS 数值 | 复用现有 CPU/GPU 投影、SH 和排序参考值。覆盖相同深度和 255/256/257 点边界，并验证大于一个扫描分块的用例。 |
| 视觉对照 | 原生与 Web 使用同一资产、相机、实际 framebuffer 尺寸、颜色模式和固定时间步，关闭动态 UI。先用非对称标记和两枚重叠高斯识别 UV、矩阵、深度、混合或 sRGB 错误，再建立可审阅的截图容差。 |
| 浏览器生命周期 | 覆盖首次加载、重载、尺寸/DPR 变化、后台页面恢复、慢帧槽、快速退出和设备丢失。确认无主线程卡死、无过期回调访问、无未处理 GPU 验证错误。 |
| 发布包 | 从干净浏览器会话打开 HTTPS 示例，检查首屏资源、错误状态、相机交互和源码入口。验收首页和示例深层链接。记录实际设备 feature/limit、资产体积、首帧时间和基本帧率。 |

测试入口可参考 [RHI 验收计划](RHI_CONFORMANCE_TEST_PLAN.md)、[Gaussian GPU 用例](../engine/tests/gaussian_gpu_tests.cpp) 和 [示例固定帧测试](EXAMPLE_SMOKE_TESTING.md)。实现完成后在同一次改动中同步 `Readme.md`、受影响的 RHI 契约和仓库 Leisure Engine 技能参考。

## 5. Web examples 的组织与部署

### 目录和永久链接

用一个项目站点组织全部示例。仓库继续在 `examples/<示例名>/` 保存共用 C++ 源码，建议把站点首页和 HTML 模板放在拟新增的 `examples/web/`。Web 构建仍输出到 `build/web/bin/`，发布时将已验证的示例整理到独立的 `build/web/site/`。GitHub Pages 和国内镜像使用同一次构建的发布目录。

```text
build/web/site/                         # 部署根目录
├── index.html                          # 示例目录、操作说明、源码链接
└── examples/
    ├── primitives/
    │   ├── index.html
    │   ├── primitives.js
    │   └── primitives.wasm
    └── gaussian-splatting/
        ├── index.html
        ├── gaussian_splatting.js
        ├── gaussian_splatting.wasm
        ├── gaussian_splatting.data      # 启用资源预载时生成
        └── assets/                     # 可选，存放发布许可明确的按需资产
```

- 首页列出已发布的示例、启动链接和对应的源码路径。每个示例用稳定目录链接，例如 `https://<owner>.github.io/leisure_engine/examples/gaussian-splatting/`。3DGS 默认加载小型场景，较大模型由用户主动选择后下载。 [GitHub Pages 项目站点地址](https://docs.github.com/en/pages/getting-started-with-github-pages/what-is-github-pages)
- 项目站点通常带 `/<仓库名>/` 前缀。首页用 `./examples/gaussian-splatting/`，示例页用 `./gaussian_splatting.js` 和 `./assets/...`。将 Emscripten 生成的 JS、WASM、可选 `.data` 及其他运行时文件按原文件名一起复制。如覆盖 `Module.locateFile`，以示例页面或加载器的 URL 为基准，保留仓库名前缀。HTML、JS、WASM 与 `.data` 应作为同一版本发布。 [Emscripten 资源定位](https://emscripten.org/docs/api_reference/module.html#Module.locateFile)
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
