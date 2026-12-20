#pragma once

#include "leisure/core/window.h"

struct GLFWwindow;

namespace leisure {

std::unique_ptr<IWindow> CreateWebWindow(const WindowConfig& config);
GLFWwindow* GetWebGlfwWindow(const IWindow* window);

}  // namespace leisure
