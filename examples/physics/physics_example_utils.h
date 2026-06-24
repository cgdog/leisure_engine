#pragma once

#include "../example_paths.h"

#include <leisure/core/resource_manager.h>
#include <leisure/physics/physics_world.h>
#include <leisure/render/renderer.h>
#include <leisure/scene/scene.h>

#include <glm/glm.hpp>

#include <algorithm>

namespace leisure::examples::physics {

constexpr float kDynamicVisualInset = 0.01f;

struct RenderResources {
    ShaderHandle vertex_shader = INVALID_SHADER;
    ShaderHandle fragment_shader = INVALID_SHADER;
    PipelineHandle pipeline = INVALID_PIPELINE;
};

inline bool CreateRenderResources(
    const char* argv0, IRenderer* renderer, RenderResources* resources) {
    resources->vertex_shader = renderer->LoadShader(
        ShaderPath(argv0, "simple_color.vert.slang"), "main");
    resources->fragment_shader = renderer->LoadShader(
        ShaderPath(argv0, "simple_color.frag.slang"), "main");
    if (resources->vertex_shader == INVALID_SHADER ||
        resources->fragment_shader == INVALID_SHADER) {
        return false;
    }
    resources->pipeline = renderer->CreateGraphicsPipeline(
        resources->vertex_shader, resources->fragment_shader);
    return resources->pipeline != INVALID_PIPELINE;
}

inline std::shared_ptr<SceneNode> CreateVisualNode(
    Scene* scene, IRenderer* renderer, ResourceManager* resource_manager,
    PipelineHandle pipeline, const char* name, const char* mesh_name,
    const glm::vec3& position, const glm::vec3& scale,
    const glm::vec4& color,
    const glm::quat& rotation = glm::quat(1.0f, 0.0f, 0.0f, 0.0f)) {
    auto mesh = resource_manager->CreateProceduralMesh(mesh_name);
    if (!mesh) {
        return nullptr;
    }
    const MeshHandle mesh_handle = renderer->CreateMesh(mesh->ToMeshData());
    if (mesh_handle == INVALID_MESH) {
        return nullptr;
    }

    auto node = scene->CreateNode(name);
    node->SetMesh(mesh_handle);
    node->SetPipeline(pipeline);
    node->GetTransform().SetPosition(position);
    node->GetTransform().SetRotation(rotation);
    node->GetTransform().SetScale(scale);
    MaterialParameters material;
    material.SetVector4("baseColor", color);
    node->SetMaterial(material);
    return node;
}

inline PhysicsBodyHandle CreateBox(
    PhysicsWorld* physics_world, Scene* scene, IRenderer* renderer,
    ResourceManager* resource_manager, PipelineHandle pipeline,
    const char* name, const glm::vec3& position, const glm::vec3& size,
    const glm::vec4& color, PhysicsMotionType motion_type,
    const glm::quat& rotation = glm::quat(1.0f, 0.0f, 0.0f, 0.0f),
    float restitution = 0.0f) {
    const float inset =
        motion_type == PhysicsMotionType::Dynamic ?
        kDynamicVisualInset : 0.0f;
    const glm::vec3 visual_size =
        glm::max(size - glm::vec3(2.0f * inset), glm::vec3(0.001f));
    auto node = CreateVisualNode(
        scene, renderer, resource_manager, pipeline, name, "cube",
        position, visual_size, color, rotation);
    if (!node) {
        return kInvalidPhysicsBody;
    }

    PhysicsBodyDesc desc;
    desc.shape = PhysicsShape::Box(size * 0.5f);
    desc.motion_type = motion_type;
    desc.transform.position = position;
    desc.transform.rotation = rotation;
    desc.friction = 0.7f;
    desc.restitution = restitution;
    return physics_world->CreateBody(desc, node);
}

inline PhysicsBodyHandle CreateSphere(
    PhysicsWorld* physics_world, Scene* scene, IRenderer* renderer,
    ResourceManager* resource_manager, PipelineHandle pipeline,
    const char* name, const glm::vec3& position, float radius,
    const glm::vec4& color, PhysicsMotionType motion_type,
    float restitution = 0.35f) {
    const float inset =
        motion_type == PhysicsMotionType::Dynamic ?
        kDynamicVisualInset : 0.0f;
    const float visual_radius = std::max(radius - inset, 0.001f);
    auto node = CreateVisualNode(
        scene, renderer, resource_manager, pipeline, name, "sphere",
        position, glm::vec3(visual_radius * 2.0f), color);
    if (!node) {
        return kInvalidPhysicsBody;
    }

    PhysicsBodyDesc desc;
    desc.shape = PhysicsShape::Sphere(radius);
    desc.motion_type = motion_type;
    desc.transform.position = position;
    desc.friction = 0.55f;
    desc.restitution = restitution;
    desc.continuous_collision = true;
    return physics_world->CreateBody(desc, node);
}

inline PhysicsBodyHandle CreateCylinder(
    PhysicsWorld* physics_world, Scene* scene, IRenderer* renderer,
    ResourceManager* resource_manager, PipelineHandle pipeline,
    const char* name, const glm::vec3& position, float radius, float height,
    const glm::vec4& color, PhysicsMotionType motion_type) {
    const float inset =
        motion_type == PhysicsMotionType::Dynamic ?
        kDynamicVisualInset : 0.0f;
    const float visual_radius = std::max(radius - inset, 0.001f);
    const float visual_height = std::max(height - 2.0f * inset, 0.001f);
    auto node = CreateVisualNode(
        scene, renderer, resource_manager, pipeline, name, "cylinder",
        position,
        glm::vec3(
            visual_radius * 2.0f, visual_height, visual_radius * 2.0f),
        color);
    if (!node) {
        return kInvalidPhysicsBody;
    }

    PhysicsBodyDesc desc;
    desc.shape = PhysicsShape::Cylinder(height * 0.5f, radius);
    desc.motion_type = motion_type;
    desc.transform.position = position;
    desc.friction = 0.65f;
    return physics_world->CreateBody(desc, node);
}

inline PhysicsBodyHandle CreateCone(
    PhysicsWorld* physics_world, Scene* scene, IRenderer* renderer,
    ResourceManager* resource_manager, PipelineHandle pipeline,
    const char* name, const glm::vec3& position, float radius, float height,
    const glm::vec4& color, PhysicsMotionType motion_type) {
    const float inset =
        motion_type == PhysicsMotionType::Dynamic ?
        kDynamicVisualInset : 0.0f;
    const float visual_radius = std::max(radius - inset, 0.001f);
    const float visual_height = std::max(height - 2.0f * inset, 0.001f);
    auto node = CreateVisualNode(
        scene, renderer, resource_manager, pipeline, name, "cone",
        position,
        glm::vec3(
            visual_radius * 2.0f, visual_height, visual_radius * 2.0f),
        color);
    if (!node) {
        return kInvalidPhysicsBody;
    }

    PhysicsBodyDesc desc;
    desc.shape = PhysicsShape::Cone(height * 0.5f, radius);
    desc.motion_type = motion_type;
    desc.transform.position = position;
    desc.friction = 0.65f;
    return physics_world->CreateBody(desc, node);
}

}  // namespace leisure::examples::physics
