#pragma once

#include <cstdint>

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

namespace leisure {

using PhysicsBodyHandle = uint32_t;
constexpr PhysicsBodyHandle kInvalidPhysicsBody = 0;

enum class PhysicsMotionType {
    Static,
    Kinematic,
    Dynamic,
};

enum class PhysicsShapeType {
    Box,
    Sphere,
    Capsule,
    Cylinder,
    Cone,
};

struct PhysicsShape {
    PhysicsShapeType type = PhysicsShapeType::Box;
    glm::vec3 half_extents = glm::vec3(0.5f);
    float radius = 0.5f;
    float half_height = 0.5f;

    static PhysicsShape Box(const glm::vec3& half_extents);
    static PhysicsShape Sphere(float radius);
    static PhysicsShape Capsule(float half_height, float radius);
    static PhysicsShape Cylinder(float half_height, float radius);
    static PhysicsShape Cone(float half_height, float radius);
};

struct PhysicsTransform {
    glm::vec3 position = glm::vec3(0.0f);
    glm::quat rotation = glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
};

struct PhysicsBodyDesc {
    PhysicsShape shape;
    PhysicsMotionType motion_type = PhysicsMotionType::Dynamic;
    PhysicsTransform transform;
    glm::vec3 linear_velocity = glm::vec3(0.0f);
    glm::vec3 angular_velocity = glm::vec3(0.0f);
    float mass = 0.0f;
    float friction = 0.5f;
    float restitution = 0.0f;
    float linear_damping = 0.05f;
    float angular_damping = 0.05f;
    float gravity_factor = 1.0f;
    bool continuous_collision = false;
    bool allow_sleeping = true;
};

struct PhysicsWorldConfig {
    glm::vec3 gravity = glm::vec3(0.0f, -9.81f, 0.0f);
    float fixed_time_step = 1.0f / 60.0f;
    uint32_t max_sub_steps = 4;
    uint32_t max_bodies = 65536;
    uint32_t max_body_pairs = 65536;
    uint32_t max_contact_constraints = 10240;
    uint32_t temp_allocator_size = 10 * 1024 * 1024;
    int worker_threads = -1;
};

struct CharacterControllerDesc {
    glm::vec3 position = glm::vec3(0.0f);
    float height = 1.2f;
    float radius = 0.35f;
    float mass = 70.0f;
    float max_strength = 100.0f;
    float max_slope_angle = glm::radians(50.0f);
    float step_height = 0.4f;
    float stick_to_floor_distance = 0.5f;
    float move_speed = 5.0f;
    float jump_speed = 6.0f;
};

}  // namespace leisure
