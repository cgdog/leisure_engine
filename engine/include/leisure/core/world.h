#pragma once

#include "leisure/physics/physics_types.h"

#include <cstdint>
#include <memory>

namespace leisure {

class PhysicsWorld;
class Scene;
struct RenderFrameData;

/** Construction policy for one simulation World. */
struct WorldConfig {
    /** Creates a world-local PhysicsWorld when true. */
    bool enable_physics = false;
    /** Fixed-step and backend settings for the optional physics world. */
    PhysicsWorldConfig physics;
};

/** Inputs used to update a World and extract its immutable render snapshot. */
struct WorldUpdateContext {
    float delta_time = 0.0f;
    uint32_t render_width = 0;
    uint32_t render_height = 0;
};

/**
 * Runtime simulation container independent of window and presentation state.
 *
 * World owns one Scene, its optional PhysicsWorld, fixed-step state, world
 * clock, and reusable RenderFrameData storage. It never owns a renderer, RHI
 * device, swapchain, resource cache, or RenderGraph.
 */
class World {
public:
    /** Creates an uninitialized World. */
    World();
    /** Releases scene and simulation state. */
    ~World();

    World(const World&) = delete;
    World& operator=(const World&) = delete;

    /** Creates the Scene and optional physics simulation. */
    bool Initialize(const WorldConfig& config = {});
    /** Idempotently destroys all world-owned state. */
    void Shutdown();
    /** Returns true while Scene and simulation APIs are available. */
    bool IsInitialized() const;

    /** Returns this World's authoritative scene, or nullptr before Initialize. */
    Scene* GetScene();
    /** Returns this World's authoritative scene, or nullptr before Initialize. */
    const Scene* GetScene() const;

    /** Returns the optional world-local physics simulation. */
    PhysicsWorld* GetPhysicsWorld();
    /** Returns the optional world-local physics simulation. */
    const PhysicsWorld* GetPhysicsWorld() const;

    /** Pauses or resumes automatic fixed-step physics simulation. */
    void SetPhysicsPaused(bool paused);
    /** Returns whether automatic physics simulation is paused. */
    bool IsPhysicsPaused() const;
    /** Queues one fixed physics step for the next AdvancePhysics call. */
    void StepPhysicsOnce();
    /** Advances the optional physics simulation using world-owned step state. */
    void AdvancePhysics(float delta_time);

    /**
     * Updates Scene scripts/camera state and rebuilds the render snapshot.
     * The returned storage remains owned by this World and is reused next call.
     */
    RenderFrameData& UpdateAndExtract(const WorldUpdateContext& context);
    /** Returns the current reusable render snapshot. */
    RenderFrameData& GetRenderFrameData();
    /** Returns the current reusable render snapshot. */
    const RenderFrameData& GetRenderFrameData() const;

    /** Returns accumulated non-negative Scene update time in seconds. */
    float GetElapsedTime() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace leisure
