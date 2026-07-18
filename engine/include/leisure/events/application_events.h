#pragma once

namespace leisure {

/** Published after the drawable framebuffer size changes. */
struct WindowResizeEvent {
    /** New drawable width in pixels. */
    int width = 0;
    /** New drawable height in pixels. */
    int height = 0;
};

/** Published after an accepted window close request. */
struct WindowCloseEvent {};

}  // namespace leisure
