#pragma once

#include "leisure/physics/physics_types.h"

#include <memory>

namespace leisure {

class SceneNode;
class PhysicsCharacterController;

class PhysicsWorld {
public:
    PhysicsWorld();
    ~PhysicsWorld();

    PhysicsWorld(const PhysicsWorld&) = delete;
    PhysicsWorld& operator=(const PhysicsWorld&) = delete;

    bool Initialize(const PhysicsWorldConfig& config = {});
    void Shutdown();
    bool IsInitialized() const;

    void Update(float delta_time);
    void Step(float fixed_delta_time);

    // node is a non-owning Scene-owned sync target. The physics body stores a
    // validated SceneNodeHandle instead of owning or pinning the node.
    PhysicsBodyHandle CreateBody(
        const PhysicsBodyDesc& desc, SceneNode* node = nullptr);
    void DestroyBody(PhysicsBodyHandle body);
    bool IsBodyValid(PhysicsBodyHandle body) const;

    PhysicsTransform GetBodyTransform(PhysicsBodyHandle body) const;
    void SetBodyTransform(PhysicsBodyHandle body,
                          const PhysicsTransform& transform,
                          bool activate = true);
    Vec3 GetLinearVelocity(PhysicsBodyHandle body) const;
    void SetLinearVelocity(PhysicsBodyHandle body,
                           const Vec3& velocity);
    void AddImpulse(PhysicsBodyHandle body, const Vec3& impulse);

    void SetGravity(const Vec3& gravity);
    Vec3 GetGravity() const;
    void OptimizeBroadPhase();

    // node is a non-owning Scene-owned sync target. The controller stores a
    // validated SceneNodeHandle instead of owning or pinning the node.
    std::unique_ptr<PhysicsCharacterController> CreateCharacterController(
        const CharacterControllerDesc& desc, SceneNode* node = nullptr);

private:
    friend class PhysicsCharacterController;
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

class PhysicsCharacterController {
public:
    ~PhysicsCharacterController();

    PhysicsCharacterController(const PhysicsCharacterController&) = delete;
    PhysicsCharacterController& operator=(
        const PhysicsCharacterController&) = delete;

    void SetMoveDirection(const Vec3& direction);
    void Jump();
    void Teleport(const Vec3& position);

    Vec3 GetPosition() const;
    Vec3 GetVelocity() const;
    bool IsGrounded() const;

private:
    friend class PhysicsWorld;
    struct Impl;

    explicit PhysicsCharacterController(std::unique_ptr<Impl> impl);
    std::unique_ptr<Impl> impl_;
};

}  // namespace leisure
