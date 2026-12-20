# 3D Gaussian Splatting / Bonsai

本例演示 Forward 基础 3DGS：读取训练好的 GraphDeco 风格 PLY，GPU 投影、SH0–3 求值、稳定 radix 排序、椭圆光栅化。默认加载经典 Mip-NeRF 360 **Bonsai** 场景（677,588 个高斯）。不需要 CUDA、训练器或 Python 运行时。

示例默认优先选择高性能显卡；启动日志和工具面板显示实际 GPU 与渲染尺寸。双显卡笔记本上请确认显示独显名称。共享参数 `--gpu-preference=minimum-power` 可主动测试核显，`--gpu-preference=default` 恢复系统枚举顺序；这些显式参数覆盖示例默认值。Metal 当前仍使用系统选择的设备。

## Windows 快速运行

在仓库根目录执行（Visual Studio 多配置生成器）：

```powershell
cmake -S . -B build -DLEISURE_BUILD_TESTS=ON
cmake --build build --config Debug --target gaussian_splatting
py -3 tools/fetch_gaussian_bonsai.py
.\build\bin\Debug\gaussian_splatting.exe --graphics-backend=d3d12
```

下载工具固定来源提交和 SHA256。首次执行会把模型保存到仓库 `.cache/gaussian_splatting/<固定提交>/bonsai.ply`；已有 Debug/其他输出目录中的模型通过校验后可直接复用，不重复下载。此后普通 CMake 构建会从该缓存校验并复制模型到当前配置的资源目录，因此后来新建的 Release preset、单配置输出及仓库外构建目录也不需要重新下载。缓存位于 `build/` 之外，清理构建目录不会删除它。

下载命令同时补齐仓库 `build/` 下已经构建的示例，包括 VSCode preset 和 Debug/Release 输出。尚未构建示例时，除缓存外会准备传统 `build/bin/Debug`（目录存在时）或 `build/bin`。首次使用仍需显式运行下载命令；缓存不存在时，离线构建正常完成，可运行 `--synthetic`。构建过程不联网、不依赖 Python，也不会把外部模型自动加入安装包。

VSCode CMake Tools 选择 `dev-windows-d3d12` preset 时，可先构建示例，再执行同一下载命令：

```powershell
cmake --preset dev-windows-d3d12
cmake --build --preset dev-windows-d3d12 --target gaussian_splatting
py -3 tools/fetch_gaussian_bonsai.py
.\build\presets\dev-windows-d3d12\bin\Debug\gaussian_splatting.exe
```

只准备一个目录或使用 `build/` 之外的构建目录时，传 `--output <exe目录>/resources/game/gaussian_splatting/bonsai.ply`。加载默认模型失败时，示例日志会给出当前运行目录对应的完整命令。

切换到 Release 时，一旦下载缓存已准备好，直接构建并运行即可：

```powershell
cmake --preset release-windows-d3d12
cmake --build --preset release-windows-d3d12 --target gaussian_splatting
.\build\presets\release-windows-d3d12\bin\Release\gaussian_splatting.exe
```

旧版下载脚本只把模型放在各构建目录中；升级后运行一次 `py -3 tools/fetch_gaussian_bonsai.py` 即可将已有模型迁移到共享缓存。

ZIP 安装包包含同一下载脚本；在包目录执行 `py -3 tools/fetch_gaussian_bonsai.py` 后直接运行 `gaussian_splatting.exe`。也可离线使用 `gaussian_splatting.exe --synthetic`。

## macOS / Linux 快速运行

在仓库根目录构建并准备 Bonsai 资源（首次准备需要联网下载；模型不会自动打包）：

```sh
cmake --preset release-macos-arm64
cmake --build --preset release-macos-arm64 --target gaussian_splatting
python3 tools/fetch_gaussian_bonsai.py
./build/presets/release-macos-arm64/bin/Release/gaussian_splatting
```

下载脚本会把校验过的模型缓存到仓库 `.cache/`，并暂存到已构建的示例运行目录。只准备单个目录或使用仓库外的构建目录时，可用 `python3 tools/fetch_gaussian_bonsai.py --output <可执行文件目录>/resources/game/gaussian_splatting/bonsai.ply`。离线检查可运行 `--synthetic` 或加载已随示例复制的 `game://gaussian_splatting/two_gaussians.ply`。

无需下载的测试：

```powershell
.\build\bin\Debug\gaussian_splatting.exe --synthetic
.\build\bin\Debug\gaussian_splatting.exe --asset=game://gaussian_splatting/two_gaussians.ply
```

鼠标拖动旋转、滚轮缩放，WASD/QE 平移。窗口提供显示开关、SH0/SH3、排序、颜色模式、双视图、orbit 和后处理控制。`--walk` 改为第一人称移动，WASD 行走、空格跳跃；地板和桌子使用手工近似碰撞代理，不是从高斯自动生成的碰撞体。

| 参数 | 行为 |
| --- | --- |
| `--asset=game://...` | 其他 PLY，使用单位导入变换；请自行设置适合该场景的相机/导入坐标 |
| `--synthetic` | 内建红蓝各向异性重叠高斯 |
| `--linear` | 在线性 HDR 空间混合，适合普通 Mesh / bloom |
| `--sh0` | 关闭高阶视角颜色 |
| `--post` | 线性模式、bloom / tone mapping；默认关闭深度景深 |
| `--split` | 两个视口，分别投影、排序和绘制 |
| `--instances` | 两个共享源数据、统一排序的实例；建议先配合 `--synthetic` |
| `--offscreen` | 600×400 Render Texture，并在工具面板中预览 |
| `--proxy` | 可见的不透明立方体，验证 Mesh 深度遮挡 |
| `--camera=1` / `--camera=2` | 另外两个固定相机 |
| `--orbit` | 连续相机轨迹；可配合 `--fixed-dt` |
| `--walk` | Jolt 胶囊角色、手工地板/桌子代理 |
| `--no-ui` | 隐藏工具面板和性能叠层，继续收集性能数据 |
| `--fullscreen` | 原生屏幕分辨率的无边框全屏 |
| `--width=N --height=N` | 窗口尺寸，默认 1200×800；性能报告记录实际渲染尺寸 |
| `--uncapped` | 关闭呈现同步限制以测吞吐率，允许撕裂；正常运行保留默认同步策略 |
| `--validate-lifecycle` | 合成场景自动隐藏/显示、删建节点、换代资产、窗口 resize 和渲染 worker 开关；运行至少 60 帧 |

默认参考颜色模式：对不透明背景编码后与训练的 SH 颜色混合，再解码回引擎线性 HDR。它用于查看训练产物；混合 Mesh 时建议 `--linear`。颜色模式不改变引擎的最终 sRGB 呈现契约。中心深度排序、过滤和 alpha 截断与某些外部 rasterizer 不完全相同，不声称逐像素复现训练器。

## 固定截图与测试

```powershell
.\build\bin\Debug\gaussian_splatting.exe --graphics-backend=d3d12 --no-ui --fixed-frame 60 --fixed-dt 0.0166667 --screenshot artifacts/3dgs/bonsai-d3d12.bmp --exit-after-screenshot --perf-report artifacts/3dgs/bonsai-d3d12.json
.\build\bin\Debug\gaussian_splatting.exe --graphics-backend=vulkan --no-ui --fixed-frame 60 --fixed-dt 0.0166667 --screenshot artifacts/3dgs/bonsai-vulkan.bmp --exit-after-screenshot --perf-report artifacts/3dgs/bonsai-vulkan.json
cmake --build build --config Debug --target leisure_gaussian_tests leisure_gaussian_gpu_tests leisure_render_graph_tests
ctest --test-dir build -C Debug -R "gaussian|render_graph|resource_locator" --output-on-failure
```

`tools/example_smoke_runner.py` 中的 `gaussian_splatting` 使用内建合成数据，离线可运行。性能报告记录实际设备、图 pass 时间和内存；Debug 数值用于回归，不能当成 Release 游戏性能结论。

性能测试使用 Release，同一相机、SH3、参考颜色模式和实际渲染尺寸；不要同时运行多个 GPU 程序。示例（从仓库根目录执行）：

```powershell
.\build\presets\release-windows-d3d12\bin\Release\gaussian_splatting.exe --no-ui --fullscreen --uncapped --fixed-frame 180 --fixed-dt 0.0166667 --screenshot artifacts/3dgs/fullscreen.bmp --exit-after-screenshot --perf-report artifacts/3dgs/fullscreen.json
```

`--fixed-frame` 指定截图帧，自动退出需同时带 `--screenshot` 和 `--exit-after-screenshot`。JSON schema 8 中 `rhi_device`、`render_width`、`render_height` 是实际设备/尺寸；FPS 是平滑帧率，GPU pass 是最后一次有效采样，不是全程平均，末帧 CPU 时间包含截图开销。此次性能定位、数据和论文实现差异见[实现说明的性能章节](../../docs/3DGS_IMPLEMENTATION_ZH.md#性能定位与修复)。

## 数据来源与再分发

- 外部 PLY：[Kyungwan/3dgs-svraster-demo](https://huggingface.co/datasets/Kyungwan/3dgs-svraster-demo)，路径 `scenes/bonsai/3dgs.ply`，提交 `890ff59c837898aa0e9c73c9ab655126d7c19d7a`。
- SHA256：`75fa3b54517654551df7faf25f776bf7d967636e41b307e7258b722eb3c0fe0f`，168,043,405 字节。文件头标记为 OpenSplat 30,000 次迭代产物；这是公开重建版本，并非声称原始论文 checkpoint。
- 拍摄场景来自 [Mip-NeRF 360](https://jonbarron.info/mipnerf360/)。发布者为演示产物标注 Apache-2.0；原始图像和场景权利需要单独核对。仓库/安装包**不包含下载的 Bonsai**，不要自动带入 Steam 商业包。
- 下载器同时保存来源 README 和坐标对齐元数据。示例相机与导入变换固定在源码中。
- `assets/two_gaussians.ply` 和内建合成数据为本项目原创数值夹具，随引擎源码许可证分发。

引擎接口、资源寿命与限制见 [实现说明](../../docs/3DGS_IMPLEMENTATION_ZH.md)。
