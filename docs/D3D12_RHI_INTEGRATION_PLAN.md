# Leisure Engine D3D12 RHI 接入方案

- 状态：Windows 实现与游戏验收已完成；macOS Metal、Linux Vulkan 的原生 CI 回归待执行
- 日期：2026-07-19
- 适用平台：Windows 11；不得改变 Vulkan/Metal 在 Windows、macOS、Linux 上的可用性
- 相关决策：[ADR 0003：RenderGraph 资源状态契约](ARCHITECTURE_DECISIONS/0003-render-graph-resource-state-contract.md)、[ADR 0004：RHI 后端契约](ARCHITECTURE_DECISIONS/0004-rhi-backend-contract.md)
- 测试基线：[RHI Conformance Test Plan](RHI_CONFORMANCE_TEST_PLAN.md)

## 1. 结论摘要

D3D12 不应作为现有 Vulkan 接口的机械翻译层接入。当前 RHI 已经覆盖设备、资源、管线、描述符、同步和交换链，但同步模型、队列族查询、格式定义、顶点输入和 push constant 等契约仍带有 Vulkan 偏置。若直接实现，会产生假的二进制 semaphore、按 location 猜测 HLSL semantic、超出 root signature 预算等长期问题。

接入分为两个连续工程：

1. 先完成一次后端无关的 RHI 契约收敛，并同步迁移 Vulkan、Metal。
2. 再实现原生 D3D12 后端，以现有 conformance tests、窗口测试和示例视觉回归为准入门槛。

关键技术决策如下：

- Windows 默认后端已在 D3D12 完成基线验收后切换为 D3D12；Vulkan
  作为显式回归后端和双后端构建选项继续保留。
- D3D12 基线为 Feature Level 12_0、Root Signature 1.1、Shader Model 6.0。更高特性必须通过能力查询启用。
- 初期使用 Windows SDK 自带的 D3D12/DXGI，暂不引入 Agility SDK；未来若确有现代特性需求，另立 ADR。
- 资源内存使用固定版本、源码随仓库管理的 D3D12 Memory Allocator；禁止 CMake 配置阶段下载依赖。
- 着色器继续只维护 Slang 源码，由同一套反射生成 Vulkan、Metal、D3D12 所需布局。DXIL 是正式离线产物，不维护独立 HLSL 副本。
- D3D12 后端私有化 `ID3D12*`、`DXGI_*`、`HWND`、root parameter、descriptor handle 等类型，公共头文件只出现引擎自有类型。
- 实现期间 Vulkan 和 Metal 必须持续通过回归测试，不能等 D3D12 完成后再集中修复。

### 1.1 2026-07-18 实施结果

本方案已完成 M0-M6 的 Windows 实现闭环，而不再只是预研设计：

- 原生 D3D12 device/queue/fence、D3D12MA 3.2.0、buffer/texture、graphics/compute、descriptor、swapchain、readback/capture、timestamp、ToolUI 与 IBL 已接入；
- Debug Layer、InfoQueue、DRED、硬件 adapter 选择和显式 WARP 路径已接入；
- D3D12 硬件 conformance 15/15、WARP conformance 15/15、Vulkan conformance 15/15 通过；同一 Windows 构建已编入两套后端并通过 D3D12/Vulkan 窗口交换链测试；
- D3D12 全量引擎目标和全部示例已编译，`primitives` 与 `gltf_demo` 固定帧截图 smoke 通过；
- `leisure_aquarium` 已使用 D3D12 完整运行和截图，实际场景为 325 次 scene draw，Debug Layer 无 correctness error；
- 尚未在当前 Windows 主机上执行 macOS Metal 与 Linux Vulkan 原生构建，因此它们仍是合并/发布前的 CI 门槛，不能以源码审查替代。

实现中确认了两个必须长期保留的约束：

1. Slang 的逻辑 `CombinedImageSampler` 在 DXIL 中会拆为独立的 `t#` 和 `s#` 命名空间，例如纹理 `t6` 可能配对 sampler `s0`。规范化反射必须同时记录两个寄存器，D3D12 root signature 不得假定二者编号相同。
2. D3D12 shader-visible sampler heap 的硬件上限为 2048。不能为每次 draw/bind group 复制一整张 sampler 表；后端必须缓存唯一 sampler descriptor，只在 bind group 中引用其 GPU handle。

### 1.2 2026-07-19 呈现一致性与性能复核

- 修复 D3D12 flip-model backbuffer 使用默认 UNORM RTV 的问题：native resource
  仍为 `B8G8R8A8_UNORM`，renderer attachment 改用兼容的
  `B8G8R8A8_UNORM_SRGB` RTV，并向上层报告 sRGB RHI format。
- 呈现配置已统一为后端中立 `PresentationPolicy`：`Synchronized`、
  `LowLatencyNoTearing` 和 `UncappedAllowTearing`，再由 Vulkan/D3D12/Metal 映射
  到 native present mode；frame-rate limit 与呈现策略独立。
- 固定 camera 的 `gltf_demo` 场景区域跨后端 MAE 从 `61.190/255` 降为
  `0.040/255`；VSync on 为 232.40/237.23 FPS，VSync off 为
  1196.37/1143.89 FPS（Vulkan/D3D12）。
- 8,000-object `multithreaded_rendering` 在相同 uncapped Release 策略下为
  21.94/21.67 FPS；自动实例数据合并后，D3D12 allocator allocation/block 数从
  112/58 降为 19/10。

## 2. 目标与非目标

### 2.1 目标

- 在 Windows 11 上支持 D3D12 的 headless、离屏和 GLFW 窗口渲染。
- 让同一份引擎上层代码可在 Vulkan、Metal、D3D12 间切换。
- 覆盖现有 renderer 能力：buffer/texture、graphics/compute、MRT、depth、timestamp、readback、swapchain capture、ToolUI、IBL 与 PBR 示例。
- 建立可扩展的同步、descriptor、资源生命周期和 shader artifact 设计，为后续异步 compute/copy、bindless、pipeline cache 留出正确边界。
- 提供 Debug Layer、DRED、对象命名和设备丢失诊断能力。
- 保证 Windows 构建可同时编译 `VULKAN;D3D12`，运行时通过 `EngineConfig::graphics_backend` 选择。

### 2.2 非目标

- 不实现 D3D11、D3D11On12 或其他兼容层。
- 第一阶段不实现 ray tracing、mesh shader、variable rate shading、work graph。
- 第一阶段不依赖 Enhanced Barriers、Agility SDK 或独立 PIX runtime。
- 不把 D3D12 register、descriptor heap、resource state 或 fence 值暴露给游戏层。
- 不为保持当前 public API 形状而保留已知错误抽象；本次允许同步修改引擎 API，并同时迁移 Vulkan/Metal。
- 不在首轮实现独立 fullscreen exclusive；支持普通窗口与 borderless fullscreen 即可。

## 3. 当前基线与主要阻塞项

2026-07-18 的代码复审与 M0 实现后，仓库已经具备以下基础：

- `RHIBackend::D3D12` 和明确的 `RHIShaderTarget::DXIL` 已存在；未指定目标使用 `Unknown`，后端不得猜测目标。
- RHI factory 已注册原生 D3D12 backend，并由编译期 backend availability 决定可选集合。
- RHI conformance tests 会枚举已编译后端，并已包含 DXIL target 映射。
- Slang CLI 与库 session 已统一为显式 column-major；DXIL 基线为 `sm_6_0`，本机已验证实际 DXIL 产出。
- vendored Dear ImGui 中已有 DX12 renderer backend；窗口平台层仍可继续使用 GLFW backend。
- 公共 RHI 已使用统一 format、vertex semantic、逐 attachment pipeline、完整 buffer descriptor、资源状态、queue/timeline fence 与不透明 present token。
- Vulkan 已迁移并通过 Windows conformance；Metal 已完成源码迁移，但仍需在 macOS 编译和运行验证。

本轮 review 确认的原契约问题及 M0 落地结果如下；后续实现不得重新引入这些旧形状：

| 原契约 | 问题 | 已锁定的长期方案 |
| --- | --- | --- |
| `IRHISemaphore` 和 `Submit(wait, signal, fence)` | 公开模型等同 Vulkan binary semaphore；Metal 已经忽略部分参数，D3D12 只能伪造 | 改为 command queue + timeline fence point；swapchain 同步用不透明 present token 隐藏 |
| `GetGraphicsQueueFamilyIndex()` | Vulkan 专属概念泄漏到公共 RHI | 改为通用 queue/capability 查询，queue family 仅留在 Vulkan 私有层 |
| `RHIFormat` 与 `RHITextureFormat` 并存 | 格式定义重复，后端映射容易分叉 | 收敛为统一引擎格式体系；vertex-only format 若保留则明确命名和边界 |
| 单一 `color_attachment_format` + count | 无法表示每个 MRT attachment 的不同格式；D3D12 PSO 需要格式数组 | pipeline descriptor 改为逐 attachment format 列表 |
| vertex attribute 只有 location | D3D12 input layout 需要 semantic name/index | 增加引擎自有 `RHIVertexSemantic` 和 `semantic_index`，禁止后端猜测 |
| `CreateRHIBuffer(size, usage, data)` | 没有 GPU-only、upload、readback 等内存意图 | 使用完整 buffer descriptor，显式 memory class 和 update/readback 策略 |
| buffer/texture state 过于粗糙 | Copy、constant、index、UAV 等状态不能准确表达 | 扩展引擎状态枚举，并由各后端显式映射 |
| shader artifact 只存 `spirv_bytecode` | 无法自然承载 byte-oriented DXIL | RHI creation artifact 使用通用 byte blob + concrete target；Slang reflection/manifest 以同一 artifact identity 独立记录，不让后端重新解析布局 |
| 任意大小 push constants | D3D12 root signature 总预算有限；当前 PBR push 数据已不适合作为 root constants | 统一映射到 frame upload ring 上的临时 constant buffer + root CBV；小型 root constants 以后单独建模 |
| logical combined image sampler | D3D12 resource heap 与 sampler heap 分离，且 DXIL 的 `t#`/`s#` 编号可以不同 | 保持上层逻辑绑定；规范化反射分别记录 texture binding 与 sampler binding，D3D12 私有层生成对应 native ranges |

## 4. 目标架构

```text
Renderer / RenderGraph / ToolUI / Environment Baker
                         |
                  public RHI contract
                         |
          +--------------+--------------+
          |              |              |
       Vulkan          Metal          D3D12
          |              |              |
   Vk private types  MTL private   D3D12/DXGI private
                                      |
       +------------------------------+-------------------------+
       | device/queues | frame contexts | memory/descriptors     |
       | command lists | resources      | root signatures/PSOs   |
       | swapchain     | timestamps     | diagnostics/readback   |
       +--------------------------------------------------------+
```

RHI 是行为契约，不是 native API 类型的公共合集。RenderGraph 继续负责声明资源用途和 pass 依赖，后端负责将其转换为 native barriers、提交和生命周期管理。

### 4.1 建议目录

```text
engine/src/rhi/backend/d3d12/
  d3d12_rhi_common.h
  d3d12_rhi_conversions.h
  d3d12_rhi_device.{h,cpp}
  d3d12_rhi_queue.{h,cpp}
  d3d12_rhi_sync.{h,cpp}
  d3d12_rhi_command_buffer.{h,cpp}
  d3d12_rhi_buffer.{h,cpp}
  d3d12_rhi_texture.{h,cpp}
  d3d12_rhi_descriptor.{h,cpp}
  d3d12_rhi_shader.{h,cpp}
  d3d12_rhi_pipeline.{h,cpp}
  d3d12_rhi_swapchain.{h,cpp}
  d3d12_ibl_baker.{h,cpp}

engine/src/platform/windows/
  windows_glfw_surface_bridge.{h,cpp}

engine/src/ui/
  d3d12_imgui_layer.{h,cpp}
```

文件可随实现复杂度合并，但职责边界必须保持。`d3d12_rhi_conversions.h` 应集中完成引擎枚举到 DXGI/D3D12 的显式映射，不能依赖枚举数值相同。

## 5. Phase 0：先收敛 RHI 契约

Phase 0 是 D3D12 的必要前置，不应与大量后端实现混在同一个改动中。

### 5.1 队列与同步

建议公共模型表达“队列提交等待某个 timeline 值，完成后推进另一个 timeline 值”，而不是表达 binary semaphore。接口形状示意：

```cpp
enum class RHIQueueType { Graphics, Compute, Copy };

struct RHIFencePoint {
    IRHITimelineFence* fence = nullptr;
    uint64_t value = 0;
};

struct RHISubmitInfo {
    std::vector<IRHICommandBuffer*> command_buffers;
    std::vector<RHIFencePoint> wait_fences;
    std::vector<RHIFencePoint> signal_fences;
    IRHIPresentToken* present_token = nullptr;
};

class IRHICommandQueue {
public:
    virtual void Submit(const RHISubmitInfo& submit) = 0;
};
```

最终名称可在 ADR 更新时调整，但语义必须满足：

- Vulkan backend 可用 timeline semaphore 表达普通队列依赖；swapchain 所需的 binary semaphore 留在 backend 内部。
- Metal 用 command buffer completion/event 实现同一契约。
- D3D12 用 `ID3D12Fence` 与递增 fence value 实现。
- CPU wait 是显式操作，不得在普通 upload、draw 或资源释放路径中隐式 `WaitIdle()`。

交换链 acquire/present 使用不透明 token：

```cpp
struct RHIAcquiredImage {
    uint32_t image_index = 0;
    std::unique_ptr<IRHIPresentToken> present_token;
};
```

token 由 backend 创建和消费。Vulkan 可在其中保存 acquire/render-complete semaphore，D3D12 保存 back-buffer/frame 状态；上层不能检查 native 内容。

### 5.2 资源描述与状态

引入完整的 buffer descriptor，至少包含：

- size；
- usage flags：vertex、index、constant、storage、indirect、copy source/destination；
- memory class：GPU-only、CPU-to-GPU、GPU-to-CPU；
- initial data；
- debug name。

默认静态资源使用 GPU-only + staging upload。频繁更新的常量使用 frame upload ring。readback 使用专用 readback 资源。不能把所有可更新 buffer 永久放在 upload heap。

状态体系至少应表达：

- Buffer：vertex/index、constant、shader read/write、copy source/destination、indirect。
- Texture：render target、depth read/write、shader read、storage、copy source/destination、present。

RenderGraph 的状态推导依然是唯一上层来源。D3D12 后端维护每个资源/子资源的已知状态并生成 `ResourceBarrier`；发现未声明的状态漂移时，Debug 构建应报错。

初期使用传统 barriers。Enhanced Barriers 以后可以作为后端私有优化路径，在能力查询和独立测试通过后启用，不能改变公共契约。

### 5.3 格式与 vertex layout

优先把 texture、attachment、shader resource 使用的格式收敛到统一 `RHIFormat`。格式表应记录：

- texel block 大小与尺寸；
- color/depth/stencil 分类；
- normalized、integer、float、sRGB 属性；
- renderable、filterable、storage、blend 等所需能力；
- 各后端 native resource/view format 映射。

D3D12 对同一资源可能需要不同 resource/view format，因此私有转换接口应返回一组信息，而不是单个 `DXGI_FORMAT`。例如 depth sampling 使用 typeless resource、DSV format 和 SRV format 的组合。

vertex attribute 增加稳定语义：

```cpp
enum class RHIVertexSemantic {
    Position,
    Color,
    TexCoord,
    Normal,
    Tangent,
    Joints,
    Weights,
    Custom
};

struct RHIVertexAttribute {
    RHIVertexSemantic semantic;
    uint32_t semantic_index;
    uint32_t location;
    uint32_t binding;
    uint32_t offset;
    RHIVertexFormat format;
};
```

Vulkan 使用 location，D3D12 使用 semantic name/index。二者来自同一 schema；D3D12 backend 不得按 location 猜测 `POSITION`、`TEXCOORD`。

### 5.4 Pipeline descriptor

graphics pipeline descriptor 必须逐项描述 color attachments：

```cpp
struct RHIPipelineDesc {
    std::vector<RHIFormat> color_attachment_formats;
    std::optional<RHIFormat> depth_attachment_format;
    // blend state 也按 color attachment 对齐
};
```

同时明确 primitive topology、rasterization、multisampling、depth/stencil、每 attachment blend 和 write mask。D3D12 不支持的 point polygon mode、可编程 line width 等能力必须通过 capability 暴露或在创建时明确拒绝，不能静默换成另一种行为。

### 5.5 Shader artifact 与 push data

将 SPIR-V 专属字段改为 target-neutral creation artifact：

```cpp
struct RHIShaderArtifact {
    RHIShaderTarget target = RHIShaderTarget::Unknown;
    std::vector<uint8_t> binary;
    std::string source_code;
    // source/artifact path, entry point, defines, permutation/debug identity
};
```

反射结果不放进 backend creation object。Renderer 使用 Slang 生成规范化 `ShaderLayout`，shader manifest/cache 记录 profile、compiler version、source hash 与 reflection hash，并与 creation artifact 使用同一身份键。D3D12 root signature、Vulkan pipeline layout、Metal binding layout 只能消费这份规范化布局，禁止各后端从 DXIL/SPIR-V/MSL 再推导一套布局。

公共命令已改名为 `SetTransientShaderData`，语义是“小块、逐 draw/dispatch 的 transient shader data”，不承诺使用任一 native push/root constants 机制。D3D12 的默认实现是：

1. 从当前 frame 的 upload ring 分配对齐空间；
2. 写入常量数据；
3. 用 root CBV 绑定 GPU virtual address。

不要把任意大小数据直接做成 root constants。若未来需要极小 root constants，应作为单独能力和显式 binding class 设计。

### 5.6 Phase 0 验收

- Vulkan 与 Metal 使用新契约实现，不保留 deprecated 旧接口。
- 所有 RHI conformance tests 在原已支持能力上通过。
- macOS Vulkan/Metal 双后端和 Windows/Linux Vulkan 构建不新增 platform header 泄漏。
- ADR 0004 更新同步、格式、vertex semantic、shader artifact 等最终决策。

## 6. D3D12 后端详细设计

### 6.1 Adapter、device 与能力

- 使用 DXGI factory 枚举高性能 adapter，默认跳过 software adapter。
- 提供显式 WARP 测试开关，供无独立 GPU 的 CI 或诊断使用；正常运行不自动回退 WARP，以免掩盖真实设备创建错误。
- 基线创建目标为 Feature Level 12_0，并查询 root signature、shader model、format support、timestamp frequency、resource binding tier、tearing 等实际能力。
- 只有实际验证过的能力才写入 `RHIBackendCapabilities`。
- graphics queue 是首个必需队列；copy/compute queue 在公共队列契约稳定后按需启用。即使初期全部工作走 graphics queue，也不得把公共接口锁死为单队列。
- Debug 构建在 device 创建前启用 Debug Layer；GPU-based validation 作为独立的慢速开关。

### 6.2 Frame contexts 与资源生命周期

每个 in-flight frame 持有：

- command allocator；
- 主 graphics command list；
- fence completion value；
- upload ring 区间；
- shader-visible descriptor heap/page；
- sampler heap/page；
- 延迟销毁列表和临时 readback/upload 资源。

command allocator 只能在对应 fence value 已完成后 reset。资源、descriptor 和 PSO 的销毁同样按最后使用 fence value 延迟，而不是立即释放或全设备 `WaitIdle()`。

内存分配采用 vendored D3D12 Memory Allocator 3.2.0。版本固定并记录来源、许可证与升级说明；CMake 不进行网络下载。

### 6.3 Descriptor heaps 与 bind groups

D3D12 后端分四类 allocator：

- CPU-only CBV/SRV/UAV descriptors：长期保存资源 view 模板。
- CPU-only sampler descriptors：长期保存 sampler 模板。
- RTV allocator。
- DSV allocator。

运行时使用一个 shader-visible CBV/SRV/UAV heap 和一个硬件上限容量的 shader-visible sampler heap。bind group 的资源 descriptor 使用连续 range，并在对应 frame fence 完成后归还可合并的空闲区间；sampler descriptor 按 RHI sampler 对象全局去重缓存，bind group 只保存 GPU handle，避免逐 draw 复制 sampler 和耗尽 2048 槽上限。command list 不因 draw 切换 descriptor heap。

RHI 的 set/binding 保持逻辑含义：

- set 映射到 register space；
- binding 与 Slang reflection 共同确定 register/class；texture `t#` 与 sampler `s#` 必须分别记录；
- 一个 logical `CombinedImageSampler` 在 D3D12 私有层产生 SRV range，并引用缓存后的 sampler descriptor；
- dynamic/transient CBV 使用 frame upload ring；
- UAV 读写需配合资源状态与 UAV barrier。

必须定义 heap/page 容量、溢出策略和统计。Debug UI 显示每帧 descriptor 使用量与峰值；不能在溢出时覆盖仍在 GPU 使用的 descriptor。

### 6.4 Root signature

root signature 根据规范化后的 bind group layout 和 shader reflection 生成，并以稳定 hash 缓存：

- 每个 set 至多一个 CBV/SRV/UAV descriptor table；
- 每个实际使用的 native sampler register 建立一个单 descriptor table，并映射回逻辑 texture binding；这允许非连续的 `s#` 直接引用全局缓存 sampler，而不要求逐 draw 构造连续 sampler table；
- transient push data 用 root CBV；
- 静态 sampler 只有在跨所有材质确实固定时才考虑，初期不使用；
- 根据 shader stage 设置 visibility，减少不必要暴露。

同一 logical binding 在 vertex/fragment 使用相同 register 时，可通过不同 visibility 的 root parameter 表达，但布局生成器必须检测冲突。root signature 预算在创建前计算并校验。

### 6.5 Slang、DXIL 与反射

Shader toolchain 增加完整 DXIL target：

- CLI：`slangc -target dxil -profile sm_6_0`；
- Slang session：`SLANG_DXIL` + `sm_6_0`；
- 文件扩展名：`.dxil`；
- artifact manifest 按 target 记录 binary、source hash、entry point、stage、defines、profile、compiler version 和 reflection hash。

matrix layout 必须显式指定为 column-major，以保持当前 GLM/着色器约定：CLI 使用 `-matrix-layout-column-major`，session 使用对应 Slang API 选项。不得依赖 `slangc` 或库 API 的默认值，并增加非对称矩阵 conformance case 防止只测试单位矩阵。

Slang reflection 是资源布局的唯一来源。规范化的 `ShaderDescriptorBinding` 同时保存逻辑 texture binding 与可选 native sampler binding；离线工具可通过显式 backend 的反射入口生成 DXIL 布局。现有 shader 同时使用 `[[vk::binding]]` 与 HLSL register annotations 的情况，应通过全量编译/反射矩阵统一规范：

- 短期可保留确定性的双 API annotations；
- 中期优先评估 Slang parameter block，让 set/space 关系由同一布局表达；
- 禁止维护 Vulkan/D3D12 两份 shader 源码；
- 禁止再用一个自制 DXIL/HLSL parser 推导布局。

回归测试必须包含纹理与 sampler 编号不相同的实际 shader（当前使用 `pbr_refraction.frag.slang` 的 `t5/s0`），并断言该映射经过 Slang DXIL reflection 后保持不变。

Release 包默认消费离线 DXIL，不要求玩家机器运行 `slangc`。若开发包支持运行时编译，必须按显式组件清单打包 Slang compiler 的完整传递依赖，包括 DXIL codegen 所需组件；不能只复制单个 `slang.dll`，也不能递归扫描系统 DLL。

### 6.6 Pipeline State Object

PSO cache key 至少包含：

- VS/PS 或 compute DXIL hash；
- root signature/layout hash；
- vertex semantic/layout；
- primitive topology；
- raster、multisample、depth/stencil state；
- 每个 render target 的 format、blend state、write mask；
- depth format。

创建失败时记录结构化描述和 shader 名称。初期只做进程内 cache；`ID3D12PipelineLibrary` 持久化属于后续优化，必须先设计 adapter/driver/compiler/layout 失效键，不能直接把不透明缓存永久保存。

### 6.7 Buffer、texture 与 copy

Buffer：

- 静态 vertex/index/storage 使用 default heap。
- 初始数据经 upload ring 或一次性 upload allocation 复制。
- readback 经 readback heap 和 fence 完成后映射。
- constant buffer offset/size 满足 D3D12 对齐约束。

Texture：

- 使用 `GetCopyableFootprints` 计算 upload/readback layout；处理 row pitch 对齐和多 mip/array subresource。
- private format table 同时返回 resource、SRV、RTV、DSV、UAV 格式和允许的 view 类型。
- depth sampling 使用 typeless resource + depth view + shader view 的正确组合。
- sRGB 明确区分资源兼容格式和 view 格式；交换链同样不能把 gamma 行为交给隐式猜测。
- flip-model swapchain resource 保持 `B8G8R8A8_UNORM`，但 backbuffer RTV 必须
  显式使用兼容的 `B8G8R8A8_UNORM_SRGB`，使 renderer 的线性输出与 Vulkan/
  Metal 的 sRGB presentation 一致。
- BC family 按能力映射；ETC2/ASTC 在 D3D12 capability 中明确为 unsupported。
- swapchain capture 把纹理复制到 readback buffer，并处理 row pitch 以及 BGRA/RGBA 转换。

### 6.8 Command buffer 与 barriers

RHI command buffer 对应可录制的 D3D12 graphics command list。实现需覆盖：

- begin/end/reset 生命周期检查；
- render target/depth 绑定与 clear/load/store 语义；
- vertex/index buffer、viewport/scissor、draw/draw indexed；
- compute dispatch；
- buffer/texture copy 与 readback；
- timestamp query 与 resolve；
- debug labels；
- transition、UAV 与必要的 aliasing barriers。

每次 barrier 映射必须由引擎状态显式转换。Debug 模式记录资源名、旧状态、新状态和 subresource range，便于发现 RenderGraph 声明与实际命令不一致。

### 6.9 Swapchain 与窗口

- public surface 继续接受 GLFW 窗口，不在公共 RHI 暴露 `HWND`。
- Windows 私有 bridge 通过 GLFW native access 得到 `HWND`，与 macOS Metal layer bridge 的职责对称。
- 创建 flip-discard DXGI swapchain，使用 2 或 3 个 back buffers。
- 对上层报告 `B8G8R8A8_SRGB` attachment format；ToolUI 和 graphics pipeline
  使用相同格式，不能把 native UNORM resource format 当作呈现色彩语义。
- 当前 back buffer 使用 `IDXGISwapChain3::GetCurrentBackBufferIndex()`。
- `Synchronized` 使用 sync interval 1；`LowLatencyNoTearing` 使用 interval 0
  但不传 tearing flag；`UncappedAllowTearing` 使用 interval 0，并且只在系统支持
  tearing 且 swapchain 创建 flags 匹配时传 `DXGI_PRESENT_ALLOW_TEARING`。
- resize 只等待相关 frame/queue，释放 backbuffer 引用，调用 `ResizeBuffers`，重建 RTV/depth/capture 状态。
- resize、minimize、restore、DPI change 和连续拖拽必须有窗口测试覆盖。

present/acquire native 同步由 swapchain/token 私有实现，不重新把 binary semaphore 暴露到公共层。

### 6.10 ToolUI 与 IBL

ToolUI：

- 平台输入继续使用 `imgui_impl_glfw`。
- renderer backend 增加 `imgui_impl_dx12` 封装，descriptor 由 D3D12 descriptor manager 提供。
- swapchain 重建时更新 render target format、frame count 和相关 device objects。
- ToolUI public API 不出现 ImGui 或 D3D12 类型。

IBL baker：

- 放在核心 graphics/compute conformance 通过之后。
- 优先复用公共 RHI pipeline、texture 和 dispatch/render pass 能力，减少第三套 native-only 算法。
- 若确需 backend 专用快速路径，输入输出和可见结果仍必须满足 `IRHIIBLBaker` 契约。
- glTF/PBR 示例是 IBL 完成的验收项，而不仅是“能创建 baker 对象”。

### 6.11 诊断与设备丢失

- Debug Layer 和可选 GPU-based validation 必须在 device 创建前配置。
- 在 device 创建前启用 DRED 设置；设备移除时收集 breadcrumb、page fault 和 removal reason。
- 所有主要 object 使用 RHI debug name 设置 native name。
- command list 的 debug label 映射到可被图形调试器识别的 event；PIX runtime 可作为以后可选集成，首轮不增加强制依赖。
- `WaitIdle()`、fence timeout、descriptor exhaustion 和 device removed 都输出结构化错误，不以普通断言代替运行时诊断。

## 7. CMake、依赖与打包

### 7.1 构建规则

- D3D12 仅在 `WIN32` 分支加入 source 和 link libraries。
- 非 Windows 平台不能解析或探测 DirectX header/library。
- 链接系统库：`d3d12`、`dxgi`、`dxguid`。
- D3D12 compile definitions 保持 target-private。
- D3D12MA 源码、许可证、版本说明放入固定 third-party 目录；不使用 `FetchContent` 在线下载。
- 当最小 backend 验收完成后，删除当前 CMake 中“D3D12 未实现”的拒绝分支，并由 backend availability 决定 factory 注册。

当前构建策略不再提供 backend-specific CMake preset 或用 CMake cache
选择默认后端。普通 Windows 配置始终同时编译 D3D12 与 Vulkan，避免发布
可执行文件因构建裁剪而无法响应运行时选择；`EngineConfig::graphics_backend`
默认使用 D3D12，也可在 `Engine::Initialize` 前切换为 Vulkan。WARP 仍通过
运行时 adapter preference 或测试环境配置选择，不作为发布构建类型。

### 7.2 Shader 与运行时包

- offline build 同时产出启用后端所需的 SPIR-V/DXIL。
- manifest 不再以 SPIR-V 为唯一目标，而是按 target 列出 artifact。
- Release 包只携带所需二进制 shader artifact。
- 开发包若携带 compiler，则用维护的组件清单复制 `slangc`、compiler DLL、DXIL codegen 和必要 plugins；缺少任一依赖时配置/打包阶段立即失败。
- 不从全局 Vulkan SDK 目录递归打包 DLL，避免把机器状态带入发布物。

## 8. 分阶段实施与退出条件

### M0：RHI 契约收敛

工作：完成第 5 节 API 变更，迁移 Vulkan/Metal，更新 ADR 和测试。

当前状态：公共 API、Vulkan/Metal 源码迁移、DXIL/column-major 工具链和 ADR 已落地；Windows Vulkan 测试通过。退出前仍需完成 macOS Metal 与 Linux Vulkan 的实际构建回归。

退出条件：

- Vulkan/Metal conformance 维持全通过；
- 无 Vulkan/Metal native 类型进入公共 RHI；
- 所有上层调用只使用新接口。

### M1：设备、队列与 headless bootstrap

工作：adapter/device、capabilities、graphics queue、fence、frame contexts、D3D12MA、Debug Layer/DRED、factory/CMake 注册。

退出条件：

- hardware 与显式 WARP 均能创建/销毁 device；
- device/capability/timestamp 基础测试通过；
- validation 无对象生命周期错误。

### M2：Buffer、copy、readback 与同步

工作：buffer heaps、upload/readback、command list、fence、barriers、timestamp resolve。

退出条件：

- buffer upload/readback、compute 前置的 copy/barrier、timestamp tests 通过；
- 普通路径没有全设备 `WaitIdle()`。

### M3：Texture、sampler、descriptor 与 compute

工作：texture format/views、copy footprints、SRV/UAV/sampler、bind group、root signature、DXIL compute pipeline。

退出条件：

- texture upload/readback、subresource barriers、compute buffer write/readback 通过；
- descriptor page 溢出有明确失败/扩容策略和统计。

### M4：Graphics pipeline 与离屏渲染

工作：vertex semantics、graphics PSO、RTV/DSV、load/store、MRT、depth、push data。

退出条件：

- clear/readback、attachment load/store、MRT、shader-written MRT、depth clear/testing 全通过；
- 不同 MRT format 的新增测试通过；
- 非对称矩阵与大于 root constants 预算的 push-data case 通过。

### M5：窗口、swapchain 与 capture

工作：GLFW Win32 bridge、DXGI swapchain、present token、resize、vsync/tearing、capture。

退出条件：

- opt-in window conformance 通过；
- resize/minimize/restore/连续拖拽稳定；
- capture 与窗口显示的 gamma、通道顺序一致；
- Debug Layer 和 DRED 无新错误。

### M6：Renderer 功能、ToolUI 与 IBL

工作：逐一运行 examples，接入 ToolUI，完成 environment baking/PBR。

退出条件：

- 基础、compute、deferred、post-process、shadow、particle、render texture、glTF/PBR 示例通过；
- ToolUI 能显示并在 resize 后保持稳定；
- Vulkan/D3D12 同场景截图差异在已定义容差内。

### M7：硬化、CI、性能与发布

工作：多 adapter、WARP CI、descriptor/内存压力、设备移除诊断、release packaging、性能分析。

退出条件：

- 第 10 节验收矩阵全部满足；
- Windows clean machine 安装包不依赖开发机 Vulkan SDK/Slang/DXC 路径；
- 连续运行、resize 和场景切换无 GPU lifetime 错误；
- Windows 默认后端已在接入验收完成后独立切换为 D3D12。

## 9. 测试策略

### 9.1 自动化层次

1. 单元测试：format mapping、state mapping、root layout normalization/hash、descriptor allocator、footprint/row pitch、PSO key。
2. Headless conformance：device、buffer、texture、compute、graphics、MRT、depth、timestamp/readback。
3. Window conformance：swapchain acquire/present、resize、capture、vsync/tearing。
4. 示例 smoke：真实 renderer 功能与 ToolUI/IBL。
5. 视觉回归：固定 camera、固定 seed、离线截图，与 Vulkan 参考图比较。
6. 长时间与压力：descriptor churn、资源创建销毁、场景切换、resize storm。

### 9.2 必增测试

- heterogeneous MRT formats；
- vertex semantic/index 不等于简单 location 顺序；
- 大块 transient shader constants；
- 非对称 matrix layout；
- texture row pitch 非 256 倍数；
- mip/array subresource copy 与 barrier；
- sRGB swapchain/texture sampling；
- typeless depth resource 的 DSV + SRV；
- descriptor page rollover；
- fence 延迟下的资源销毁；
- window minimize/restore/resize；
- hardware adapter 与显式 WARP 的 capability 差异。

能力不支持时允许 skip，但必须由 capability 驱动，并在测试输出中记录原因。D3D12 基线声明支持的能力不能 unexpected skip。

## 10. 最终验收矩阵

| 范围 | 验收标准 |
| --- | --- |
| 编译 | MSVC Debug/Release；D3D12-only；Vulkan+D3D12；非 Windows 构建不受 DirectX 依赖影响 |
| RHI | 基线 capability 对应 conformance tests 全通过，无 unexpected skip |
| 窗口 | present、resize、minimize/restore、vsync off/on、支持时 tearing、capture 通过 |
| Shader | 全量 Slang source 能离线产出 DXIL；reflection/layout hash 稳定；matrix test 通过 |
| Renderer | primitives、custom shader、render texture、compute、deferred、post、shadow、particles、glTF/PBR、ToolUI 通过 |
| 回归 | Vulkan Windows/Linux 与 Metal macOS 的原能力和测试不退化 |
| 诊断 | Debug Layer 无 error；device removed 能输出 DRED；主要对象有 debug name |
| 生命周期 | 压力与长时间测试无 use-after-free、descriptor overwrite、allocator reset-before-complete |
| 打包 | clean machine 可运行；release 使用离线 DXIL；依赖清单固定且可审计 |
| 性能 | 无逐 draw heap switch、无普通路径 `WaitIdle()`；CPU/GPU frame timing 可观测 |

## 11. 主要风险与控制措施

| 风险 | 表现 | 控制措施 |
| --- | --- | --- |
| Vulkan 形状继续泄漏 | D3D12 出现 fake semaphore/queue family | M0 单独完成；ADR 审核公共 API |
| Shader binding 不一致 | register/space 与 set/binding 错位 | Slang reflection 唯一来源；全量 target reflection 测试 |
| Matrix layout 差异 | 几何变形但简单测试未发现 | 显式 column-major；非对称矩阵测试 |
| Root signature 超预算 | 大 push constants 创建失败 | transient CBV；创建前预算校验 |
| Descriptor 被提前覆盖 | 随机材质/纹理错误 | frame-local pages + fence 回收 + 峰值统计 |
| Resource state 漂移 | validation error、黑屏或间歇故障 | RenderGraph 唯一声明；backend state tracker 和 debug 日志 |
| Texture layout/format 错误 | 花屏、gamma 或 depth sampling 错 | format/view 表；footprint、sRGB、typeless depth 专项测试 |
| GPU lifetime 错误 | resize/切场景崩溃 | fence-keyed deferred destruction；禁止普通路径 WaitIdle |
| WARP 掩盖硬件问题 | CI 通过但真机失败 | WARP 只是附加矩阵；至少一台硬件 adapter 验收 |
| 运行时 compiler 打包缺件 | clean machine 无法编译 shader | Release 离线产物；dev compiler 用显式完整组件清单 |
| ToolUI/IBL 扩大首轮范围 | 核心 backend 长期无法收口 | 放到 M6，先以 RHI conformance 封闭 M1-M5 |

## 12. 预计改动清单

### 公共 RHI

- `rhi_device.h`：queue 获取和通用 capability；删除 queue family 泄漏。
- `rhi_sync.h` / `rhi_command_buffer.h`：timeline fence point、submit info、present token。
- `rhi_buffer.h`：完整 descriptor、memory class 和扩展状态。
- `rhi_texture.h` / `rhi_constants.h`：统一 format、扩展状态。
- `rhi_vertex_layout.h`：semantic + index。
- `rhi_pipeline.h`：逐 attachment format/blend。
- `rhi_shader.h`：target-neutral creation artifact；规范化反射 metadata 保持在 renderer/manifest 层并共享 artifact identity。
- `rhi_factory.h`：D3D12 availability 与构造注册。

### 实现与工具链

- Vulkan/Metal backend：迁移新公共契约。
- `renderer/shader_compiler` 与 CMake shader helpers：DXIL compile、反射、manifest、column-major。
- D3D12 backend：第 4.1 节目录。
- Windows platform bridge、D3D12 ToolUI layer。
- CMake backend selection、presets、packaging component manifest。
- RHI tests、window conformance、shader artifact/reflection tests、example smoke/visual regression。

每个里程碑应保持可编译、可测试，避免一个长期分支同时改完所有文件后才集成。

## 13. 需要同步记录的架构决策

实施 M0 时更新 ADR 0004，至少锁定：

- queue/timeline/present token 模型；
- 格式与 vertex semantic 契约；
- buffer memory class 和资源状态；
- target-neutral shader artifact；
- transient shader data 不等于 native push/root constants。

若以后引入以下内容，应单独建立 ADR：

- Agility SDK 与运行时二进制分发；
- Enhanced Barriers 作为默认路径；
- persistent pipeline library 格式和失效策略；
- bindless/global descriptor heap 公共模型；
- 多队列异步 compute/copy 调度策略。

## 14. 官方参考资料

- Microsoft：[Direct3D 12 programming guide](https://learn.microsoft.com/en-us/windows/win32/direct3d12/directx-12-programming-guide)
- Microsoft：[Root signatures overview](https://learn.microsoft.com/en-us/windows/win32/direct3d12/root-signatures-overview)
- Microsoft：[Using descriptor tables](https://learn.microsoft.com/en-us/windows/win32/direct3d12/using-descriptor-tables)
- Microsoft：[Managing graphics pipeline state](https://learn.microsoft.com/en-us/windows/win32/direct3d12/managing-graphics-pipeline-state-in-direct3d-12)
- Microsoft：[Uploading texture data through buffers](https://learn.microsoft.com/en-us/windows/win32/direct3d12/uploading-resources)
- Microsoft：[DXGI/D3D12 swapchain porting guidance](https://learn.microsoft.com/en-us/windows/win32/direct3d12/porting-from-direct3d-11-to-direct3d-12)
- Microsoft：[Device Removed Extended Data (DRED)](https://learn.microsoft.com/en-us/windows/win32/direct3d12/use-dred)
- Microsoft：[Enhanced Barriers](https://learn.microsoft.com/en-us/windows-hardware/drivers/display/enhanced-barriers)
- GPUOpen：[D3D12 Memory Allocator](https://gpuopen.com/d3d12-memory-allocator/)
- Slang：[Compilation targets](https://docs.shader-slang.org/en/stable/external/slang/docs/user-guide/09-targets.html)
- Slang：[Command-line reference](https://docs.shader-slang.org/en/latest/external/slang/docs/command-line-slangc-reference.html)
- Slang：[Compiling Slang code](https://docs.shader-slang.org/en/stable/external/slang/docs/user-guide/08-compiling.html)
- Slang：[Handling matrix layout differences](https://docs.shader-slang.org/en/stable/external/slang/docs/user-guide/a1-01-matrix-layout.html)
- Slang：[Explicit parameter binding](https://docs.shader-slang.org/en/latest/external/slang/docs/user-guide/02-conventional-features.html)
- Slang：[Parameter blocks](https://docs.shader-slang.org/en/stable/parameter-blocks.html)
- Slang：[Reflection](https://docs.shader-slang.org/en/stable/external/slang/docs/user-guide/09-reflection.html)

## 15. 推荐实施顺序

M0 已按三个可独立验证的切片实施：格式/vertex semantic/pipeline attachment；queue/timeline/present token；shader artifact/DXIL 离线链路。完成 Windows Vulkan 回归后可开始 D3D12 M1，同时保留 macOS Metal 与 Linux Vulkan 的必过回归门槛。

这样可以把“公共设计变更”和“新后端功能实现”的错误来源分开，也能让每一步都由现有测试验证。D3D12 M1-M5 应严格按 headless → 离屏 graphics → window 的顺序推进，ToolUI/IBL 留到核心后端闭环之后。

## 16. 当前验证记录与剩余发布门槛

### 16.1 已验证

| 项目 | 结果 |
| --- | --- |
| Windows MSVC D3D12 全量构建 | 通过；引擎测试、工具与全部示例目标完成 |
| Shader reflection / artifact | 18/18 通过；含 DXIL `t5/s0` 独立寄存器回归 |
| D3D12 hardware conformance | 15/15 通过，RTX 5070 Laptop GPU |
| D3D12 WARP conformance | 15/15 通过，Microsoft Basic Render Driver |
| Windows Vulkan conformance | 15/15 通过 |
| Window/swapchain | D3D12 与 Vulkan 均通过 acquire、clear、submit、present 基线 |
| Windows dual-backend | 普通 Windows 构建同时编译 `VULKAN;D3D12`；共享离屏测试和两种真实窗口/交换链运行通过 |
| Engine CTest | D3D12-only 38/38 通过；包含可独立筛选的 D3D12 hardware 与 WARP 回归项 |
| Example smoke | `primitives`、`gltf_demo` 固定帧截图与性能报告通过；截图非均匀清屏图 |
| Aquarium | CTest 51/51；9 秒 D3D12 完整运行、截图、正常 shutdown；325 scene draws；Debug Layer correctness error 为 0 |

### 16.2 必须继续保留的门槛

- macOS：Xcode/AppleClang 下编译 Metal 与 Vulkan（MoltenVK）配置，运行 Metal conformance、窗口与核心示例；
- Linux：GCC/Clang 下编译 Vulkan-only 配置，运行 headless/window conformance 与核心示例；
- Windows Release：验证离线 DXIL、安装/打包产物和不依赖开发机绝对路径；
- 长时间运行：descriptor churn、resize storm、场景切换和 device removal 诊断；
- 性能：Release + validation off 下持续采集 CPU/GPU frame time、descriptor 峰值与显存占用，验证 Windows 默认 D3D12 的回归表现。

在上述发布门槛完成前，可将 D3D12 视为“Windows 开发与游戏运行已可用”，但不应宣称三平台发布矩阵全部完成。
