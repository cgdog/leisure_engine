# macOS External Surface Hosting

Leisure Engine can render into an externally owned `CAMetalLayer` when a
macOS application, screen saver, or embedded view owns the AppKit lifecycle.
The layer remains owned by the host.

## Host contract

1. Create or obtain the target `NSView` on the AppKit main thread.
2. Enable layer backing, attach a `CAMetalLayer`, and retain it for the entire
   Engine lifetime.
3. Set `EngineConfig::external_macos_metal_layer` to that layer and set
   `window_width`/`window_height` to its initial drawable pixel size.
4. Choose either Metal or Vulkan. Both backends consume the same
   `CAMetalLayer`; Vulkan uses `VK_EXT_metal_surface` through MoltenVK.
5. Keep `enable_tool_ui` disabled. An external host owns input and may feed
   translated events through `InputSystem::ProcessEvent`.
6. Drive rendering from the host loop with `Engine::Tick()` instead of
   `Engine::Run()`.
7. On view/backing-scale changes call
   `engine.GetWindow()->SetExternalSurfaceSize(contentWidth, contentHeight,
   framebufferWidth, framebufferHeight)`. This recreates the swapchain and
   updates `CAMetalLayer::drawableSize`.
8. Call `RequestShutdown()` and one final `Tick()` before releasing the layer,
   so application shutdown callbacks run and GPU work becomes idle.

For composited transparent content, use an alpha-capable host window/layer and
set `Scene::SetClearColor` with alpha zero. Window decoration, level, and mouse
passthrough remain responsibilities of the host when using an external layer.

The external-surface `IWindow` does not create, destroy, resize, or poll AppKit
objects. Its lifetime is strictly subordinate to the host-provided layer.
