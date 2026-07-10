#pragma once

#include <cstdint>

#include <leisure/math/math.h>

namespace leisure {

/** Opaque identifier for a rigid body owned by PhysicsWorld. */
using PhysicsBodyHandle = uint32_t;
/** Sentinel value that does not identify a rigid body. */
constexpr PhysicsBodyHandle kInvalidPhysicsBody = 0;

/** Simulation behavior assigned to a rigid body. */
enum class PhysicsMotionType {
    /** Immovable body that participates in collision detection. */
    Static,
    /** Application-driven body that affects dynamic bodies. */
    Kinematic,
    /** Fully simulated body affected by forces and gravity. */
    Dynamic,
};

/** Primitive collision shape represented by PhysicsShape. */
enum class PhysicsShapeType {
    Box,
    Sphere,
    Capsule,
    Cylinder,
    Cone,
};

/** Backend-independent primitive collision-shape description. */
struct PhysicsShape {
    /** Shape discriminator that selects the active dimensions. */
    PhysicsShapeType type = PhysicsShapeType::Box;
    /** Box half extents along the local X, Y, and Z axes. */
    Vec3 half_extents = Vec3(0.5f);
    /** Radius used by sphere, capsule, cylinder, and cone shapes. */
    float radius = 0.5f;
    /** Half of the cylindrical/conical section height. */
    float half_height = 0.5f;

    /** Creates a box shape from positive half extents. */
    static PhysicsShape Box(const Vec3& half_extents);
    /** Creates a sphere shape from its radius. */
    static PhysicsShape Sphere(float radius);
    /** Creates a capsule from cylindrical half height and radius. */
    static PhysicsShape Capsule(float half_height, float radius);
    /** Creates a cylinder from half height and radius. */
    static PhysicsShape Cylinder(float half_height, float radius);
    /** Creates a cone from half height and base radius. */
    static PhysicsShape Cone(float half_height, float radius);
};

/** World-space rigid transform used by the physics API. */
struct PhysicsTransform {
    /** World-space origin in engine units. */
    Vec3 position = Vec3(0.0f);
    /** World-space orientation quaternion. */
    Quat rotation = Quat(1.0f, 0.0f, 0.0f, 0.0f);
};

/** Complete creation parameters for a rigid body. */
struct PhysicsBodyDesc {
    /** Collision shape owned by the resulting body. */
    PhysicsShape shape;
    /** Static, kinematic, or dynamic simulation behavior. */
    PhysicsMotionType motion_type = PhysicsMotionType::Dynamic;
    /** Initial world transform. */
    PhysicsTransform transform;
    /** Initial linear velocity in world units per second. */
    Vec3 linear_velocity = Vec3(0.0f);
    /** Initial angular velocity in radians per second. */
    Vec3 angular_velocity = Vec3(0.0f);
    /** Mass in kilograms; zero requests backend-computed mass. */
    float mass = 0.0f;
    /** Surface friction coefficient. */
    float friction = 0.5f;
    /** Collision bounciness in the range [0, 1]. */
    float restitution = 0.0f;
    /** Per-second linear velocity damping. */
    float linear_damping = 0.05f;
    /** Per-second angular velocity damping. */
    float angular_damping = 0.05f;
    /** Multiplier applied to world gravity for this body. */
    float gravity_factor = 1.0f;
    /** Enables continuous collision detection for fast bodies. */
    bool continuous_collision = false;
    /** Allows an inactive dynamic body to enter the sleeping state. */
    bool allow_sleeping = true;
};

/** Capacity and stepping settings used to initialize PhysicsWorld. */
struct PhysicsWorldConfig {
    /** World gravity acceleration. */
    Vec3 gravity = Vec3(0.0f, -9.81f, 0.0f);
    /** Duration of one fixed simulation step in seconds. */
    float fixed_time_step = 1.0f / 60.0f;
    /** Maximum fixed steps Engine may execute for one rendered frame. */
    uint32_t max_sub_steps = 4;
    /** Maximum number of simultaneously allocated rigid bodies. */
    uint32_t max_bodies = 65536;
    /** Maximum number of broad-phase body pairs. */
    uint32_t max_body_pairs = 65536;
    /** Maximum number of simultaneous contact constraints. */
    uint32_t max_contact_constraints = 10240;
    /** Temporary physics allocator capacity in bytes. */
    uint32_t temp_allocator_size = 10 * 1024 * 1024;
    /** Worker count, or -1 to select an automatic value. */
    int worker_threads = -1;
};

/** Creation and movement settings for PhysicsCharacterController. */
struct CharacterControllerDesc {
    /** Initial position at the bottom center of the character. */
    Vec3 position = Vec3(0.0f);
    /** Height of the capsule's cylindrical section. */
    float height = 1.2f;
    /** Radius of the character capsule. */
    float radius = 0.35f;
    /** Character mass used when interacting with dynamic bodies. */
    float mass = 70.0f;
    /** Maximum force used to reach the requested velocity. */
    float max_strength = 100.0f;
    /** Steepest surface considered walkable, in radians. */
    float max_slope_angle = Radians(50.0f);
    /** Maximum ledge height the character may step onto. */
    float step_height = 0.4f;
    /** Downward probe distance used to remain attached to the floor. */
    float stick_to_floor_distance = 0.5f;
    /** Horizontal movement speed in world units per second. */
    float move_speed = 5.0f;
    /** Upward velocity applied by Jump. */
    float jump_speed = 6.0f;
};

}  // namespace leisure
