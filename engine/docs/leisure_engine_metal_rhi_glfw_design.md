# leisure_engine Metal RHI 后端接入设计方案（GLFW + metal-cpp + Slang）

## 0. 背景与结论

`leisure_engine` 当前状态：

- 引擎语言：C++20，不使用 C++ module。
- Shader 语言：Slang。
- 窗口系统：GLFW。
- macOS 上已有 RHI 基本功能。
- macOS 上 Vulkan 后端已经能通过 Vulkan SDK / MoltenVK 跑起 PBR 等 demo。
- 新目标：新增原生 Metal RHI 后端，使用 metal-cpp。
- 验收目标：已有 example 在 Vulkan 与 Metal 后端都能正常运行，并可固定帧截图对比。

关键结论：**使用 GLFW 后仍然需要 `CAMetalLayer`。**

GLFW 负责窗口、输入、事件、DPI/framebuffer size 等平台抽象；Metal 的屏幕呈现路径仍然需要 `CAMetalLayer` 提供 drawable texture。也就是说，GLFW 不替代 `CAMetalLayer`，而是让引擎在 macOS 上拿到 `NSView` / `NSWindow`，然后把 `CAMetalLayer` 挂到 GLFW 创建的 Cocoa view 上。

最终结构：

```text
GLFWwindow
   ↓ native access
NSView / NSWindow
   ↓ attach layer
CAMetalLayer / CA::MetalLayer
   ↓ nextDrawable
CAMetalDrawable texture
   ↓ RHI swapchain backbuffer
MetalRHI present
```

本方案将前一版中“macOS surface bridge”的描述具体化为 **GLFW Metal surface bridge**。

---

## 1. GLFW 与 CAMetalLayer 的关系

### 1.1 需要 `CAMetalLayer` 的原因

Metal 的 on-screen presentation 不是通过 GLFW swap buffer 完成的。Metal 在 macOS 上通常通过 `CAMetalLayer` 获取 `CAMetalDrawable`，再把 drawable 的 texture 作为 render target，最后 present drawable。

因此：

```text
Vulkan/MoltenVK 路径：
GLFWwindow → glfwCreateWindowSurface → VkSurfaceKHR → MoltenVK 内部映射到 Metal presentation

原生 Metal 路径：
GLFWwindow → NSView/NSWindow → CAMetalLayer → CAMetalDrawable → MTLTexture
```

对于原生 Metal 后端，`MetalSwapchain` 的核心对象应该是 `CA::MetalLayer*`，而不是 `GLFWwindow*`。

### 1.2 GLFW 该做什么

GLFW 负责：

```text
- 创建 window。
- 输入事件。
- 窗口大小、framebuffer size、content scale。
- macOS 下暴露 NSWindow / NSView native handle。
- 主循环 event polling。
```

GLFW 不负责：

```text
- 创建 MTLDevice。
- 创建 MTLCommandQueue。
- 编译 Metal shader。
- 创建 CAMetalDrawable。
- present Metal drawable。
- 管理 Metal swapchain。
```

### 1.3 GLFW window 创建要求

Metal 与 Vulkan 一样，不应该让 GLFW 创建 OpenGL context。窗口创建前必须设置：

```cpp
glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
```

创建：

```cpp
GLFWwindow* window = glfwCreateWindow(width, height, title, nullptr, nullptr);
```

不要在 Metal/Vulkan 后端调用：

```cpp
glfwMakeContextCurrent(window);
glfwSwapBuffers(window);
```

Metal 后端 present 由 `MTL::CommandBuffer::presentDrawable` / drawable present 路径完成。

---

## 2. 需要对原方案做的调整

原方案中的这部分：

```text
platform/macos/
  MacOSMetalSurfaceBridge.h
  MacOSMetalSurfaceBridge.mm
```

建议调整为：

```text
platform/glfw/
  GLFWWindow.h
  GLFWWindow.cpp

platform/macos/
  MacOSGLFWMetalSurfaceBridge.h
  MacOSGLFWMetalSurfaceBridge.mm
```

或者，如果项目已有 GLFW 平台层：

```text
platform/glfw/
  GLFWPlatformWindow.h
  GLFWPlatformWindow.cpp
  GLFWMetalSurfaceBridge.h
  GLFWMetalSurfaceBridge.mm
```

职责变化：

```text
旧：
RHI desc 直接接收 nativeLayer。

新：
Window 层持有 GLFWwindow*。
Metal 后端初始化 swapchain 时，通过 GLFW bridge 创建或获取 CA::MetalLayer*。
RHI 层只消费抽象后的 RHINativeSurface / RHISwapchainDesc。
```

推荐接口：

```cpp
struct RHINativeSurface {
    enum class Type {
        Unknown,
        GLFWWindow,
        MetalLayer,
    };

    Type type = Type::Unknown;
    void* handle = nullptr;
};
```

Metal 后端：

```cpp
RHISwapchainHandle MetalDevice::CreateSwapchain(const RHISwapchainDesc& desc) {
    if (desc.nativeSurface.type == RHINativeSurface::Type::GLFWWindow) {
        auto* glfwWindow = static_cast<GLFWwindow*>(desc.nativeSurface.handle);
        CA::MetalLayer* layer = CreateOrGetMetalLayerFromGLFWWindow(glfwWindow, device_.get(), desc);
        return CreateMetalSwapchainFromLayer(layer, desc);
    }

    if (desc.nativeSurface.type == RHINativeSurface::Type::MetalLayer) {
        auto* layer = static_cast<CA::MetalLayer*>(desc.nativeSurface.handle);
        return CreateMetalSwapchainFromLayer(layer, desc);
    }

    return {};
}
```

---

## 3. GLFW Metal Surface Bridge 设计

### 3.1 为什么建议保留一个很小的 `.mm` 文件

项目使用 metal-cpp，但 GLFW native access 在 macOS 上暴露的是 Cocoa 对象：`NSWindow` / `NSView`。`metal-cpp` 覆盖 Metal / QuartzCore / Foundation 的 C++ 接口，但 AppKit 的 `NSView` layer 挂载、`wantsLayer` 设置通常仍然用 Objective-C++ 最直接、最稳。

推荐策略：

```text
- RHI Metal 后端主体使用 .cpp + metal-cpp。
- 只在 GLFW/Cocoa bridge 中使用一个很薄的 .mm。
- Objective-C++ 不进入 renderer，不进入 RHI 公共接口。
```

这样既满足“Metal 接入使用 metal-cpp”，也避免用 C++ runtime 手搓 AppKit 调用。

### 3.2 头文件：纯 C++ 接口

```cpp
// source/platform/macos/MacOSGLFWMetalSurfaceBridge.h
#pragma once

#include <cstdint>

struct GLFWwindow;

namespace leisure::platform {

struct GLFWMetalLayerDesc {
    void* mtlDevice = nullptr; // MTL::Device*，在 .mm 中桥接为 id<MTLDevice>
    uint32_t width = 0;
    uint32_t height = 0;
    bool srgb = true;
    bool framebufferOnly = true;
    const char* debugName = "leisure_engine CAMetalLayer";
};

// 返回 CA::MetalLayer*，但头文件不暴露 QuartzCore 类型。
void* CreateOrGetMetalLayerFromGLFWWindow(GLFWwindow* window, const GLFWMetalLayerDesc& desc);

void ResizeMetalLayerForGLFWWindow(GLFWwindow* window, void* metalLayer);

} // namespace leisure::platform
```

### 3.3 Objective-C++ 实现

```objective-c++
// source/platform/macos/MacOSGLFWMetalSurfaceBridge.mm

#include "MacOSGLFWMetalSurfaceBridge.h"

#define GLFW_EXPOSE_NATIVE_COCOA
#include <GLFW/glfw3.h>
#include <GLFW/glfw3native.h>

#import <AppKit/AppKit.h>
#import <QuartzCore/CAMetalLayer.h>
#import <Metal/Metal.h>

namespace leisure::platform {

static CAMetalLayer* AsMetalLayer(CALayer* layer) {
    if ([layer isKindOfClass:[CAMetalLayer class]]) {
        return static_cast<CAMetalLayer*>(layer);
    }
    return nil;
}

void* CreateOrGetMetalLayerFromGLFWWindow(GLFWwindow* window, const GLFWMetalLayerDesc& desc) {
    if (!window || !desc.mtlDevice) {
        return nullptr;
    }

#if GLFW_VERSION_MAJOR > 3 || (GLFW_VERSION_MAJOR == 3 && GLFW_VERSION_MINOR >= 4)
    NSView* view = glfwGetCocoaView(window);
#else
    NSWindow* nsWindow = glfwGetCocoaWindow(window);
    NSView* view = [nsWindow contentView];
#endif

    if (!view) {
        return nullptr;
    }

    view.wantsLayer = YES;

    CAMetalLayer* layer = AsMetalLayer(view.layer);
    if (!layer) {
        layer = [CAMetalLayer layer];
        view.layer = layer;
    }

    layer.device = (__bridge id<MTLDevice>)desc.mtlDevice;
    layer.pixelFormat = desc.srgb ? MTLPixelFormatBGRA8Unorm_sRGB : MTLPixelFormatBGRA8Unorm;
    layer.framebufferOnly = desc.framebufferOnly ? YES : NO;
    layer.contentsScale = view.window.backingScaleFactor;

    int fbWidth = 0;
    int fbHeight = 0;
    glfwGetFramebufferSize(window, &fbWidth, &fbHeight);
    layer.drawableSize = CGSizeMake(fbWidth, fbHeight);

    if (desc.debugName) {
        layer.name = [NSString stringWithUTF8String:desc.debugName];
    }

    return (__bridge void*)layer;
}

void ResizeMetalLayerForGLFWWindow(GLFWwindow* window, void* metalLayer) {
    if (!window || !metalLayer) {
        return;
    }

    CAMetalLayer* layer = (__bridge CAMetalLayer*)metalLayer;

    int fbWidth = 0;
    int fbHeight = 0;
    glfwGetFramebufferSize(window, &fbWidth, &fbHeight);
    layer.drawableSize = CGSizeMake(fbWidth, fbHeight);
}

} // namespace leisure::platform
```

### 3.4 如果强制不想写 `.mm`

理论上可以通过 Objective-C runtime 和 metal-cpp/QuartzCore C++ wrapper 操作对象，但不推荐 Codex 采用这条路：

```text
- 可读性差。
- AppKit 调用容易出错。
- 调试困难。
- 没有明显收益。
```

本方案允许存在一个很薄的 `.mm` 文件，Metal API 主体仍然通过 metal-cpp 完成。

---

## 4. Build 系统调整

### 4.1 CMake option

```cmake
option(LEISURE_ENGINE_ENABLE_METAL "Enable Metal RHI backend on Apple platforms" ON)
```

### 4.2 metal-cpp implementation translation unit

```cpp
// source/rhi_metal/MetalCppImpl.cpp

#define NS_PRIVATE_IMPLEMENTATION
#define CA_PRIVATE_IMPLEMENTATION
#define MTL_PRIVATE_IMPLEMENTATION

#include <Foundation/Foundation.hpp>
#include <QuartzCore/QuartzCore.hpp>
#include <Metal/Metal.hpp>
```

规则：

```text
- NS_PRIVATE_IMPLEMENTATION / CA_PRIVATE_IMPLEMENTATION / MTL_PRIVATE_IMPLEMENTATION 只能在一个 .cpp 中定义一次。
- 其他 Metal 后端 .cpp 只 include metal-cpp headers，不再定义 implementation 宏。
```

### 4.3 CMake 链接与 Objective-C++ bridge

```cmake
if(APPLE AND LEISURE_ENGINE_ENABLE_METAL)
    enable_language(OBJCXX)

    target_compile_definitions(leisure_engine PRIVATE LE_RHI_METAL=1)

    target_sources(leisure_engine PRIVATE
        source/rhi_metal/MetalCppImpl.cpp
        source/rhi_metal/MetalDevice.cpp
        source/rhi_metal/MetalQueue.cpp
        source/rhi_metal/MetalSwapchain.cpp
        source/rhi_metal/MetalCommandList.cpp
        source/rhi_metal/MetalBuffer.cpp
        source/rhi_metal/MetalTexture.cpp
        source/rhi_metal/MetalSampler.cpp
        source/rhi_metal/MetalShader.cpp
        source/rhi_metal/MetalPipeline.cpp
        source/rhi_metal/MetalBindGroup.cpp
        source/rhi_metal/MetalFormat.cpp
        source/rhi_metal/MetalReadback.cpp
        source/platform/macos/MacOSGLFWMetalSurfaceBridge.mm
    )

    target_link_libraries(leisure_engine PRIVATE
        glfw
        "-framework Foundation"
        "-framework QuartzCore"
        "-framework Metal"
        "-framework AppKit"
    )

    target_compile_options(leisure_engine PRIVATE
        "$<$<COMPILE_LANGUAGE:OBJCXX>:-fobjc-arc>"
    )
endif()
```

---

## 5. RHI 后端注册与启动参数

### 5.1 Backend enum

```cpp
enum class RHIBackendType {
    Vulkan,
    Metal,
};
```

### 5.2 Factory

```cpp
std::unique_ptr<RHIDevice> CreateRHIDevice(const RHIDeviceDesc& desc) {
    switch (desc.backend) {
        case RHIBackendType::Vulkan:
            return CreateVulkanDevice(desc);
        case RHIBackendType::Metal:
            return CreateMetalDevice(desc);
        default:
            return nullptr;
    }
}
```

### 5.3 Example 参数

所有 example 应支持：

```bash
--rhi vulkan
--rhi metal
--width 1280
--height 720
--fixed-frame 120
--fixed-dt 0.0166667
--seed 0
--screenshot <path>
--exit-after-screenshot
--disable-vsync
```

GLFW window 创建逻辑中统一：

```cpp
glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
```

Vulkan 后端继续通过 GLFW 创建 `VkSurfaceKHR`；Metal 后端通过 `MacOSGLFWMetalSurfaceBridge` 获取 `CAMetalLayer`。

---

## 6. MetalSwapchain 设计：GLFW + CA::MetalLayer

### 6.1 类职责

```cpp
class MetalSwapchain final : public RHISwapchain {
public:
    bool Initialize(MetalDevice* device, const RHISwapchainDesc& desc);

    bool AcquireNextImage() override;
    RHITextureHandle GetCurrentBackbuffer() override;
    void Present(MetalCommandList* cmd) override;
    void Resize(uint32_t width, uint32_t height) override;

private:
    MetalDevice* device_ = nullptr;
    GLFWwindow* glfwWindow_ = nullptr;       // borrowed
    CA::MetalLayer* layer_ = nullptr;       // borrowed; lifetime owned by NSView layer tree
    CA::MetalDrawable* currentDrawable_ = nullptr; // autoreleased / borrowed for current frame

    RHIFormat format_ = RHIFormat::BGRA8_UNORM_SRGB;
    uint32_t width_ = 0;
    uint32_t height_ = 0;
};
```

### 6.2 初始化

```cpp
bool MetalSwapchain::Initialize(MetalDevice* device, const RHISwapchainDesc& desc) {
    device_ = device;

    if (desc.nativeSurface.type == RHINativeSurface::Type::GLFWWindow) {
        glfwWindow_ = static_cast<GLFWwindow*>(desc.nativeSurface.handle);

        leisure::platform::GLFWMetalLayerDesc layerDesc;
        layerDesc.mtlDevice = device_->GetNativeDevice();
        layerDesc.width = desc.width;
        layerDesc.height = desc.height;
        layerDesc.srgb = desc.format == RHIFormat::BGRA8_UNORM_SRGB;
        layerDesc.framebufferOnly = true;

        layer_ = static_cast<CA::MetalLayer*>(
            leisure::platform::CreateOrGetMetalLayerFromGLFWWindow(glfwWindow_, layerDesc)
        );
    } else if (desc.nativeSurface.type == RHINativeSurface::Type::MetalLayer) {
        layer_ = static_cast<CA::MetalLayer*>(desc.nativeSurface.handle);
    }

    return layer_ != nullptr;
}
```

### 6.3 Acquire / present

```cpp
bool MetalSwapchain::AcquireNextImage() {
    if (glfwWindow_) {
        leisure::platform::ResizeMetalLayerForGLFWWindow(glfwWindow_, layer_);
    }

    currentDrawable_ = layer_->nextDrawable();
    return currentDrawable_ != nullptr;
}

void MetalSwapchain::Present(MetalCommandList* cmd) {
    if (!currentDrawable_) {
        return;
    }

    cmd->GetNativeCommandBuffer()->presentDrawable(currentDrawable_);
    currentDrawable_ = nullptr;
}
```

注意：

```text
- 每帧在 nextDrawable 前同步 drawableSize，避免 Retina / resize 后尺寸不一致。
- 如果 nextDrawable 返回 null，本帧跳过 present，不崩溃。
- drawable texture 是当前帧 backbuffer，不要跨帧保存。
- 测试截图建议从 offscreen final color readback，而不是直接依赖 drawable。
```

---

## 7. MetalDevice / Queue / 对象生命周期

### 7.1 MetalPtr RAII wrapper

metal-cpp 不使用 ARC 管理 C++ 对象。后端应封装 RAII：

```cpp
template <class T>
class MetalPtr {
public:
    MetalPtr() = default;
    explicit MetalPtr(T* ptr) : ptr_(ptr) {}

    MetalPtr(const MetalPtr&) = delete;
    MetalPtr& operator=(const MetalPtr&) = delete;

    MetalPtr(MetalPtr&& rhs) noexcept : ptr_(rhs.ptr_) {
        rhs.ptr_ = nullptr;
    }

    MetalPtr& operator=(MetalPtr&& rhs) noexcept {
        if (this != &rhs) {
            reset();
            ptr_ = rhs.ptr_;
            rhs.ptr_ = nullptr;
        }
        return *this;
    }

    ~MetalPtr() { reset(); }

    T* get() const { return ptr_; }
    T* operator->() const { return ptr_; }
    explicit operator bool() const { return ptr_ != nullptr; }

    T* release() {
        T* p = ptr_;
        ptr_ = nullptr;
        return p;
    }

    void reset(T* p = nullptr) {
        if (ptr_) {
            ptr_->release();
        }
        ptr_ = p;
    }

private:
    T* ptr_ = nullptr;
};
```

### 7.2 MetalDevice

```cpp
class MetalDevice final : public RHIDevice {
public:
    bool Initialize(const RHIDeviceDesc& desc) override;

    RHIBufferHandle CreateBuffer(const RHIBufferDesc& desc, const void* initialData) override;
    RHITextureHandle CreateTexture(const RHITextureDesc& desc) override;
    RHISamplerHandle CreateSampler(const RHISamplerDesc& desc) override;
    RHIShaderHandle CreateShader(const RHIShaderDesc& desc) override;
    RHIGraphicsPipelineHandle CreateGraphicsPipeline(const RHIGraphicsPipelineDesc& desc) override;
    RHIComputePipelineHandle CreateComputePipeline(const RHIComputePipelineDesc& desc) override;
    RHIBindGroupHandle CreateBindGroup(const RHIBindGroupDesc& desc) override;
    RHISwapchainHandle CreateSwapchain(const RHISwapchainDesc& desc) override;

    MTL::Device* GetNativeDevice() const { return device_.get(); }
    MTL::CommandQueue* GetNativeQueue() const { return queue_.get(); }

private:
    MetalPtr<MTL::Device> device_;
    MetalPtr<MTL::CommandQueue> queue_;
    RHICaps caps_;
};
```

---

## 8. RHI 资源映射

### 8.1 Buffer

```cpp
class MetalBuffer final : public RHIBuffer {
public:
    MTL::Buffer* GetNative() const { return buffer_.get(); }
    uint64_t GetSize() const { return size_; }

private:
    MetalPtr<MTL::Buffer> buffer_;
    uint64_t size_ = 0;
    RHIBufferUsage usage_;
    RHIMemoryUsage memoryUsage_;
};
```

推荐 storage mode：

| RHI 用途 | Metal storage mode |
|---|---|
| 每帧 uniform / small constant ring buffer | Shared |
| 静态 vertex / index buffer | Private + staging upload |
| GPU-only structured/storage buffer | Private |
| CPU readback buffer | Shared |
| 截图 readback | Shared buffer |

### 8.2 Texture

```cpp
class MetalTexture final : public RHITexture {
public:
    MTL::Texture* GetNative() const { return texture_.get(); }
    const RHITextureDesc& GetDesc() const { return desc_; }

private:
    MetalPtr<MTL::Texture> texture_;
    RHITextureDesc desc_;
};
```

Metal texture usage 映射：

```cpp
MTL::TextureUsage usage = MTL::TextureUsageUnknown;

if (desc.usage & RHITextureUsage::Sampled)
    usage |= MTL::TextureUsageShaderRead;

if (desc.usage & RHITextureUsage::Storage)
    usage |= MTL::TextureUsageShaderWrite;

if (desc.usage & RHITextureUsage::RenderTarget)
    usage |= MTL::TextureUsageRenderTarget;

if (desc.usage & RHITextureUsage::PixelFormatView)
    usage |= MTL::TextureUsagePixelFormatView;
```

必须实现 `RHIFormat → MTL::PixelFormat`，至少覆盖：

| RHIFormat | Metal |
|---|---|
| R8_UNORM | R8Unorm |
| RG8_UNORM | RG8Unorm |
| RGBA8_UNORM | RGBA8Unorm |
| RGBA8_UNORM_SRGB | RGBA8Unorm_sRGB |
| BGRA8_UNORM | BGRA8Unorm |
| BGRA8_UNORM_SRGB | BGRA8Unorm_sRGB |
| RGBA16_FLOAT | RGBA16Float |
| RGBA32_FLOAT | RGBA32Float |
| R16_FLOAT | R16Float |
| R32_FLOAT | R32Float |
| D32_FLOAT | Depth32Float |
| D24_UNORM_S8_UINT | Depth24Unorm_Stencil8，需 caps 检查 |
| D32_FLOAT_S8_UINT | Depth32Float_Stencil8 |

规则：

```text
- format 不支持时 fail fast。
- 不静默替换格式。
- PBR 的 albedo/baseColor 使用 sRGB。
- normal/roughness/metallic/AO 不使用 sRGB。
```

---

## 9. Render pass / CommandList

### 9.1 Render pass

RHI render pass begin info 映射为 `MTL::RenderPassDescriptor`：

```cpp
MTL::RenderPassDescriptor* rp = MTL::RenderPassDescriptor::renderPassDescriptor();

for each color attachment:
    auto* ca = rp->colorAttachments()->object(i);
    ca->setTexture(colorTexture);
    ca->setLoadAction(ToMetalLoadAction(loadOp));
    ca->setStoreAction(ToMetalStoreAction(storeOp));
    ca->setClearColor(ToMTLClearColor(clearValue));

    if (resolveTexture) {
        ca->setResolveTexture(resolveTexture);
        ca->setStoreAction(MTL::StoreActionMultisampleResolve);
    }
```

规则：

```text
- BeginRenderPass 创建 render encoder。
- EndRenderPass 必须 endEncoding。
- 切换到 blit/compute 前必须结束当前 encoder。
- MSAA resolve 明确设置 resolveTexture 和 store action。
```

### 9.2 CommandList encoder model

```cpp
enum class MetalEncoderType {
    None,
    Render,
    Compute,
    Blit,
};
```

```cpp
class MetalCommandList final : public RHICommandList {
public:
    void Begin() override;
    void End() override;

    void BeginRenderPass(const RHIRenderPassBeginInfo& info) override;
    void EndRenderPass() override;

    void SetGraphicsPipeline(RHIGraphicsPipelineHandle pipeline) override;
    void SetComputePipeline(RHIComputePipelineHandle pipeline) override;
    void SetBindGroup(uint32_t slot, RHIBindGroupHandle bindGroup) override;
    void SetVertexBuffer(uint32_t slot, RHIBufferHandle buffer, uint64_t offset) override;
    void SetIndexBuffer(RHIBufferHandle buffer, RHIIndexType indexType, uint64_t offset) override;

    void Draw(uint32_t vertexCount, uint32_t firstVertex) override;
    void DrawIndexed(uint32_t indexCount, uint32_t firstIndex, int32_t vertexOffset) override;
    void Dispatch(uint32_t x, uint32_t y, uint32_t z) override;

    void CopyBuffer(... ) override;
    void CopyTexture(... ) override;
    void CopyTextureToBuffer(... ) override;
    void GenerateMips(RHITextureHandle texture) override;

    MTL::CommandBuffer* GetNativeCommandBuffer() const;

private:
    void EnsureBlitEncoder();
    void EnsureComputeEncoder();
    void EndCurrentEncoder();

    MetalPtr<MTL::CommandBuffer> commandBuffer_;
    MTL::RenderCommandEncoder* renderEncoder_ = nullptr;
    MTL::ComputeCommandEncoder* computeEncoder_ = nullptr;
    MTL::BlitCommandEncoder* blitEncoder_ = nullptr;
    MetalEncoderType encoderType_ = MetalEncoderType::None;
};
```

---

## 10. Slang → Metal shader pipeline

### 10.1 编译目标

现有 shader 不复制 `.metal` 文件，应从同一套 Slang 源生成两套后端产物：

```text
Slang source
  ├─ Vulkan target → SPIR-V → VulkanRHI
  └─ Metal target  → MSL / metallib → MetalRHI
```

### 10.2 编译请求

```cpp
enum class RHIShaderTarget {
    VulkanSPIRV,
    MetalMSL,
};

struct ShaderCompileRequest {
    std::string path;
    std::string entryPoint;
    RHIShaderStage stage;
    RHIShaderTarget target;
    std::vector<std::string> includeDirs;
    std::vector<std::pair<std::string, std::string>> defines;
    ShaderPermutationKey permutation;
    bool debugInfo = false;
};

struct ShaderCompileResult {
    std::vector<uint8_t> binary;
    std::string sourceText;
    ShaderReflection reflection;
    std::string diagnostics;
};
```

Metal 编译时设置：

```text
LE_SHADER_TARGET_METAL=1
LE_SHADER_TARGET_VULKAN=0
```

Vulkan 编译时设置：

```text
LE_SHADER_TARGET_METAL=0
LE_SHADER_TARGET_VULKAN=1
```

### 10.3 Binding reflection

必须使用 Slang Metal target 的 reflection/layout，不要直接复用 Vulkan descriptor layout。

```cpp
enum class MetalBindingKind {
    Buffer,
    Texture,
    Sampler,
    ArgumentBuffer,
};

struct MetalBinding {
    std::string name;
    RHIShaderStage visibility;
    MetalBindingKind kind;
    uint32_t metalIndex;
    uint32_t set;
    uint32_t binding;
    uint32_t arrayCount;
};

struct MetalBindingLayout {
    std::vector<MetalBinding> bindings;
};
```

重要风险：HLSL/Slang 的 `register(tN, spaceM)` 在 Metal 目标中不能按 Vulkan descriptor set/space 语义直接理解。若现有 shader 依赖 `spaceN` 分 set，需要集中迁移到 `ParameterBlock<T>` 或通过 Metal reflection 重建 binding layout。

推荐长期策略：

```text
RHI BindGroup
  Vulkan → VkDescriptorSet
  Metal  → Slang ParameterBlock 对应的 argument buffer
```

第一阶段允许：

```text
简单 shader / 少量 resource → direct binding
复杂 material / per-frame / per-object set → argument buffer
```

---

## 11. BindGroup 设计

```cpp
class MetalBindGroup final : public RHIBindGroup {
public:
    void Apply(MetalCommandList& cmd, RHIShaderStage stages);

private:
    MetalBindingLayout layout_;

    struct DirectResource {
        MetalBindingKind kind;
        uint32_t metalIndex;
        RHIShaderStage stages;
        MetalBuffer* buffer = nullptr;
        uint64_t offset = 0;
        uint64_t size = 0;
        MetalTexture* texture = nullptr;
        MetalSampler* sampler = nullptr;
    };

    struct ArgumentBufferResource {
        uint32_t metalBufferIndex = 0;
        MetalPtr<MTL::ArgumentEncoder> encoder;
        MetalPtr<MTL::Buffer> argumentBuffer;
        std::vector<RHIBindingResource> containedResources;
    };

    std::vector<DirectResource> directResources_;
    std::vector<ArgumentBufferResource> argumentBuffers_;
};
```

Direct binding：

```cpp
if (stage includes vertex) {
    renderEncoder->setVertexBuffer(buffer, offset, index);
}

if (stage includes fragment) {
    renderEncoder->setFragmentTexture(texture, index);
    renderEncoder->setFragmentSamplerState(sampler, index);
}

if (compute) {
    computeEncoder->setBuffer(buffer, offset, index);
    computeEncoder->setTexture(texture, index);
    computeEncoder->setSamplerState(sampler, index);
}
```

Argument buffer：

```text
- 从 MTL::Function 获取 argument encoder。
- 分配 MTL::Buffer 作为 argument buffer。
- encoder->setArgumentBuffer(...)
- encoder->setBuffer / setTexture / setSamplerState 写入 argument buffer。
- draw/dispatch 前把 argument buffer 绑定到 function 要求的 [[buffer(N)]] slot。
```

---

## 12. Pipeline 设计

### 12.1 Graphics pipeline

Metal PSO key 必须包含 render target format：

```cpp
struct MetalGraphicsPipelineKey {
    ShaderId vertexShader;
    ShaderId fragmentShader;
    std::string vertexEntry;
    std::string fragmentEntry;

    RHIVertexLayout vertexLayout;
    RHIPrimitiveTopology primitiveTopology;

    RHIRasterState rasterState;
    RHIBlendState blendState[MaxColorAttachments];
    RHIDepthStencilState depthStencilState;

    RHIFormat colorFormats[MaxColorAttachments];
    RHIFormat depthStencilFormat;
    uint32_t sampleCount;

    ShaderPermutationKey permutation;
};
```

规则：

```text
- color attachment format 是 PSO key 的一部分。
- depth/stencil format 是 PSO key 的一部分。
- sample count 是 PSO key 的一部分。
- 同一 shader 渲染到 BGRA8_sRGB 和 RGBA16F 应创建不同 PSO。
```

### 12.2 Render state mapping

必须实现：

```text
RHIPrimitiveTopology → MTL::PrimitiveType
RHICullMode          → MTL::CullMode
RHIFrontFace         → MTL::Winding
RHICompareOp         → MTL::CompareFunction
RHIStencilOp         → MTL::StencilOperation
RHIBlendFactor       → MTL::BlendFactor
RHIBlendOp           → MTL::BlendOperation
RHIColorWriteMask    → MTL::ColorWriteMask
```

### 12.3 Compute pipeline

如果已有 example 使用 IBL prefilter、BRDF LUT、particles、culling 或 compute postprocess，Metal 后端必须实现 compute pipeline、storage buffer、storage texture 与 dispatch。

---

## 13. 坐标系、DPI、颜色空间

GLFW + macOS + Metal 特别需要注意 Retina framebuffer size。

### 13.1 尺寸来源

```text
window size：glfwGetWindowSize，单位通常是 screen coordinate。
framebuffer size：glfwGetFramebufferSize，单位是 pixel。
CAMetalLayer.drawableSize：必须使用 framebuffer size。
viewport/scissor：必须使用 framebuffer size。
screenshot：必须使用 framebuffer size。
```

不要用 window size 设置 drawableSize。

### 13.2 坐标与深度

需要统一验证：

```text
- Clip space Z range。
- Viewport Y 方向。
- Front face winding。
- Screen-space UV origin。
- Texture upload row order。
- Cubemap face order。
- Shadow map compare。
- Reversed-Z depth compare。
```

修复位置只能是：

```text
- RHI viewport/scissor 转换层。
- RHI front-face mapping。
- shader common compatibility helper。
- texture upload common path。
```

禁止在各 example 中散落 Metal 专用修正。

### 13.3 色彩空间

建议第一阶段：

```text
- Swapchain 使用 BGRA8_UNORM_SRGB。
- Renderer final color 固定输出 LDR sRGB，用于截图对比。
- PBR HDR 中间 RT 可用 RGBA16_FLOAT。
- 截图对比使用 tone-mapped final color，不直接比较 HDR buffer。
```

---

## 14. Screenshot 回归系统

### 14.1 不使用 OS 截图

正式对比不要截窗口。应从 RHI final color texture readback。

推荐 test mode：

```text
Renderer final color RT
    ↓
Tone mapping / gamma / UI final pass
    ↓
Offscreen LDR final color texture
    ├─ copy/blit 到 swapchain drawable 显示
    └─ CopyTextureToBuffer → PNG 截图
```

### 14.2 Screenshot API

```cpp
struct RHIScreenshotDesc {
    RHITextureHandle source;
    uint32_t width;
    uint32_t height;
    RHIFormat format;
    std::filesystem::path outputPath;
};

class RHIDevice {
public:
    virtual bool CaptureTextureToPNG(
        RHICommandList* cmd,
        const RHIScreenshotDesc& desc
    ) = 0;
};
```

Metal readback：

```text
- 创建 Shared readback MTL::Buffer。
- bytesPerRow 按 256 对齐。
- blitEncoder copyFromTexture:toBuffer。
- test mode 等待 command buffer complete。
- 去除 row padding。
- 写 PNG。
```

### 14.3 Diff 工具

新增：

```text
tools/compare_rhi_screenshots.py
tools/run_rhi_image_tests.py
```

单图对比：

```bash
python tools/compare_rhi_screenshots.py \
  --reference artifacts/screenshots/vulkan/pbr.png \
  --candidate artifacts/screenshots/metal/pbr.png \
  --diff artifacts/screenshots/diff/pbr_diff.png \
  --report artifacts/screenshots/diff/pbr_report.json
```

默认阈值：

```text
LDR 8-bit final color:
  max_abs_diff <= 8
  mean_abs_diff <= 1.5
  different_pixel_ratio <= 0.01
```

批量：

```bash
python tools/run_rhi_image_tests.py \
  --examples-dir build/examples \
  --out artifacts/rhi_image_tests \
  --width 1280 \
  --height 720 \
  --frame 120
```

输出：

```text
artifacts/rhi_image_tests/
  vulkan/<example>.png
  metal/<example>.png
  diff/<example>_diff.png
  diff/<example>_report.json
  rhi_image_test_report.json
  rhi_image_test_report.html
```

---

## 15. Example 验收矩阵

Codex 应先扫描仓库中的所有 example，生成实际列表。然后按下面矩阵补齐功能。

| Example 类型 | Metal 必需能力 | 常见差异来源 |
|---|---|---|
| Triangle / basic mesh | swapchain、vertex buffer、PSO | viewport / winding / DPI |
| Textured quad | texture upload、sampler、sRGB | UV 上下翻转、sRGB 格式 |
| PBR | uniform、storage、IBL、cubemap、mip、BRDF LUT | binding、cubemap face、normal map、tone mapping |
| Shadow | depth texture、compare sampler、render-to-depth | depth compare、bias、clip space |
| Postprocess | render-to-texture、fullscreen pass | screen UV、final color format |
| MSAA | multisampled RT、resolve | store/resolve action |
| Compute | compute PSO、storage buffer/texture | threadgroup size、UAV binding |
| ImGui/debug UI | dynamic VB/IB、scissor、alpha blend | Retina scissor scale、blend state |

所有 example 至少满足：

```text
- Vulkan 后端正常运行。
- Metal 后端正常运行。
- 二者固定帧截图生成成功。
- diff 报告生成成功。
- 没有 Metal API validation error。
- 没有 shader compilation error。
- 没有 GPU hang / drawable nil 未处理。
```

---

## 16. 实现顺序

### Phase 1：GLFW + Metal 编译接入

交付：

```text
- LEISURE_ENGINE_ENABLE_METAL build option。
- MetalCppImpl.cpp。
- MacOSGLFWMetalSurfaceBridge.mm。
- RHIBackendType::Metal。
- --rhi metal 参数可识别。
- MetalDevice 可创建 MTL::Device / MTL::CommandQueue。
```

测试：

```bash
leisure_example_triangle --rhi metal
```

允许暂时只输出初始化日志。

### Phase 2：GLFW window → CAMetalLayer → clear/present

交付：

```text
- glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API)。
- CreateOrGetMetalLayerFromGLFWWindow。
- MetalSwapchain。
- Acquire nextDrawable。
- Clear drawable texture。
- Present drawable。
- resize 时更新 drawableSize。
```

测试：

```bash
leisure_example_clear --rhi metal --screenshot metal_clear.png
```

### Phase 3：Buffer / basic pipeline / triangle

交付：

```text
- MetalBuffer。
- MetalShader runtime compile MSL。
- MetalGraphicsPipeline。
- vertex buffer。
- Draw / DrawIndexed。
```

测试：

```bash
leisure_example_triangle --rhi vulkan --screenshot vk_triangle.png
leisure_example_triangle --rhi metal  --screenshot mt_triangle.png
python tools/compare_rhi_screenshots.py ...
```

### Phase 4：Texture / sampler / bind group direct path

交付：

```text
- MetalTexture。
- Texture upload。
- MetalSampler。
- direct binding。
- textured quad example pass。
```

### Phase 5：Slang reflection + BindGroup 完整化

交付：

```text
- Metal target Slang reflection。
- MetalBindingLayout。
- direct resource binding。
- ParameterBlock / argument buffer path。
- binding collision 检查。
```

### Phase 6：Render target / depth / postprocess

交付：

```text
- offscreen render target。
- depth/stencil texture。
- load/store action。
- render-to-texture。
- fullscreen postprocess。
```

### Phase 7：PBR example

交付：

```text
- cubemap。
- mipmap。
- IBL textures。
- BRDF LUT。
- all material textures。
- sampler correctness。
- screenshot diff within threshold。
```

### Phase 8：Compute / MSAA / remaining examples

交付：

```text
- compute pipeline。
- storage buffer / storage texture。
- MSAA resolve。
- remaining example features。
```

### Phase 9：Debug validation 与 CI

交付：

```text
- Metal API validation clean。
- shader validation optional clean。
- screenshot report in CI artifact。
- 每个 example 的 vk/metal/diff png。
```

---

## 17. 差异排查顺序

当 Vulkan 与 Metal 截图不一致时，按顺序排查：

1. 画面上下翻转：viewport、screen-space UV、texture upload row order、fullscreen triangle。
2. 模型消失或只显示背面：front face winding、cull mode、vertex layout、index type。
3. PBR 偏暗或偏亮：sRGB format、tone mapping、gamma encode、albedo/normal texture format。
4. 法线或高光异常：normal map sRGB、tangent space、纹理通道 swizzle。
5. IBL 方向错误：cubemap face order、采样坐标、mip level、roughness to mip mapping。
6. 阴影错误：depth compare op、shadow sampler compare、depth bias、clip space、reversed-Z。
7. 材质全黑：Slang Metal binding layout、spaceN 忽略导致 binding collision、argument buffer 编码。
8. Metal 随机闪烁：deferred release、dynamic uniform ring buffer、CPU/GPU frame overlap、未初始化 attachment load action。
9. MSAA 不一致：sample count 是否进入 PSO key、resolve texture/store action 是否正确。
10. 边缘轻微 diff：raster precision、derivative、filter、mipmap、floating point；允许阈值接受，但需确认不是系统性错误。

---

## 18. 不允许的实现方式

```text
- 不要为 Metal 复制一套 example。
- 不要在每个 example 中写 Metal 专用渲染分支。
- 不要用 OS window screenshot 作为正式对比。
- 不要把 Vulkan descriptor set layout 直接当成 Metal binding layout。
- 不要忽略 Slang Metal target reflection。
- 不要在多个 .cpp 定义 MTL_PRIVATE_IMPLEMENTATION。
- 不要创建 MTL resource 后不处理 release。
- 不要在 command buffer 完成前释放 MTL resource。
- 不要静默 fallback texture format。
- 不要用 window size 设置 CAMetalLayer.drawableSize，应使用 framebuffer size。
- 不要调用 glfwSwapBuffers 作为 Metal present。
- 不要为了通过截图 diff 调高阈值掩盖明显错误。
```

---

## 19. 最终验收标准

```text
1. leisure_engine 在 macOS 上可同时构建 Vulkan 和 Metal 后端。
2. GLFW window 创建对 Vulkan 与 Metal 都使用 GLFW_CLIENT_API = GLFW_NO_API。
3. Metal 后端通过 GLFW native access 创建或获取 CAMetalLayer。
4. CAMetalLayer.drawableSize 跟随 glfwGetFramebufferSize。
5. 所有已有 example 支持 --rhi vulkan 和 --rhi metal。
6. 所有已有 example 在 Metal 后端无崩溃、无黑屏、无 Metal API validation error。
7. 所有已有 example 可以输出固定帧截图。
8. 每个 example 生成 Vulkan / Metal / diff 三张图。
9. tools/run_rhi_image_tests.py 输出总报告。
10. 截图差异在设定阈值内；超阈值项必须有明确原因和 issue。
11. PBR example 的材质、IBL、tone mapping、shadow、postprocess 与 Vulkan 后端视觉一致。
12. Vulkan 后端原有行为不回退。
13. 所有 Metal 对象有 debug label，shader compile error 可定位到 Slang 源和生成 MSL。
```

---

## 20. 推荐给 Codex 的第一条执行指令

```text
请在 leisure_engine 中新增 macOS Metal RHI backend，使用 metal-cpp，不使用 C++ modules，并保持 GLFW 作为窗口系统。

先扫描现有 RHI、Vulkan 后端、Slang shader 编译系统、example 启动参数和 GLFW 窗口封装。
保持 Vulkan 后端不变，新增 RHIBackendType::Metal 和 CreateMetalDevice。

必须采用 GLFW_CLIENT_API = GLFW_NO_API 创建窗口。
Metal 后端不要调用 glfwSwapBuffers。
在 macOS 下新增一个很薄的 MacOSGLFWMetalSurfaceBridge.mm，通过 glfwGetCocoaView 或 glfwGetCocoaWindow 获取 Cocoa view，把 CAMetalLayer 挂到 GLFW window 的 content view 上；CAMetalLayer.drawableSize 必须使用 glfwGetFramebufferSize。

按以下顺序实现：
1. metal-cpp build integration 和 MetalCppImpl.cpp。
2. MetalDevice + MTL::CommandQueue 初始化。
3. MacOSGLFWMetalSurfaceBridge.mm 和 MetalSwapchain clear/present。
4. MetalBuffer、MetalTexture、MetalSampler。
5. Slang target=metal 编译到 MSL，并使用 Metal target reflection 生成 binding layout。
6. MetalGraphicsPipeline / MetalComputePipeline。
7. MetalBindGroup，先 direct binding，再支持 Slang ParameterBlock 对应的 argument buffer。
8. Render pass、depth、offscreen render target、postprocess。
9. Texture readback screenshot。
10. 添加 tools/run_rhi_image_tests.py 和 tools/compare_rhi_screenshots.py，对每个 existing example 运行 Vulkan 与 Metal 后端并生成 diff 报告。

不要为 Metal 修改各 example 的渲染逻辑；所有 Metal 差异必须集中在 RHI 后端、GLFW/Cocoa bridge 或 shader common compatibility 层。
每完成一个阶段都运行现有 Vulkan example，确认没有回归。
```

---

## 21. 参考资料

- GLFW Native access 文档：<https://www.glfw.org/docs/latest/group__native.html>
- GLFW `glfw3native.h` 文档：<https://www.glfw.org/docs/latest/glfw3native_8h.html>
- Apple CAMetalLayer 文档：<https://developer.apple.com/documentation/quartzcore/cametallayer>
- Apple Metal Onscreen Presentation 文档：<https://developer.apple.com/documentation/metal/onscreen-presentation>
- Apple metal-cpp 文档：<https://developer.apple.com/metal/cpp/>
- Slang 编译与 target 文档：<https://shader-slang.org/slang/user-guide/compiling>
- Slang Metal target-specific 文档：<https://shader-slang.org/slang/user-guide/metal-target-specific>
