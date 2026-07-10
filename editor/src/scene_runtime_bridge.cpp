#include <leisure/editor/scene_runtime_bridge.h>

#include <algorithm>
#include <filesystem>
#include <sstream>
#include <string>
#include <system_error>
#include <utility>

#include <leisure/core/material.h>
#include <leisure/core/render_asset_manager.h>
#include <leisure/core/resource_manager.h>
#include <leisure/core/transform.h>
#include <leisure/editor/asset_diagnostics.h>
#include <leisure/physics/physics_world.h>
#include <leisure/render/handles.h>
#include <leisure/scene/camera_component.h>
#include <leisure/scene/light_component.h>
#include <leisure/scene/mesh_renderer.h>
#include <leisure/scene/scene.h>

namespace leisure::editor {
namespace {

LightComponentType ToRuntimeLightType(EditorLightType type) {
    switch (type) {
        case EditorLightType::Ambient:
            return LightComponentType::Ambient;
        case EditorLightType::Directional:
            return LightComponentType::Directional;
        case EditorLightType::Point:
            return LightComponentType::Point;
        case EditorLightType::Spot:
            return LightComponentType::Spot;
        case EditorLightType::Area:
            return LightComponentType::Area;
    }
    return LightComponentType::Directional;
}

PhysicsShape ToRuntimePhysicsShape(
    const EditorPhysicsBodyComponentData& body) {
    switch (body.shape_type) {
        case PhysicsShapeType::Box:
            return PhysicsShape::Box(Max(body.half_extents, Vec3(0.001f)));
        case PhysicsShapeType::Sphere:
            return PhysicsShape::Sphere(std::max(body.radius, 0.001f));
        case PhysicsShapeType::Capsule:
            return PhysicsShape::Capsule(
                std::max(body.half_height, 0.001f),
                std::max(body.radius, 0.001f));
        case PhysicsShapeType::Cylinder:
            return PhysicsShape::Cylinder(
                std::max(body.half_height, 0.001f),
                std::max(body.radius, 0.001f));
        case PhysicsShapeType::Cone:
            return PhysicsShape::Cone(
                std::max(body.half_height, 0.001f),
                std::max(body.radius, 0.001f));
    }
    return PhysicsShape::Box(Vec3(0.5f));
}

void ApplyTransform(const EditorTransformData& source, Transform* target) {
    if (!target) {
        return;
    }
    target->SetPosition(source.position);
    target->SetRotation(source.rotation);
    target->SetScale(source.scale);
}

Mat4 BuildTransformMatrix(const EditorTransformData& source) {
    Transform transform;
    ApplyTransform(source, &transform);
    transform.Update();
    return transform.GetWorldMatrix();
}

bool FileExists(const std::filesystem::path& path) {
    std::error_code error;
    return std::filesystem::is_regular_file(path, error);
}

std::string AssetDiagnostic(
    const ResourceManager& resources, std::string_view asset_type,
    std::string_view entity_name, std::string_view requested_path) {
    const ResourcePathResolution resolution =
        resources.ResolvePathWithDiagnostics(std::string(requested_path));
    std::ostringstream stream;
    stream << asset_type << " for entity '" << entity_name
           << "' (" << BuildAssetResolutionDetail(resources, resolution)
           << ")";
    return stream.str();
}

std::string LoaderDetail(const ResourceManager& resources) {
    const std::string& detail = resources.GetLastError();
    return detail.empty() ? std::string{} :
        " Loader detail: " + detail;
}

bool ValidateAssetFile(
    const ResourceManager& resources, std::string_view asset_type,
    std::string_view entity_name, std::string_view requested_path,
    std::string* error) {
    const ResourcePathResolution resolution =
        resources.ResolvePathWithDiagnostics(std::string(requested_path));
    if (resolution.exists || FileExists(resolution.resolved_path)) {
        return true;
    }

    if (error) {
        std::ostringstream stream;
        stream << "Missing " << asset_type << " for entity '"
               << entity_name << "' ("
               << BuildAssetResolutionDetail(resources, resolution) << ")";
        *error = stream.str();
    }
    return false;
}

bool ValidateShaderFile(
    const std::filesystem::path& path, std::string_view shader_name,
    std::string* error) {
    if (FileExists(path)) {
        return true;
    }

    if (error) {
        *error = "Missing editor shader '" + std::string(shader_name) +
            "': " + path.string();
    }
    return false;
}

bool RuntimeLightUsesPosition(LightComponentType type) {
    return type == LightComponentType::Point ||
        type == LightComponentType::Spot ||
        type == LightComponentType::Area;
}

void RefreshTransformDerivedComponents(SceneNode* node) {
    if (!node) {
        return;
    }

    node->GetTransform().Update();
    if (LightComponent* light = node->GetComponent<LightComponent>()) {
        if (RuntimeLightUsesPosition(light->GetType())) {
            light->SetPosition(node->GetTransform().GetWorldPosition());
        }
    }

    node->ForEachChild(
        [](SceneNode& child) {
            RefreshTransformDerivedComponents(&child);
        });
}

void ApplyCameraComponentData(const EditorCameraComponentData& source,
                              CameraComponent* target) {
    if (!target) {
        return;
    }

    Camera::Config config = target->GetConfig();
    config.type = source.projection == EditorCameraProjection::Orthographic ?
        CameraType::Orthographic : CameraType::Perspective;
    config.fov = source.fov;
    config.ortho_size = std::max(source.orthographic_size, 0.001f);
    config.near_plane = source.near_plane;
    config.far_plane = source.far_plane;
    target->SetConfig(config);
}

void ApplyLightComponentData(
    const EditorLightComponentData& source, const Transform& transform,
    LightComponent* target) {
    if (!target) {
        return;
    }

    target->SetType(ToRuntimeLightType(source.type));
    target->SetColor(source.color);
    target->SetIntensity(source.intensity);
    target->SetDirection(source.direction);
    const Vec3 light_position = EditorLightUsesPosition(source.type) ?
        transform.GetWorldPosition() : source.position;
    target->SetPosition(light_position);
    target->SetRange(source.range);
}

void ApplyProceduralMaterialParameters(
    const EditorMeshComponentData& mesh, Material* material) {
    if (!material) {
        return;
    }

    material->SetVector4("baseColor", mesh.base_color);
    material->SetFloat("roughnessFactor", mesh.roughness);
    material->SetFloat("metallicFactor", mesh.metallic);
}

bool ApplyGLTFMaterialOverrideToRenderer(
    const EditorMeshComponentData& mesh, MeshRenderer* renderer) {
    if (!renderer) {
        return false;
    }

    bool updated = false;
    for (size_t slot = 0; slot < renderer->GetSubmeshCount(); ++slot) {
        Material* material = renderer->GetSubmeshMaterial(slot);
        if (!material) {
            continue;
        }
        material->SetVector4("baseColorFactor", mesh.base_color);
        material->SetFloat("roughnessFactor", mesh.roughness);
        material->SetFloat("metallicFactor", mesh.metallic);
        material->SetInt("useAlbedoTexture", 0);
        material->SetInt("useMetallicRoughnessTexture", 0);
        updated = true;
    }
    return updated;
}

void ApplyGLTFMaterialOverride(
    const EditorMeshComponentData& mesh,
    const GLTFSceneInstance& instance) {
    if (!mesh.override_material) {
        return;
    }

    for (const GLTFSceneNode& gltf_node : instance.GetNodes()) {
        SceneNode* scene_node = instance.ResolveNode(gltf_node);
        if (!scene_node) {
            continue;
        }
        ApplyGLTFMaterialOverrideToRenderer(
            mesh, scene_node->GetMeshRenderer());
    }
}

bool ApplyGLTFMaterialOverrideRecursive(
    const EditorMeshComponentData& mesh, SceneNode* node) {
    if (!node) {
        return false;
    }

    bool updated = ApplyGLTFMaterialOverrideToRenderer(
        mesh, node->GetMeshRenderer());
    node->ForEachChild(
        [&mesh, &updated](SceneNode& child) {
            if (ApplyGLTFMaterialOverrideRecursive(mesh, &child)) {
                updated = true;
            }
        });
    return updated;
}

bool IsRuntimeAncestor(const SceneNode* ancestor, const SceneNode* node) {
    for (const SceneNode* current = node; current;
         current = current->GetParent()) {
        if (current == ancestor) {
            return true;
        }
    }
    return false;
}

}  // namespace

SceneRuntimeBridge::~SceneRuntimeBridge() {
    DestroyPhysicsBodies();
}

bool SceneRuntimeBridge::Rebuild(
    const EditorDocument& document,
    const SceneRuntimeBridgeContext& context,
    std::string* error) {
    DestroyPhysicsBodies();
    scene_ = nullptr;
    physics_world_ = context.physics_world;
    nodes_.clear();
    entities_.clear();
    physics_body_entities_.clear();
    if (!context.scene || !context.assets) {
        if (error) {
            *error = "SceneRuntimeBridge requires a scene and asset manager";
        }
        return false;
    }

    scene_ = context.scene;
    context.scene->Clear();
    if (context.editor_camera) {
        context.scene->SetActiveCamera(context.editor_camera);
    }

    bool success = true;
    for (const EditorEntity* root : document.GetRootEntities()) {
        if (!root) {
            continue;
        }
        if (!CreateNodeRecursive(
                document, *root, context, nullptr, error)) {
            success = false;
            break;
        }
    }
    if (!success) {
        DestroyPhysicsBodies();
    }
    return success;
}

SceneNode* SceneRuntimeBridge::ResolveNode(
    const EditorEntityId& id) const {
    const auto it = nodes_.find(id);
    if (it == nodes_.end() || !scene_) {
        return nullptr;
    }
    return scene_->GetNode(it->second);
}

EditorEntityId SceneRuntimeBridge::ResolveEntity(
    const SceneNode* node) const {
    if (!scene_ || !node) {
        return {};
    }

    const SceneNodeHandle handle = scene_->GetNodeHandle(node);
    if (!handle) {
        return {};
    }

    const auto it = entities_.find(handle);
    return it == entities_.end() ? EditorEntityId{} : it->second;
}

PhysicsBodyHandle SceneRuntimeBridge::ResolvePhysicsBody(
    const EditorEntityId& id) const {
    const auto it = physics_body_entities_.find(id);
    return it == physics_body_entities_.end() ? kInvalidPhysicsBody :
        it->second;
}

bool SceneRuntimeBridge::SyncEntityBasics(const EditorEntity& entity) {
    SceneNode* node = ResolveNode(entity.id);
    if (!node) {
        return false;
    }

    node->SetName(entity.name);
    node->SetVisible(entity.visible);
    node->SetLayerMask(entity.layer_mask);
    ApplyTransform(entity.transform, &node->GetTransform());
    RefreshTransformDerivedComponents(node);
    SyncPhysicsBodyTransforms(node);
    return true;
}

bool SceneRuntimeBridge::SyncEntityParent(const EditorEntity& entity) {
    SceneNode* node = ResolveNode(entity.id);
    if (!scene_ || !node) {
        return false;
    }

    SceneNode* new_parent = nullptr;
    if (!entity.parent_id.empty()) {
        new_parent = ResolveNode(entity.parent_id);
        if (!new_parent || IsRuntimeAncestor(node, new_parent)) {
            return false;
        }
    }

    SceneNode* detached = scene_->DetachNode(node);
    if (!detached) {
        return false;
    }

    if (new_parent) {
        new_parent->AddChild(detached);
    } else {
        scene_->AddNode(detached);
    }

    ApplyTransform(entity.transform, &detached->GetTransform());
    RefreshTransformDerivedComponents(detached);
    SyncPhysicsBodyTransforms(detached);
    return true;
}

bool SceneRuntimeBridge::SyncEntityCamera(const EditorEntity& entity) {
    SceneNode* node = ResolveNode(entity.id);
    if (!node || !entity.has_camera) {
        return false;
    }

    CameraComponent* camera = node->GetComponent<CameraComponent>();
    if (!camera) {
        return false;
    }
    ApplyCameraComponentData(entity.camera, camera);
    return true;
}

bool SceneRuntimeBridge::SyncEntityLight(const EditorEntity& entity) {
    SceneNode* node = ResolveNode(entity.id);
    if (!node || !entity.has_light) {
        return false;
    }

    LightComponent* light = node->GetComponent<LightComponent>();
    if (!light) {
        return false;
    }
    node->GetTransform().Update();
    ApplyLightComponentData(entity.light, node->GetTransform(), light);
    return true;
}

bool SceneRuntimeBridge::SyncEntityMeshMaterial(
    const EditorEntity& entity) {
    SceneNode* node = ResolveNode(entity.id);
    if (!node || !entity.has_mesh) {
        return false;
    }

    if (entity.mesh.kind == "procedural") {
        MeshRenderer* renderer = node->GetMeshRenderer();
        if (!renderer) {
            return false;
        }
        Material* material = renderer->GetMaterial();
        if (!material) {
            return false;
        }
        ApplyProceduralMaterialParameters(entity.mesh, material);
        return true;
    }

    if (entity.mesh.kind == "gltf" && entity.mesh.override_material) {
        return ApplyGLTFMaterialOverrideRecursive(entity.mesh, node);
    }

    return false;
}

SceneNode* SceneRuntimeBridge::CreateNodeRecursive(
    const EditorDocument& document, const EditorEntity& entity,
    const SceneRuntimeBridgeContext& context, SceneNode* parent,
    std::string* error) {
    SceneNode* node = context.scene->CreateNodeForSetup(entity.name);
    if (node && parent) {
        parent->AddChild(node);
    }
    if (!node) {
        if (error) {
            *error = "Failed to create scene node";
        }
        return nullptr;
    }

    node->SetVisible(entity.visible);
    node->SetLayerMask(entity.layer_mask);
    ApplyTransform(entity.transform, &node->GetTransform());
    node->GetTransform().Update();
    const SceneNodeHandle handle = node->GetHandle();
    nodes_[entity.id] = handle;
    entities_[handle] = entity.id;

    if (!ApplyComponents(entity, node, context, error)) {
        return nullptr;
    }

    for (const EditorEntity* child : document.GetChildren(entity.id)) {
        if (!child) {
            continue;
        }
        if (!CreateNodeRecursive(
                document, *child, context, node, error)) {
            return nullptr;
        }
    }
    return node;
}

bool SceneRuntimeBridge::ApplyComponents(
    const EditorEntity& entity, SceneNode* node,
    const SceneRuntimeBridgeContext& context, std::string* error) {
    if (!node) {
        return false;
    }

    if (entity.has_camera) {
        CameraComponent* camera = node->AddComponent<CameraComponent>();
        ApplyCameraComponentData(entity.camera, camera);
    }

    if (entity.has_light) {
        LightComponent* light =
            node->AddComponent<LightComponent>(
                ToRuntimeLightType(entity.light.type));
        ApplyLightComponentData(entity.light, node->GetTransform(), light);
    }

    if (entity.has_physics_body && context.physics_world) {
        node->GetTransform().Update();
        PhysicsBodyDesc desc;
        desc.shape = ToRuntimePhysicsShape(entity.physics_body);
        desc.motion_type = entity.physics_body.motion_type;
        desc.transform.position =
            node->GetTransform().GetWorldPosition();
        desc.transform.rotation =
            node->GetTransform().GetWorldRotation();
        desc.mass = entity.physics_body.mass;
        desc.friction = entity.physics_body.friction;
        desc.restitution = entity.physics_body.restitution;
        desc.gravity_factor = entity.physics_body.gravity_factor;
        desc.continuous_collision =
            entity.physics_body.continuous_collision;
        desc.allow_sleeping = entity.physics_body.allow_sleeping;

        const PhysicsBodyHandle body =
            context.physics_world->CreateBody(desc, node);
        if (body == kInvalidPhysicsBody) {
            if (error) {
                *error = "Failed to create physics body for entity: " +
                    entity.name;
            }
            return false;
        }
        physics_bodies_.push_back(body);
        physics_body_entities_[entity.id] = body;
    }

    if (!entity.has_mesh) {
        return true;
    }

    if (entity.mesh.kind == "gltf") {
        ResourceManager* resources = context.assets->GetResourceManager();
        if (!resources) {
            if (error) {
                *error = "Cannot load glTF asset without ResourceManager";
            }
            return false;
        }
        if (!ValidateAssetFile(
                *resources, "glTF asset", entity.name,
                entity.mesh.path, error)) {
            return false;
        }

        const GLTFModelResourceHandle model_handle =
            resources->LoadGLTF(entity.mesh.path);
        const GLTFModel* model =
            resources->GetGLTFModel(model_handle);
        if (!model || !model->IsLoaded()) {
            if (error) {
                *error = "Failed to load " + AssetDiagnostic(
                    *resources, "glTF asset", entity.name,
                    entity.mesh.path) + LoaderDetail(*resources);
            }
            return false;
        }

        MaterialPipelineDesc desc;
        desc.vertex_shader =
            (context.shader_directory / "pbr.vert.slang").string();
        desc.fragment_shader =
            (context.shader_directory / "pbr.frag.slang").string();
        if (!ValidateShaderFile(
                desc.vertex_shader, "pbr.vert.slang", error) ||
            !ValidateShaderFile(
                desc.fragment_shader, "pbr.frag.slang", error)) {
            return false;
        }
        PipelineHandle shader =
            context.assets->LoadMaterialPipeline(
                desc, "editor_gltf_pbr");
        if (shader == INVALID_PIPELINE) {
            if (error) {
                *error = "Failed to load editor glTF PBR shader from '" +
                    desc.vertex_shader + "' and '" + desc.fragment_shader +
                    "'";
            }
            return false;
        }

        GLTFSceneInstance instance =
            context.assets->CreateGLTFSceneInstance(
                context.scene, model_handle, shader,
                "editor:" + entity.mesh.path);
        if (instance.IsEmpty()) {
            if (error) {
                *error = "Failed to instantiate glTF asset: " +
                    entity.mesh.path;
            }
            return false;
        }

        instance.SetModelMatrix(BuildTransformMatrix(entity.transform));
        ApplyGLTFMaterialOverride(entity.mesh, instance);
        for (const GLTFSceneNode& gltf_node : instance.GetNodes()) {
            SceneNode* scene_node = instance.ResolveNode(gltf_node);
            if (!scene_node) {
                continue;
            }
            SceneNode* detached =
                context.scene->DetachNode(scene_node);
            if (detached) {
                node->AddChild(detached);
            }
        }
        return true;
    }

    if (entity.mesh.kind == "procedural") {
        const MeshHandle mesh = context.assets->CreateProceduralMesh(
            entity.mesh.name);
        if (mesh == INVALID_MESH) {
            if (error) {
                *error = "Failed to create procedural mesh: " +
                    entity.mesh.name;
            }
            return false;
        }

        const std::filesystem::path vertex_shader =
            context.shader_directory / "simple_color.vert.slang";
        const std::filesystem::path fragment_shader =
            context.shader_directory / "simple_color.frag.slang";
        if (!ValidateShaderFile(
                vertex_shader, "simple_color.vert.slang", error) ||
            !ValidateShaderFile(
                fragment_shader, "simple_color.frag.slang", error)) {
            return false;
        }
        PipelineHandle shader = context.assets->LoadMaterialPipeline(
            vertex_shader.string(), fragment_shader.string(),
            "editor_simple_color");
        if (shader == INVALID_PIPELINE) {
            if (error) {
                *error = "Failed to load editor simple_color shader from '" +
                    vertex_shader.string() + "' and '" +
                    fragment_shader.string() + "'";
            }
            return false;
        }

        Material material;
        material.SetName(entity.name + " Material");
        material.SetPipeline(shader);
        ApplyProceduralMaterialParameters(entity.mesh, &material);
        material.SetInt("useAlbedoTexture", 0);
        if (!entity.mesh.albedo_texture_path.empty()) {
            ResourceManager* resources = context.assets->GetResourceManager();
            if (!resources) {
                if (error) {
                    *error = "Cannot load albedo texture without "
                        "ResourceManager";
                }
                return false;
            }
            if (!ValidateAssetFile(
                    *resources, "albedo texture", entity.name,
                    entity.mesh.albedo_texture_path, error)) {
                return false;
            }
            const TextureHandle albedo =
                context.assets->LoadTexture(entity.mesh.albedo_texture_path);
            if (albedo == INVALID_TEXTURE) {
                if (error) {
                    *error = "Failed to load " + AssetDiagnostic(
                        *resources, "albedo texture", entity.name,
                        entity.mesh.albedo_texture_path) +
                        LoaderDetail(*resources);
                }
                return false;
            }
            material.SetTexture("gAlbedoMap", albedo);
            material.SetInt("useAlbedoTexture", 1);
        }
        node->SetMesh(mesh);
        node->SetSubmeshIndex(entity.mesh.submesh);
        node->SetMaterial(material);
        return true;
    }

    if (error) {
        *error = "Unsupported editor mesh kind: " + entity.mesh.kind;
    }
    return false;
}

void SceneRuntimeBridge::SyncPhysicsBodyTransforms(SceneNode* node) {
    if (!node || !physics_world_) {
        return;
    }

    node->GetTransform().Update();
    const auto entity_it = entities_.find(node->GetHandle());
    if (entity_it != entities_.end()) {
        const auto body_it = physics_body_entities_.find(entity_it->second);
        if (body_it != physics_body_entities_.end() &&
            body_it->second != kInvalidPhysicsBody &&
            physics_world_->IsBodyValid(body_it->second)) {
            PhysicsTransform transform;
            transform.position = node->GetTransform().GetWorldPosition();
            transform.rotation = node->GetTransform().GetWorldRotation();
            physics_world_->SetBodyTransform(body_it->second, transform);
        }
    }

    node->ForEachChild(
        [this](SceneNode& child) {
            SyncPhysicsBodyTransforms(&child);
        });
}

void SceneRuntimeBridge::DestroyPhysicsBodies() {
    if (physics_world_) {
        for (PhysicsBodyHandle body : physics_bodies_) {
            if (body != kInvalidPhysicsBody &&
                physics_world_->IsBodyValid(body)) {
                physics_world_->DestroyBody(body);
            }
        }
    }
    physics_bodies_.clear();
    physics_body_entities_.clear();
}

}  // namespace leisure::editor
