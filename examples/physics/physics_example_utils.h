#pragma once

#include "../example_paths.h"

#include <leisure/core/camera.h>
#include <leisure/core/engine.h>
#include <leisure/core/resource_manager.h>
#include <leisure/physics/physics_world.h>
#include <leisure/render/cascaded_shadow_map.h>
#include <leisure/render/renderer.h>
#include <leisure/scene/scene.h>

#include <glm/glm.hpp>

#include <algorithm>

namespace leisure::examples::physics {

constexpr float kDynamicVisualInset = 0.01f;

struct RenderResources {
    IRenderer* renderer = nullptr;
    ShaderHandle vertex_shader = INVALID_SHADER;
    ShaderHandle fragment_shader = INVALID_SHADER;
    PipelineHandle pipeline = INVALID_PIPELINE;
    std::shared_ptr<EnvironmentMap> environment_map;
    CascadedShadowMap shadows;
    std::vector<std::shared_ptr<SceneNode>> nodes;
    glm::vec3 light_direction =
        glm::normalize(glm::vec3(1.0f, 2.0f, 1.5f));
    glm::vec3 light_color = glm::vec3(1.0f, 0.96f, 0.9f);
    float light_intensity = 4.0f;

    void Cleanup() {
        shadows.Cleanup();
        if (!renderer) {
            return;
        }
        if (pipeline != INVALID_PIPELINE) {
            renderer->DestroyPipeline(pipeline);
        }
        if (fragment_shader != INVALID_SHADER) {
            renderer->DestroyShader(fragment_shader);
        }
        if (vertex_shader != INVALID_SHADER) {
            renderer->DestroyShader(vertex_shader);
        }
        pipeline = INVALID_PIPELINE;
        fragment_shader = INVALID_SHADER;
        vertex_shader = INVALID_SHADER;
        renderer = nullptr;
    }
};

inline bool CreateRenderResources(
    const char* argv0, Engine* engine, ResourceManager* resource_manager,
    Scene* scene, RenderResources* resources) {
    if (!engine || !resource_manager || !scene || !resources) {
        return false;
    }

    IRenderer* renderer = engine->GetRenderer();
    resources->renderer = renderer;
    resources->vertex_shader = renderer->LoadShader(
        ShaderPath(argv0, "pbr.vert.slang"), "main");
    resources->fragment_shader = renderer->LoadShader(
        ShaderPath(argv0, "physics_pbr.frag.slang"), "main");
    if (resources->vertex_shader == INVALID_SHADER ||
        resources->fragment_shader == INVALID_SHADER) {
        return false;
    }
    resources->pipeline = renderer->CreateGraphicsPipeline(
        resources->vertex_shader, resources->fragment_shader);
    if (resources->pipeline == INVALID_PIPELINE) {
        return false;
    }

    resources->environment_map = resource_manager->LoadEnvironmentMap(
        AssetPath(argv0, "physics", "environment.hdr"), 256);
    if (!resources->environment_map ||
        !resources->environment_map->IsLoaded()) {
        return false;
    }

    const auto register_texture = [renderer](
        const std::shared_ptr<Texture>& texture) {
        return renderer->RegisterTexture(
            texture->GetRHITexture(), texture->GetRHISampler());
    };
    RenderEnvironment environment;
    environment.skybox =
        register_texture(resources->environment_map->GetSkybox());
    environment.irradiance =
        register_texture(resources->environment_map->GetIrradiance());
    environment.prefiltered =
        register_texture(resources->environment_map->GetPrefiltered());
    environment.brdf_lut =
        register_texture(resources->environment_map->GetBRDFLUT());
    environment.intensity = 1.0f;
    scene->SetEnvironment(environment);

    AmbientLight ambient;
    ambient.color = glm::vec3(0.06f, 0.07f, 0.09f);
    ambient.intensity = 1.0f;
    scene->SetAmbientLight(ambient);

    scene->ClearDirectionalLights();
    DirectionalLight light;
    light.direction = resources->light_direction;
    light.color = resources->light_color;
    light.intensity = resources->light_intensity;
    scene->AddDirectionalLight(light);

    CascadedShadowConfig shadow_config;
    shadow_config.resolution = 1024;
    shadow_config.cascade_count = 3;
    shadow_config.max_distance = 80.0f;
    return resources->shadows.Initialize(
        engine->GetDevice(), renderer,
        ShaderPath(argv0, "csm_depth.vert.slang"),
        shadow_config, engine->GetFramesInFlight());
}

inline void UpdateRenderResources(
    RenderResources* resources, Scene* scene, const Camera& camera,
    uint32_t frame_index) {
    const Camera::Config& camera_config = camera.GetConfig();
    resources->shadows.Update(
        camera.GetViewMatrix(), camera_config.fov,
        camera_config.aspect_ratio, camera_config.near_plane,
        camera_config.far_plane, resources->light_direction, frame_index);
    for (const auto& node : resources->nodes) {
        resources->shadows.ApplyToMaterial(&node->GetMaterial());
    }
    scene->SetRenderView(camera.CreateRenderView());
}

inline std::shared_ptr<SceneNode> CreateVisualNode(
    Scene* scene, IRenderer* renderer, ResourceManager* resource_manager,
    RenderResources* resources, const char* name, const char* mesh_name,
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
    node->SetPipeline(resources->pipeline);
    node->GetTransform().SetPosition(position);
    node->GetTransform().SetRotation(rotation);
    node->GetTransform().SetScale(scale);
    MaterialParameters material;
    material.SetVector4("baseColorFactor", color);
    material.SetFloat("metallicFactor", 0.05f);
    material.SetFloat("roughnessFactor", 0.58f);
    material.SetFloat("occlusionStrength", 1.0f);
    material.SetFloat("emissiveStrength", 0.0f);
    material.SetFloat("iblIntensity", 1.0f);
    material.SetInt("useAlbedoTexture", 0);
    material.SetInt("useNormalTexture", 0);
    material.SetInt("useMetallicRoughnessTexture", 0);
    material.SetInt("useOcclusionTexture", 0);
    material.SetInt("useEmissiveTexture", 0);
    material.SetInt("useIBL", 1);
    resources->shadows.ApplyToMaterial(&material);
    node->SetMaterial(material);
    resources->nodes.push_back(node);
    return node;
}

inline PhysicsBodyHandle CreateBox(
    PhysicsWorld* physics_world, Scene* scene, IRenderer* renderer,
    ResourceManager* resource_manager, RenderResources* resources,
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
        scene, renderer, resource_manager, resources, name, "cube",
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
    ResourceManager* resource_manager, RenderResources* resources,
    const char* name, const glm::vec3& position, float radius,
    const glm::vec4& color, PhysicsMotionType motion_type,
    float restitution = 0.35f) {
    const float inset =
        motion_type == PhysicsMotionType::Dynamic ?
        kDynamicVisualInset : 0.0f;
    const float visual_radius = std::max(radius - inset, 0.001f);
    auto node = CreateVisualNode(
        scene, renderer, resource_manager, resources, name, "sphere",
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
    ResourceManager* resource_manager, RenderResources* resources,
    const char* name, const glm::vec3& position, float radius, float height,
    const glm::vec4& color, PhysicsMotionType motion_type) {
    const float inset =
        motion_type == PhysicsMotionType::Dynamic ?
        kDynamicVisualInset : 0.0f;
    const float visual_radius = std::max(radius - inset, 0.001f);
    const float visual_height = std::max(height - 2.0f * inset, 0.001f);
    auto node = CreateVisualNode(
        scene, renderer, resource_manager, resources, name, "cylinder",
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
    ResourceManager* resource_manager, RenderResources* resources,
    const char* name, const glm::vec3& position, float radius, float height,
    const glm::vec4& color, PhysicsMotionType motion_type) {
    const float inset =
        motion_type == PhysicsMotionType::Dynamic ?
        kDynamicVisualInset : 0.0f;
    const float visual_radius = std::max(radius - inset, 0.001f);
    const float visual_height = std::max(height - 2.0f * inset, 0.001f);
    auto node = CreateVisualNode(
        scene, renderer, resource_manager, resources, name, "cone",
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
