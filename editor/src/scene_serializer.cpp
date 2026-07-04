#include <leisure/editor/scene_serializer.h>

#include <algorithm>
#include <array>
#include <map>
#include <utility>

#include <leisure/editor/editor_project.h>
#include <leisure/serialization/save_system.h>

namespace leisure::editor {
namespace {

constexpr uint32_t kSceneSchemaVersion = 2;

SerializationValue Vec3ToValue(const Vec3& value) {
    SerializationValue array = SerializationValue::MakeArray();
    array.AsArray().emplace_back(value.x);
    array.AsArray().emplace_back(value.y);
    array.AsArray().emplace_back(value.z);
    return array;
}

SerializationValue Vec4ToValue(const Vec4& value) {
    SerializationValue array = SerializationValue::MakeArray();
    array.AsArray().emplace_back(value.x);
    array.AsArray().emplace_back(value.y);
    array.AsArray().emplace_back(value.z);
    array.AsArray().emplace_back(value.w);
    return array;
}

Vec3 ValueToVec3(const SerializationValue* value,
                 const Vec3& fallback = Vec3(0.0f)) {
    if (!value || !value->IsArray()) {
        return fallback;
    }
    const auto& array = value->AsArray();
    if (array.size() < 3) {
        return fallback;
    }
    return Vec3(
        static_cast<float>(array[0].GetNumber(fallback.x)),
        static_cast<float>(array[1].GetNumber(fallback.y)),
        static_cast<float>(array[2].GetNumber(fallback.z)));
}

Vec4 ValueToVec4(const SerializationValue* value,
                 const Vec4& fallback = Vec4(1.0f)) {
    if (!value || !value->IsArray()) {
        return fallback;
    }
    const auto& array = value->AsArray();
    if (array.size() < 4) {
        return fallback;
    }
    return Vec4(
        static_cast<float>(array[0].GetNumber(fallback.x)),
        static_cast<float>(array[1].GetNumber(fallback.y)),
        static_cast<float>(array[2].GetNumber(fallback.z)),
        static_cast<float>(array[3].GetNumber(fallback.w)));
}

std::string LightTypeToString(EditorLightType type) {
    switch (type) {
        case EditorLightType::Ambient:
            return "Ambient";
        case EditorLightType::Directional:
            return "Directional";
        case EditorLightType::Point:
            return "Point";
        case EditorLightType::Spot:
            return "Spot";
        case EditorLightType::Area:
            return "Area";
    }
    return "Directional";
}

EditorLightType LightTypeFromString(const std::string& value) {
    if (value == "Ambient") {
        return EditorLightType::Ambient;
    }
    if (value == "Point") {
        return EditorLightType::Point;
    }
    if (value == "Spot") {
        return EditorLightType::Spot;
    }
    if (value == "Area") {
        return EditorLightType::Area;
    }
    return EditorLightType::Directional;
}

std::string CameraProjectionToString(EditorCameraProjection projection) {
    switch (projection) {
        case EditorCameraProjection::Perspective:
            return "Perspective";
        case EditorCameraProjection::Orthographic:
            return "Orthographic";
    }
    return "Perspective";
}

EditorCameraProjection CameraProjectionFromString(const std::string& value) {
    if (value == "Orthographic") {
        return EditorCameraProjection::Orthographic;
    }
    return EditorCameraProjection::Perspective;
}

std::string PhysicsMotionTypeToString(PhysicsMotionType type) {
    switch (type) {
        case PhysicsMotionType::Static:
            return "Static";
        case PhysicsMotionType::Kinematic:
            return "Kinematic";
        case PhysicsMotionType::Dynamic:
            return "Dynamic";
    }
    return "Static";
}

PhysicsMotionType PhysicsMotionTypeFromString(const std::string& value) {
    if (value == "Kinematic") {
        return PhysicsMotionType::Kinematic;
    }
    if (value == "Dynamic") {
        return PhysicsMotionType::Dynamic;
    }
    return PhysicsMotionType::Static;
}

std::string PhysicsShapeTypeToString(PhysicsShapeType type) {
    switch (type) {
        case PhysicsShapeType::Box:
            return "Box";
        case PhysicsShapeType::Sphere:
            return "Sphere";
        case PhysicsShapeType::Capsule:
            return "Capsule";
        case PhysicsShapeType::Cylinder:
            return "Cylinder";
        case PhysicsShapeType::Cone:
            return "Cone";
    }
    return "Box";
}

PhysicsShapeType PhysicsShapeTypeFromString(const std::string& value) {
    if (value == "Sphere") {
        return PhysicsShapeType::Sphere;
    }
    if (value == "Capsule") {
        return PhysicsShapeType::Capsule;
    }
    if (value == "Cylinder") {
        return PhysicsShapeType::Cylinder;
    }
    if (value == "Cone") {
        return PhysicsShapeType::Cone;
    }
    return PhysicsShapeType::Box;
}

SerializationValue TransformToValue(const EditorTransformData& transform) {
    SerializationValue value = SerializationValue::MakeObject();
    value.Set("position", Vec3ToValue(transform.position));
    value.Set("rotation_euler", Vec3ToValue(transform.rotation));
    value.Set("scale", Vec3ToValue(transform.scale));
    return value;
}

EditorTransformData TransformFromValue(
    const SerializationValue* value,
    const EditorTransformData& fallback = {}) {
    EditorTransformData transform = fallback;
    if (!value || !value->IsObject()) {
        return transform;
    }
    transform.position =
        ValueToVec3(value->Find("position"), transform.position);
    transform.rotation =
        ValueToVec3(value->Find("rotation_euler"), transform.rotation);
    transform.scale = ValueToVec3(value->Find("scale"), transform.scale);
    return transform;
}

bool MigrateSceneV1ToV2(
    SerializationValue& payload, SaveMetadata& metadata,
    std::string* error) {
    (void)metadata;
    if (!payload.IsObject()) {
        if (error) {
            *error = "Scene payload is not an object";
        }
        return false;
    }

    SerializationValue* entities = payload.Find("entities");
    if (!entities || !entities->IsArray()) {
        return true;
    }

    for (SerializationValue& entity : entities->AsArray()) {
        if (!entity.IsObject()) {
            continue;
        }
        SerializationValue* transform = entity.Find("transform");
        if (!transform || !transform->IsObject() ||
            transform->Contains("rotation_euler")) {
            continue;
        }
        if (const SerializationValue* legacy_rotation =
                transform->Find("rotation")) {
            transform->Set("rotation_euler", *legacy_rotation);
        }
    }
    return true;
}

void RegisterSceneMigrations(SaveSystem& save_system) {
    save_system.RegisterMigration(1, MigrateSceneV1ToV2);
}

SerializationValue EditorMetadataToValue(
    const std::map<std::string, std::string>& metadata) {
    SerializationValue value = SerializationValue::MakeObject();
    for (const auto& [key, entry_value] : metadata) {
        if (!key.empty()) {
            value.Set(key, entry_value);
        }
    }
    return value;
}

std::map<std::string, std::string> EditorMetadataFromValue(
    const SerializationValue* value) {
    std::map<std::string, std::string> metadata;
    if (!value || !value->IsObject()) {
        return metadata;
    }
    for (const auto& [key, entry_value] : value->AsObject()) {
        if (key.empty() ||
            entry_value.GetType() != SerializationValue::Type::String) {
            continue;
        }
        metadata[key] = entry_value.GetString();
    }
    return metadata;
}

SerializationValue MeshToValue(const EditorMeshComponentData& mesh) {
    SerializationValue value = SerializationValue::MakeObject();
    value.Set("kind", mesh.kind);
    value.Set("name", mesh.name);
    value.Set("path", mesh.path);
    value.Set("albedo_texture_path", mesh.albedo_texture_path);
    value.Set("material_asset_path", mesh.material_asset_path);
    value.Set("submesh", mesh.submesh);
    value.Set("override_material", mesh.override_material);
    value.Set("base_color", Vec4ToValue(mesh.base_color));
    value.Set("roughness", mesh.roughness);
    value.Set("metallic", mesh.metallic);
    return value;
}

EditorMeshComponentData MeshFromValue(const SerializationValue* value) {
    EditorMeshComponentData mesh;
    if (!value || !value->IsObject()) {
        return mesh;
    }
    mesh.kind = value->GetString("kind", mesh.kind);
    mesh.name = value->GetString("name", mesh.name);
    mesh.path = value->GetString("path", mesh.path);
    mesh.albedo_texture_path =
        value->GetString("albedo_texture_path", mesh.albedo_texture_path);
    mesh.material_asset_path =
        value->GetString("material_asset_path", mesh.material_asset_path);
    mesh.submesh = static_cast<uint32_t>(
        std::max<int64_t>(0, value->GetInteger("submesh", mesh.submesh)));
    mesh.override_material =
        value->GetBoolean("override_material", mesh.override_material);
    mesh.base_color =
        ValueToVec4(value->Find("base_color"), mesh.base_color);
    mesh.roughness =
        static_cast<float>(value->GetNumber("roughness", mesh.roughness));
    mesh.metallic =
        static_cast<float>(value->GetNumber("metallic", mesh.metallic));
    return mesh;
}

SerializationValue LightToValue(const EditorLightComponentData& light) {
    SerializationValue value = SerializationValue::MakeObject();
    value.Set("type", LightTypeToString(light.type));
    value.Set("color", Vec3ToValue(light.color));
    value.Set("intensity", light.intensity);
    value.Set("direction", Vec3ToValue(light.direction));
    value.Set("position", Vec3ToValue(light.position));
    value.Set("range", light.range);
    return value;
}

EditorLightComponentData LightFromValue(const SerializationValue* value) {
    EditorLightComponentData light;
    if (!value || !value->IsObject()) {
        return light;
    }
    light.type = LightTypeFromString(value->GetString("type", "Directional"));
    light.color = ValueToVec3(value->Find("color"), light.color);
    light.intensity =
        static_cast<float>(value->GetNumber("intensity", light.intensity));
    light.direction = ValueToVec3(value->Find("direction"), light.direction);
    light.position = ValueToVec3(value->Find("position"), light.position);
    light.range = static_cast<float>(value->GetNumber("range", light.range));
    return light;
}

SerializationValue CameraToValue(const EditorCameraComponentData& camera) {
    SerializationValue value = SerializationValue::MakeObject();
    value.Set("projection", CameraProjectionToString(camera.projection));
    value.Set("fov", camera.fov);
    value.Set("orthographic_size", camera.orthographic_size);
    value.Set("near_plane", camera.near_plane);
    value.Set("far_plane", camera.far_plane);
    return value;
}

EditorCameraComponentData CameraFromValue(const SerializationValue* value) {
    EditorCameraComponentData camera;
    if (!value || !value->IsObject()) {
        return camera;
    }
    camera.projection = CameraProjectionFromString(
        value->GetString("projection", "Perspective"));
    camera.fov = static_cast<float>(value->GetNumber("fov", camera.fov));
    camera.orthographic_size = static_cast<float>(
        value->GetNumber("orthographic_size", camera.orthographic_size));
    camera.near_plane =
        static_cast<float>(value->GetNumber("near_plane", camera.near_plane));
    camera.far_plane =
        static_cast<float>(value->GetNumber("far_plane", camera.far_plane));
    return camera;
}

SerializationValue PhysicsBodyToValue(
    const EditorPhysicsBodyComponentData& body) {
    SerializationValue value = SerializationValue::MakeObject();
    value.Set("motion_type", PhysicsMotionTypeToString(body.motion_type));
    value.Set("shape_type", PhysicsShapeTypeToString(body.shape_type));
    value.Set("half_extents", Vec3ToValue(body.half_extents));
    value.Set("radius", body.radius);
    value.Set("half_height", body.half_height);
    value.Set("mass", body.mass);
    value.Set("friction", body.friction);
    value.Set("restitution", body.restitution);
    value.Set("gravity_factor", body.gravity_factor);
    value.Set("continuous_collision", body.continuous_collision);
    value.Set("allow_sleeping", body.allow_sleeping);
    return value;
}

EditorPhysicsBodyComponentData PhysicsBodyFromValue(
    const SerializationValue* value) {
    EditorPhysicsBodyComponentData body;
    if (!value || !value->IsObject()) {
        return body;
    }
    body.motion_type = PhysicsMotionTypeFromString(
        value->GetString("motion_type", "Static"));
    body.shape_type = PhysicsShapeTypeFromString(
        value->GetString("shape_type", "Box"));
    body.half_extents =
        Max(ValueToVec3(value->Find("half_extents"), body.half_extents),
            Vec3(0.001f));
    body.radius = std::max(
        0.001f, static_cast<float>(value->GetNumber(
                    "radius", body.radius)));
    body.half_height = std::max(
        0.001f, static_cast<float>(value->GetNumber(
                    "half_height", body.half_height)));
    body.mass = std::max(
        0.0f, static_cast<float>(value->GetNumber("mass", body.mass)));
    body.friction = std::max(
        0.0f, static_cast<float>(value->GetNumber(
                    "friction", body.friction)));
    body.restitution = std::max(
        0.0f, static_cast<float>(value->GetNumber(
                    "restitution", body.restitution)));
    body.gravity_factor = static_cast<float>(
        value->GetNumber("gravity_factor", body.gravity_factor));
    body.continuous_collision = value->GetBoolean(
        "continuous_collision", body.continuous_collision);
    body.allow_sleeping = value->GetBoolean(
        "allow_sleeping", body.allow_sleeping);
    return body;
}

SerializationValue EnvironmentToValue(
    const EditorEnvironmentData& environment) {
    SerializationValue value = SerializationValue::MakeObject();
    value.Set("enabled", environment.enabled);
    value.Set("path", environment.path);
    value.Set("intensity", environment.intensity);
    value.Set("cube_face_size", environment.cube_face_size);
    value.Set("show_skybox", environment.show_skybox);
    return value;
}

EditorEnvironmentData EnvironmentFromValue(
    const SerializationValue* value) {
    EditorEnvironmentData environment;
    if (!value || !value->IsObject()) {
        return environment;
    }
    environment.enabled =
        value->GetBoolean("enabled", environment.enabled);
    environment.path = value->GetString("path", environment.path);
    environment.intensity =
        static_cast<float>(value->GetNumber(
            "intensity", environment.intensity));
    environment.intensity = std::max(0.0f, environment.intensity);
    environment.cube_face_size = static_cast<uint32_t>(
        std::max<int64_t>(
            16, value->GetInteger(
                    "cube_face_size", environment.cube_face_size)));
    environment.show_skybox =
        value->GetBoolean("show_skybox", environment.show_skybox);
    if (environment.path.empty()) {
        environment.enabled = false;
    }
    return environment;
}

}  // namespace

SceneSerializer::SceneSerializer() = default;

SceneSaveResult SceneSerializer::Save(
    const std::filesystem::path& path,
    const EditorDocument& document) const {
    SaveSystem save_system({
        .current_schema_version = kSceneSchemaVersion,
        .engine_version = "0.0.1",
        .keep_backup = true,
    });
    SaveOperationResult result = save_system.Save(path, ToValue(document));
    if (!result.success) {
        result.error = BuildEditorFileOperationDiagnostic(
            EditorFileOperation::Save, path, result.error);
    }
    return {
        .success = result.success,
        .error = std::move(result.error),
    };
}

SceneLoadResult SceneSerializer::Load(
    const std::filesystem::path& path) const {
    SaveSystem save_system({
        .current_schema_version = kSceneSchemaVersion,
        .engine_version = "0.0.1",
        .keep_backup = true,
    });
    RegisterSceneMigrations(save_system);

    SaveLoadResult result = save_system.Load(path);
    SceneLoadResult scene_result;
    scene_result.success = result.success;
    scene_result.used_backup = result.used_backup;
    scene_result.error = std::move(result.error);
    if (!result.success) {
        scene_result.error = BuildEditorFileOperationDiagnostic(
            EditorFileOperation::Load, path, scene_result.error);
        return scene_result;
    }

    std::string error;
    if (!FromValue(result.payload, &scene_result.document, &error)) {
        scene_result.success = false;
        scene_result.error = BuildEditorFileOperationDiagnostic(
            EditorFileOperation::Load, path, error);
        return scene_result;
    }
    scene_result.document.SetDirty(false);
    return scene_result;
}

SerializationValue SceneSerializer::ToValue(
    const EditorDocument& document) const {
    SerializationValue root = SerializationValue::MakeObject();
    root.Set("name", document.GetName());
    root.Set("active_camera", document.GetActiveCameraId());
    root.Set("environment", EnvironmentToValue(document.GetEnvironment()));

    SerializationValue entities = SerializationValue::MakeArray();
    for (const EditorEntity& entity : document.GetEntities()) {
        SerializationValue value = SerializationValue::MakeObject();
        value.Set("id", entity.id);
        value.Set("name", entity.name);
        value.Set("parent", entity.parent_id);
        value.Set("visible", entity.visible);
        value.Set("layer_mask", entity.layer_mask);
        if (!entity.editor_metadata.empty()) {
            value.Set("editor_metadata",
                      EditorMetadataToValue(entity.editor_metadata));
        }
        value.Set("transform", TransformToValue(entity.transform));

        SerializationValue components = SerializationValue::MakeObject();
        if (entity.has_mesh) {
            components.Set("MeshRenderer", MeshToValue(entity.mesh));
        }
        if (entity.has_light) {
            components.Set("Light", LightToValue(entity.light));
        }
        if (entity.has_camera) {
            components.Set("Camera", CameraToValue(entity.camera));
        }
        if (entity.has_physics_body) {
            components.Set(
                "PhysicsBody", PhysicsBodyToValue(entity.physics_body));
        }
        value.Set("components", std::move(components));
        entities.AsArray().push_back(std::move(value));
    }
    root.Set("entities", std::move(entities));
    return root;
}

bool SceneSerializer::FromValue(
    const SerializationValue& value, EditorDocument* document,
    std::string* error) const {
    if (!document) {
        if (error) {
            *error = "Document output is null";
        }
        return false;
    }
    if (!value.IsObject()) {
        if (error) {
            *error = "Scene payload is not an object";
        }
        return false;
    }

    EditorDocument loaded;
    loaded.SetName(value.GetString("name", "Untitled"));
    loaded.SetEnvironment(EnvironmentFromValue(value.Find("environment")));
    loaded.SetDirty(false);

    const SerializationValue* entities = value.Find("entities");
    if (!entities || !entities->IsArray()) {
        if (error) {
            *error = "Scene payload does not contain an entities array";
        }
        return false;
    }

    for (const SerializationValue& entity_value : entities->AsArray()) {
        if (!entity_value.IsObject()) {
            continue;
        }
        EditorEntity entity;
        entity.id = entity_value.GetString("id", "");
        if (entity.id.empty()) {
            entity.id = loaded.GenerateEntityId();
        }
        entity.name = entity_value.GetString("name", "Entity");
        entity.parent_id = entity_value.GetString("parent", "");
        entity.visible = entity_value.GetBoolean("visible", true);
        entity.layer_mask = static_cast<uint32_t>(
            std::max<int64_t>(
                0, entity_value.GetInteger("layer_mask", 1)));
        entity.editor_metadata =
            EditorMetadataFromValue(entity_value.Find("editor_metadata"));
        entity.transform =
            TransformFromValue(entity_value.Find("transform"));

        if (const SerializationValue* components =
                entity_value.Find("components")) {
            if (const SerializationValue* mesh =
                    components->Find("MeshRenderer")) {
                entity.has_mesh = true;
                entity.mesh = MeshFromValue(mesh);
            }
            if (const SerializationValue* light =
                    components->Find("Light")) {
                entity.has_light = true;
                entity.light = LightFromValue(light);
            }
            if (const SerializationValue* camera =
                    components->Find("Camera")) {
                entity.has_camera = true;
                entity.camera = CameraFromValue(camera);
            }
            if (const SerializationValue* physics_body =
                    components->Find("PhysicsBody")) {
                entity.has_physics_body = true;
                entity.physics_body = PhysicsBodyFromValue(physics_body);
            }
        }

        loaded.GetEntities().push_back(std::move(entity));
    }

    const std::string active_camera_id =
        value.GetString("active_camera", "");
    if (!active_camera_id.empty()) {
        loaded.SetActiveCamera(active_camera_id);
    } else if (const EditorEntity* fallback_camera =
                   loaded.FindEntity("editor-camera");
               fallback_camera && fallback_camera->has_camera) {
        loaded.SetActiveCamera(fallback_camera->id);
    }

    loaded.SetDirty(false);
    *document = std::move(loaded);
    return true;
}

}  // namespace leisure::editor
