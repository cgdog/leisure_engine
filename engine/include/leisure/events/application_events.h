#pragma once

namespace leisure {

/** Published after the platform window content size changes. */
struct WindowResizeEvent {
    /** New content width in logical window units. */
    int width = 0;
    /** New content height in logical window units. */
    int height = 0;
};

/** Published after an accepted window close request. */
struct WindowCloseEvent {};

}  // namespace leisure
