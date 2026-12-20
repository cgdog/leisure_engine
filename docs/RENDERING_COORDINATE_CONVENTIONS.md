# Leisure Engine 坐标系与图形后端约定

## 目的

本文定义 Leisure Engine 唯一的、后端无关的坐标与纹理约定，并说明
D3D12、Vulkan、Metal 在 RHI 内部如何映射这些约定。引擎上层、资源加载器、
RenderGraph、材质和 Slang shader 都只使用本文的 canonical convention；原生
API 的差异只能在对应 RHI 后端处理。

修改可见图形行为时，应同时检查三类内容：

1. 输入数据是否已转换为 canonical convention；
2. shader 是否只依赖 canonical convention；
3. D3D12、Vulkan、Metal 的 viewport、winding、resource view 和 upload 映射是否
   仍然产生相同画面。

不保留旧的错误朝向或错误 UV 作为兼容模式。

## 1. 世界、观察与模型空间

Leisure Engine 使用右手坐标系：

```text
                         +Y (up)
                          |
                          |
                          o------ +X (right)
                         /
                        /
                      +Z (toward viewer for the default camera)

Default camera: position on +Z, looking along -Z.
Cross(+X, +Y) = +Z.
```

- 世界上方向为 `+Y`。
- 默认相机 forward 为 `-Z`，right 为 `+X`。
- `LookAtRH`、`PerspectiveRH_ZO` 和 `OrthoRH_ZO` 是语义明确的构造函数。
  现有 `LookAt`、`Perspective`、`Ortho` 在工程的 GLM 编译配置下也使用右手系和
  zero-to-one depth，但新代码优先使用带 `RH_ZO` 后缀的版本。
- transform 按 `clip = projection * view * model * localPosition` 组合。
- C++ `Mat4` 与 Slang `float4x4` 均按 column-major 解释；shader 使用
  `mul(matrix, vector)`。

## 2. Clip、NDC、viewport 与正面绕序

WebGPU 采用下述标准 NDC 和左上角 framebuffer 原点。直接使用正 viewport 高度、
显式的 CW/CCW 和深度范围 `0..1`。Slang 的 WGSL 路径与 D3D12 共用矩阵、
UV 和 cubemap 面顺序，无需额外翻转。

Canonical clip/NDC 约定为：

```text
NDC x: -1 left  -> +1 right
NDC y: -1 bottom -> +1 top
NDC z:  0 near  ->  1 far
front face: counter-clockwise after canonical viewport mapping
```

Framebuffer、scissor、鼠标和屏幕 UI 使用左上角原点：

```text
(0, 0) ----------------------> +screen X
  |
  |
  v
+screen Y
```

RHI 的 `SetViewport(x, y, width, height, ...)` 和 `SetScissor(...)` 均接收这个
左上角原点约定。各后端映射如下：

| 项目 | D3D12 | Vulkan | Metal |
| --- | --- | --- | --- |
| clip depth | 原生 `0..1` | projection 已为 `0..1` | 原生 `0..1` |
| viewport origin | 左上 | 传入 `y + height` | 左上 |
| viewport height | 正值 | 负值，统一 Y 方向 | 正值 |
| front face | 显式映射到 `FrontCounterClockwise` | 显式映射到 `VkFrontFace` | 显式映射到 `MTL::Winding` |

Vulkan 的负 viewport height 是后端转换，不允许上层再次翻转 projection Y、vertex
Y 或 front-face。否则会造成后处理、render texture、shadow map 和 skybox 在不同
后端出现二次翻转。

## 3. 二维纹理与 UV

引擎 canonical UV 原点位于纹理左上角：

```text
(u=0, v=0) ------------------> u
    |
    |
    v
    v
(u=0, v=1)              (u=1, v=1)
```

- `u` 向右，`v` 向下。
- CPU image rows、`RHITextureSubresourceData` 和 GPU texel row 0 都表示图像顶部。
- framebuffer attachment 被后续 pass 采样时也遵循相同 UV，shader 不按后端翻转。
- glTF UV 按 glTF 定义导入；普通图片与其材质 UV 一起保持视觉朝向一致。
- 资源 metadata 如果声明非 canonical 方向，loader 必须在上传前归一化。对不能
  安全重排的压缩 payload，应给出明确错误，而不是让某一个后端在采样时猜测。
- `g*UvTransform` 只表示 logical subrect/atlas 变换，不承担后端 Y 翻转。

## 4. Cubemap

### 4.1 Face 顺序

`cube_compatible` texture 的 array layer 固定为：

```text
layer 0  +X       layer 1  -X
layer 2  +Y       layer 3  -Y
layer 4  +Z       layer 5  -Z
```

这也是 KTX2 cubemap、D3D12 texture cube、Vulkan cube image view 和 Metal cube
texture 之间的边界契约。RHI 后端不得重新解释 layer 的含义。

### 4.2 Face texel 到方向

每个 face 仍使用左上角 `(u=0,v=0)`。令
`s = 2*u - 1`、`t = 2*v - 1`，采样方向为：

| Face | 未归一化方向 |
| --- | --- |
| `+X` | `( 1, -t, -s)` |
| `-X` | `(-1, -t,  s)` |
| `+Y` | `( s,  1,  t)` |
| `-Y` | `( s, -1, -t)` |
| `+Z` | `( s, -t,  1)` |
| `-Z` | `(-s, -t, -1)` |

```text
                 +Y
                  |
           -X ----+---- +X
                 / \
               +Z   -Z
                  |
                 -Y

All six faces share edges through the table above; a seam means either the
payload orientation, layer order, or sampling direction violated the contract.
```

HDR equirectangular bake、irradiance convolution 和 specular prefilter 必须复用同一
套 face-direction helper。直接上传的 KTX2 cubemap 只有在 face order 与 row
orientation 已满足上述约定时才可原样上传。

IBL bake 的 native fullscreen triangle 也必须令 framebuffer 顶边插值得到
`v=0`。D3D12/Metal 的正高度 viewport 在顶边对应 NDC `+Y`；Vulkan 当前的
native IBL bake 使用正高度 viewport，在顶边对应 NDC `-Y`。因此各后端 vertex
UV 数值可以不同，但最终 render target 的 row orientation 必须相同。BRDF LUT
使用同一 fullscreen 映射，也要遵守这条约定。

### 4.3 Skybox ray

Skybox 用不含相机平移的 inverse view-projection 从 canonical NDC 还原世界方向：

```text
clip = (ndc.x, ndc.y, 1, 1)
world = inverse(projection * viewWithoutTranslation) * clip
direction = normalize(world.xyz / world.w)
```

fullscreen triangle 的 varying 必须在 D3D12、Vulkan 和 Metal 上代表相同的
canonical NDC；不能根据后端单独翻转 `ndc.y`。

## 5. 阴影、render texture 与后处理

- shadow projection 使用相同的右手、`0..1` depth 矩阵。
- shader 从 NDC 转换到 sampled UV 时使用
  `uv = (ndc.x * 0.5 + 0.5, 0.5 - ndc.y * 0.5)`。
- RenderGraph attachment 在 pass 间不改变坐标约定；render texture 与 backbuffer
  的 sampled UV 相同。
- fullscreen/post-processing vertex shader 输出 canonical clip position；Vulkan Y
  转换仍只由负 viewport 完成。

## 6. 呈现色彩空间与帧节奏

WebGPU 根据 Surface 能力选择 BGRA8 或 RGBA8 UNORM，在 `viewFormats`
中启用配套的 sRGB 格式。管线、ToolUI 和 RHI 都使用该 sRGB view。
逻辑帧槽按 fence 轮转，Canvas 的当前纹理每帧重新获取，提交后由浏览器合成。
浏览器控制刷新时机，页面通过 `requestAnimationFrame` 请求下一帧。

Renderer、RenderGraph 和 shader 的场景输出使用线性色彩。最终 backbuffer 必须
通过 sRGB attachment/view 完成线性到显示编码，不能让某个后端使用 UNORM view
直接显示线性值，也不能在共享 shader 中增加后端专用 gamma 补偿。

| 项目 | D3D12 | Vulkan | Metal |
| --- | --- | --- | --- |
| swapchain native resource | flip-model `B8G8R8A8_UNORM` | sRGB surface image | sRGB drawable |
| renderer attachment format | compatible `B8G8R8A8_UNORM_SRGB` RTV | `B8G8R8A8_SRGB` 或 `R8G8B8A8_SRGB` view | sRGB color attachment |
| RHI reported format | `B8G8R8A8_SRGB` | selected sRGB format | sRGB format |
| capture bytes | 已编码的 RGBA8 presented image | 已编码的 RGBA8 presented image | 已编码的 presented image |

D3D12 flip-model 对 swapchain resource format 的限制不改变引擎契约：resource
保持 UNORM，兼容的 RTV 使用 sRGB view。Vulkan surface 如果没有引擎支持的 sRGB
format，应明确初始化失败，不能静默回退到 UNORM 后产生跨后端亮度差。

`EngineConfig::presentation_policy` 通过后端中立的 `PresentationPolicy` 表达产品
目标：`Synchronized` 映射到 Vulkan FIFO、D3D12 sync interval 1 和 Metal display
sync；`LowLatencyNoTearing` 优先 Vulkan Mailbox，D3D12 使用不带 tearing flag 的
flip-model interval 0，Metal 安全回退到 display sync；`UncappedAllowTearing`
优先 Vulkan Immediate（再回退 Mailbox/FIFO）、D3D12 interval 0 + 可用时 tearing，
并关闭 Metal display sync。`EngineConfig::frame_rate_limit` 是独立 CPU limiter。
性能对比必须固定相同的 presentation policy 和 frame-rate limit。

## 7. 验证矩阵

坐标或纹理路径发生变化时，至少验证：

1. 一个带不对称四角标记的 2D texture，确认没有上下/左右翻转；
2. 六个 face 使用不同颜色并带 `+X/-X/+Y/-Y/+Z/-Z` 文字的 cubemap；
3. 可 orbit 的 skybox，在 axis-aligned 方向和 face 边界截图；
4. render texture 中的不对称 offscreen scene；
5. directional/local shadow；
6. 一个 fullscreen post-processing pass；
7. Windows/D3D12 实跑，并检查 Vulkan/Metal 映射代码和对应 conformance/test；有
   可用原生环境时再运行其 display smoke。
8. 固定 camera 的 Vulkan/D3D12 sRGB backbuffer 截图，排除动态 UI 后比较亮度和
   像素差；同时分别验证 `Synchronized` 的帧节奏与
   `UncappedAllowTearing` 的 uncapped 性能。

任何为了修复单一后端而加入的 shader/backend 条件分支，都必须解释它映射的是
哪一个原生 API 差异，以及为什么 canonical input/output 不变。

## Frame capture readback

A ticket names the frame in which the copy was recorded. The ordinary source is the acquired swapchain image after overlays. The optical source is the resolved still exposure from the same extracted scene before overlays. Startup defers recording through the first-present reveal. Legacy and same-frame synchronous fallback captures disable deferred alpha composition. A recorded capture owns its staging allocation independently and ordinary composition remains eligible for deferral. The copy precedes the end of the original command list and receives that submission's graphics fence only after submission succeeds.

D3D12 uses the native copyable footprint and strips row padding. Vulkan restores the presentation layout after the copy, makes transfer writes visible to the host and invalidates non-coherent memory before reading. Offscreen exposures use a transfer-source layout. Both return tightly packed RGBA8 rows starting at the top left, swizzling BGRA bytes when needed. There is no vertical flip or extra transfer-function conversion. A backend without recording support, including Metal, uses the original synchronous read on that frame. If an already recorded read fails, the ticket fails.

Staging belongs to the engine until completion of the original fence. Device removal does not count as completion. After GPU idle, resize drains old submissions before replacing their timeline and preserves unrecorded requests. Shutdown also joins outstanding writes and fails unfinished tickets. Only owned CPU bytes and the destination cross to the encoder worker. A private staging directory on the destination volume protects neighboring photos, including names ending in `.partial.bmp`. Publication is a rename. A ticket becomes Saved only after this succeeds.

Time spent recording, mapping and encoding is logged separately. These values do not measure all GPU or presentation costs. Compare frame-slot waits, present time and actual exposure spacing on the same workload.

Minimized and hidden ticks may poll already submitted readbacks without acquiring a drawable image. Windows hands owned pixel data to the system thread pool. A rejected submission fails the ticket. Other platforms may encode inline when a worker is unavailable. Synchronous Vulkan fallbacks check queue completion, map before invalidation and refuse to publish if host visibility could not be established.

For Win32 Vulkan with the DirectComposition bridge, ordinary WSI releases use the copy semaphore only when the staging copy has actually been queued. When the compositor has its first image, it may keep that image until a newer copy completes. Completed staging pixels are copied to owned memory. At most one worker uses the D3D11 immediate context, with one additional pending image that may be superseded. The transition paths drain the native upload before surface changes or current-frame publication. Upload errors are visible even on an ordinary frame without a new copy.
