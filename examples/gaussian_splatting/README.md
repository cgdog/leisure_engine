# 3D Gaussian Splatting 示例

两个示例共用查看器和引擎的 Forward 渲染路径，使用 GPU 完成投影、SH0–3 求值、稳定基数排序和椭圆光栅化。原生程序和浏览器页面使用同名的 CMake 目标，启动时无需传参来选择场景。

| 构建目标 | 启动画面 | 数据要求 |
| --- | --- | --- |
| `gaussian_splatting_synthetic` | 红蓝两个重叠的各向异性高斯，适合检查投影和混合 | 内建数据，离线可用。另附两点 PLY 供加载测试 |
| `gaussian_splatting_bonsai` | Mip-NeRF 360 的 Bonsai 实景重建，含 677,588 个高斯 | 需要单独准备约 160 MiB 的模型，见[数据来源与再分发](#数据来源与再分发) |

两个示例继承引擎的高性能显卡偏好。启动日志和工具面板显示可用的 GPU 信息与渲染尺寸。`--gpu-preference=minimum-power` 优先低功耗设备，`--gpu-preference=default` 恢复平台选择。浏览器决定 WebGPU 最终使用哪块显卡。运行时无需 CUDA、训练器或 Python。

## Windows 快速运行

在仓库根目录使用 Visual Studio 多配置生成器。先构建并运行离线合成示例。

```powershell
cmake -S . -B build -DLEISURE_BUILD_TESTS=ON
cmake --build build --config Debug --target gaussian_splatting_synthetic
.\build\bin\Debug\gaussian_splatting_synthetic.exe --graphics-backend=d3d12
```

要验证 PLY 导入，可在同一示例中使用随包提供的小文件。

```powershell
.\build\bin\Debug\gaussian_splatting_synthetic.exe --asset=game://gaussian_splatting/two_gaussians.ply
```

查看 Bonsai 时，用 Python 3.11 或更高版本下载一次模型，再构建并启动实景示例。

```powershell
py -3 tools/fetch_gaussian_bonsai.py
cmake --build build --config Debug --target gaussian_splatting_bonsai
.\build\bin\Debug\gaussian_splatting_bonsai.exe --graphics-backend=d3d12
```

使用 VSCode CMake Tools 或命令行 preset 时，Debug 和 Release 各有自己的输出目录。准备好缓存后可直接构建。

```powershell
cmake --preset dev-windows-d3d12
cmake --build --preset dev-windows-d3d12 --target gaussian_splatting_synthetic gaussian_splatting_bonsai
.\build\presets\dev-windows-d3d12\bin\Debug\gaussian_splatting_bonsai.exe

cmake --preset release-windows-d3d12
cmake --build --preset release-windows-d3d12 --target gaussian_splatting_bonsai
.\build\presets\release-windows-d3d12\bin\Release\gaussian_splatting_bonsai.exe
```

## macOS / Linux 快速运行

macOS Apple Silicon 可使用仓库的 Release preset。

```sh
python3 tools/fetch_gaussian_bonsai.py
cmake --preset release-macos-arm64
cmake --build --preset release-macos-arm64 --target gaussian_splatting_synthetic gaussian_splatting_bonsai
./build/presets/release-macos-arm64/bin/Release/gaussian_splatting_bonsai
```

Linux 可使用 Ninja。只看合成场景时跳过下载和最后一条命令即可。

```sh
python3 tools/fetch_gaussian_bonsai.py
cmake -S . -B build/linux -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build/linux --target gaussian_splatting_synthetic gaussian_splatting_bonsai
./build/linux/bin/gaussian_splatting_synthetic
./build/linux/bin/gaussian_splatting_bonsai
```

## 原生模型缓存与安装包

下载工具固定来源提交和 SHA256。在源码仓库运行时，模型会保存到 `.cache/gaussian_splatting/<固定提交>/bonsai.ply`。工具会复用已校验的本地副本，并将模型放入仓库 `build/` 下已构建的 Bonsai 程序对应的资源目录。若已有同一版本的 Bonsai 文件，也可把它复制到 `<可执行文件目录>/resources/game/gaussian_splatting/bonsai.ply`，保留默认的坐标对齐和相机。

只有原生 `gaussian_splatting_bonsai` 依赖 `leisure_bonsai_assets`。构建时它会检查缓存并复制到当前配置的 `resources/game/gaussian_splatting/`，包括新增的 Release preset、单配置和仓库外构建。清理 `build/` 不影响缓存。缺少缓存时原生程序仍能编译，运行实景示例前需准备模型，合成示例始终可独立运行。

需要指定目标位置时，给下载器传入 `--output <可执行文件目录>/resources/game/gaussian_splatting/bonsai.ply`。原生 ZIP 安装包包含两个程序、两点 PLY 和下载脚本。解压后可直接运行合成示例，或在包目录执行 `python tools/fetch_gaussian_bonsai.py` 后运行 Bonsai 示例。

## WebGPU 快速运行

按[根目录构建指南](../../Readme.md#build-the-webgpu-rhi-and-examples)激活 Emscripten 环境。只构建合成场景时，执行以下命令。

```sh
emcmake cmake -S . -B build/web -G Ninja -DCMAKE_BUILD_TYPE=Release -DLEISURE_BUILD_EXAMPLES=ON
cmake --build build/web --target gaussian_splatting_synthetic -j 6
```

要同时展示两个场景，在同一构建目录指定本地 PLY。已有模型时跳过下载并替换配置中的路径。

```sh
python tools/fetch_gaussian_bonsai.py --output artifacts/3dgs/bonsai.ply
emcmake cmake -S . -B build/web -G Ninja -DCMAKE_BUILD_TYPE=Release -DLEISURE_BUILD_EXAMPLES=ON "-DLEISURE_WEB_BONSAI_FILE=artifacts/3dgs/bonsai.ply"
cmake --build build/web --target gaussian_splatting_synthetic gaussian_splatting_bonsai -j 6
```

两种构建均使用同一个静态服务器。

```sh
python -m http.server 8000 --bind 127.0.0.1 --directory build/web/bin
```

打开[合成场景](http://127.0.0.1:8000/gaussian_splatting_synthetic.html)、[两点 PLY](http://127.0.0.1:8000/gaussian_splatting_synthetic.html?arg=--asset=game://gaussian_splatting/two_gaussians.ply)或已构建的 [Bonsai 场景](http://127.0.0.1:8000/gaussian_splatting_bonsai.html)。模型只打入 Bonsai 页面的资源包，访问合成页面不会加载大模型。

## 操作和参数

鼠标拖动旋转、滚轮缩放，WASD/QE 平移。窗口提供显示开关、SH0/SH3、排序、颜色模式、双视图、orbit 和后处理控制。`--walk` 改为第一人称移动，WASD 行走、空格跳跃。地板和桌子使用手工近似碰撞代理。

原生程序可将其他训练好的 PLY 放入 `<可执行文件目录>/resources/game/`，再用 `--asset=game://my_scene.ply` 加载。Web 页面只能读取预先挂载的资源。

| 参数 | 行为 |
| --- | --- |
| `--asset=game://...` | 指定 PLY 资源标识。自定义路径采用单位导入变换，按需调整相机和坐标 |
| `--linear` | 在线性 HDR 空间混合，适合普通 Mesh / bloom |
| `--sh0` | 关闭高阶视角颜色 |
| `--post` | 线性模式、bloom / tone mapping；默认关闭深度景深 |
| `--split` | 两个视口，分别投影、排序和绘制 |
| `--instances` | 两个共享源数据、统一排序的实例，建议先用合成示例验证 |
| `--offscreen` | 600×400 Render Texture，并在工具面板中预览 |
| `--proxy` | 可见的不透明立方体，验证 Mesh 深度遮挡 |
| `--camera=1` / `--camera=2` | 另外两个固定相机 |
| `--orbit` | 连续相机轨迹；可配合 `--fixed-dt` |
| `--walk` | Jolt 胶囊角色、手工地板/桌子代理 |
| `--no-ui` | 隐藏工具面板和性能叠层，继续收集性能数据 |
| `--fullscreen` | 原生屏幕分辨率的无边框全屏 |
| `--width=N --height=N` | 窗口尺寸，默认 1200×800；性能报告记录实际渲染尺寸 |
| `--uncapped` | 关闭呈现同步限制以测吞吐率，允许撕裂；正常运行保留默认同步策略 |
| `--validate-lifecycle` | 仅适用于合成示例的内建数据，不能与 `--asset=` 同用。自动隐藏和显示、删建节点、更换资产、调整窗口尺寸并切换渲染 worker，运行至少 60 帧 |

默认参考颜色模式：对不透明背景编码后与训练的 SH 颜色混合，再解码回引擎线性 HDR。它用于查看训练产物；混合 Mesh 时建议 `--linear`。颜色模式不改变引擎的最终 sRGB 呈现契约。中心深度排序、过滤和 alpha 截断与某些外部 rasterizer 不完全相同，不声称逐像素复现训练器。

## 固定截图与测试

```powershell
.\build\bin\Debug\gaussian_splatting_synthetic.exe --validate-lifecycle --no-ui --fixed-frame 65 --fixed-dt 0.0166667 --screenshot artifacts/3dgs/lifecycle.bmp --exit-after-screenshot
.\build\bin\Debug\gaussian_splatting_bonsai.exe --graphics-backend=d3d12 --no-ui --fixed-frame 60 --fixed-dt 0.0166667 --screenshot artifacts/3dgs/bonsai-d3d12.bmp --exit-after-screenshot --perf-report artifacts/3dgs/bonsai-d3d12.json
.\build\bin\Debug\gaussian_splatting_bonsai.exe --graphics-backend=vulkan --no-ui --fixed-frame 60 --fixed-dt 0.0166667 --screenshot artifacts/3dgs/bonsai-vulkan.bmp --exit-after-screenshot --perf-report artifacts/3dgs/bonsai-vulkan.json
cmake --build build --config Debug --target leisure_gaussian_tests leisure_gaussian_gpu_tests leisure_render_graph_tests leisure_resource_locator_tests
ctest --test-dir build -C Debug -R "gaussian|render_graph|resource_locator" --output-on-failure
```

`tools/example_smoke_runner.py` 默认选择离线合成示例。准备好模型后可单独指定 Bonsai。

```powershell
py -3 tools/example_smoke_runner.py --bin-dir build/bin/Debug --examples gaussian_splatting_bonsai
```

性能测试使用 Release，同一相机、SH3、参考颜色模式和实际渲染尺寸；不要同时运行多个 GPU 程序。示例（从仓库根目录执行）：

```powershell
.\build\presets\release-windows-d3d12\bin\Release\gaussian_splatting_bonsai.exe --no-ui --fullscreen --uncapped --fixed-frame 180 --fixed-dt 0.0166667 --screenshot artifacts/3dgs/fullscreen.bmp --exit-after-screenshot --perf-report artifacts/3dgs/fullscreen.json
```

`--fixed-frame` 指定截图帧，自动退出需同时带 `--screenshot` 和 `--exit-after-screenshot`。JSON schema 8 中 `rhi_device`、`render_width`、`render_height` 是实际设备/尺寸；FPS 是平滑帧率，GPU pass 是最后一次有效采样，不是全程平均，末帧 CPU 时间包含截图开销。此次性能定位、数据和论文实现差异见[实现说明的性能章节](../../docs/3DGS_IMPLEMENTATION_ZH.md#性能定位与修复)。

## 数据来源与再分发

- 外部 PLY：[Kyungwan/3dgs-svraster-demo](https://huggingface.co/datasets/Kyungwan/3dgs-svraster-demo)，路径 `scenes/bonsai/3dgs.ply`，提交 `890ff59c837898aa0e9c73c9ab655126d7c19d7a`。
- SHA256：`75fa3b54517654551df7faf25f776bf7d967636e41b307e7258b722eb3c0fe0f`，168,043,405 字节。文件头标记为 OpenSplat 30,000 次迭代产物；这是公开重建版本，并非声称原始论文 checkpoint。
- 拍摄场景来自 [Mip-NeRF 360](https://jonbarron.info/mipnerf360/)。发布者为演示产物标注 Apache-2.0；原始图像和场景权利需要单独核对。仓库/安装包**不包含下载的 Bonsai**，不要自动带入 Steam 商业包。
- 下载器同时保存来源 README 和坐标对齐元数据。示例相机与导入变换固定在源码中。
- `assets/two_gaussians.ply` 和内建合成数据为本项目原创数值夹具，随引擎源码许可证分发。

引擎接口、资源寿命与限制见 [实现说明](../../docs/3DGS_IMPLEMENTATION_ZH.md)。
