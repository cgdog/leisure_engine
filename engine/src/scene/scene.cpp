#include "leisure/scene/scene.h"
#include "leisure/render/renderer.h"
#include <algorithm>
#include <utility>

namespace leisure {
    Scene::Scene() {
        // Default filter accepts all nodes
        traversal_filter_ = [](const SceneNode&) { return true; };
    }

    Scene::~Scene() {
        Clear();
    }

    std::shared_ptr<SceneNode> Scene::CreateNode(const std::string& name) {
        auto node = std::make_shared<SceneNode>(name);
        root_nodes_.push_back(node);
        return node;
    }

    bool Scene::RemoveNode(SceneNode* node) {
        if (!node) {
            return false;
        }
        
        // If node has a parent, remove from parent instead
        if (node->GetParent()) {
            node->GetParent()->RemoveChild(node);
            return true;
        }
        
        // Otherwise, remove from root nodes
        auto it = std::find_if(root_nodes_.begin(), root_nodes_.end(),
            [node](const std::shared_ptr<SceneNode>& root_node) {
                return root_node.get() == node;
            });
        
        if (it != root_nodes_.end()) {
            root_nodes_.erase(it);
            return true;
        }
        
        return false;
    }

    SceneNode* Scene::FindNodeByName(const std::string& name) {
        for (auto& root : root_nodes_) {
            if (auto* found = FindNodeByNameRecursive(*root, name)) {
                return found;
            }
        }
        return nullptr;
    }

    void Scene::Clear() {
        root_nodes_.clear();
    }

    size_t Scene::GetNodeCount() const {
        size_t count = 0;
        for (const auto& root : root_nodes_) {
            count += CountNodesRecursive(*root);
        }
        return count;
    }

    void Scene::Update(float delta_time) {
        for (auto& root : root_nodes_) {
            UpdateNodeRecursive(*root, delta_time);
        }
    }

    void Scene::SubmitDrawCalls(IRenderer* renderer) const {
        if (!renderer) {
            return;
        }
        
        for (const auto& root : root_nodes_) {
            SubmitDrawCallsRecursive(*root, renderer);
        }
    }

    void Scene::BuildRenderFrameData(RenderFrameData* frame_data) const {
        if (!frame_data) {
            return;
        }

        frame_data->frame = frame_;
        frame_data->ambient = ambient_;
        frame_data->directional_lights = directional_lights_;
        frame_data->point_lights = point_lights_;
        frame_data->spot_lights = spot_lights_;
        frame_data->area_lights = area_lights_;
        frame_data->forward_plus = forward_plus_;
        frame_data->frustum_culling_enabled = frustum_culling_enabled_;
        frame_data->environment = environment_;
        frame_data->views = render_views_;
        frame_data->draws.clear();

        for (const auto& root : root_nodes_) {
            CollectDrawCallsRecursive(*root, &frame_data->draws);
        }
    }

    void Scene::UpdateNodeRecursive(SceneNode& node, float delta_time) {
        // Apply filter
        if (!traversal_filter_(node)) {
            return;
        }
        
        // Update this node
        node.Update(delta_time);
        
        // Recursively update children
        for (auto& child : node.GetChildren()) {
            UpdateNodeRecursive(*child, delta_time);
        }
    }

    void Scene::SubmitDrawCallsRecursive(const SceneNode& node, IRenderer* renderer) const {
        // Apply filter
        if (!traversal_filter_(node)) {
            return;
        }
        
        // Submit draw call if node is visible and has valid resources
        if (node.IsVisible() && 
            node.GetMesh() != INVALID_MESH && 
            node.GetPipeline() != INVALID_PIPELINE) {
            renderer->SubmitDraw(node.CreateDrawCall());
        }
        
        // Recursively submit children
        for (const auto& child : node.GetChildren()) {
            SubmitDrawCallsRecursive(*child, renderer);
        }
    }

    void Scene::CollectDrawCallsRecursive(const SceneNode& node, std::vector<DrawCall>* draws) const {
        if (!draws || !traversal_filter_(node)) {
            return;
        }

        if (node.IsVisible() &&
            node.GetMesh() != INVALID_MESH &&
            node.GetPipeline() != INVALID_PIPELINE) {
            DrawCall draw_call = node.CreateDrawCall();
            if (draw_call.frame.view_proj == glm::mat4(1.0f)) {
                draw_call.frame = frame_;
            }
            draws->push_back(std::move(draw_call));
        }

        for (const auto& child : node.GetChildren()) {
            CollectDrawCallsRecursive(*child, draws);
        }
    }

    size_t Scene::CountNodesRecursive(const SceneNode& node) const {
        size_t count = 1; // Count this node
        
        for (const auto& child : node.GetChildren()) {
            count += CountNodesRecursive(*child);
        }
        
        return count;
    }

    SceneNode* Scene::FindNodeByNameRecursive(SceneNode& node, const std::string& name) {
        // Check current node
        if (node.GetName() == name) {
            return &node;
        }
        
        // Search children
        for (auto& child : node.GetChildren()) {
            if (auto* found = FindNodeByNameRecursive(*child, name)) {
                return found;
            }
        }
        
        return nullptr;
    }
}
