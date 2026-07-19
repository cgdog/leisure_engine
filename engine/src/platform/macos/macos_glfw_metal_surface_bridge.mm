#include "platform/macos/macos_glfw_metal_surface_bridge.h"

#define GLFW_EXPOSE_NATIVE_COCOA
#include <GLFW/glfw3.h>
#include <GLFW/glfw3native.h>

#import <AppKit/AppKit.h>
#import <Metal/Metal.h>
#import <QuartzCore/CAMetalLayer.h>

namespace leisure::platform {
namespace {

CAMetalLayer* AsMetalLayer(CALayer* layer) {
    if ([layer isKindOfClass:[CAMetalLayer class]]) {
        return static_cast<CAMetalLayer*>(layer);
    }
    return nil;
}

void ApplyMetalLayerSize(GLFWwindow* window, CAMetalLayer* layer) {
    if (!window || !layer) {
        return;
    }

    int framebuffer_width = 0;
    int framebuffer_height = 0;
    glfwGetFramebufferSize(window, &framebuffer_width, &framebuffer_height);
    if (framebuffer_width < 1) {
        framebuffer_width = 1;
    }
    if (framebuffer_height < 1) {
        framebuffer_height = 1;
    }
    layer.drawableSize = CGSizeMake(framebuffer_width, framebuffer_height);
}

}  // namespace

void* CreateOrGetMetalLayerFromGLFWWindow(GLFWwindow* window,
                                          const GLFWMetalLayerDesc& desc) {
    if (!window || !desc.mtl_device) {
        return nullptr;
    }

#if GLFW_VERSION_MAJOR > 3 || \
    (GLFW_VERSION_MAJOR == 3 && GLFW_VERSION_MINOR >= 4)
    NSView* view = glfwGetCocoaView(window);
#else
    NSWindow* ns_window = glfwGetCocoaWindow(window);
    NSView* view = [ns_window contentView];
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

    layer.device = (__bridge id<MTLDevice>)desc.mtl_device;
    layer.pixelFormat =
        desc.srgb ? MTLPixelFormatBGRA8Unorm_sRGB : MTLPixelFormatBGRA8Unorm;
    layer.framebufferOnly = desc.framebuffer_only ? YES : NO;
    layer.displaySyncEnabled = desc.display_sync_enabled ? YES : NO;
    layer.contentsScale = view.window ?
        view.window.backingScaleFactor : NSScreen.mainScreen.backingScaleFactor;
    if (desc.debug_name) {
        layer.name = [NSString stringWithUTF8String:desc.debug_name];
    }
    ApplyMetalLayerSize(window, layer);
    return (__bridge void*)layer;
}

void ResizeMetalLayerForGLFWWindow(GLFWwindow* window, void* metal_layer) {
    if (!window || !metal_layer) {
        return;
    }
    ApplyMetalLayerSize(window, (__bridge CAMetalLayer*)metal_layer);
}

}  // namespace leisure::platform
