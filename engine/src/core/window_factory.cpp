#include "leisure/core/window.h"

#ifdef LEISURE_PLATFORM_DESKTOP
    #include "platform/desktop/glfw_window.h"
#endif

namespace leisure {
    /**
     * @brief Factory function to create a platform-specific window instance.
     * 
     * @param config Window configuration parameters.
     * @return std::unique_ptr<IWindow> Platform-specific window implementation.
     */
    std::unique_ptr<IWindow> CreateWindow(const WindowConfig& config) {
#ifdef LEISURE_PLATFORM_DESKTOP
        return std::make_unique<GLFWWindow>(config);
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
