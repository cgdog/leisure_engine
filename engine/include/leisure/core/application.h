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
    /** Allows destruction through an Application pointer. */
    virtual ~Application() = default;

    /** Called once after Engine initialization and before the first frame. */
    virtual void OnStart(Engine&) {}
    /** Called once per frame before physics and Scene scripts. */
    virtual void OnUpdate(Engine&, float) {}
    /** Called once while Engine subsystems are still available. */
    virtual void OnShutdown(Engine&) {}
};

}  // namespace leisure
