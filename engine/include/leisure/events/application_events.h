#pragma once

namespace leisure {

struct WindowResizeEvent {
    int width = 0;
    int height = 0;
};

struct WindowCloseEvent {};

}  // namespace leisure
