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

    PhysicsBodyHandle CreateBody(
        const PhysicsBodyDesc& desc,
        const std::shared_ptr<SceneNode>& node = nullptr);
    void DestroyBody(PhysicsBodyHandle body);
    bool IsBodyValid(PhysicsBodyHandle body) const;

    PhysicsTransform GetBodyTransform(PhysicsBodyHandle body) const;
    void SetBodyTransform(PhysicsBodyHandle body,
                          const PhysicsTransform& transform,
                          bool activate = true);
    glm::vec3 GetLinearVelocity(PhysicsBodyHandle body) const;
    void SetLinearVelocity(PhysicsBodyHandle body,
                           const glm::vec3& velocity);
    void AddImpulse(PhysicsBodyHandle body, const glm::vec3& impulse);

    void SetGravity(const glm::vec3& gravity);
    glm::vec3 GetGravity() const;
    void OptimizeBroadPhase();

    std::unique_ptr<PhysicsCharacterController> CreateCharacterController(
        const CharacterControllerDesc& desc,
        const std::shared_ptr<SceneNode>& node = nullptr);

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

    void SetMoveDirection(const glm::vec3& direction);
    void Jump();
    void Teleport(const glm::vec3& position);

    glm::vec3 GetPosition() const;
    glm::vec3 GetVelocity() const;
    bool IsGrounded() const;

private:
    friend class PhysicsWorld;
    struct Impl;

    explicit PhysicsCharacterController(std::unique_ptr<Impl> impl);
    std::unique_ptr<Impl> impl_;
};

}  // namespace leisure
