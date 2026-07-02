#pragma once

#include <cstddef>
#include <filesystem>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

#include <leisure/core/camera.h>
#include <leisure/editor/editor_document.h>
#include <leisure/physics/physics_types.h>
#include <leisure/scene/node.h>

namespace leisure {
class PhysicsWorld;
class RenderAssetManager;
class Scene;
}  // namespace leisure

namespace leisure::editor {

struct SceneRuntimeBridgeContext {
    Scene* scene = nullptr;
    RenderAssetManager* assets = nullptr;
    PhysicsWorld* physics_world = nullptr;
    Camera* editor_camera = nullptr;
    std::filesystem::path shader_directory;
};

class SceneRuntimeBridge {
public:
    ~SceneRuntimeBridge();

    bool Rebuild(const EditorDocument& document,
                 const SceneRuntimeBridgeContext& context,
                 std::string* error = nullptr);

    SceneNode* ResolveNode(const EditorEntityId& id) const;
    EditorEntityId ResolveEntity(const SceneNode* node) const;
    size_t GetRuntimeNodeCount() const { return nodes_.size(); }
    size_t GetPhysicsBodyCount() const { return physics_bodies_.size(); }

private:
    std::shared_ptr<SceneNode> CreateNodeRecursive(
        const EditorDocument& document, const EditorEntity& entity,
        const SceneRuntimeBridgeContext& context, SceneNode* parent,
        std::string* error);
    bool ApplyComponents(const EditorEntity& entity,
                         const std::shared_ptr<SceneNode>& node,
                         const SceneRuntimeBridgeContext& context,
                         std::string* error);
    void DestroyPhysicsBodies();

    std::unordered_map<EditorEntityId, SceneNode*> nodes_;
    std::unordered_map<const SceneNode*, EditorEntityId> entities_;
    PhysicsWorld* physics_world_ = nullptr;
    std::vector<PhysicsBodyHandle> physics_bodies_;
};

}  // namespace leisure::editor
