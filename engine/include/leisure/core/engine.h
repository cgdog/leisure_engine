#pragma once

#include "window.h"
#include <memory>

namespace leisure {
    /**
     * @brief Main engine class that manages the application lifecycle.
     */
    class Engine {
    public:
        /**
         * @brief Constructs an Engine object.
         */
        Engine();

        /**
         * @brief Destroys the Engine object.
         */
        ~Engine();

        /**
         * @brief Initializes the engine and all subsystems.
         * 
         * @return true if initialization succeeds, false otherwise.
         */
        bool Initialize();

        /**
         * @brief Runs the main engine loop.
         */
        void Run();

    private:
        std::unique_ptr<Window> window_;
    };
}
