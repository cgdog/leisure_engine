#pragma once

namespace leisure {

class Engine;

/**
 * @brief Optional high-level application lifecycle for game code.
 *
 * Engine subsystems are initialized before OnStart is called. OnUpdate runs
 * once per frame before physics, scene-node scripts, and render-frame
 * extraction. OnShutdown is called while engine subsystems are still alive.
 */
class Application {
public:
    virtual ~Application() = default;

    virtual void OnStart(Engine&) {}
    virtual void OnUpdate(Engine&, float) {}
    virtual void OnShutdown(Engine&) {}
};

}  // namespace leisure
