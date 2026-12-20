#include "leisure/core/window.h"
#include <utility>

#ifdef LEISURE_PLATFORM_DESKTOP
    #include "platform/desktop/glfw_window.h"
#elif defined(LEISURE_PLATFORM_WEB)
    #include "platform/web/web_window.h"
#endif

namespace leisure {
    namespace {
    class ExternalSurfaceWindow final : public IWindow {
    public:
        explicit ExternalSurfaceWindow(const WindowConfig& config)
            : config_(config), content_width_(config.width),
              content_height_(config.height), framebuffer_width_(config.width),
              framebuffer_height_(config.height) {}

        bool Initialize() override {
            return config_.external_surface_type !=
                       WindowNativeHandleType::Unknown &&
                   config_.external_surface != nullptr &&
                   framebuffer_width_ > 0 && framebuffer_height_ > 0;
        }
        bool Update() override { return !close_requested_; }
        void SwapBuffers() override {}
        bool ShouldClose() const override { return close_requested_; }
        void RequestClose() override { close_requested_ = true; }
        int GetWidth() const override { return framebuffer_width_; }
        int GetHeight() const override { return framebuffer_height_; }
        int GetFramebufferWidth() const override { return framebuffer_width_; }
        int GetFramebufferHeight() const override { return framebuffer_height_; }
        int GetContentWidth() const override { return content_width_; }
        int GetContentHeight() const override { return content_height_; }
        bool SetWindowMode(WindowMode) override { return false; }
        WindowMode GetWindowMode() const override { return WindowMode::Windowed; }
        bool SetTitle(std::string_view title) override {
            config_.title = std::string(title);
            return true;
        }
        bool SetDecorated(bool) override { return false; }
        bool IsDecorated() const override { return false; }
        bool SetAlwaysOnTop(bool) override { return false; }
        bool IsAlwaysOnTop() const override { return false; }
        bool SetMousePassthrough(bool) override { return false; }
        bool IsMousePassthrough() const override { return false; }
        bool SetVisible(bool visible) override { return visible; }
        bool IsVisible() const override { return true; }
        bool IsMinimized() const override { return false; }
        bool SetTransparent(bool transparent) override { return transparent; }
        bool IsTransparent() const override { return true; }
        bool SetExternalSurfaceSize(int content_width, int content_height,
                                    int framebuffer_width,
                                    int framebuffer_height) override {
            if (content_width <= 0 || content_height <= 0 ||
                framebuffer_width <= 0 || framebuffer_height <= 0) {
                return false;
            }
            content_width_ = content_width;
            content_height_ = content_height;
            framebuffer_width_ = framebuffer_width;
            framebuffer_height_ = framebuffer_height;
            if (resize_callback_) {
                resize_callback_(framebuffer_width_, framebuffer_height_);
            }
            return true;
        }
        void SetResizeCallback(std::function<void(int, int)> callback) override {
            resize_callback_ = std::move(callback);
        }
        void SetCloseCallback(std::function<bool()> callback) override {
            close_callback_ = std::move(callback);
        }
        void SetKeyCallback(std::function<void(const KeyEvent&)>) override {}
        void SetMouseButtonCallback(
            std::function<void(const MouseButtonEvent&)>) override {}
        void SetMouseMoveCallback(
            std::function<void(const MouseMoveEvent&)>) override {}
        void SetMouseScrollCallback(
            std::function<void(const MouseScrollEvent&)>) override {}
        void SetTextInputCallback(
            std::function<void(const TextInputEvent&)>) override {}
        void SetTextCompositionCallback(
            std::function<void(const TextCompositionEvent&)>) override {}
        void SetTextInputArea(
            std::optional<TextInputArea>) override {}
        void SetTextInputActive(bool) override {}
        WindowNativeHandle GetNativeHandle() const override {
            return {.type = config_.external_surface_type,
                    .handle = config_.external_surface};
        }

    private:
        WindowConfig config_;
        int content_width_ = 0;
        int content_height_ = 0;
        int framebuffer_width_ = 0;
        int framebuffer_height_ = 0;
        bool close_requested_ = false;
        std::function<void(int, int)> resize_callback_;
        std::function<bool()> close_callback_;
    };
    }  // namespace
    /**
     * @brief Factory function to create a platform-specific window instance.
     * 
     * @param config Window configuration parameters.
     * @return std::unique_ptr<IWindow> Platform-specific window implementation.
     */
    std::unique_ptr<IWindow> CreatePlatformWindow(
        const WindowConfig& config) {
        if (config.external_surface_type != WindowNativeHandleType::Unknown ||
            config.external_surface != nullptr) {
            return std::make_unique<ExternalSurfaceWindow>(config);
        }
#ifdef LEISURE_PLATFORM_DESKTOP
        return std::make_unique<GLFWWindow>(config);
#elif defined(LEISURE_PLATFORM_WEB)
        return CreateWebWindow(config);
#elif defined(LEISURE_PLATFORM_ANDROID)
        // TODO: Implement Android window
        // return std::make_unique<AndroidWindow>(config);
        return nullptr;
#elif defined(LEISURE_PLATFORM_IOS)
        // TODO: Implement iOS window
        // return std::make_unique<IOSWindow>(config);
        return nullptr;
#else
        #error "Unsupported platform"
#endif
    }
}
