#pragma once

#include <memory>
#include <string>
#include <vector>

#include "leisure/ui/tool_ui.h"

namespace leisure {

enum class RHIBackend;
class IRHICommandBuffer;
class IRHIDevice;
class IRHISwapchain;
class IWindow;
class PerformanceStats;

class ToolUIBackend : public ToolUI {
public:
    ~ToolUIBackend() override = default;

    virtual bool Initialize(IWindow* window, IRHIDevice* device,
                            IRHISwapchain* swapchain,
                            const std::vector<std::string>& font_paths) = 0;
    virtual void Shutdown() = 0;
    virtual void BeginFrame() = 0;
    virtual void EndFrame() = 0;
    virtual void Render(IRHICommandBuffer* command_buffer) = 0;
    virtual void SetPerformanceStats(PerformanceStats*) {}
    virtual void OnSwapchainRecreated(IRHISwapchain* swapchain) = 0;
};

std::unique_ptr<ToolUIBackend> CreateToolUIBackend(RHIBackend backend);
std::unique_ptr<ToolUIBackend> CreateToolUIBackend();
std::unique_ptr<ToolUIBackend> CreateVulkanToolUIBackend();
std::unique_ptr<ToolUIBackend> CreateMetalToolUIBackend();
std::unique_ptr<ToolUIBackend> CreateNullToolUIBackend();

}  // namespace leisure
