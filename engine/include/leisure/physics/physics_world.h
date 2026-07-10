#pragma once

#include "leisure/physics/physics_types.h"

#include <memory>

namespace leisure {

class SceneNode;
class PhysicsCharacterController;

/**
 * @brief Backend-independent rigid-body simulation owned by Engine.
 *
 * Body handles and character controllers become invalid after Shutdown.
 * SceneNode pointers supplied at creation are non-owning synchronization
 * targets and must belong to a live Scene.
 */
class PhysicsWorld {
public:
    /** Creates an uninitialized physics world. */
    PhysicsWorld();
    /** Releases backend resources and all remaining bodies. */
    ~PhysicsWorld();

    PhysicsWorld(const PhysicsWorld&) = delete;
    PhysicsWorld& operator=(const PhysicsWorld&) = delete;

    /** Initializes the backend and fixed-step simulation resources. */
    bool Initialize(const PhysicsWorldConfig& config = {});
    /** Destroys all bodies, controllers, and backend resources. */
    void Shutdown();
    /** Returns true after successful initialization and before Shutdown. */
    bool IsInitialized() const;

    /** Accumulates time and performs configured fixed simulation steps. */
    void Update(float delta_time);
    /** Advances the world by exactly one caller-provided fixed step. */
    void Step(float fixed_delta_time);

    /**
     * Creates a rigid body and optionally synchronizes a Scene-owned node.
     * @param desc Initial shape, transform, motion, and material properties.
     * @param node Non-owning visual synchronization target, or nullptr.
     * @return A valid body handle, or kInvalidPhysicsBody on failure.
     */
    PhysicsBodyHandle CreateBody(
        const PhysicsBodyDesc& desc, SceneNode* node = nullptr);
    /** Destroys a body; invalid or already-destroyed handles are ignored. */
    void DestroyBody(PhysicsBodyHandle body);
    /** Returns whether a handle currently identifies a live body. */
    bool IsBodyValid(PhysicsBodyHandle body) const;

    /** Returns a body's world transform, or a default transform if invalid. */
    PhysicsTransform GetBodyTransform(PhysicsBodyHandle body) const;
    /** Sets a body's world transform and optionally wakes it. */
    void SetBodyTransform(PhysicsBodyHandle body,
                          const PhysicsTransform& transform,
                          bool activate = true);
    /** Returns a body's world-space linear velocity. */
    Vec3 GetLinearVelocity(PhysicsBodyHandle body) const;
    /** Replaces a body's world-space linear velocity. */
    void SetLinearVelocity(PhysicsBodyHandle body,
                           const Vec3& velocity);
    /** Applies an instantaneous world-space impulse to a dynamic body. */
    void AddImpulse(PhysicsBodyHandle body, const Vec3& impulse);

    /** Replaces world gravity for subsequent simulation steps. */
    void SetGravity(const Vec3& gravity);
    /** Returns the current world gravity acceleration. */
    Vec3 GetGravity() const;
    /** Optimizes broad-phase data after a batch of body creation operations. */
    void OptimizeBroadPhase();

    /**
     * Creates an owned capsule character and optional Scene synchronization.
     * @param desc Shape, movement, slope, and stepping configuration.
     * @param node Non-owning Scene-owned visual target, or nullptr.
     * @return Controller ownership, or nullptr on failure.
     */
    std::unique_ptr<PhysicsCharacterController> CreateCharacterController(
        const CharacterControllerDesc& desc, SceneNode* node = nullptr);

private:
    friend class PhysicsCharacterController;
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

/**
 * @brief Capsule character with velocity-based movement and floor detection.
 *
 * Instances are created by PhysicsWorld and must not outlive that world.
 */
class PhysicsCharacterController {
public:
    /** Removes the character from its owning PhysicsWorld. */
    ~PhysicsCharacterController();

    PhysicsCharacterController(const PhysicsCharacterController&) = delete;
    PhysicsCharacterController& operator=(
        const PhysicsCharacterController&) = delete;

    /** Sets the desired world-space horizontal movement direction. */
    void SetMoveDirection(const Vec3& direction);
    /** Requests a jump when the character is grounded. */
    void Jump();
    /** Immediately moves the character to a world-space position. */
    void Teleport(const Vec3& position);

    /** Returns the character bottom-center world position. */
    Vec3 GetPosition() const;
    /** Returns the current world-space velocity. */
    Vec3 GetVelocity() const;
    /** Returns whether the latest simulation step found walkable ground. */
    bool IsGrounded() const;

private:
    friend class PhysicsWorld;
    struct Impl;

    explicit PhysicsCharacterController(std::unique_ptr<Impl> impl);
    std::unique_ptr<Impl> impl_;
};

}  // namespace leisure
