#include "core/platform/web/web_window.h"

#include "core/platform/glfw_input.h"

#include <algorithm>
#include <cmath>
#include <deque>
#include <emscripten.h>
#include <emscripten/html5.h>
#include <tuple>
#include <utility>
#include <variant>

EM_JS(void, SetCanvasVisibility, (bool visible), {
    Module['canvas'].style.visibility = visible ? "visible" : "hidden";
});

namespace leisure {
namespace {

// Emscripten's built-in GLFW targets Module.canvas. In HiDPI mode it also
// sets the canvas's CSS size, so measure its responsive parent instead.
char kCanvasSelector[] = "#canvas";
constexpr char kViewportSelector[] = "#viewport";

class WebWindow final : public IWindow {
public:
    explicit WebWindow(const WindowConfig& config)
        : title_(config.title), width_(config.width), height_(config.height),
          visible_(config.visible) {}

    ~WebWindow() override {
        if (window_) {
            emscripten_set_visibilitychange_callback(nullptr, false, nullptr);
            glfwDestroyWindow(window_);
            glfwTerminate();
        }
    }

    bool Initialize() override {
        if (window_ || !glfwInit()) {
            return false;
        }

        MeasureViewport();
        glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
        glfwWindowHint(GLFW_SCALE_TO_MONITOR, GLFW_TRUE);
        window_ = glfwCreateWindow(std::max(1, width_), std::max(1, height_),
                                   title_.c_str(), nullptr, nullptr);
        if (!window_) {
            glfwTerminate();
            return false;
        }
        glfwGetFramebufferSize(window_, &framebuffer_width_, &framebuffer_height_);
        glfwSetWindowUserPointer(window_, this);
        glfwSetWindowTitle(window_, title_.c_str());
        SetVisible(visible_);
        InstallInputCallbacks();
        emscripten_set_visibilitychange_callback(
            this, false, [](int, const EmscriptenVisibilityChangeEvent* event,
                            void* context) {
                auto& self = *static_cast<WebWindow*>(context);
                self.backgrounded_ = event->hidden;
                self.reset_frame_clock_ = true;
                return false;
            });
        return true;
    }

    bool Update() override {
        if (ShouldClose()) {
            return false;
        }
        // Browsers may stop rAF completely while hidden. Let the engine run
        // one suspended tick on return to exclude background time from dt.
        suspended_ = backgrounded_ || std::exchange(reset_frame_clock_, false);
        if (MeasureViewport()) {
            glfwSetWindowSize(window_, width_, height_);
        }
        // Zooming or switching displays can change DPR without changing CSS.
        int width = 0;
        int height = 0;
        glfwGetFramebufferSize(window_, &width, &height);
        if (width != framebuffer_width_ || height != framebuffer_height_) {
            framebuffer_width_ = width;
            framebuffer_height_ = height;
            if (resize_callback_) {
                resize_callback_(width, height);
            }
        }

        // Browser callbacks can fire between ticks. Deliver input only after
        // InputSystem::BeginFrame clears the preceding frame's edge state.
        while (!events_.empty()) {
            std::visit([this]<typename T>(const T& event) {
                const auto& callback = std::get<Callback<T>>(callbacks_);
                if (callback) {
                    callback(event);
                }
            }, events_.front());
            events_.pop_front();
        }
        return !ShouldClose();
    }

    void SwapBuffers() override {}  // Browser presents on returning to JS.
    bool ShouldClose() const override { return close_requested_; }
    void RequestClose() override { close_requested_ = true; }
    int GetWidth() const override { return framebuffer_width_; }
    int GetHeight() const override { return framebuffer_height_; }
    int GetFramebufferWidth() const override { return framebuffer_width_; }
    int GetFramebufferHeight() const override { return framebuffer_height_; }
    int GetContentWidth() const override { return width_; }
    int GetContentHeight() const override { return height_; }
    bool SetTitle(std::string_view title) override {
        title_ = title;
        glfwSetWindowTitle(window_, title_.c_str());
        return true;
    }
    bool SetWindowMode(WindowMode mode) override {
        return mode == WindowMode::Windowed;
    }
    WindowMode GetWindowMode() const override { return WindowMode::Windowed; }
    bool SetDecorated(bool decorated) override { return !decorated; }
    bool IsDecorated() const override { return false; }
    bool SetAlwaysOnTop(bool enabled) override { return !enabled; }
    bool IsAlwaysOnTop() const override { return false; }
    bool SetMousePassthrough(bool enabled) override { return !enabled; }
    bool IsMousePassthrough() const override { return false; }
    bool SetVisible(bool visible) override {
        visible_ = visible;
        SetCanvasVisibility(visible_);
        return true;
    }
    bool IsVisible() const override { return visible_; }
    bool IsMinimized() const override { return minimized_ || suspended_; }
    bool SetTransparent(bool enabled) override { return !enabled; }
    bool IsTransparent() const override { return false; }
    std::optional<WindowBounds> GetBounds() const override {
        return WindowBounds{.width = width_, .height = height_};
    }
    bool SetBounds(const WindowBounds& bounds) override {
        return bounds.width > 0 && bounds.height > 0 &&
               emscripten_set_element_css_size(kViewportSelector, bounds.width,
                                               bounds.height) == EMSCRIPTEN_RESULT_SUCCESS;
    }

    void SetResizeCallback(std::function<void(int, int)> callback) override {
        resize_callback_ = std::move(callback);
    }
    // Navigating away cannot be vetoed by an engine close callback.
    void SetCloseCallback(std::function<bool()>) override {}
    void SetKeyCallback(std::function<void(const KeyEvent&)> callback) override {
        std::get<Callback<KeyEvent>>(callbacks_) = std::move(callback);
    }
    void SetMouseButtonCallback(
        std::function<void(const MouseButtonEvent&)> callback) override {
        std::get<Callback<MouseButtonEvent>>(callbacks_) = std::move(callback);
    }
    void SetMouseMoveCallback(
        std::function<void(const MouseMoveEvent&)> callback) override {
        std::get<Callback<MouseMoveEvent>>(callbacks_) = std::move(callback);
    }
    void SetMouseScrollCallback(
        std::function<void(const MouseScrollEvent&)> callback) override {
        std::get<Callback<MouseScrollEvent>>(callbacks_) = std::move(callback);
    }
    void SetTextInputCallback(
        std::function<void(const TextInputEvent&)> callback) override {
        std::get<Callback<TextInputEvent>>(callbacks_) = std::move(callback);
    }
    void SetTextCompositionCallback(
        std::function<void(const TextCompositionEvent&)>) override {}
    void SetTextInputArea(std::optional<TextInputArea>) override {}
    void SetTextInputActive(bool) override {}
    WindowNativeHandle GetNativeHandle() const override {
        return {.type = WindowNativeHandleType::WebCanvas,
                .handle = kCanvasSelector};
    }

private:
    bool MeasureViewport() {
        double css_width = 0;
        double css_height = 0;
        if (emscripten_get_element_css_size(kViewportSelector, &css_width,
                                             &css_height) != EMSCRIPTEN_RESULT_SUCCESS) {
            return false;
        }
        const int width = static_cast<int>(std::round(css_width));
        const int height = static_cast<int>(std::round(css_height));
        minimized_ = width <= 0 || height <= 0;
        if (minimized_ || (width == width_ && height == height_)) {
            return false;
        }
        width_ = width;
        height_ = height;
        return true;
    }

    static WebWindow& From(GLFWwindow* window) {
        return *static_cast<WebWindow*>(glfwGetWindowUserPointer(window));
    }

    void InstallInputCallbacks() {
        glfwSetKeyCallback(window_, [](GLFWwindow* w, int key, int,
                                       int action, int mods) {
            From(w).events_.emplace_back(KeyEvent{
                glfw_input::ToKeyCode(key), glfw_input::ToButtonAction(action),
                glfw_input::ToModifierMask(mods)});
        });
        glfwSetCharCallback(window_, [](GLFWwindow* w, unsigned int codepoint) {
            std::string text = glfw_input::CodepointToUtf8(codepoint);
            if (!text.empty()) {
                From(w).events_.emplace_back(TextInputEvent{std::move(text)});
            }
        });
        glfwSetMouseButtonCallback(window_, [](GLFWwindow* w, int button,
                                               int action, int mods) {
            From(w).events_.emplace_back(MouseButtonEvent{
                glfw_input::ToMouseButton(button), glfw_input::ToButtonAction(action),
                glfw_input::ToModifierMask(mods)});
        });
        glfwSetCursorPosCallback(window_, [](GLFWwindow* w, double x, double y) {
            From(w).events_.emplace_back(MouseMoveEvent{
                Vec2(static_cast<float>(x), static_cast<float>(y))});
        });
        glfwSetScrollCallback(window_, [](GLFWwindow* w, double x, double y) {
            From(w).events_.emplace_back(MouseScrollEvent{
                Vec2(static_cast<float>(x), static_cast<float>(y))});
        });
    }

    template <typename T>
    using Callback = std::function<void(const T&)>;
    using Event = std::variant<KeyEvent, MouseButtonEvent, MouseMoveEvent,
                               MouseScrollEvent, TextInputEvent>;
    std::tuple<Callback<KeyEvent>, Callback<MouseButtonEvent>,
               Callback<MouseMoveEvent>, Callback<MouseScrollEvent>,
               Callback<TextInputEvent>> callbacks_;
    std::deque<Event> events_;
    std::function<void(int, int)> resize_callback_;
    GLFWwindow* window_ = nullptr;
    std::string title_;
    int width_;
    int height_;
    int framebuffer_width_ = 0;
    int framebuffer_height_ = 0;
    bool visible_;
    bool minimized_ = false;
    bool backgrounded_ = false;
    bool reset_frame_clock_ = false;
    bool suspended_ = false;
    bool close_requested_ = false;
};

}  // namespace

std::unique_ptr<IWindow> CreateWebWindow(const WindowConfig& config) {
    return std::make_unique<WebWindow>(config);
}

GLFWwindow* GetWebGlfwWindow(const IWindow* window) {
    // Embedded GLFW exposes its single active window even with GLFW_NO_API.
    GLFWwindow* active = glfwGetCurrentContext();
    return active && glfwGetWindowUserPointer(active) == window ? active : nullptr;
}

}  // namespace leisure
