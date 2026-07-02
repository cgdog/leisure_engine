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

std::string JoinSearchPaths(const ResourceManager& resources) {
    const std::vector<std::string>& search_paths = resources.GetSearchPaths();
    if (search_paths.empty()) {
        return "<none>";
    }

    std::ostringstream stream;
    for (size_t index = 0; index < search_paths.size(); ++index) {
        if (index > 0) {
            stream << ", ";
        }
        stream << search_paths[index];
    }
    return stream.str();
}

std::string AssetDiagnostic(
    const ResourceManager& resources, std::string_view asset_type,
    std::string_view entity_name, std::string_view requested_path) {
    const std::string requested(requested_path);
    const std::string resolved = resources.ResolvePath(requested);
    std::ostringstream stream;
    stream << asset_type << " for entity '" << entity_name
           << "' (requested '" << requested
           << "', resolved '" << resolved
           << "', search paths: " << JoinSearchPaths(resources) << ")";
    return stream.str();
}

bool ValidateAssetFile(
    const ResourceManager& resources, std::string_view asset_type,
    std::string_view entity_name, std::string_view requested_path,
    std::string* error) {
    const std::string resolved =
        resources.ResolvePath(std::string(requested_path));
    if (FileExists(resolved)) {
        return true;
    }

    if (error) {
        *error = "Missing " + AssetDiagnostic(
            resources, asset_type, entity_name, requested_path);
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

void ApplyGLTFMaterialOverride(
    const EditorMeshComponentData& mesh,
    const GLTFSceneInstance& instance) {
    if (!mesh.override_material) {
        return;
    }

    for (const GLTFSceneNode& gltf_node : instance.GetNodes()) {
        if (!gltf_node.node) {
            continue;
        }
        MeshRenderer* renderer = gltf_node.node->GetMeshRenderer();
        if (!renderer) {
            continue;
        }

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
        }
    }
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
    physics_world_ = context.physics_world;
    nodes_.clear();
    entities_.clear();
    if (!context.scene || !context.assets) {
        if (error) {
            *error = "SceneRuntimeBridge requires a scene and asset manager";
        }
        return false;
    }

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
    return it == nodes_.end() ? nullptr : it->second;
}

EditorEntityId SceneRuntimeBridge::ResolveEntity(
    const SceneNode* node) const {
    const auto it = entities_.find(node);
    return it == entities_.end() ? EditorEntityId{} : it->second;
}

std::shared_ptr<SceneNode> SceneRuntimeBridge::CreateNodeRecursive(
    const EditorDocument& document, const EditorEntity& entity,
    const SceneRuntimeBridgeContext& context, SceneNode* parent,
    std::string* error) {
    std::shared_ptr<SceneNode> node;
    if (parent) {
        node = std::make_shared<SceneNode>(entity.name);
        parent->AddChild(node);
    } else {
        node = context.scene->CreateNode(entity.name);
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
    nodes_[entity.id] = node.get();
    entities_[node.get()] = entity.id;

    if (!ApplyComponents(entity, node, context, error)) {
        return nullptr;
    }

    for (const EditorEntity* child : document.GetChildren(entity.id)) {
        if (!child) {
            continue;
        }
        if (!CreateNodeRecursive(
                document, *child, context, node.get(), error)) {
            return nullptr;
        }
    }
    return node;
}

bool SceneRuntimeBridge::ApplyComponents(
    const EditorEntity& entity, const std::shared_ptr<SceneNode>& node,
    const SceneRuntimeBridgeContext& context, std::string* error) {
    if (!node) {
        return false;
    }

    if (entity.has_camera) {
        Camera::Config config;
        config.fov = entity.camera.fov;
        config.near_plane = entity.camera.near_plane;
        config.far_plane = entity.camera.far_plane;
        node->AddComponent<CameraComponent>(config);
    }

    if (entity.has_light) {
        LightComponent* light =
            node->AddComponent<LightComponent>(
                ToRuntimeLightType(entity.light.type));
        if (light) {
            light->SetColor(entity.light.color);
            light->SetIntensity(entity.light.intensity);
            light->SetDirection(entity.light.direction);
            const Vec3 light_position =
                EditorLightUsesPosition(entity.light.type) ?
                    node->GetTransform().GetWorldPosition() :
                    entity.light.position;
            light->SetPosition(light_position);
            light->SetRange(entity.light.range);
        }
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

        std::shared_ptr<GLTFModel> model =
            resources->LoadGLTF(entity.mesh.path);
        if (!model || !model->IsLoaded()) {
            if (error) {
                *error = "Failed to load " + AssetDiagnostic(
                    *resources, "glTF asset", entity.name,
                    entity.mesh.path);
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
        std::shared_ptr<Shader> shader =
            context.assets->LoadMaterialShader(
                desc, "editor_gltf_pbr");
        if (!shader) {
            if (error) {
                *error = "Failed to load editor glTF PBR shader from '" +
                    desc.vertex_shader + "' and '" + desc.fragment_shader +
                    "'";
            }
            return false;
        }

        GLTFSceneInstance instance =
            context.assets->CreateGLTFSceneInstance(
                context.scene, model, shader,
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
            if (!gltf_node.node) {
                continue;
            }
            context.scene->RemoveNode(gltf_node.node.get());
            node->AddChild(gltf_node.node);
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
        std::shared_ptr<Shader> shader = context.assets->LoadMaterialShader(
            vertex_shader.string(), fragment_shader.string(),
            "editor_simple_color");
        if (!shader) {
            if (error) {
                *error = "Failed to load editor simple_color shader from '" +
                    vertex_shader.string() + "' and '" +
                    fragment_shader.string() + "'";
            }
            return false;
        }

        Material material;
        material.SetName(entity.name + " Material");
        material.SetShader(std::move(shader));
        material.SetVector4("baseColor", entity.mesh.base_color);
        material.SetFloat("roughnessFactor", entity.mesh.roughness);
        material.SetFloat("metallicFactor", entity.mesh.metallic);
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
                        entity.mesh.albedo_texture_path);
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
}

}  // namespace leisure::editor
