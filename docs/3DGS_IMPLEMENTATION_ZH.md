# 3DGS 首版实现与验证

2026-11-03。按 [接入方案](3DGS_INTEGRATION_PLAN_ZH.md) 的基础四边形路线实现 Forward 支持，并完成显卡选择、排序与片元访存的首轮性能修复。Deferred 自动合成、Metal 原生验证和进一步 tile/LOD 优化仍是后续工作。

## 示例入口

[两个示例](../examples/gaussian_splatting/README.md)共用查看器、场景组件与 GPU 渲染流程。两种入口分别构建，浏览器页面也彼此独立。

- `gaussian_splatting_synthetic` 离线创建两个红蓝重叠高斯，适合检查投影、遮挡和混合。通过 `--asset=game://gaussian_splatting/two_gaussians.ply` 还可验证两点 PLY 的导入。
- `gaussian_splatting_bonsai` 加载经典 Bonsai 场景，适合观察真实场景的视角变化和测量大规模排序、光栅化性能。原生版本读取本地模型，WebGPU 版在构建时用 `LEISURE_WEB_BONSAI_FILE` 指定要预载的文件。

## 使用接口

```cpp
std::string error;
GaussianImportSettings settings; // 明确源坐标、单位和资源预算
auto handle = engine.GetRenderAssets()->LoadGaussianAsset(
    "game://gaussian_splatting/bonsai.ply", settings, &error);
if (handle.IsValid()) {
    auto* node = engine.GetScene()->CreateNodeForSetup("Gaussian scene");
    node->AddComponent<GaussianSplatComponent>(handle);
}
```

上面是通用资产加载接口；Bonsai 需使用示例中的固定坐标变换。`ResourceManager::PrepareGaussianAsset` / `LoadGaussianPly` 只执行 CPU 解析，可在工作线程准备；GPU `CreateGaussianAsset`、`DestroyGaussianAsset` 和缓存操作由 renderer 所在线程调用，避开帧录制。

资产不可变。缓存键包含解析后的规范物理路径及导入设置的精确浮点位模式。组件持有非拥有的 `GaussianHandle`；节点 world transform、继承可见性、组件 enabled 和 layer 被提取到独立的 `RenderFrameData::gaussians`。同一资产的多个实例共享静态 geometry / SH buffer，在同一视图中统一排序。

销毁前先移除/替换引用它的组件，确保未执行的 CPU frame snapshot / RenderGraph 不再使用旧 handle。销毁立即使代际 handle 失效，底层 GPU buffer 按在途 frame slot 退休；重新初始化 renderer 也不会复用旧代际。当前 Engine 调用线程拥有提取、图构建和资源修改；并行可见性/录制 worker 不允许发布或销毁资产。

## 数据与渲染契约

- 输入是未压缩 ASCII 或 binary little-endian GraphDeco PLY，SH0–3，属性按名称解析。额外元素、list 属性、重复/缺失字段、非有限数、零四元数、非法 scale、截断数据及超预算输入明确失败。中文物理路径由 `ResourceLocator` 保留。
- `scale` 使用 exp，opacity 使用稳定 sigmoid，四元数按 wxyz 归一化。导入正单位缩放和正交 basis（可反射）作用于中心及协方差；SH 保留源方向基并在求值时逆变换。运行时实例支持平移、旋转和正均匀缩放，拒绝剪切、反射和非均匀缩放。
- 静态布局为每点 48 字节 geometry + SH 浮点数组，SH stride 为 4/12/28/48。按设备 storage range 分块上传。每视图工作集为 projected 64 字节/点、key/index 8 字节/点及排序 scratch，由 RenderGraph 分配，生命周期随 frame slot 隔离。
- 每视图最多 400 万实例点，还受设备 `max_storage_buffer_range / 64` 限制。加载默认预算 400 万点、1 GiB 解码数据。超限报错，不截断。视图没有 CPU 剔除/compact，固定容量 `Draw(6,N)`，无逐帧 GPU 计数回读。
- Slang Compute 进行协方差 Jacobian 投影和 SH0–3；32 位深度 key、4 bit × 8 轮稳定 radix sort，多级 scan，重复深度保留稳定输入顺序。跨实例按稳定节点 id 和源点顺序展开。
- Scatter 通过每个 bin 的 256 位线程掩码及前缀 popcount 求局部稳定排名，替代逐个比较前面线程；尾组也完整参与两次同步，不依赖硬件 wave 大小。光栅化由顶点阶段读取 projected 数据，使用 flat varying 传递中心、conic、颜色和 alpha 限制，片元不再重复读取 storage buffer。投影、SH、alpha 截断和混合算法保持原有画质设置。
- 像素坐标采用引擎统一左上原点。投影过滤默认 0.3 像素平方；alpha 下限 1/255、上限 0.99。近/远裁剪外中心和病态/超大 footprint 被拒绝，不把半径硬夹成错误轮廓。
- Forward 顺序为 opaque / skybox → opaque 快照 → Gaussian → 普通透明及 priority 快照 → post → present → UI。原始 `scene_color` 保持只含 opaque；后续 `composited_scene_color` 含 Gaussian。
- `ReadDepthAttachment` 消费已有 depth 版本，Load/Store、DepthRead，不生产新的深度。D3D12 用只读 DSV + DEPTH_READ/SRV 状态；Vulkan 用只读 depth layout；Metal 用 Load/Store 与禁止 depth write 的 PSO。
- 自定义 RT 通过 `IRenderer::AddGaussianSplatPasses` 接入：提供 RGBA16F HDR、D32 depth、完整相机矩阵和真实目标尺寸；放在 opaque 与普通透明之间。返回的颜色可能因参考颜色转换而是新图资源，调用者必须继续使用返回值。

## 已验证与待验证

Windows / Intel(R) Graphics，Debug，D3D12 和 Vulkan：真实 Bonsai、稳定排序、GPU 投影、SH、只读深度、标准呈现已运行。CPU tests 覆盖 ASCII/二进制各 SH degree、乱序属性、坏数据、预算、坐标反射、中文路径和 Scene 提取；GPU tests 直接在原生设备执行双精度投影对照、独立 Legendre SH 基函数对照和 1 / 257 / 65,537 / 1,048,577 条目的稳定排序。

合成示例可组合 `--proxy --split --offscreen --post` 验证深度、多视图、RT 和后处理；`--validate-lifecycle` 已在 D3D12/Vulkan 上覆盖 65 帧的隐藏/删建节点、资产代际替换、窗口 resize 和 worker 开关。固定 1200×800 Bonsai 截图的两后端 RGB 最大差为 1/255，平均绝对差为 0.002564/255（本机、本次测试）；这不是与外部训练器的像素一致性声明。`GS Project and SH`、Histogram、Scan、Stable Scatter、Raster 作为独立图 pass 进入现有性能报告。实际截图和报告保存在本地 `artifacts/3dgs/`，大型资产不提交版本库。

限制：仅基础 Forward 自动接入；Deferred 尚未接 Gaussian 尾部。Metal 已适配只读深度契约，未在 macOS 编译/运行验证。还没有压缩、LOD、tile/indirect、可见数和半径分布 GPU 统计，也没有完整性能档位基准。SH 颜色已含拍摄光照，不参与 PBR 重照明/动态阴影；只做中心深度 Mesh 遮挡，不能精确处理 Mesh 穿过高斯、普通透明层逐点交错。主 depth 不含 Gaussian，DOF 等深度效果不保证正确；物理与拾取需要显式代理。

## 性能定位与修复

本机同时有 Intel(R) Graphics 核显与 NVIDIA GeForce RTX 5070 Laptop GPU。旧示例继承引擎的 `Default` 设备选择，在 D3D12/Vulkan 上保留枚举顺序，实际选中 Intel。当前引擎默认使用 `HighPerformance`，3DGS 和其他示例都优先选兼容独显。显式传入 `--gpu-preference=default` 可恢复平台选择。启动日志、工具面板和性能 JSON 记录可用的 GPU 信息。Metal 会按设备功耗类别选择，本轮尚未在 macOS 上实测。

2026-11-03，本机 Windows / D3D12 / Release，固定参考相机、677,588 点、SH3、参考颜色、无 UI、无后处理，稳定运行至少 120 帧后的示例报告：

| 实际尺寸 | 旧默认：Intel 核显 | 仅切 RTX，旧 shader | RTX + shader 优化 |
| --- | ---: | ---: | ---: |
| 1200×800 | 16.8 FPS | 181.3 FPS | 213.7 FPS |
| 2560×1600 全屏 | 5.5 FPS | 77.9 FPS | 约 82–83 FPS |

这里是本机平滑帧率和固定视角采样，并非跨设备保证或严格论文基准；全屏对照使用 `--uncapped`，最终也复测了默认同步策略。前后没有降低点数、SH、分辨率或 alpha 质量。主要收益来自正确选用独显；窗口 RTX GPU pass 总耗时从约 5.58 ms 降到 4.67 ms，八轮 scatter 合计从 0.326 ms 降到 0.122 ms。旧核显窗口 GPU 总耗时约 58 ms，其中 Raster 约 39 ms；全屏像素数增加到约 4.27 倍，旧核显 Raster 达到约 160 ms，解释了个位数帧率。核显全屏即使优化后仍只有约 6 FPS，不声称此四边形路径在核显上达成实时。

优化前后 RTX 全屏截图 RGB 最大差 1/255、平均绝对差 0.000210/255；优化后 RTX 的 D3D12/Vulkan 默认窗口截图最大差 1/255。Shader 编译与 manifest 校验、CPU Gaussian / RenderGraph 测试、D3D12/Vulkan 原生 GPU 投影/SH/排序测试均通过；排序测试额外覆盖 31/32/33、255/256/257 边界。原始报告和截图位于本地 `artifacts/3dgs/perf-*.json` / 图片中，不提交大型产物。

[原论文](https://repo-sam.inria.fr/fungraph/3d-gaussian-splatting/) 的实时结果依赖其快速可见性算法；[官方 rasterizer](https://github.com/graphdeco-inria/diff-gaussian-rasterization/blob/main/cuda_rasterizer/forward.cu) 按 tile 从前向后累积，并在像素透射率足够低时提前结束。引擎目前是全局深度排序、从后向前的实例化四边形，尚无这种提前终止，高分辨率重叠覆盖仍是主要瓶颈。这里下载的模型也是 OpenSplat 重建版本，不能把 FPS 与论文模型直接等同。
