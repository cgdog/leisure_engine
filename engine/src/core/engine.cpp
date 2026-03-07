#include "leisure/core/engine.h"
#include <iostream>

namespace leisure {
    bool Engine::Initialize() {
        std::cout << "Engine Initialize()" << std::endl;
        return true;
    }

    void Engine::Run() {
        std::cout << "Engine Run()" << std::endl;
    }
}