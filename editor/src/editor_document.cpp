#include <leisure/editor/editor_document.h>

#include <algorithm>
#include <iomanip>
#include <random>
#include <sstream>
#include <utility>
#include <vector>

namespace leisure::editor {
namespace {

EditorEntityId GenerateRandomId() {
    static std::random_device random_device;
    static std::mt19937_64 generator(random_device());
    std::uniform_int_distribution<uint64_t> distribution;

    std::ostringstream stream;
    stream << std::hex << std::setfill('0')
           << std::setw(16) << distribution(generator)
           << std::setw(16) << distribution(generator);
    return stream.str();
}

Quat RotationEulerToQuat(const Vec3& rotation) {
    const Quat rot_x =
        AngleAxis(rotation.x, Vec3(1.0f, 0.0f, 0.0f));
    const Quat rot_y =
        AngleAxis(rotation.y, Vec3(0.0f, 1.0f, 0.0f));
    const Quat rot_z =
        AngleAxis(rotation.z, Vec3(0.0f, 0.0f, 1.0f));
    return Normalize(rot_z * rot_y * rot_x);
}

Mat4 BuildDocumentLocalMatrix(const EditorTransformData& transform) {
    return Translate(Mat4(1.0f), transform.position) *
        Mat4Cast(RotationEulerToQuat(transform.rotation)) *
        Scale(Mat4(1.0f), transform.scale);
}

Mat4 BuildDocumentWorldMatrix(
    const EditorDocument& document, const EditorEntity& entity) {
    std::vector<const EditorEntity*> chain;
    const EditorEntity* current = &entity;
    while (current) {
        chain.push_back(current);
        current = current->parent_id.empty() ?
            nullptr : document.FindEntity(current->parent_id);
    }

    Mat4 world(1.0f);
    for (auto it = chain.rbegin(); it != chain.rend(); ++it) {
        world *= BuildDocumentLocalMatrix((*it)->transform);
    }
    return world;
}

Vec3 GetDocumentWorldPosition(
    const EditorDocument& document, const EditorEntity& entity) {
    return Vec3(BuildDocumentWorldMatrix(document, entity)[3]);
}

void SyncPositionLightToTransform(
    const EditorDocument& document, EditorEntity* entity) {
    if (!entity || !entity->has_light ||
        !EditorLightUsesPosition(entity->light.type)) {
        return;
    }
    entity->light.position = GetDocumentWorldPosition(document, *entity);
}

void SyncPositionLightsToTransforms(EditorDocument* document) {
    if (!document) {
        return;
    }
    for (EditorEntity& entity : document->GetEntities()) {
        SyncPositionLightToTransform(*document, &entity);
    }
}

}  // namespace

bool EditorLightUsesPosition(EditorLightType type) {
    return type == EditorLightType::Point ||
        type == EditorLightType::Spot ||
        type == EditorLightType::Area;
}

EditorDocument EditorDocument::CreateDefault() {
    EditorDocument document;
    document.name_ = "Untitled";

    EditorEntity camera;
    camera.id = "editor-camera";
    camera.name = "Editor Camera";
    camera.has_camera = true;
    camera.transform.position = Vec3(0.0f, 2.2f, 6.0f);
    document.entities_.push_back(camera);
    document.active_camera_id_ = "editor-camera";

    EditorEntity light;
    light.id = "key-light";
    light.name = "Key Light";
    light.has_light = true;
    light.light.type = EditorLightType::Directional;
    light.light.color = Vec3(1.0f, 0.96f, 0.9f);
    light.light.intensity = 1.2f;
    light.light.direction = Normalize(Vec3(-0.4f, -1.0f, -0.5f));
    document.entities_.push_back(light);

    EditorEntity cube;
    cube.id = "preview-cube";
    cube.name = "Preview Cube";
    cube.has_mesh = true;
    cube.mesh.kind = "procedural";
    cube.mesh.name = "cube";
    cube.mesh.base_color = Vec4(0.35f, 0.62f, 0.95f, 1.0f);
    cube.transform.position = Vec3(0.0f, 0.5f, 0.0f);
    document.entities_.push_back(cube);

    document.dirty_ = false;
    return document;
}

void EditorDocument::SetName(std::string name) {
    if (name_ == name) {
        return;
    }
    name_ = std::move(name);
    dirty_ = true;
}

void EditorDocument::SetEnvironment(EditorEnvironmentData environment) {
    environment_ = std::move(environment);
    dirty_ = true;
}

bool EditorDocument::SetActiveCamera(std::string_view id) {
    if (!id.empty()) {
        const EditorEntity* entity = FindEntity(id);
        if (!entity || !entity->has_camera) {
            return false;
        }
    }

    if (active_camera_id_ == id) {
        return false;
    }
    active_camera_id_ = std::string(id);
    dirty_ = true;
    return true;
}

EditorEntity* EditorDocument::FindEntity(std::string_view id) {
    auto it = std::find_if(
        entities_.begin(), entities_.end(),
        [id](const EditorEntity& entity) {
            return entity.id == id;
        });
    return it == entities_.end() ? nullptr : &*it;
}

const EditorEntity* EditorDocument::FindEntity(std::string_view id) const {
    auto it = std::find_if(
        entities_.begin(), entities_.end(),
        [id](const EditorEntity& entity) {
            return entity.id == id;
        });
    return it == entities_.end() ? nullptr : &*it;
}

bool EditorDocument::ContainsEntity(std::string_view id) const {
    return FindEntity(id) != nullptr;
}

EditorEntity& EditorDocument::CreateEntity(
    std::string name, EditorEntityId parent_id) {
    EditorEntity entity;
    entity.id = GenerateEntityId();
    entity.name = std::move(name);
    if (!parent_id.empty() && ContainsEntity(parent_id)) {
        entity.parent_id = std::move(parent_id);
    }
    entities_.push_back(std::move(entity));
    dirty_ = true;
    return entities_.back();
}

bool EditorDocument::DuplicateEntity(
    std::string_view id, EditorEntityId* duplicated_root_id) {
    const EditorEntity* source = FindEntity(id);
    if (!source) {
        return false;
    }

    std::vector<EditorEntityId> ids_to_duplicate;
    ids_to_duplicate.emplace_back(source->id);
    bool found_child = true;
    while (found_child) {
        found_child = false;
        for (const EditorEntity& entity : entities_) {
            if (std::find(
                    ids_to_duplicate.begin(), ids_to_duplicate.end(),
                    entity.id) != ids_to_duplicate.end()) {
                continue;
            }
            if (std::find(
                    ids_to_duplicate.begin(), ids_to_duplicate.end(),
                    entity.parent_id) != ids_to_duplicate.end()) {
                ids_to_duplicate.push_back(entity.id);
                found_child = true;
            }
        }
    }

    std::vector<std::pair<EditorEntityId, EditorEntityId>> id_map;
    id_map.reserve(ids_to_duplicate.size());
    auto remap_id =
        [&id_map](const EditorEntityId& old_id) -> EditorEntityId {
        const auto it = std::find_if(
            id_map.begin(), id_map.end(),
            [&old_id](const auto& entry) {
                return entry.first == old_id;
            });
        return it == id_map.end() ? EditorEntityId{} : it->second;
    };

    EditorEntityId new_root_id;
    for (const EditorEntityId& old_id : ids_to_duplicate) {
        const EditorEntity* original = FindEntity(old_id);
        if (!original) {
            continue;
        }

        EditorEntity duplicate = *original;
        duplicate.id = GenerateEntityId();
        id_map.emplace_back(original->id, duplicate.id);
        if (original->id == id) {
            duplicate.name = duplicate.name.empty() ?
                "Entity Copy" : duplicate.name + " Copy";
            if (!duplicate.parent_id.empty() &&
                !ContainsEntity(duplicate.parent_id)) {
                duplicate.parent_id.clear();
            }
            new_root_id = duplicate.id;
        } else {
            const EditorEntityId mapped_parent =
                remap_id(original->parent_id);
            duplicate.parent_id = mapped_parent.empty() ?
                EditorEntityId{} : mapped_parent;
        }
        entities_.push_back(std::move(duplicate));
    }

    if (new_root_id.empty()) {
        return false;
    }
    if (duplicated_root_id) {
        *duplicated_root_id = new_root_id;
    }
    dirty_ = true;
    return true;
}

bool EditorDocument::DeleteEntity(std::string_view id) {
    if (!ContainsEntity(id)) {
        return false;
    }

    std::vector<EditorEntityId> ids_to_delete;
    ids_to_delete.emplace_back(id);
    bool found_child = true;
    while (found_child) {
        found_child = false;
        for (const EditorEntity& entity : entities_) {
            if (std::find(
                    ids_to_delete.begin(), ids_to_delete.end(),
                    entity.id) != ids_to_delete.end()) {
                continue;
            }
            if (std::find(
                    ids_to_delete.begin(), ids_to_delete.end(),
                    entity.parent_id) != ids_to_delete.end()) {
                ids_to_delete.push_back(entity.id);
                found_child = true;
            }
        }
    }

    const size_t old_size = entities_.size();
    entities_.erase(
        std::remove_if(
            entities_.begin(), entities_.end(),
            [&ids_to_delete](const EditorEntity& entity) {
                return std::find(
                    ids_to_delete.begin(), ids_to_delete.end(),
                    entity.id) != ids_to_delete.end();
            }),
        entities_.end());
    if (entities_.size() == old_size) {
        return false;
    }
    if (std::find(ids_to_delete.begin(), ids_to_delete.end(),
                  active_camera_id_) != ids_to_delete.end()) {
        active_camera_id_.clear();
    }
    dirty_ = true;
    return true;
}

bool EditorDocument::SetEntityName(
    std::string_view id, std::string name) {
    EditorEntity* entity = FindEntity(id);
    if (!entity || entity->name == name) {
        return false;
    }
    entity->name = std::move(name);
    dirty_ = true;
    return true;
}

bool EditorDocument::SetEntityVisible(std::string_view id, bool visible) {
    EditorEntity* entity = FindEntity(id);
    if (!entity || entity->visible == visible) {
        return false;
    }
    entity->visible = visible;
    dirty_ = true;
    return true;
}

bool EditorDocument::SetEntityTransform(
    std::string_view id, const EditorTransformData& transform) {
    EditorEntity* entity = FindEntity(id);
    if (!entity) {
        return false;
    }
    entity->transform = transform;
    SyncPositionLightsToTransforms(this);
    dirty_ = true;
    return true;
}

bool EditorDocument::SetEntityParent(
    std::string_view id, std::string parent_id) {
    EditorEntity* entity = FindEntity(id);
    if (!entity) {
        return false;
    }
    if (parent_id == id) {
        return false;
    }
    if (!parent_id.empty() && !ContainsEntity(parent_id)) {
        return false;
    }
    if (!parent_id.empty() && IsDescendantOf(parent_id, id)) {
        return false;
    }
    if (entity->parent_id == parent_id) {
        return false;
    }

    entity->parent_id = std::move(parent_id);
    SyncPositionLightsToTransforms(this);
    dirty_ = true;
    return true;
}

bool EditorDocument::IsDescendantOf(
    std::string_view id, std::string_view possible_parent_id) const {
    const EditorEntity* entity = FindEntity(id);
    while (entity && !entity->parent_id.empty()) {
        if (entity->parent_id == possible_parent_id) {
            return true;
        }
        entity = FindEntity(entity->parent_id);
    }
    return false;
}

std::vector<const EditorEntity*> EditorDocument::GetRootEntities() const {
    std::vector<const EditorEntity*> roots;
    for (const EditorEntity& entity : entities_) {
        if (entity.parent_id.empty() || !ContainsEntity(entity.parent_id)) {
            roots.push_back(&entity);
        }
    }
    return roots;
}

std::vector<const EditorEntity*> EditorDocument::GetChildren(
    std::string_view parent_id) const {
    std::vector<const EditorEntity*> children;
    for (const EditorEntity& entity : entities_) {
        if (entity.parent_id == parent_id) {
            children.push_back(&entity);
        }
    }
    return children;
}

EditorEntityId EditorDocument::GenerateEntityId() const {
    EditorEntityId id;
    do {
        id = GenerateRandomId();
    } while (ContainsEntity(id));
    return id;
}

}  // namespace leisure::editor
