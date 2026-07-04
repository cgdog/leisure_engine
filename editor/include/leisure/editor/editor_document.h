#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <vector>

#include <leisure/math/math.h>
#include <leisure/physics/physics_types.h>

namespace leisure::editor {

using EditorEntityId = std::string;

struct EditorTransformData {
    Vec3 position = Vec3(0.0f);
    Vec3 rotation = Vec3(0.0f);
    Vec3 scale = Vec3(1.0f);
};

struct EditorMeshComponentData {
    std::string kind = "procedural";
    std::string name = "cube";
    std::string path;
    std::string albedo_texture_path;
    std::string material_asset_path;
    uint32_t submesh = 0;
    bool override_material = false;
    Vec4 base_color = Vec4(0.35f, 0.62f, 0.95f, 1.0f);
    float roughness = 0.6f;
    float metallic = 0.0f;
};

enum class EditorLightType {
    Ambient,
    Directional,
    Point,
    Spot,
    Area,
};

bool EditorLightUsesPosition(EditorLightType type);

struct EditorLightComponentData {
    EditorLightType type = EditorLightType::Directional;
    Vec3 color = Vec3(1.0f);
    float intensity = 1.0f;
    Vec3 direction = Vec3(-0.4f, -1.0f, -0.5f);
    Vec3 position = Vec3(0.0f);
    float range = 10.0f;
};

enum class EditorCameraProjection {
    Perspective,
    Orthographic,
};

struct EditorCameraComponentData {
    EditorCameraProjection projection = EditorCameraProjection::Perspective;
    float fov = Radians(60.0f);
    float orthographic_size = 10.0f;
    float near_plane = 0.05f;
    float far_plane = 500.0f;
};

struct EditorPhysicsBodyComponentData {
    PhysicsMotionType motion_type = PhysicsMotionType::Static;
    PhysicsShapeType shape_type = PhysicsShapeType::Box;
    Vec3 half_extents = Vec3(0.5f);
    float radius = 0.5f;
    float half_height = 0.5f;
    float mass = 0.0f;
    float friction = 0.5f;
    float restitution = 0.0f;
    float gravity_factor = 1.0f;
    bool continuous_collision = false;
    bool allow_sleeping = true;
};

struct EditorEnvironmentData {
    bool enabled = false;
    std::string path;
    float intensity = 1.0f;
    uint32_t cube_face_size = 512;
    bool show_skybox = true;
};

struct EditorEntity {
    EditorEntityId id;
    std::string name = "Entity";
    EditorEntityId parent_id;
    bool visible = true;
    uint32_t layer_mask = 1;
    std::map<std::string, std::string> editor_metadata;
    EditorTransformData transform;

    bool has_mesh = false;
    EditorMeshComponentData mesh;
    bool has_light = false;
    EditorLightComponentData light;
    bool has_camera = false;
    EditorCameraComponentData camera;
    bool has_physics_body = false;
    EditorPhysicsBodyComponentData physics_body;
};

class EditorDocument {
public:
    static EditorDocument CreateDefault();

    const std::string& GetName() const { return name_; }
    void SetName(std::string name);

    bool IsDirty() const { return dirty_; }
    void SetDirty(bool dirty) { dirty_ = dirty; }

    const std::vector<EditorEntity>& GetEntities() const {
        return entities_;
    }
    std::vector<EditorEntity>& GetEntities() { return entities_; }
    const EditorEnvironmentData& GetEnvironment() const {
        return environment_;
    }
    EditorEnvironmentData& GetEnvironment() { return environment_; }
    void SetEnvironment(EditorEnvironmentData environment);

    const EditorEntityId& GetActiveCameraId() const {
        return active_camera_id_;
    }
    bool SetActiveCamera(std::string_view id);

    EditorEntity* FindEntity(std::string_view id);
    const EditorEntity* FindEntity(std::string_view id) const;
    bool ContainsEntity(std::string_view id) const;

    EditorEntity& CreateEntity(std::string name = "Entity",
                               EditorEntityId parent_id = {});
    bool DuplicateEntity(std::string_view id,
                         EditorEntityId* duplicated_root_id = nullptr);
    bool DeleteEntity(std::string_view id);
    bool SetEntityName(std::string_view id, std::string name);
    bool SetEntityVisible(std::string_view id, bool visible);
    bool SetEntityLayerMask(std::string_view id, uint32_t layer_mask);
    bool SetEntityEditorMetadata(
        std::string_view id, std::string key, std::string value);
    bool ClearEntityEditorMetadata(std::string_view id,
                                   std::string_view key);
    bool SetEntityTransform(std::string_view id,
                            const EditorTransformData& transform);
    bool SetEntityParent(std::string_view id, std::string parent_id);
    bool AddMeshComponent(std::string_view id,
                          EditorMeshComponentData mesh = {});
    bool SetMeshComponent(std::string_view id, EditorMeshComponentData mesh);
    bool RemoveMeshComponent(std::string_view id);
    bool AddPhysicsBodyComponent(
        std::string_view id, EditorPhysicsBodyComponentData body = {});
    bool SetPhysicsBodyComponent(
        std::string_view id, EditorPhysicsBodyComponentData body);
    bool RemovePhysicsBodyComponent(std::string_view id);
    bool AddCameraComponent(std::string_view id,
                            EditorCameraComponentData camera = {});
    bool SetCameraComponent(
        std::string_view id, EditorCameraComponentData camera);
    bool RemoveCameraComponent(std::string_view id);
    bool AddLightComponent(std::string_view id,
                           EditorLightComponentData light = {});
    bool SetLightComponent(std::string_view id,
                           EditorLightComponentData light);
    bool RemoveLightComponent(std::string_view id);
    bool IsDescendantOf(std::string_view id,
                        std::string_view possible_parent_id) const;

    std::vector<const EditorEntity*> GetRootEntities() const;
    std::vector<const EditorEntity*> GetChildren(
        std::string_view parent_id) const;

    EditorEntityId GenerateEntityId() const;

private:
    std::string name_ = "Untitled";
    EditorEnvironmentData environment_;
    EditorEntityId active_camera_id_;
    std::vector<EditorEntity> entities_;
    bool dirty_ = false;
};

}  // namespace leisure::editor
