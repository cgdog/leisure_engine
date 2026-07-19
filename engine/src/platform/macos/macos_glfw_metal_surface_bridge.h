#pragma once

#include <cstdint>

struct GLFWwindow;

namespace leisure::platform {

struct GLFWMetalLayerDesc {
    void* mtl_device = nullptr;
    uint32_t width = 0;
    uint32_t height = 0;
    bool srgb = true;
    bool framebuffer_only = true;
    bool display_sync_enabled = true;
    const char* debug_name = "leisure_engine CAMetalLayer";
};

void* CreateOrGetMetalLayerFromGLFWWindow(GLFWwindow* window,
                                          const GLFWMetalLayerDesc& desc);
void ResizeMetalLayerForGLFWWindow(GLFWwindow* window, void* metal_layer);

}  // namespace leisure::platform
