#pragma once

namespace leisure {

class IRHICommandBuffer;
class IRHIDevice;
class IRHISwapchain;
class IWindow;

class ImGuiLayer {
public:
    bool Initialize(IWindow* window, IRHIDevice* device, IRHISwapchain* swapchain);
    void Shutdown();
    void BeginFrame();
    void EndFrame();
    void Render(IRHICommandBuffer* command_buffer);
    void OnSwapchainRecreated(IRHISwapchain* swapchain);

private:
    bool initialized_ = false;
};

}  // namespace leisure
