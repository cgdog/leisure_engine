#include "leisure/physics/physics_types.h"

namespace leisure {

PhysicsShape PhysicsShape::Box(const glm::vec3& half_extents) {
    PhysicsShape shape;
    shape.type = PhysicsShapeType::Box;
    shape.half_extents = half_extents;
    return shape;
}

PhysicsShape PhysicsShape::Sphere(float radius) {
    PhysicsShape shape;
    shape.type = PhysicsShapeType::Sphere;
    shape.radius = radius;
    return shape;
}

PhysicsShape PhysicsShape::Capsule(float half_height, float radius) {
    PhysicsShape shape;
    shape.type = PhysicsShapeType::Capsule;
    shape.half_height = half_height;
    shape.radius = radius;
    return shape;
}

PhysicsShape PhysicsShape::Cylinder(float half_height, float radius) {
    PhysicsShape shape;
    shape.type = PhysicsShapeType::Cylinder;
    shape.half_height = half_height;
    shape.radius = radius;
    return shape;
}

PhysicsShape PhysicsShape::Cone(float half_height, float radius) {
    PhysicsShape shape;
    shape.type = PhysicsShapeType::Cone;
    shape.half_height = half_height;
    shape.radius = radius;
    return shape;
}

}  // namespace leisure
