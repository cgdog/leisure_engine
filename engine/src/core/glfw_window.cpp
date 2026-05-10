#include "glfw_window.h"
#include <spdlog/spdlog.h>
#include <GLFW/glfw3.h>

namespace leisure {
    /**
     * @brief Implementation class that hides GLFW details.
     */
    class GLFWWindow::Impl {
    public:
        /**
         * @brief Constructs the implementation with window configuration.
         * 
         * @param config Window configuration parameters.
         */
        explicit Impl(const WindowConfig& config)
            : config_(config) {
        }

        /**
         * @brief Destroys the implementation and cleans up GLFW resources.
         */
        ~Impl() {
            if (window_) {
                glfwDestroyWindow(window_);
                SPDLOG_INFO("Window destroyed");
            }
        }

        /**
         * @brief Initializes GLFW and creates the window.
         * 
         * @return true if initialization succeeds, false otherwise.
         */
        bool Initialize() {
            if (!glfwInit()) {
                SPDLOG_ERROR("Failed to initialize GLFW");
                return false;
            }

            glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
            
            if (!config_.resizable) {
                glfwWindowHint(GLFW_RESIZABLE, GLFW_FALSE);
            }

            window_ = glfwCreateWindow(
                config_.width,
                config_.height,
                config_.title.c_str(),
                nullptr,
                nullptr
            );

            if (!window_) {
                SPDLOG_ERROR("Failed to create GLFW window");
                glfwTerminate();
                return false;
            }

            glfwSetWindowUserPointer(window_, this);
            glfwSetFramebufferSizeCallback(window_, FramebufferSizeCallback);

            SPDLOG_INFO("Window created: {}x{} - {}", config_.width, config_.height, config_.title);
            
            return true;
        }

        /**
         * @brief Processes window events.
         * 
         * @return true if window should remain open.
         */
        bool Update() {
            glfwPollEvents();
            return !ShouldClose();
        }

        /**
         * @brief Swaps front and back buffers.
         */
        void SwapBuffers() {
            if (window_) {
                glfwSwapBuffers(window_);
            }
        }

        /**
         * @brief Checks if window close was requested.
         * 
         * @return true if close requested.
         */
        bool ShouldClose() const {
            return window_ && glfwWindowShouldClose(window_);
        }

        /**
         * @brief Gets window width.
         * 
         * @return int current width.
         */
        int GetWidth() const {
            return config_.width;
        }

        /**
         * @brief Gets window height.
         * 
         * @return int current height.
         */
        int GetHeight() const {
            return config_.height;
        }

        /**
         * @brief Sets resize callback.
         * 
         * @param callback Resize event handler.
         */
        void SetResizeCallback(std::function<void(int, int)> callback) {
            resize_callback_ = std::move(callback);
        }

        /**
         * @brief Sets close callback.
         * 
         * @param callback Close event handler.
         */
        void SetCloseCallback(std::function<void()> callback) {
            close_callback_ = std::move(callback);
        }

        /**
         * @brief Gets the native GLFW window handle (for internal use only).
         * 
         * @return GLFWwindow* pointer.
         */
        GLFWwindow* GetNativeWindow() const {
            return window_;
        }

    private:
        /**
         * @brief Static callback for framebuffer size changes.
         * 
         * @param window GLFW window pointer.
         * @param width New framebuffer width.
         * @param height New framebuffer height.
         */
        static void FramebufferSizeCallback(GLFWwindow* window, int width, int height) {
            auto* self = static_cast<Impl*>(glfwGetWindowUserPointer(window));
            if (self) {
                self->config_.width = width;
                self->config_.height = height;
                
                if (self->resize_callback_) {
                    self->resize_callback_(width, height);
                }
            }
        }

        WindowConfig config_;
        GLFWwindow* window_ = nullptr;
        std::function<void(int, int)> resize_callback_;
        std::function<void()> close_callback_;
    };

    GLFWWindow::GLFWWindow(const WindowConfig& config)
        : impl_(std::make_unique<Impl>(config)) {
    }

    GLFWWindow::~GLFWWindow() = default;

    bool GLFWWindow::Initialize() {
        return impl_->Initialize();
    }

    bool GLFWWindow::Update() {
        return impl_->Update();
    }

    void GLFWWindow::SwapBuffers() {
        impl_->SwapBuffers();
    }

    bool GLFWWindow::ShouldClose() const {
        return impl_->ShouldClose();
    }

    int GLFWWindow::GetWidth() const {
        return impl_->GetWidth();
    }

    int GLFWWindow::GetHeight() const {
        return impl_->GetHeight();
    }

    void GLFWWindow::SetResizeCallback(std::function<void(int, int)> callback) {
        impl_->SetResizeCallback(std::move(callback));
    }

    void GLFWWindow::SetCloseCallback(std::function<void()> callback) {
        impl_->SetCloseCallback(std::move(callback));
    }

    /**
     * @brief Factory function implementation for desktop platforms.
     * 
     * @param config Window configuration parameters.
     * @return std::unique_ptr<IWindow> GLFW-based window instance.
     */
    std::unique_ptr<IWindow> CreateWindow(const WindowConfig& config) {
        return std::make_unique<GLFWWindow>(config);
    }
}
