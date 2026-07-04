#include "leisure/scene/scene.h"
#include "leisure/render/renderer.h"
#include "leisure/scene/camera_component.h"
#include "leisure/scene/light_component.h"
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

    void Scene::AddNode(std::shared_ptr<SceneNode> node) {
        if (!node) {
            return;
        }

        const auto existing = std::find_if(
            root_nodes_.begin(), root_nodes_.end(),
            [&node](const std::shared_ptr<SceneNode>& root_node) {
                return root_node.get() == node.get();
            });
        if (existing != root_nodes_.end()) {
            return;
        }

        if (SceneNode* parent = node->GetParent()) {
            parent->DetachChild(node.get());
        }
        root_nodes_.push_back(std::move(node));
    }

    LightComponent* Scene::CreateLight(
        const std::string& name, LightComponentType type) {
        auto node = CreateNode(name);
        return node->AddComponent<LightComponent>(type);
    }

    SceneUpdateScript* Scene::CreateUpdateScript(
        const std::string& name, SceneUpdateScript::Callback callback) {
        auto node = CreateNode(name);
        return node->AddScript<SceneUpdateScript>(std::move(callback));
    }

    bool Scene::RemoveNode(SceneNode* node) {
        return DetachNode(node) != nullptr;
    }

    std::shared_ptr<SceneNode> Scene::DetachNode(SceneNode* node) {
        if (!node) {
            return nullptr;
        }

        if (SceneNode* parent = node->GetParent()) {
            return parent->DetachChild(node);
        }

        auto it = std::find_if(root_nodes_.begin(), root_nodes_.end(),
            [node](const std::shared_ptr<SceneNode>& root_node) {
                return root_node.get() == node;
            });

        if (it == root_nodes_.end()) {
            return nullptr;
        }

        std::shared_ptr<SceneNode> detached = std::move(*it);
        root_nodes_.erase(it);
        return detached;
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
        frame_data->fog = fog_;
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
            CollectLightComponentsRecursive(*root, frame_data);
        }
        for (const auto& root : root_nodes_) {
            CollectDrawCallsRecursive(*root, &frame_data->draws);
        }
    }

    void Scene::SetViewProjection(const Mat4& view_projection,
                                  const Vec3& camera_position,
                                  float time) {
        frame_.view_proj = view_projection;
        frame_.camera_pos = camera_position;
        frame_.time = time;
    }

    void Scene::SetActiveCamera(Camera* camera) {
        active_camera_ = camera;
        if (active_camera_) {
            auto_render_view_enabled_ = true;
        }
    }

    void Scene::UpdateActiveCameraRenderView(uint32_t render_width,
                                             uint32_t render_height,
                                             float time) {
        if (!auto_render_view_enabled_) {
            return;
        }

        const uint32_t safe_width = std::max(1u, render_width);
        const uint32_t safe_height = std::max(1u, render_height);
        if (active_camera_) {
            active_camera_->SetAspectRatio(
                static_cast<float>(safe_width) /
                static_cast<float>(safe_height));
            SetRenderView(*active_camera_, time);
            return;
        }

        std::vector<RenderView> views;
        for (const auto& root : root_nodes_) {
            CollectCameraComponentsRecursive(
                *root, safe_width, safe_height, time, &views);
        }
        if (!views.empty()) {
            frame_ = views.front().frame;
            render_views_ = std::move(views);
        }
    }

    void Scene::SetRenderView(const Camera& camera, float time) {
        RenderView view = camera.CreateRenderView();
        view.frame.time = time;
        frame_ = view.frame;
        render_views_ = {view};
    }

    void Scene::SetRenderView(const Camera& camera,
                              const RenderViewport& viewport,
                              LayerMask layer_mask,
                              float time) {
        RenderView view = camera.CreateRenderView();
        view.viewport = viewport;
        view.layer_mask = layer_mask;
        view.frame.time = time;
        frame_ = view.frame;
        render_views_ = {view};
    }

    void Scene::SetRenderView(const Mat4& view_projection,
                              const Vec3& camera_position,
                              float time,
                              const RenderViewport& viewport,
                              LayerMask layer_mask) {
        SetViewProjection(view_projection, camera_position, time);
        RenderView view;
        view.frame = frame_;
        view.viewport = viewport;
        view.layer_mask = layer_mask;
        render_views_ = {view};
    }

    void Scene::AddRenderView(const Camera& camera, float time) {
        RenderView view = camera.CreateRenderView();
        view.frame.time = time;
        if (render_views_.empty()) {
            frame_ = view.frame;
        }
        render_views_.push_back(view);
    }

    void Scene::AddRenderView(const Camera& camera,
                              const RenderViewport& viewport,
                              LayerMask layer_mask,
                              float time) {
        RenderView view = camera.CreateRenderView();
        view.viewport = viewport;
        view.layer_mask = layer_mask;
        view.frame.time = time;
        if (render_views_.empty()) {
            frame_ = view.frame;
        }
        render_views_.push_back(view);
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

    void Scene::CollectCameraComponentsRecursive(
        const SceneNode& node, uint32_t render_width,
        uint32_t render_height, float time,
        std::vector<RenderView>* views) const {
        if (!views || !traversal_filter_(node)) {
            return;
        }

        if (const auto* camera = node.GetComponent<CameraComponent>()) {
            if (camera->IsEnabled()) {
                views->push_back(
                    camera->CreateRenderView(
                        node.GetTransform(), render_width,
                        render_height, time));
            }
        }

        for (const auto& child : node.GetChildren()) {
            CollectCameraComponentsRecursive(
                *child, render_width, render_height, time, views);
        }
    }

    void Scene::SubmitDrawCallsRecursive(const SceneNode& node, IRenderer* renderer) const {
        // Apply filter
        if (!traversal_filter_(node)) {
            return;
        }
        
        // Submit draw call if node is visible and has valid resources
        if (node.IsVisible()) {
            std::vector<DrawCall> draws;
            node.AppendDrawCalls(&draws);
            for (const DrawCall& draw : draws) {
                renderer->SubmitDraw(draw);
            }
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

        if (node.IsVisible()) {
            const size_t old_size = draws->size();
            node.AppendDrawCalls(draws);
            for (size_t i = old_size; i < draws->size(); ++i) {
                DrawCall& draw_call = (*draws)[i];
                if (draw_call.frame.view_proj == Mat4(1.0f)) {
                    draw_call.frame = frame_;
                }
            }
        }

        for (const auto& child : node.GetChildren()) {
            CollectDrawCallsRecursive(*child, draws);
        }
    }

    void Scene::CollectLightComponentsRecursive(
        const SceneNode& node, RenderFrameData* frame_data) const {
        if (!frame_data || !traversal_filter_(node)) {
            return;
        }

        if (const auto* light = node.GetComponent<LightComponent>()) {
            light->AppendToFrameData(node.GetTransform(), frame_data);
        }

        for (const auto& child : node.GetChildren()) {
            CollectLightComponentsRecursive(*child, frame_data);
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
