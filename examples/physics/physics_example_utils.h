#pragma once

#include "../example_paths.h"

#include <leisure/core/camera.h>
#include <leisure/core/engine.h>
#include <leisure/core/render_asset_manager.h>
#include <leisure/physics/physics_world.h>
#include <leisure/render/cascaded_shadow_map.h>
#include <leisure/render/renderer.h>
#include <leisure/scene/light_component.h>
#include <leisure/scene/scene.h>

#include <leisure/math/math.h>

#include <algorithm>

namespace leisure::examples::physics {

constexpr float kDynamicVisualInset = 0.01f;

struct RenderResources {
    IRenderer* renderer = nullptr;
    RenderAssetManager* assets = nullptr;
    PipelineHandle pipeline = INVALID_PIPELINE;
    CascadedShadowMap shadows;
    std::vector<SceneNodeHandle> nodes;
    Vec3 light_direction =
        Normalize(Vec3(1.0f, 2.0f, 1.5f));
    Vec3 light_color = Vec3(1.0f, 0.96f, 0.9f);
    float light_intensity = 4.0f;

    void Cleanup() {
        shadows.Cleanup();
        if (!renderer) {
            return;
        }
        pipeline = INVALID_PIPELINE;
        assets = nullptr;
        renderer = nullptr;
    }
};

inline bool CreateRenderResources(
    const char* argv0, Engine* engine, Scene* scene,
    RenderResources* resources) {
    if (!engine || !scene || !resources) {
        return false;
    }

    IRenderer* renderer = engine->GetRenderer();
    RenderAssetManager* assets = engine->GetRenderAssets();
    resources->renderer = renderer;
    resources->assets = assets;
    resources->pipeline = assets->LoadMaterialPipeline(
        ShaderPath(argv0, "pbr.vert.slang"),
        ShaderPath(argv0, "physics_pbr.frag.slang"));
    if (resources->pipeline == INVALID_PIPELINE) {
        return false;
    }

    if (!engine->LoadEnvironmentMap(
            AssetPath(argv0, "physics", "environment.hdr"), 256, 1.0f,
            false)) {
        return false;
    }

    auto* ambient_light =
        scene->CreateLightForSetup(
            "ambient_light", LightComponentType::Ambient);
    ambient_light->SetColor(Vec3(0.06f, 0.07f, 0.09f));
    ambient_light->SetIntensity(1.0f);

    auto* key_light =
        scene->CreateLightForSetup(
            "key_light", LightComponentType::Directional);
    key_light->SetDirection(resources->light_direction);
    key_light->SetColor(resources->light_color);
    key_light->SetIntensity(resources->light_intensity);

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
    for (SceneNodeHandle node_handle : resources->nodes) {
        SceneNode* node = scene->GetNode(node_handle);
        if (node) {
            resources->shadows.ApplyToMaterial(node->GetMaterial());
        }
    }
    scene->SetRenderView(camera);
}

inline SceneNode* CreateVisualNode(
    Scene* scene, RenderResources* resources, const char* name,
    const char* mesh_name,
    const Vec3& position, const Vec3& scale,
    const Vec4& color,
    const Quat& rotation = Quat(1.0f, 0.0f, 0.0f, 0.0f)) {
    if (!resources || !resources->assets) {
        return nullptr;
    }
    const MeshHandle mesh_handle =
        resources->assets->CreateProceduralMesh(mesh_name);
    if (mesh_handle == INVALID_MESH) {
        return nullptr;
    }

    auto node = scene->CreateNodeForSetup(name);
    node->SetMesh(mesh_handle);
    node->GetTransform().SetPosition(position);
    node->GetTransform().SetRotation(rotation);
    node->GetTransform().SetScale(scale);
    Material material;
    material.SetPipeline(resources->pipeline);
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
    resources->nodes.push_back(node->GetHandle());
    return node;
}

inline PhysicsBodyHandle CreateBox(
    PhysicsWorld* physics_world, Scene* scene, RenderResources* resources,
    const char* name, const Vec3& position, const Vec3& size,
    const Vec4& color, PhysicsMotionType motion_type,
    const Quat& rotation = Quat(1.0f, 0.0f, 0.0f, 0.0f),
    float restitution = 0.0f) {
    const float inset =
        motion_type == PhysicsMotionType::Dynamic ?
        kDynamicVisualInset : 0.0f;
    const Vec3 visual_size =
        Max(size - Vec3(2.0f * inset), Vec3(0.001f));
    auto node = CreateVisualNode(
        scene, resources, name, "cube", position, visual_size, color,
        rotation);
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
    PhysicsWorld* physics_world, Scene* scene, RenderResources* resources,
    const char* name, const Vec3& position, float radius,
    const Vec4& color, PhysicsMotionType motion_type,
    float restitution = 0.35f) {
    const float inset =
        motion_type == PhysicsMotionType::Dynamic ?
        kDynamicVisualInset : 0.0f;
    const float visual_radius = std::max(radius - inset, 0.001f);
    auto node = CreateVisualNode(
        scene, resources, name, "sphere", position,
        Vec3(visual_radius * 2.0f), color);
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
    PhysicsWorld* physics_world, Scene* scene, RenderResources* resources,
    const char* name, const Vec3& position, float radius, float height,
    const Vec4& color, PhysicsMotionType motion_type) {
    const float inset =
        motion_type == PhysicsMotionType::Dynamic ?
        kDynamicVisualInset : 0.0f;
    const float visual_radius = std::max(radius - inset, 0.001f);
    const float visual_height = std::max(height - 2.0f * inset, 0.001f);
    auto node = CreateVisualNode(
        scene, resources, name, "cylinder", position,
        Vec3(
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
    PhysicsWorld* physics_world, Scene* scene, RenderResources* resources,
    const char* name, const Vec3& position, float radius, float height,
    const Vec4& color, PhysicsMotionType motion_type) {
    const float inset =
        motion_type == PhysicsMotionType::Dynamic ?
        kDynamicVisualInset : 0.0f;
    const float visual_radius = std::max(radius - inset, 0.001f);
    const float visual_height = std::max(height - 2.0f * inset, 0.001f);
    auto node = CreateVisualNode(
        scene, resources, name, "cone", position,
        Vec3(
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
