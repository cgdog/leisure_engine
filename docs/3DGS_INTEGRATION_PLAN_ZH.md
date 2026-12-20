# Leisure Engine 3D Gaussian Splatting 接入方案

基础 Forward 路线已于 2026-11-03 实现并在 D3D12/Vulkan 上运行验证。当前提供[合成测试和 Bonsai 两个独立示例](../examples/gaussian_splatting/README.md)。本文保留原始分阶段设计，实际接口、验证覆盖和后续缺项以 [实现说明](3DGS_IMPLEMENTATION_ZH.md) 为准。

- 编写日期：2026-10-31。
- 代码基线：本地 `feat/3dgs` 分支，提交 `1b9b8fe4dd8beb12c5d37294e565db291c3a42fc`。
- 调研时工作区干净；下文“已有”以该提交的头文件与实现为准，“建议新增”均不是现有 API。
- 首要平台：按仓库 [AGENTS.md](../AGENTS.md) 的要求，Windows / D3D12；公共设计同时遵守 Vulkan、Metal 的后端中立契约。
- 本文范围：加载已经训练好的静态 3DGS 资产，在引擎场景中渲染，并与普通不透明模型组合。训练工具不进入游戏运行时。

建议阅读顺序：先读第 2、13 节建立直觉，再读第 1、11 节决定开发顺序；开始编码后，把第 3、5–9、12 节作为接口、算法与验收手册。第 10 节的优化可以等基础版本跑通后再做。

## 1. 建议采用的路线

**先实现独立的 Gaussian 资产、场景组件和渲染通道，以 Slang Compute 完成投影与排序，再用实例化四边形和预乘 Alpha 混合绘制。** 这条路径适配现有 RHI，能逐步验证，也可以作为长期保留的基础渲染器。不要把每个高斯变成一个 SceneNode，也不要把它硬塞进现有 PBR / `InstanceData` 布局。

首个完整版本的边界：

| 项目 | 首版决定 |
| --- | --- |
| 输入 | 明确定义的 GraphDeco 风格 Gaussian PLY；支持 SH degree 0–3 |
| 资产内容 | 静态高斯集合；组件支持平移、旋转、正的均匀缩放 |
| 渲染 | 每个视图单独预处理，跨可见 Gaussian 实例统一按高斯中心的观察深度排序 |
| 排序 | GPU 32 位稳定 radix sort；小数据 CPU 排序仅作正确性参照 |
| 光栅化 | GPU 生成屏幕椭圆参数，`Draw(6, N)` 绘制，无逐帧计数回读 |
| 合成 | Forward 的不透明颜色/深度之后，普通透明层及后处理之前；Deferred 后续复用同一合成模块 |
| 光照 | 已烘焙的视角相关颜色，不参与 PBR 再照明，不默认收/投动态阴影 |
| 交互 | 另配 Mesh / 简化碰撞代理；不把高斯直接变成 Jolt 碰撞体 |
| 开发验证 | 自造微型场景 → 小型 PLY → 百万级压力场景；先 D3D12，随后 Windows/Vulkan 对照，Metal 在原生环境验证 |

首版不包含训练、反向传播、动态/4DGS、骨骼高斯、自动重建碰撞网格、完整透明物体交错、重光照、流式大世界和 VR。它们可以扩展，但不应阻塞首次可用的运行时。

**完成 M0–M4 即得到可使用的 Forward 3DGS 支持；M5 完成第二后端及 Deferred 集成；M6 按实测瓶颈选择优化。** 不需要为了“接入 3DGS”先实现论文整套 CUDA 光栅化器。

## 2. 先理解 3DGS：开发所需的最小知识

### 2.1 它存储的是什么

可以把一个高斯想成空间中一个有方向、有长短轴、边缘渐隐的椭球状色斑。整个资产由很多这样的色斑组成。每个高斯主要有：

| 数据 | 含义 | 与普通模型的区别 |
| --- | --- | --- |
| 位置 `μ` | 高斯中心 | 类似点的位置，但不是三角形顶点 |
| 尺度 `s` 和旋转 `q` | 椭球的大小、朝向 | 一般是各向异性的，三个轴可长短不同 |
| 不透明度 `α₀` | 中心附近的覆盖强度 | 向边缘按高斯函数衰减 |
| 球谐系数 SH | 不同观察方向下的颜色 | 不等同于 albedo，也不是 PBR 法线/粗糙度 |

运行时把三维高斯投影为屏幕二维椭圆，再依可见顺序合成。并不需要给每个椭球建立三角网格，也不需要运行神经网络。训练阶段则从照片及相机信息出发，优化这些参数，使渲染结果接近照片。[原始论文与演示](https://repo-sam.inria.fr/fungraph/3d-gaussian-splatting/)

因此需要区分三件事：

1. **采集/重建**：照片、相机位姿、稀疏点云。
2. **训练/导出**：优化高斯，生成可供渲染的资产。
3. **引擎运行时**：读取资产、投影、排序、合成。本方案实现这一部分。

普通只有 `x/y/z/RGB` 的 PLY 点云不是完整的 3DGS 资产；文件后缀相同不代表语义相同。

### 2.2 为什么不能直接复用普通透明粒子

现有粒子系统可以提供 Compute、Storage Buffer、实例绘制的接入范例，但 Gaussian 多了三项核心工作：协方差投影得到正确椭圆、逐高斯排序、SH 视角颜色。把高斯画成固定大小的圆形 billboard，只是调试视图，不是完整 3DGS。

Alpha 合成有顺序依赖：同一像素上“红在蓝前”和“蓝在红前”结果不同。普通透明对象按整个对象排序；3DGS 需要处理资产内部甚至多个资产之间的高斯顺序。中心深度排序本身仍是一种近似，旋转相机时可能出现跳变，后续可学习 [StopThePop](https://r4dl.github.io/StopThePop/)。

### 2.3 对游戏开发的意义与边界

适合先用于静态扫描场景、远景、展示物和固定光照的环境。运行时模型可以移动，但采集到的照明不会自动随游戏灯光变化。未拍到的背面、近距离细节、镜面反射和透明表面，也可能存在重建缺陷。

游戏中的可行组合是：**3DGS 负责外观，普通模型负责角色、可交互物和需要动态光照的内容，简化几何负责碰撞、导航与必要的遮挡代理。** 这是本方案的产品取舍，不代表 Gaussian 表示天然具备这些几何能力。

## 3. 当前分支的可复用能力与真实缺口

以下链接均指向仓库现有文件。旧设计文档和技能清单若与代码不同，以代码为准。

| 代码入口 | 已有能力 | 3DGS 接入含义 |
| --- | --- | --- |
| [renderer.h](../engine/include/leisure/render/renderer.h) | `CreateBuffer`、`DispatchCompute`、`GraphicsPipelineDesc`，独立颜色/Alpha 混合因子 | 可复用 Buffer、反射和 Compute；需新增专用 Gaussian 录制入口/内部实现 |
| [rhi_command_buffer.h](../engine/include/leisure/rhi/rhi_command_buffer.h) | `Draw`、`DrawIndexed`、`Dispatch`、`ResourceBarrier` | 实例绘制已足够实现基础路径；**没有 `DrawIndirect` / `DispatchIndirect` 方法** |
| [rhi_buffer.h](../engine/include/leisure/rhi/rhi_buffer.h) | `GpuOnly` / `CpuToGpu` / `GpuToCpu`，Storage / Indirect usage，结构步长 | `Indirect` usage 的存在不代表间接命令已实现；GPU 输出须用 `GpuOnly` |
| [render_graph.h](../engine/include/leisure/render/render_graph.h)、[render_graph.cpp](../engine/src/render/render_graph.cpp) | 纹理/缓冲区版本化读写、显式导入状态、瞬态池、依赖、barrier、GPU timing | 已有 Buffer 同步能力，不必先重写 RenderGraph |
| [rhi_descriptor.h](../engine/include/leisure/rhi/rhi_descriptor.h) | Sampled texture、Uniform、只读/可写 Storage Buffer | **尚无可写 Storage Texture descriptor 及写入接口**；不能直接假设 `RWTexture2D` 链路已通 |
| [particle_system.cpp](../engine/src/render/particle_system.cpp) | Compute 更新、图内读写声明、分帧参数/实例 Buffer | 可参考录制模式；当前固定容量路径不是现成 GPU 排序或间接绘制实现 |
| [frame_data.h](../engine/include/leisure/render/frame_data.h) | 不可变帧快照；`FrameParams` 已含 view / projection；多 `RenderView` | 添加独立 Gaussian submission 列表；每个视图单独投影、排序 |
| [scene.cpp](../engine/src/scene/scene.cpp)、[node.h](../engine/include/leisure/scene/node.h)、[node.cpp](../engine/src/scene/node.cpp) | `CollectFrameDataRecursive`、组件提取和组件快速引用 | 增加 Gaussian 组件的提取与注册；不是只添加一个组件头文件就能自动渲染 |
| [renderer_impl.cpp](../engine/src/render/renderer_impl.cpp) | `AddForwardScenePasses`、`AddDefaultFramePasses`、透明 priority、颜色/深度快照 | 必须在默认场景管线内部安排 Gaussian 合成位置；普通透明队列仅按 DrawCall 排序 |
| [frame_pipeline.h](../engine/include/leisure/render/frame_pipeline.h)、[deferred_rendering.cpp](../engine/src/render/deferred_rendering.cpp) | `SceneRenderGraphOutputs` 提供 HDR color/depth，Deferred 输出 lighting color | 可作为共享合成模块输入；现有 Deferred 代码没有自动完成 Gaussian/普通透明尾部集成 |
| [resource_manager.h](../engine/include/leisure/core/resource_manager.h)、[render_asset_manager.h](../engine/include/leisure/core/render_asset_manager.h) | CPU 资源、准备/提交、GPU 资产缓存、逻辑资源定位 | 加 Gaussian loader 与资源种类；当前没有 Gaussian PLY loader |
| [handles.h](../engine/include/leisure/render/handles.h)、[buffer_retirement_queue.h](../engine/src/render/buffer_retirement_queue.h) | 类型化代际 Handle；`RetireBuffer` 延后释放 GPU 存储 | Gaussian handle 使用同一契约，换资产时不覆盖正在使用的 Buffer |

对 `engine/` 和 `examples/` 的源文件搜索没有发现现成 3DGS renderer、Gaussian 排序或通用 radix sort 实现。**分支名称不代表功能已经落地。**

还需遵守现有约定：

- [坐标约定](RENDERING_COORDINATE_CONVENTIONS.md)：右手、`+Y` 向上、相机看 `-Z`、NDC 深度 `0..1`、屏幕与纹理原点在左上、矩阵 column-major。
- [资源边界 ADR](ARCHITECTURE_DECISIONS/0005-runtime-asset-pipeline-boundaries.md)、[GPU 所有权 ADR](ARCHITECTURE_DECISIONS/0006-renderer-gpu-resource-ownership.md)、[代际 Handle ADR](ARCHITECTURE_DECISIONS/0007-typed-generational-renderer-handles.md)。
- 资源标识使用 `game://...`、`engine://...`；不依赖工作目录，中文路径走现有 UTF-8/native path 转换。
- 引擎不启用异常或 RTTI。解析错误返回显式 result；新依赖如有必要，源码和许可证放 `third_party/`，保持离线 CMake 配置。
- 工具面板使用 `ToolUI`，本次不扩大 `editor/` 的功能范围。

## 4. 渲染路线比较

| 路线 | 优点 | 成本/限制 | 本方案定位 |
| --- | --- | --- | --- |
| CPU 排序 + GPU 四边形 | 容易检查排序与投影 | 大量点每帧排序/上传有 CPU 开销 | 小数据参考和调试工具 |
| GPU 全局排序 + GPU 四边形 | 适配当前 RHI，结构清晰；不依赖 CUDA | overdraw 大时片元成本高，不能按像素透射率提前结束 | **首版正式路径** |
| GPU tile 分桶、排序、Compute 合成 | 可按像素提前结束；适合高重叠内容 | scan、重复列表、容量控制、合成输出和更多同步 | 性能数据证明需要时实现 |
| Weighted blended OIT | 可避免精确排序 | 不等价于标准有序 Alpha，可能明显改变训练结果 | 不作为默认正确性路径 |
| CUDA renderer 直接接入 | 可以利用研究实现 | 与跨厂商 RHI、Metal、发布依赖和授权目标不匹配 | 不作为引擎运行时架构 |

四边形方案有实际工程参考：[Aras 的实现说明](https://aras-p.info/blog/2023/09/05/Gaussian-Splatting-is-pretty-cool/)、[UnityGaussianSplatting](https://github.com/aras-p/UnityGaussianSplatting)。学习其数据/投影/排序思路，保留 Leisure 自己的资源与帧管线结构。

## 5. 模块、所有权与建议 API

本节命名是设计草案，实施时可按现有风格调整；不要把伪接口当作当前可调用 API。

```mermaid
flowchart LR
    A[离线训练导出的 Gaussian PLY] --> B[CPU Gaussian loader]
    B --> C[PreparedGaussianAsset]
    C --> D[RenderAssetManager 提交与缓存]
    D --> E[Renderer GaussianHandle 与不可变 GPU 数据]
    E --> F[GaussianSplatComponent]
    F --> G[RenderFrameData 高斯实例快照]
    G --> H[每视图投影和全局排序]
    H --> I[Gaussian 图形 Pass]
    J[不透明场景颜色与深度] --> I
    I --> K[透明层和后处理]
```

建议分工：

| 建议新增对象 | 职责与边界 |
| --- | --- |
| `GaussianAssetData` / `PreparedGaussianAsset` | CPU 数据、SH degree、局部 bounds、导入元数据、诊断；后台准备时不碰 RHI/Scene |
| `GaussianImportSettings` | 来源格式 profile、轴转换、单位、颜色编码、异常值策略；参与资源缓存 key |
| `GaussianHandle` | renderer 类型化代际句柄，单独资源池；内部聚合几何/SH Buffer 和 chunk 描述 |
| `RenderAssetManager::LoadGaussianAsset` | 解析/提交的同步便利入口，返回 handle 或显式错误；可后续增加异步入口 |
| `IRenderer::CreateGaussianAsset` / `DestroyGaussianAsset` | 建立/释放聚合 GPU 资源；部分创建失败时回收已创建 Buffer |
| `GaussianSplatComponent` | handle、可见性/layer、外观开关；变换来自 SceneNode，不持有 GPU 指针 |
| `GaussianSplatSubmission` | handle、不可变 model transform、layer、实例稳定标识、可选 tint/opacity；只有每资产实例一条 |
| `GaussianSplatRenderer` | renderer 内部模块：build graph、每视图工作集、预处理、排序、绘制、统计 |
| `GaussianSplatPassDesc` / `RenderGaussianSplatPass` | 建议的后端中立专用录制入口：技术、已解析 Buffer、排序数量、view、颜色/深度 attachment |

`GaussianSplatRenderer` 应从一开始由渲染层持有，通过默认管线接入。示例只负责创建资产、组件、相机和 UI；不要让示例绕开默认管线自己维护一套常驻渲染器。

资源生命周期：

1. `ResourceLocator` 解析逻辑路径；CPU loader 在隔离数据中完成校验与准备。准备失败不污染缓存。
2. 在 renderer 所属线程提交，静态 Buffer 上传一次，成功后才发布 handle。首版允许在加载界面同步提交；不要把纹理 upload ticket 当作已有通用异步 Buffer 上传器。
3. Scene 提取只复制 handle 和变换等小数据，不复制百万个高斯。执行图的 lambda 捕获本帧值/安全快照，不捕获可被主线程修改的组件指针。
4. 只有所有待执行帧快照都不再引用旧 handle，才使它失效；随后用 `RetireBuffer` 保留已经提交的 GPU 存储直到 fence 完成。**GPU 延迟释放不能单独解决“CPU 队列里尚未执行的快照”问题。**
5. 同一资产多个实例共享静态 Buffer；投影/排序输出按视图、按帧隔离。卸载与失败清理保证单一所有者。

不建议把 Gaussian 直接当成 `Model` 中的一组 `Mesh`。未来容器可组合 Mesh 和 Gaussian，但底层渲染资源应各自保留清晰类型。

## 6. 资产导入与数据契约

### 6.1 首版 PLY profile

首版明确支持“GraphDeco 风格的、未压缩 Gaussian PLY”，先实现 `binary_little_endian 1.0`，再补 ASCII 以便人工构造测试。遇到 big-endian、压缩 PLY、SPZ、SOG 或非本 profile，返回明确不支持错误，不猜数据含义。

字段按**属性名和声明类型**读取，不按固定文件偏移读结构体。下表来自 [GraphDeco 的保存/加载实现](https://github.com/graphdeco-inria/gaussian-splatting/blob/main/scene/gaussian_model.py)，仅用于格式语义说明。

| 字段 | 文件中的含义 | 导入动作 |
| --- | --- | --- |
| `x, y, z` | 中心 | 校验有限值，再做轴/单位转换 |
| `scale_0..2` | 对数尺度 | `s = exp(scale)`，之后校验有限且大于零 |
| `rot_0..3` | 四元数，顺序 `w,x,y,z` | 按该顺序构造并归一化；不能当 `x,y,z,w` 原样拷贝 |
| `opacity` | logit | 数值稳定的 sigmoid，得到 `[0,1]` 中的 `α₀` |
| `f_dc_0..2` | RGB 三通道的 SH 常数项 | 保留为系数；SH0 显色约为 `0.5 + 0.2820947918 * f_dc` |
| `f_rest_*` | 更高阶 SH | 按数字后缀排序；文件按颜色通道分组，需重排到约定的运行时顺序 |
| `nx, ny, nz` | 常见占位字段 | 不作为真实表面法线使用 |

degree 为 `L` 时，每颜色通道有 `(L+1)^2` 个系数；`f_rest` 总数应为 `3*((L+1)^2-1)`，即 `0 / 9 / 24 / 45`。拒绝缺号、重复字段、错误数量或高于 3 的 degree；不能悄悄把 SH3 当 SH0。对于 SH3，`f_rest_0..14` 是 R 的 15 个非 DC 系数，`15..29` 是 G，`30..44` 是 B。

导入校验至少包括：头长度与点数上限、计数/stride 乘法溢出、文件截断、必要字段类型、NaN/Inf、零四元数、exp 溢出、过大尺度、无效 SH。未知标量字段可以跳过；未知 list 属性/额外 element 必须正确跳过或明确拒绝，不能导致 vertex 起点错位。

默认严格失败并报告点号、字段和原因；可选容错模式允许丢弃坏点，但必须统计并提示。高斯数、CPU/GPU 内存预算都是显式配置，不能相信外部文件声明的容量。错误结果不使用异常穿过引擎边界。

### 6.2 坐标、尺度与 SH 方向

PLY 本身没有可靠的通用“向上轴/单位/颜色空间”约定。保存导入 metadata：来源 exporter/profile、`source_to_engine_basis`、`unit_scale`、可选重定中心、颜色编码与滤波模式。默认基变换为单位阵，并在调试视图显示轴；不自动套用某个示例的旋转角度。

设正交轴变换为 `B`，单位比例为 `u > 0`：

```text
μ_engine = u * B * μ_source + import_translation
Σ_engine = u² * B * Σ_source * transpose(B)
```

协方差可以安全表达导入时的轴反射；不要试图把反射硬塞进普通旋转四元数。把 SH 保存在来源坐标的方向基中，并保留 `B`：运行时把观察方向变回来源方向后再求 SH，从而避免首先实现高阶 SH 系数旋转。

首版节点变换限定为平移、旋转、正的均匀缩放。若节点旋转为 `R_node`，评估方向使用：

```text
d_world  = normalize(μ_world - camera_world)  // 相机指向高斯，与参考方向保持一致
d_source = transpose(B) * transpose(R_node) * d_world
```

这能让旋转资产时，视角相关外观随资产一起旋转。视线向量不可反号；相机与中心几乎重合时要有确定的安全方向。非均匀缩放、shear、运行时负缩放先返回不支持诊断；后续几何协方差可用 `A*Σ*Aᵀ` 扩展，但 SH 外观语义需要同时定义。

若导入参考相机，明确其 camera-to-world/world-to-camera 以及前向轴；不能仅复制 COLMAP/GraphDeco 矩阵。使用不对称测试物、相机轴和已知训练视角共同校准。

### 6.3 首版 GPU 布局

优先 float32 和显式 `float4`/`uint` 布局，让三个后端容易核对。不要使用 `bool` 或依赖 `float3` 的隐含填充。静态几何可预计算为对称协方差的六个独立分量。

建议每高斯静态几何 48 字节：

```text
float4 centerOpacity  // x, y, z, alpha0
float4 covariance0   // xx, xy, xz, yy
float4 covariance1   // yz, zz, reserved, reserved
```

SH 放独立 Buffer：逻辑顺序 `[basis][RGB]`；SH3 为 48 个 float，可打包为 12 个 float4，即 192 字节/高斯。SH0 单独版本可填充到 16 字节。C++ `sizeof/offsetof`、反射结果和 Slang 索引必须由测试共同确认。

每视图投影输出建议预留 64 字节，包含屏幕中心、device depth、conic、边界半径、颜色/不透明度及有效标志。排序仅移动 `(uint key, uint projectedIndex)`，不移动整个高斯。

所有输入按 `RHIBackendCapabilities::max_storage_buffer_range` 分 chunk；非零 descriptor offset 满足 `min_storage_buffer_offset_alignment`。百万级 SH3 的单个 Buffer 范围可能超出某些设备上限，不能用“显存够”代替 descriptor 范围检查。每 chunk 独立 dispatch，并写入全局投影表的对应区间，之后统一排序；不需要 bindless 或一次绑定全部资产。

首版全局 projected table 与 key/index 工作 Buffer 也必须满足单次绑定的范围限制，据此计算每视图总高斯数上限；超限明确失败或由业务选择低密度资产。仅分块输入不能解决输出表超限，跨多个输出 Buffer 且保持排序顺序的绘制留到大场景阶段。

首版直接加载 PLY 即可。测得加载/文件体积成为瓶颈后，再增加带 magic、version、endianness、数量、bounds、SH degree、导入 metadata 和源文件指纹的离线运行时格式；不要把 GPU 句柄序列化到磁盘。

## 7. 投影、排序与绘制算法

### 7.1 三维协方差到屏幕椭圆

基础关系：`Σ = R * diag(s²) * Rᵀ`。协方差的特征向量决定长短轴方向，特征值决定轴长度的平方。投影是高斯中心附近的一阶近似。[gsplat 数学说明](https://docs.gsplat.studio/main/apis/rasterization.html)

为避免直接搬用 `+Z` 相机公式造成符号错误，以下给出从 Leisure 矩阵契约推导的通用 Jacobian：

```text
p_view = V * M * float4(μ_local, 1)
c      = P * p_view
ndc    = c.xyz / c.w
screen = viewport_origin + ( (ndc.x + 1)*width/2, (1 - ndc.y)*height/2 )

Jx =  width/2 * (P.row0.xyz*c.w - c.x*P.row3.xyz) / (c.w*c.w)
Jy = -height/2 * (P.row1.xyz*c.w - c.y*P.row3.xyz) / (c.w*c.w)
J  = rows(Jx, Jy)  // 2x3，单位为像素/观察空间单位

A        = linear_part(V * M)
Σ_view   = A * Σ_local * transpose(A)
Σ_screen = J * Σ_view * transpose(J) + epsilon_pixel * identity2
Q        = inverse(Σ_screen)
```

`P.rowN` 表示数学上的行，不是 GLM 的 `matrix[N]` 列。上式在 `c.w` 有效时也可覆盖普通正交投影；首版测试先覆盖透视。若便利 API 只给 `view_proj`，必须补齐真实 `view/projection` 再启用 Gaussian，不能把默认单位矩阵当有效相机。

关键约束：

- 使用真实 framebuffer viewport 尺寸和左上原点；`SV_Position.xy` 的像素中心是半整数，投影中心也采用一致的连续像素坐标，不能重复加减半像素。
- 正观察深度为 `d = -p_view.z`；不要按距相机欧氏距离排序，也不要直接按世界 Z 排序。
- 在除以 `c.w` 前剔除中心位于 near 后/相机后的点。跨 near 的大高斯在基础路径可能跳变，必须记录为近似限制；后续改善不能以 NaN/无界矩形为代价。
- 只剔除投影椭圆 bounds 完全位于视口外的高斯，不能仅用中心判断左右/上下不可见。资产粗剔除 bounds 必须包含高斯尺度。
- `epsilon_pixel` 单位为像素平方；可从经典路径常用的 `0.3` 起步，但它是可记录的滤波参数，不是物理尺度。[参考投影实现](https://github.com/graphdeco-inria/diff-gaussian-rasterization/blob/main/cuda_rasterizer/forward.cu)
- 检查 `det(Σ_screen)`、特征值和所有输出的有限性；极大 footprint、near 裁剪与小半径剔除计数进入调试统计。
- 不在 Slang 添加 D3D12/Vulkan/Metal Y-flip；现有 Vulkan 负 viewport 已负责原生映射。

用双精度 CPU 实现计算同一组小数据的 `screen/Σ_screen/Q/depth`，作为长期测试 oracle。

### 7.2 可控的支持范围与片元 Alpha

二维高斯的尾部理论上无限，运行时必须截断。基础实现建议固定一种有说明的支持策略：`alpha_min = 1/255`，当中心 `α₀ > alpha_min` 时取 `k² = 2*ln(α₀/alpha_min)`，否则剔除。屏幕轴对齐 bounds 可取 `rx=k*sqrt(Σ_screen.xx)`、`ry=k*sqrt(Σ_screen.yy)`，加一个像素的保守取整边界。不要只根据未旋转的原始 scale 估计 bounds。

在 fragment 中：

```text
delta = pixel_center - gaussian_center
power = -0.5 * dot(delta, Q * delta)
alpha = min(alpha_max, alpha0 * exp(power))
if invalid or alpha < alpha_min: discard
return float4(color * alpha, alpha)  // 预乘 Alpha
```

`alpha_max` 可从 `0.99` 起步。所有阈值写入质量配置与基线报告；默认不启用小点剔除以免先丢细节。与参考查看器对照时统一它的支持范围、低通、Alpha 阈值及 early-out 设置；例如其 3σ 半径与上述按 Alpha 截断并非逐像素完全等价，差异应能解释。

顶点阶段按 `SV_VertexID` 产生两个三角形、6 个顶点，不必分配百万份顶点数据。矩形角点以 `clip.xy += ndc_delta * clip.w` 展开，保持中心的 `clip.z/clip.w`；无效条目输出固定裁剪外的退化几何。fragment 使用屏幕位置计算 conic，可避免错误的透视插值。

### 7.3 全局稳定排序

对当前视图/合成层内所有 Gaussian 实例统一处理。多个资产各自排序再按资产中心排序，在彼此交错时仍错误，因此不能作为正式多实例方案。

1. 为每个实例分配确定的全局投影区间；实例顺序由稳定标识决定，区间内部按原始高斯索引排列。
2. 预处理写 `(key, projectedIndex)`；对有限且为正的 `d`，使用 `key = ~asuint(d)` 并按无符号升序排序，即远到近。无效条目使用 `UINT_MAX`，排在末尾。
3. 用稳定的 LSD radix sort，例如每轮 8 bit、共 4 轮。相同深度保留初始确定顺序。
4. 每轮拆为 histogram → 多级 exclusive scan → stable scatter，乒乓切换 key/index Buffer。计数和局部 rank 不能依赖无序 atomic add 的返回次序来冒充稳定排序。
5. 跨 workgroup 的 scan 用多 dispatch/图依赖；`GroupMemoryBarrierWithGroupSync` 仅同步一个 workgroup，不能用它同步整个 GPU。
6. 使用普通 32 位整数、groupshared 和有界组大小，首版不强制 64 位 atomic 或固定 32-lane subgroup。wave 优化须有 capability/fallback。

首版 CPU 已知总输入数 `N`，固定 `Draw(6,N)`，无效项由 vertex 丢弃；无需同步回读可见数。若使用 padded sort 数量 `Npad`，padding 必须标无效，绘制仍为 `N`。`N=0` 不创建零字节 Buffer、不发空 dispatch/draw。

输入/调度上限须考虑 Buffer 范围、索引位宽和 dispatch 维度；超过单维 dispatch 上限时使用明确的二维展开或分段 dispatch，不截断 group count。首版每帧/每视图排序；先不要通过“隔几帧排序”掩盖成本与画面错误。

### 7.4 混合状态

四边形按远到近提交，输出预乘颜色，设置：

```text
color: src = One, dst = OneMinusSourceAlpha, op = Add
alpha: src = One, dst = OneMinusSourceAlpha, op = Add
depth test = enabled, compare = LessOrEqual
depth write = disabled
cull = None
```

这样颜色满足 `C_out = α*c + (1-α)*C_dst`。不要把已经乘过 Alpha 的 RGB 再配 `SourceAlpha`，否则会重复乘。也不要把论文的前到后累积公式直接配这组后到前 blend。

深度测试使用高斯中心深度，只能近似处理 Gaussian 与 Mesh 的交界。高斯**不写主 depth**，避免一片透明尾部遮住后续内容。后续 tile renderer 可以在逐像素合成时读取 opaque depth，但若仍采用中心深度，同样不等于真实几何交界。

## 8. RenderGraph 与现有场景管线的接入

### 8.1 默认管线中的位置

目前 `Renderer::AddForwardScenePasses` 仅在场景需要颜色/深度快照或透明边界时拆分 opaque/transparent；否则可能把整场景画在一个 pass 内。`AddDefaultFramePasses` 在无后处理等条件下还会直接走 backbuffer。因此不能简单追加一个最后的 Gaussian pass。

建议在有 Gaussian submission 时强制建立 HDR 场景输出，并使用明确顺序：

```mermaid
flowchart TD
    A[Gaussian 静态资源与帧快照] --> B[GS ProjectAndKey]
    B --> C[GS Radix Histogram / Scan / Scatter]
    D[Forward Opaque 或 Deferred Lighting] --> E[GS Raster]
    C --> E
    E --> F[普通透明 priority 层 / 按语义生成颜色快照]
    F --> G[Bloom / Tone Mapping / Present]
    G --> H[OverlayUI / ToolUI]
```

改造控制在场景合成边界：

- 提取可复用的“opaque 输出 → Gaussian → ordinary transparency”尾部；不要为 3DGS 复制整套 `AddForwardScenePasses`。
- 主体调用仍在 renderer 内部，`Engine::SetRenderGraphCallback` 可用于例子的额外 debug pass，但它运行在默认场景 pass 追加之前，不能作为唯一的插入方案。
- Gaussian 消费 `SceneRenderGraphOutputs` 的 HDR color/depth，再返回最新版本。没有 Gaussian 时保留现有空路径开销与行为。
- 首个可用版本覆盖 Forward；M5 在 Deferred Lighting 之后接同一模块，并显式补足普通透明阶段、skybox/背景及快照契约，不假设现有 Deferred 已经具备该尾部。

### 8.2 资源声明与同步

| Pass | 读取 | 写入 | 必须保证的依赖 |
| --- | --- | --- | --- |
| `GS ProjectAndKey` | 静态几何/SH、实例与相机参数 | projected table、初始 key/index | CPU 输入上传完成后读取；多个 chunk 的输出范围正确保留 |
| `GS SortHistogram` | 本轮 key/index | histogram | preprocess/scatter 的 storage write → compute read |
| `GS SortScan` | histogram、分级 block sum | offsets | 每个 scan 层级是单独图节点或具备明确中间 barrier |
| `GS SortScatter` | key/index、offsets | 另一份 key/index | UAV 写入后供下一轮读取 |
| `GS Raster` | projected table、最终排序、opaque depth attachment | HDR color 的新版本 | compute write → vertex/fragment read；color Load 保留前序颜色 |

使用现有 `ReadStorageBuffer` / `WriteStorageBuffer`、`ImportBuffer` 与显式状态契约；瞬态 scratch 走图资源池。每次写产生新版本，后继传递返回的 view。乒乓 Buffer 不允许在同一 pass 对同一重叠范围既声明只读又写入，也不能依赖 pass 名称或插入顺序代替资源依赖。

`GS Raster` 的 depth 只测试、不修改。当前 builder 公开便利接口主要是 `WriteDepth`；建议新增 **`ReadDepthAttachment` 的类型化声明**，接通编译器与 recorder 的只读 depth 状态，复用已有 `DepthRead` 枚举。该声明消费前序 depth 版本，不产生新的深度内容；opaque depth 原 view 可继续返回给下游。

这不仅是 builder 加一个方法：当前原生 attachment 录制仍有固定切到 `DepthWrite` 的路径。需要为 RHI attachment 录制补充后端中立的只读语义，D3D12 选择合法只读 DSV/状态，Vulkan 的 attachment layout 与 barrier 一致，Metal 的 depth-write 和 load/store 行为一致；`Load` 保留深度，不能在只读 pass 清深度。基础渲染验收覆盖这条链路，不能只有 PSO 的 `depth_write=false`。

采样 depth 和作为 attachment 使用 depth 是两个不同访问契约。若需要 shader 采样，采用已有 `R32_SFLOAT` 快照模式，或完成三后端合法只读 depth view 的支持；不能同时把同一纹理当可写 depth attachment 与 sampled texture。

生命周期依赖由最终 scene color → presentation 保活，不要对所有 GS pass 一律 `SetSideEffect()`。调试用回读才需要显式导出/副作用。先在同一 graphics queue 上完成所有 Compute/Graphics，不把 async compute 队列调度作为首版依赖。

审计实际 RHI barrier：D3D12 UAV→SRV/attachment 状态；Vulkan stage/access；Metal encoder 边界与资源依赖。共享 shader 中不出现原生 API 分支。

### 8.3 多视图与工作集

每个 `RenderView` 使用自己的矩阵、viewport、layer mask、projected table 与排序结果。共享静态输入，不能共享不同相机的排序。图临时资源可按不重叠生命周期复用，但帧槽 fence 完成前不能覆盖。

第一阶段示例可以只有一台相机，正式 API 从开始保留 view 维度。M4 加双视口测试：不同朝向看到不同顺序，viewport offset 与 resize 后投影正确。渲染到纹理的 Gaussian 路径与默认 backbuffer/HDR 路径共用构图函数，不依赖屏幕分辨率全局变量。

## 9. 颜色、遮挡、透明与后处理约定

### 9.1 明确区分参考画面与引擎线性颜色

SH 输出的数值域由训练输入/导出约定决定。**不能只看 PLY 就断言它是物理线性 HDR 辐射值，也不能直接对每个 SH 系数做 sRGB 解码。** SH 先对当前方向求值，再根据 metadata 处理求得的颜色。

建议保留两个明确模式：

| 模式 | 做法 | 用途 |
| --- | --- | --- |
| `EngineLinear`，游戏默认 | 求值 SH；若来源声明为 sRGB 编码颜色，先转线性，再以线性预乘 Alpha 合成到 HDR scene | 与 Mesh、Bloom、透明层和最终 sRGB attachment 一致 |
| `ReferenceEncoded`，仅调试 | 在 float RT 内按来源编码值合成到指定背景；合成结束整体解码成线性后交给 sRGB present；关闭曝光、Bloom、tone mapping | 单独 Gaussian 场景与对应参考 renderer 对比 |

来源本来就是线性颜色时不再解码。`EngineLinear` 中“先逐点解码后混合”和参考实现“在编码空间混合”数学上不等价，因此不承诺两者逐像素相同。`ReferenceEncoded` 不用于普通 Mesh 混合场景；它的误差判断必须与模式一致。

按来源 profile 定义 SH 输出负值裁剪、是否限制上界、外部 exposure 文件的处理；首版不读取逐训练相机 exposure 时要记录这一限制。`0.5 + SH(d)` 不是第二次打光。引擎 HDR texture 只是合成容器，不会把 LDR 训练内容变成真实 HDR。

### 9.2 与其他内容的组合

| 内容 | 首版行为 | 限制 |
| --- | --- | --- |
| 不透明 Mesh | 先渲染 color/depth，Gaussian 做中心深度测试后覆盖 | 几何交界是近似；大高斯穿过表面可能出现边缘错误 |
| 多个 Gaussian 资产 | 同层内按高斯统一排序 | 不允许“资产 A 全部先画、B 全部后画”代替全局排序 |
| 普通透明 Mesh/粒子 | Gaussian 作为明确背景层，之后绘制普通透明 | 与 Gaussian 相互穿插不保证正确；首版示例避免此类布局 |
| 折射 | 保持 `scene_color` 为 opaque-only；需要包含 Gaussian 时在其后生成 `composited_scene_color` 快照 | 现有折射 depth 仍是 opaque depth，不声称得到 Gaussian 表面 |
| Skybox | 作为最远背景先合成 | 不能在 Gaussian 后用未被 GS 写入的 depth 覆盖整片背景 |
| Bloom / Tone Mapping | `EngineLinear` 下在 GS 合成后处理 | 参考对比须关闭；曝光会影响与照片的相似度 |
| DOF 等深度效果 | 首版不承诺对 Gaussian 正确；示例默认关闭深度相关效果 | 主 depth 不含 GS，直接套用会按背景/后方 Mesh 深度模糊 |
| Shadow / PBR / Fog | 默认不参与，需要独立后续设计 | 含拍摄光照的颜色再次照明可能重复；雾也不能只靠对象中心随意处理 |
| Physics / Picking | 使用显式碰撞/拾取代理或资产 bounds | 高斯中心/密度不是可靠封闭表面；bounds 命中不是精确表面命中 |

如果需要更好的深度效果，后续输出单独的 `GaussianDepth` 与 coverage，明确它是期望深度、累积 Alpha 首次越阈值深度还是其他统计值；通过效果专用输入使用，不直接覆盖主 opaque depth。半透明/多层情况下不存在唯一正确的“表面深度”。

## 10. 内存、性能与后续扩展

### 10.1 先建立可解释的预算

以下只是按第 6 节候选布局计算的**预算**，不是当前引擎实测结果。按十进制 MB，单资产 `N=1,000,000`、SH3：

| 数据 | 字节/高斯或分辨率 | 约占内存 |
| --- | --- | --- |
| 静态几何 + SH3 | `48 + 192` | 240 MB，共享、不逐帧复制 |
| 每视图 projected table | 64 | 64 MB/活动工作集 |
| 排序 key/index 乒乓 | `8 * 2` | 16 MB/活动工作集 |
| histogram / scan scratch | 由 block size、radix 和层数决定 | 单独计算和报告，不能忽略 |
| HDR RGBA16F 颜色 | `width*height*8` | 1080p 约 16.6 MB/张 |
| D32 / R32 depth | `width*height*4` | 1080p 约 8.3 MB/张 |

仅前三项就是约 320 MB；若三个帧槽都保留投影/排序工作集，是 `240 + 3*(64+16) = 480 MB`，尚未计入其他资源。多资产多实例时，静态内存按唯一资产计，工作集按参与当前视图的所有实例高斯数计。

导入时还会存在 PLY 原数据、CPU 解码数据和上传 staging；要测峰值而非只测稳定显存。发布 GPU 资产后按配置释放 CPU 明细，仅保留 bounds/metadata；用于 debug 的保留行为必须可关闭。拒绝超预算应早于大分配；加载新资产失败仍保留旧资产。

通过图内 GPU timestamp 分开记录 preprocess、sort 各阶段、raster、composite；再看总 CPU/GPU 帧时间。高斯数相同但屏幕覆盖率不同，成本可相差很大，所以不能只用“百万点多少 FPS”评价。

### 10.2 按瓶颈决定优化

| 实测瓶颈 | 优先措施 | 注意 |
| --- | --- | --- |
| 静态资产/带宽 | SH degree 降级、半精度/量化、分块和运行时格式 | 量化前后固定相机与转动视频对照 |
| 排序成本 | GPU compact、可见数驱动、radix 优化、有限场景中复用排序 | 添加间接绘制前先确认排序是否真的主导 |
| 大量重叠片元 | tile-based Compute 合成、early termination、屏幕空间 LOD | 容量与近裁面病态 footprint 必须同时解决 |
| 场景很大 | chunk bounds、空间层级、渐进加载/LOD | 按空间块独立排序不能破坏同像素全局可见顺序 |
| 缩放/远处闪烁 | 与训练匹配的过滤与抗锯齿 | 学习 Mip-Splatting；不能仅加一个 blur 就声称完整支持 |
| 转动时 popping | 更精确的深度/分层重排 | 学习 StopThePop，单纯加快中心深度排序无法根治 |

原理参考：[Mip-Splatting](https://niujinshuchong.github.io/mip-splatting/)、[StopThePop](https://r4dl.github.io/StopThePop/)。

### 10.3 选择 tile 路线时需要补什么

推荐流程是 preprocess → 每高斯覆盖 tile 计数 → prefix sum → 生成 `(tileID, depth, gaussianID)` 重复列表 → 排序 → tile range → 每 tile 像素前到后累积 → 合成。可从 16×16 tile 验证，但需按硬件调整。参考 [原始 rasterizer 的组织方式](https://github.com/graphdeco-inria/diff-gaussian-rasterization/blob/main/cuda_rasterizer/rasterizer_impl.cu)。

需要提前设计：

- 重复条目数 `M = sum(tilesTouched)` 可能远大于 `N`；设容量/字节预算，scan 和写入做溢出检查。超限给出可见诊断或退回四边形路径，不能越界或悄悄截断高密度 tile。
- `(tileID, depth)` 可用两个 uint 的稳定多轮排序，不必强制 shader 64 位类型。tile 内采用近到远，和基础四边形路径顺序相反。
- 前到后累积：`C += T*alpha*color; T *= (1-alpha)`，足够小的 `T` 才可提前结束；最后 `C += T*opaqueColor`。不能把这个结果再次当未预乘颜色 blend。
- Compute 输出可先写像素 Storage Buffer，再由 fullscreen 读出；若改用 `RWTexture2D`，必须贯通 Slang 反射、RHI descriptor、纹理 usage/view、三个后端和 RenderGraph 的 storage texture 访问接口。只有图中的枚举还不够。
- 若采用 GPU compact/间接命令，另行增加 renderer/RHI `DrawIndirect` / `DispatchIndirect` 及参数结构、barrier 和 conformance。D3D12、Vulkan、Metal 分别映射原生命令，而不是在公共接口暴露它们。

tile 与四边形应共用资产、投影/SH 数学、质量配置和场景合成协议，作为内部可切换实现，而不是第二套业务 API。

## 11. 分阶段手动开发计划

按验收点推进，不承诺尚未测量的帧率或开发天数。每阶段尽量形成一个可独立运行和检查的提交。

### M0：基础学习、数据与数学基线

- 阅读第 13 节前四项；看演示，再阅读论文渲染部分，不必先学习反向传播推导。
- 写离线/测试用的双精度 CPU 投影、SH、混合与排序参考。
- 构造单个球状高斯、斜长椭球、前后红蓝高斯、非对称坐标轴场景，保存相机和预期值。
- 定下颜色模式、像素坐标、四元数、SH 系数顺序和 Alpha 截断约定。

验收：可手算/数值核对单点中心与椭圆方向；前后交换确实改变颜色；右手坐标与屏幕 Y 映射一致。

### M1：资产与场景数据链

- 新增 PLY loader、CPU result、导入 settings、缓存 key 和坏数据诊断。
- 新增 renderer Gaussian handle/资源池，GPU 静态 Buffer chunk 上传与失败清理。
- 新增组件、Scene 提取和 `RenderFrameData` submission；两个场景实例共享一份源数据。
- 加载路径使用 `game://gaussian_splatting/...`，支持中文物理路径，小资产和许可说明随示例提供。

验收：格式错误可定位；加载/卸载不泄漏；过期 handle 不解析到新资源；变换、可见性和 layer 提取正确。

### M2：最小 GPU 画面

- 使用 `gaussian_splatting_synthetic` 验证 renderer 内部基础路径，已有默认管线在存在 GS 时创建 HDR 输出。
- 实现 Slang 协方差投影、SH0、屏幕四边形、预乘 Alpha、opaque depth test，并接通只读 depth attachment 的图/RHI 契约。
- 用少量高斯 CPU 参考排序帮助确认结果；该模式留作 debug，不作为性能路径。
- ToolUI 显示点数、颜色模式、无排序/有排序、中心点/椭圆、单点索引和错误计数。

验收：单点/重叠/旋转/近裁剪的固定截图正确，没有 backend flip；空资产稳定；黑白背景无错误暗边。

### M3：GPU 排序与完整视角颜色

- 实现稳定 radix sort 与多级 scan，各阶段图内同步；完成 SH1–SH3 与实例旋转后的方向求值。
- 多资产/多实例统一排序，使用固定输入容量绘制；GPU 工作集按 frame slot 隔离。
- 使用 `gaussian_splatting_bonsai` 检查真实场景，另建立 1 万、10 万、100 万点档位，记录实际设备名、分辨率、点数、覆盖率和各 pass 耗时。

验收：随机/重复 key 的排序结果与 CPU 一致；无逐帧同步回读；连续相机移动不出现因为排序稳定性错误造成的闪烁；真实 PLY 的形状与视角变化可对照。

### M4：Forward 场景集成与首版交付

- 完成 opaque → GS → transparent → post processing，含无后处理与有后处理两条路径。
- 验证只读 depth attachment 与后续透明 pass 的状态切换；保留颜色/深度快照语义及 transparent priority 边界。
- 加双视口、Render Texture、resize、组件隐藏/删除/换资产、渲染线程队列与资源退休测试。
- 增加带碰撞代理的小型可行走场景，明确展示 Mesh/GS 交界近似和透明限制。
- 更新 README、示例说明、相关架构文档和 `.agents/skills/leisure-engine/` 的能力清单。

验收：D3D12 上可加载、观察和移动一个真实小场景；关闭 GS 后已有模型/后处理行为保持；开关和卸载无验证错误；打包后从其他工作目录启动正常。M0–M4 结束可称为“Forward 基础 3DGS 支持”。

### M5：Deferred 与后端验证

- 将相同 GS 合成接到 Deferred Lighting 后，补齐所需普通透明/背景尾部；不向 GBuffer 写伪法线/粗糙度。
- Windows 下 D3D12/Vulkan 跑同一资产和固定相机；审计 descriptor、结构布局、barrier 与 viewport。
- Metal 完成 MSL 编译/反射及 native smoke 后再标记运行通过；没有 macOS 环境时明确保留“待原生验证”。

验收：Forward/Deferred 的 GS 颜色/方向一致；第二后端无缺图、翻转和明显色差；记录各后端真实验证范围。

### M6：按测量结果优化

- 从第 10 节挑一个主导瓶颈，先设置可测目标，再实现 compression/LOD/indirect/tile 中必要的部分。
- 不把全套 GPU-driven 基建、全功能编辑器或训练器纳入同一阶段。

验收：在固定资产、硬件、相机轨迹和画质下有可重现改善；内存和画质代价可量化。

## 12. 文件改动地图与验收方法

### 12.1 建议改动地图

新文件名是建议，不表示仓库中已存在。

| 路径 | 改动 |
| --- | --- |
| `engine/include/leisure/core/gaussian_asset.h`（新增） | CPU 格式、导入 settings/result、metadata |
| `engine/src/core/gaussian_asset.cpp`（新增） | PLY 解析、字段转换、验证；必要时拆内部 parser |
| `engine/include/leisure/core/resource_manager.h`、`engine/src/core/resource_manager.cpp` | CPU Gaussian 准备/缓存入口 |
| `engine/include/leisure/core/render_asset_manager.h`、`engine/src/core/render_asset_manager.cpp` | GPU 提交、缓存、加载诊断和清理 |
| `engine/include/leisure/render/handles.h`、`renderer.h` | Gaussian handle 与专用资源/录制契约 |
| `engine/include/leisure/scene/gaussian_splat_component.h`（新增）、`scene/node.h`、`engine/src/scene/node.cpp`、`scene.cpp` | 组件注册、提取、可见性/layer |
| `engine/include/leisure/render/frame_data.h` | Gaussian submission 列表 |
| `engine/src/render/gaussian_splat_renderer.h/.cpp`（新增） | 独立内部模块，图构建、投影/排序/绘制与统计 |
| `engine/src/render/renderer_impl.h/.cpp`、`deferred_rendering.cpp` | 模块所有权、default frame 接入、透明/快照边界 |
| `engine/include/leisure/render/render_graph.h`、`engine/src/render/render_graph.cpp` | 必要的只读 depth attachment 便利接口/验证；复用现有 Buffer 图能力 |
| `engine/include/leisure/rhi/rhi_command_buffer.h`、`engine/src/rhi/backend/` 下三个后端 | 只读 depth attachment 的录制语义、合法 view/state 和 conformance；不只改 graph 枚举 |
| `engine/shaders/gaussian_splatting/`（新增） | project、radix histogram/scan/scatter、splat vertex/fragment 和共享布局 |
| `examples/gaussian_splatting/`（新增） | 合成测试和 Bonsai 两个入口，共用查看器、ToolUI 和相机控制，附小型 PLY 和许可说明 |
| `engine/tests/gaussian_*_tests.cpp`（新增） | loader、数学、排序、图依赖、资源/场景集成验证 |
| `engine/CMakeLists.txt`、`examples/CMakeLists.txt`、shader 编译与 manifest 规则 | 注册源文件、测试、示例和 shader artifacts；检查新增子目录是否被构建规则覆盖 |
| `tools/example_smoke_runner.py` 及相关 baseline 配置 | 固定截图和性能报告默认覆盖合成示例，准备好实景模型后可显式选择 Bonsai |

RHI 的 indirect / storage texture 改动只在 M6 选择对应优化时增加，不作为基础四边形路径的先决条件。

### 12.2 正确性测试矩阵

| 类别 | 必测情形 | 判定方式 |
| --- | --- | --- |
| 导入 | SH0/1/2/3，属性乱序，ASCII/二进制，截断/坏数字/重复属性/容量超限 | 转换后的数值与手工期望一致；错误有资源与字段上下文 |
| 数学 | 单点、旋转椭球、各向异性、viewport offset、SH 方向和坐标转换 | double CPU oracle；良态输入相对/绝对误差先以 `1e-4` 为候选，病态输入检查安全拒绝 |
| 排序 | 0/1/非整 block 数量、全部同深度、随机深度、无效尾部、多资产交错 | GPU key/index 与确定性 CPU 排序逐项一致；重复 key 的稳定性保持 |
| 混合 | 红蓝重叠、黑白背景、低 opacity、前后交换 | 与 CPU 同模式/同阈值混合一致；检查是否重复乘 Alpha |
| 深度 | Mesh 在前/在后、空背景、近裁剪、大 footprint | 中心深度契约正确；已知几何交界近似单独记录 |
| 图与同步 | preprocess→多轮 sort→raster、未使用 pass 裁剪、Load 前序版本、depth 只读 | RenderGraph 编译图/barrier 检查，加原生 validation 与 GPU 读回 |
| 生命周期 | resize、隐藏/删除、切换资产、缓存清理、两帧以上在途、render thread 开关 | 无悬空 handle、资源覆盖、内存持续增长 |
| 管线 | Forward 有/无 post、Deferred、RT、双视图、UI、透明 priority/折射快照 | 相机与颜色一致；UI 总在最终呈现之后 |
| 平台/发布 | D3D12、Windows Vulkan、可用时 Metal；无开发 SDK 的打包目录 | 固定画面、编译反射与资源路径通过；未运行平台不记“已通过” |

真实场景至少保留 3 个固定相机与一段连续 orbit。与外部参考对照时锁定资产 hash、导入变换、相机内外参、分辨率、SH degree、背景、曝光、滤波和颜色模式。建议先让 `ReferenceEncoded` 小场景达到可解释的像素差，再评价 `EngineLinear` 的视觉结果；不使用不匹配的截图计算一个无意义 PSNR。

合成确定性测试可先以 8-bit 输出大多数像素不超过 1–2 级差异为候选门槛；抗锯齿边界/浮点累积误差另列。最终阈值由实测基线确定，不能放宽到掩盖翻转、错序或错误颜色空间。

性能报告至少记录：实际 adapter/backend、build 类型、分辨率、唯一资产点数/实例点数/可见数、SH degree、投影半径分布、CPU frame、GPU preprocess/sort/raster、稳态与加载峰值内存。关闭 vsync/FPS cap、固定轨迹，预热后采样足够帧数并报告中位数及高分位；读回调试与正式测量分开。

### 12.3 开发时的检查命令

以下命令使用 Windows 多配置生成器，适用于[离线 smoke 流程](EXAMPLE_SMOKE_TESTING.md)。准备和运行 Bonsai 的步骤见[示例说明](../examples/gaussian_splatting/README.md)。

```powershell
cmake -S . -B build -DLEISURE_BUILD_TESTS=ON
cmake --build build --config Debug --target gaussian_splatting_synthetic leisure_gaussian_tests leisure_gaussian_gpu_tests leisure_render_graph_tests leisure_resource_locator_tests
ctest --test-dir build -C Debug -R "gaussian|render_graph|resource_locator" --output-on-failure
```

引擎 shader 仍用仓库 `engine/shaders/compile_shaders.sh` 工作流，并更新相应 manifest；Windows runtime asset 构建还要验证 DXIL。新增 GPU 数学/排序测试须验证真实设备执行结果，不能只有 mock dispatch。

使用相同的合成数据、时间步和截图帧对比两个原生后端。

```powershell
.\build\bin\Debug\gaussian_splatting_synthetic.exe --graphics-backend=d3d12 --no-ui --fixed-frame 60 --fixed-dt 0.0166667 --screenshot artifacts/3dgs/synthetic-d3d12.bmp --exit-after-screenshot --perf-report artifacts/3dgs/synthetic-d3d12.json
.\build\bin\Debug\gaussian_splatting_synthetic.exe --graphics-backend=vulkan --no-ui --fixed-frame 60 --fixed-dt 0.0166667 --screenshot artifacts/3dgs/synthetic-vulkan.bmp --exit-after-screenshot --perf-report artifacts/3dgs/synthetic-vulkan.json
```

还要跑相关现有 `post_processing`、`pbr_refraction`、`render_texture` 回归；所有权改动运行 `tools/check_shared_ptr_allowlist.py`。公共 API 添加说明，能力变化同步仓库技能。纯本文档变更无需编译引擎。

## 13. 学习路径与资料

不需要一次读完。按下面顺序，每一步都带着一个实现问题阅读。资料访问日期：2026-10-31；移动分支文档会变化，正式采用代码时记录具体提交和许可证。

| 顺序 | 资料 | 带着什么问题阅读 |
| --- | --- | --- |
| 1，入门 | [原始项目主页：论文、视频、结果](https://repo-sam.inria.fr/fungraph/3d-gaussian-splatting/) | 3DGS 表示与 Mesh 有何区别？训练产物究竟是什么？先看视频，再读摘要和渲染部分 |
| 2，工程直觉 | [Aras：Gaussian Splatting is pretty cool!](https://aras-p.info/blog/2023/09/05/Gaussian-Splatting-is-pretty-cool/) | 为什么是投影的二维椭圆？四边形和 Compute tile 两条路线怎样取舍？ |
| 3，数学 | [gsplat Rasterization](https://docs.gsplat.studio/main/apis/rasterization.html) | 协方差、投影 Jacobian、SH degree、近裁面和滤波参数如何影响结果？注意它的相机约定与引擎不同 |
| 4，资产语义 | [官方 GaussianModel](https://github.com/graphdeco-inria/gaussian-splatting/blob/main/scene/gaussian_model.py) | 聚焦 `setup_functions`、`save_ply`、`load_ply`，理解 exp/sigmoid、四元数和 SH 排列；不必先读训练优化器 |
| 5，运行时实现 | [UnityGaussianSplatting](https://github.com/aras-p/UnityGaussianSplatting)、[其投影/SH shader](https://github.com/aras-p/UnityGaussianSplatting/blob/main/package/Shaders/GaussianSplatting.hlsl) | 如何组织 GPU 数据、排序和绘制？只借鉴数学/工程结构，不照搬 Unity 或其坐标翻转 |
| 6，可微实现参照 | [gsplat 源码](https://github.com/nerfstudio-project/gsplat) | 需要验证公式/滤波和产生参考结果时查阅；它不是本方案的游戏运行时依赖 |
| 7，自己制作资产时 | [COLMAP 官方教程](https://colmap.github.io/tutorial.html)、[Nerfstudio Splatfacto](https://docs.nerf.studio/nerfology/methods/splat.html) | 照片如何得到相机位姿，再如何训练/导出？先完成 viewer 再研究采集流程即可 |
| 8，性能进阶 | [原始 tile rasterizer](https://github.com/graphdeco-inria/diff-gaussian-rasterization/blob/main/cuda_rasterizer/rasterizer_impl.cu) | 为什么需要重复 tile 列表、scan、深度排序和 early termination？读流程而非移植 CUDA 工程 |
| 9，画质进阶 | [Mip-Splatting](https://niujinshuchong.github.io/mip-splatting/)、[StopThePop](https://r4dl.github.io/StopThePop/) | 缩放闪烁与转动 popping 分别由什么引起？哪些需要训练侧配合？ |

第一次动手建议从“一个椭球正确投影”开始，然后画“两层红蓝高斯”，最后才加载完整扫描场景。这样出错时能区分是解析、矩阵、SH、排序还是合成的问题。

## 14. 面向 Steam 发布的依赖与资产选择

本节针对实际可能采用的依赖，不要求先接入任何外部训练框架。

- 原始 GraphDeco 软件许可证限制商业使用，不能把其 CUDA 实现直接搬到拟商业发布的游戏里并默认无条件可用。学习论文/格式与复制软件代码是不同事项，正式采用前按实际版本确认授权。[GraphDeco LICENSE](https://github.com/graphdeco-inria/gaussian-splatting/blob/main/LICENSE.md)
- Aras 项目声明 MIT，gsplat 主项目声明 Apache-2.0，可优先作为工程参考候选；真正引用代码时仍需核对具体文件及第三方依赖、保留必要声明。[Aras LICENSE](https://github.com/aras-p/UnityGaussianSplatting/blob/main/LICENSE.md)、[gsplat LICENSE](https://github.com/nerfstudio-project/gsplat/blob/main/LICENSE)
- 训练工具许可、照片/扫描资产权利、预训练模型/示例数据的再分发条件分别记录，代码开源不自动覆盖这些资产。仓库只放自造微型测试数据或明确允许再分发的小资产；大扫描放外部资源目录，并记录来源、hash 和许可。
- 游戏包只包含 Leisure renderer、Slang 编译产物、选定资产及必要运行库，不包含 Python、PyTorch、CUDA 训练环境。遵循现有离线构建和资源打包契约。

## 15. 本文的验证范围

本方案已基于上述提交核对资源、场景快照、RenderGraph、RHI 命令/descriptor、Forward/Deferred 合成和粒子代码，并查阅所列第一方论文/文档/实现。结论区分了代码现状、设计建议与后续候选。

这次交付是文档，没有实现 3DGS、没有编译新增 shader、没有进行 GPU 性能测试。文中的内存数字是布局估算，时间/性能门槛需要开发时实测。后续若基线分支变化，优先重新核对第 3、8、12 节的接口和插入点，再按 M0–M4 推进。
