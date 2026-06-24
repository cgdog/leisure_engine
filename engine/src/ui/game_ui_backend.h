#pragma once

#include <memory>

#include "leisure/ui/game_ui.h"

namespace leisure {

class IRHICommandBuffer;
class IRHIDevice;
class IRHISwapchain;
class IWindow;

class GameUIBackend : public GameUI {
public:
    ~GameUIBackend() override = default;

    virtual bool Initialize(IWindow* window, IRHIDevice* device,
                            IRHISwapchain* swapchain) = 0;
    virtual void Shutdown() = 0;
    virtual void BeginFrame() = 0;
    virtual void EndFrame() = 0;
    virtual void Render(IRHICommandBuffer* command_buffer) = 0;
    virtual void OnSwapchainRecreated(IRHISwapchain* swapchain) = 0;
};

std::unique_ptr<GameUIBackend> CreateGameUIBackend();

}  // namespace leisure
