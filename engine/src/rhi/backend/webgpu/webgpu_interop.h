#pragma once

#include <webgpu/webgpu.h>

namespace leisure {
class IRHIDevice;
class IRHICommandBuffer;
class IRHITexture;

// Borrowed handles for the ToolUI renderer. The pass is valid only inside
// the corresponding Begin/End rendering scope.
WGPUDevice GetWebGPUDevice(IRHIDevice* device);
WGPURenderPassEncoder GetWebGPURenderPass(IRHICommandBuffer* command);
WGPUTextureView GetWebGPUTextureView(IRHITexture* texture);
}  // namespace leisure
