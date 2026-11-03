#include "leisure/scene/scene.h"
#include "leisure/scene/gaussian_splat_component.h"
#include <limits>
#include "leisure/scene/camera_component.h"
#include "leisure/scene/light_component.h"
#include "leisure/scene/mesh_renderer.h"
#include <algorithm>
#include <unordered_set>
#include <utility>

namespace leisure {
namespace {
BoundingSphere WorldPickingBounds(const SceneNode& node) {
    // Picking is commonly issued from the game update callback, before the
    // Scene update phase has refreshed transform caches for this frame.
    const_cast<Transform&>(node.GetTransform()).Update();
    const BoundingSphere local = node.GetPickingBounds();
    const Mat4 world = node.GetTransform().GetWorldMatrix();
    BoundingSphere result;
    result.center = Vec3(world * Vec4(local.center, 1.0f));
    const Vec3 x(world[0]);
    const Vec3 y(world[1]);
    const Vec3 z(world[2]);
    result.radius = local.radius *
        std::max({Length(x), Length(y), Length(z)});
    return result;
}

bool IntersectRaySphere(const SceneRay& ray, const BoundingSphere& sphere,
                        float* distance) {
    if (sphere.radius <= 0.0f || Length(ray.direction) <= 0.000001f) return false;
    const Vec3 direction = Normalize(ray.direction);
    const Vec3 offset = ray.origin - sphere.center;
    const float b = Dot(offset, direction);
    const float c = Dot(offset, offset) - sphere.radius * sphere.radius;
    const float discriminant = b * b - c;
    if (discriminant < 0.0f) return false;
    const float root = std::sqrt(discriminant);
    float hit = -b - root;
    if (hit < 0.0f) hit = -b + root;
    if (hit < 0.0f) return false;
    *distance = hit;
    return true;
}
}  // namespace
namespace {

uint32_t NextSceneNodeGeneration(uint32_t generation) {
    ++generation;
    if (generation == 0) {
        generation = 1;
    }
    return generation;
}

size_t SceneNodeDepth(const SceneNode* node) {
    size_t depth = 0;
    for (const SceneNode* current = node ? node->GetParent() : nullptr;
         current; current = current->GetParent()) {
        ++depth;
    }
    return depth;
}

void AppendMeshRendererDraws(const SceneNode& node,
                             const MeshRenderer& renderer,
                             std::vector<DrawCall>* draws) {
    if (!draws || !renderer.IsEnabled() ||
        renderer.GetMesh() == INVALID_MESH) {
        return;
    }

    const Mat4 model_matrix = node.GetTransform().GetWorldMatrix();
    for (size_t slot_index = 0;
         slot_index < renderer.GetSubmeshCount(); ++slot_index) {
        const MeshRenderer::SubmeshSlot* slot =
            renderer.GetSubmeshSlot(slot_index);
        if (!slot || !slot->visible ||
            slot->material_handle == INVALID_MATERIAL) {
            continue;
        }

        DrawCall draw;
        draw.material_handle = slot->material_handle;
        draw.mesh = renderer.GetMesh();
        draw.model_matrix = model_matrix;
        draw.material = slot->material_parameters;
        draw.layer_mask = node.GetLayerMask();
        draw.frustum_culling = renderer.IsFrustumCullingEnabled();
        draw.casts_shadow = slot->casts_shadow;
        draw.submesh_index = slot->submesh_index;
        draw.instance_buffer = slot->instance_buffer;
        draw.instance_count = slot->instance_count;
        draws->push_back(std::move(draw));
    }
}

}  // namespace

    Scene::Scene() {
        // Default filter accepts all nodes
        traversal_filter_ = [](const SceneNode&) { return true; };
    }

    Scene::~Scene() {
        Clear();
    }

    SceneNodeHandle Scene::CreateNode(const std::string& name) {
        SceneNode* node = AllocateNode(name);
        root_nodes_.push_back(node);
        return node ? node->GetHandle() : SceneNodeHandle{};
    }

    SceneNode* Scene::CreateNodeForSetup(const std::string& name) {
        const SceneNodeHandle handle = CreateNode(name);
        return GetNode(handle);
    }

    SceneNode* Scene::GetNode(SceneNodeHandle handle) {
        return const_cast<SceneNode*>(
            static_cast<const Scene*>(this)->GetNode(handle));
    }

    const SceneNode* Scene::GetNode(SceneNodeHandle handle) const {
        if (!handle.IsValid() || handle.index >= nodes_.size()) {
            return nullptr;
        }
        const NodeSlot& slot = nodes_[handle.index];
        if (slot.generation != handle.generation || !slot.node) {
            return nullptr;
        }
        return slot.node.get();
    }

    SceneNodeHandle Scene::GetNodeHandle(const SceneNode* node) const {
        return OwnsNode(node) ? node->GetHandle() : SceneNodeHandle{};
    }

    bool Scene::IsNodeHandleValid(SceneNodeHandle handle) const {
        return GetNode(handle) != nullptr;
    }

    void Scene::AddNode(SceneNode* node) {
        if (!node) {
            return;
        }
        if (!OwnsNode(node) || IsRootNode(node)) {
            return;
        }

        if (SceneNode* parent = node->GetParent()) {
            parent->DetachChild(node);
        }
        node->parent_ = nullptr;
        node->transform_.SetParent(nullptr);
        root_nodes_.push_back(node);
    }

    void Scene::AddNode(SceneNodeHandle handle) {
        AddNode(GetNode(handle));
    }

    SceneNodeHandle Scene::CreateLight(
        const std::string& name, LightComponentType type) {
        const SceneNodeHandle handle = CreateNode(name);
        SceneNode* node = GetNode(handle);
        if (node && node->AddComponent<LightComponent>(type)) {
            return handle;
        }
        RemoveNode(handle);
        return {};
    }

    LightComponent* Scene::CreateLightForSetup(
        const std::string& name, LightComponentType type) {
        return GetLight(CreateLight(name, type));
    }

    LightComponent* Scene::GetLight(SceneNodeHandle handle) {
        return const_cast<LightComponent*>(
            static_cast<const Scene*>(this)->GetLight(handle));
    }

    const LightComponent* Scene::GetLight(SceneNodeHandle handle) const {
        const SceneNode* node = GetNode(handle);
        return node ? node->GetComponent<LightComponent>() : nullptr;
    }

    SceneNodeHandle Scene::CreateUpdateScript(
        const std::string& name, SceneUpdateScript::Callback callback) {
        const SceneNodeHandle handle = CreateNode(name);
        SceneNode* node = GetNode(handle);
        if (node &&
            node->AddScript<SceneUpdateScript>(std::move(callback))) {
            return handle;
        }
        RemoveNode(handle);
        return {};
    }

    bool Scene::RemoveNode(SceneNode* node) {
        if (!OwnsNode(node)) {
            return false;
        }

        DetachNode(node);

        std::vector<SceneNode*> subtree;
        CollectSubtree(node, &subtree);
        std::unordered_set<SceneNode*> removed(
            subtree.begin(), subtree.end());

        root_nodes_.erase(
            std::remove_if(root_nodes_.begin(), root_nodes_.end(),
                           [&removed](SceneNode* root) {
                               return removed.contains(root);
                           }),
            root_nodes_.end());

        for (auto it = subtree.rbegin(); it != subtree.rend(); ++it) {
            if (removed.contains(*it)) {
                ReleaseNodeSlot(*it);
            }
        }
        return true;
    }

    bool Scene::RemoveNode(SceneNodeHandle handle) {
        return RemoveNode(GetNode(handle));
    }

    SceneNode* Scene::DetachNode(SceneNode* node) {
        if (!node) {
            return nullptr;
        }

        if (SceneNode* parent = node->GetParent()) {
            return parent->DetachChild(node);
        }

        if (!IsRootNode(node)) {
            return nullptr;
        }

        DetachRootNode(node);
        node->parent_ = nullptr;
        node->transform_.SetParent(nullptr);
        return node;
    }

    SceneNodeHandle Scene::DetachNode(SceneNodeHandle handle) {
        SceneNode* detached = DetachNode(GetNode(handle));
        return detached ? detached->GetHandle() : SceneNodeHandle{};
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
        std::vector<SceneNode*> live_nodes;
        live_nodes.reserve(nodes_.size());
        for (const NodeSlot& slot : nodes_) {
            if (slot.node) {
                live_nodes.push_back(slot.node.get());
            }
        }
        std::sort(
            live_nodes.begin(), live_nodes.end(),
            [](const SceneNode* lhs, const SceneNode* rhs) {
                return SceneNodeDepth(lhs) > SceneNodeDepth(rhs);
            });

        root_nodes_.clear();
        free_node_slots_.clear();
        for (uint32_t index = 0; index < nodes_.size(); ++index) {
            if (!nodes_[index].node) {
                free_node_slots_.push_back(index);
            }
        }
        for (SceneNode* node : live_nodes) {
            ReleaseNodeSlot(node);
        }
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

    void Scene::BuildRenderFrameData(RenderFrameData* frame_data) const {
        if (!frame_data) {
            return;
        }

        frame_data->frame = frame_;
        frame_data->ambient = ambient_;
        frame_data->fog = fog_;
        frame_data->clear_color = clear_color_;
        frame_data->gaussian_settings = gaussian_settings_;
        frame_data->directional_lights = directional_lights_;
        frame_data->point_lights = point_lights_;
        frame_data->spot_lights = spot_lights_;
        frame_data->area_lights = area_lights_;
        frame_data->forward_plus = forward_plus_;
        frame_data->frustum_culling_enabled = frustum_culling_enabled_;
        frame_data->environment = environment_;
        frame_data->views = render_views_;
        frame_data->draws.clear();
        frame_data->gaussians.clear();

        for (const auto& root : root_nodes_) {
            CollectFrameDataRecursive(*root, frame_data);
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
        node.ForEachChild(
            [this, delta_time](SceneNode& child) {
                UpdateNodeRecursive(child, delta_time);
            });
    }

    void Scene::CollectCameraComponentsRecursive(
        const SceneNode& node, uint32_t render_width,
        uint32_t render_height, float time,
        std::vector<RenderView>* views) const {
        if (!views || !traversal_filter_(node)) {
            return;
        }

        if (const auto* camera = node.camera_component_) {
            if (camera->IsEnabled()) {
                views->push_back(
                    camera->CreateRenderView(
                        node.GetTransform(), render_width,
                        render_height, time));
            }
        }

        node.ForEachChild(
            [this, render_width, render_height, time, views](
                const SceneNode& child) {
                CollectCameraComponentsRecursive(
                    child, render_width, render_height, time, views);
            });
    }

    void Scene::CollectFrameDataRecursive(
        const SceneNode& node, RenderFrameData* frame_data) const {
        if (!frame_data || !traversal_filter_(node)) {
            return;
        }

        if (const auto* light = node.light_component_) {
            light->AppendToFrameData(node.GetTransform(), frame_data);
        }

        if (node.IsVisible() && node.mesh_renderer_) {
            AppendMeshRendererDraws(
                node, *node.mesh_renderer_, &frame_data->draws);
        }
        if (node.IsVisible()) {
            const auto* gaussian = node.GetComponent<GaussianSplatComponent>();
            if (gaussian && gaussian->IsEnabled() && gaussian->GetAsset().IsValid()) {
                const auto handle = node.GetHandle();
                frame_data->gaussians.push_back({gaussian->GetAsset(),
                    node.GetTransform().GetWorldMatrix(), node.GetLayerMask(),
                    (uint64_t(handle.generation) << 32) | handle.index,
                    gaussian->GetTint()});
            }
        }

        node.ForEachChild(
            [this, frame_data](const SceneNode& child) {
                CollectFrameDataRecursive(child, frame_data);
            });
    }

    size_t Scene::CountNodesRecursive(const SceneNode& node) const {
        size_t count = 1; // Count this node
        
        node.ForEachChild(
            [this, &count](const SceneNode& child) {
                count += CountNodesRecursive(child);
            });
        
        return count;
    }

    SceneNode* Scene::FindNodeByNameRecursive(SceneNode& node, const std::string& name) {
        // Check current node
        if (node.GetName() == name) {
            return &node;
        }
        
        // Search children
        SceneNode* found_node = nullptr;
        node.ForEachChild(
            [this, &name, &found_node](SceneNode& child) {
                if (found_node) {
                    return;
                }
                found_node = FindNodeByNameRecursive(child, name);
            });
        if (found_node) {
            return found_node;
        }
        
        return nullptr;
    }

    bool Scene::OwnsNode(const SceneNode* node) const {
        return node && node->scene_ == this &&
            GetNode(node->GetHandle()) == node;
    }

    SceneNode* Scene::AllocateNode(const std::string& name) {
        uint32_t index = 0;
        if (!free_node_slots_.empty()) {
            index = free_node_slots_.back();
            free_node_slots_.pop_back();
        } else {
            index = static_cast<uint32_t>(nodes_.size());
            nodes_.push_back({});
        }

        NodeSlot& slot = nodes_[index];
        slot.node = std::make_unique<SceneNode>(name);
        SceneNode* node = slot.node.get();
        node->scene_ = this;
        node->handle_ = SceneNodeHandle{
            .index = index,
            .generation = slot.generation,
        };
        return node;
    }

    void Scene::ReleaseNodeSlot(SceneNode* node) {
        if (!OwnsNode(node)) {
            return;
        }

        const SceneNodeHandle handle = node->GetHandle();
        NodeSlot& slot = nodes_[handle.index];
        slot.node.reset();
        slot.generation = NextSceneNodeGeneration(slot.generation);
        free_node_slots_.push_back(handle.index);
    }

    bool Scene::IsRootNode(const SceneNode* node) const {
        return std::find(root_nodes_.begin(), root_nodes_.end(), node) !=
            root_nodes_.end();
    }

    void Scene::DetachRootNode(SceneNode* node) {
        root_nodes_.erase(
            std::remove(root_nodes_.begin(), root_nodes_.end(), node),
            root_nodes_.end());
    }

    void Scene::CollectSubtree(
        SceneNode* node, std::vector<SceneNode*>* subtree) const {
        if (!node || !subtree) {
            return;
        }
        subtree->push_back(node);
        node->ForEachChild(
            [this, subtree](SceneNode& child) {
                CollectSubtree(&child, subtree);
            });
    }
ScenePickResult Scene::PickRay(const SceneRay& ray,
                               LayerMask layer_mask) const {
    ScenePickResult closest;
    float closest_distance = std::numeric_limits<float>::max();
    const Vec3 direction = Normalize(ray.direction);
    std::function<void(const SceneNode&)> visit = [&](const SceneNode& node) {
        if (node.IsVisible() && (node.GetLayerMask() & layer_mask) != 0) {
            float distance = 0.0f;
            if (IntersectRaySphere(ray, WorldPickingBounds(node), &distance) &&
                distance < closest_distance) {
                closest_distance = distance;
                closest.node = node.GetHandle();
                closest.distance = distance;
                closest.position = ray.origin + direction * distance;
            }
        }
        node.ForEachChild([&](const SceneNode& child) { visit(child); });
    };
    ForEachRootNode([&](const SceneNode& root) { visit(root); });
    return closest;
}

SceneRay Scene::ScreenPointToRay(const Camera& camera,
                                 const Vec2& content_point,
                                 const Vec2& content_size) {
    if (content_size.x <= 0.0f || content_size.y <= 0.0f) {
        return {.origin = camera.GetPosition(),
                .direction = camera.GetForward()};
    }
    const float ndc_x = content_point.x / content_size.x * 2.0f - 1.0f;
    const float ndc_y = 1.0f - content_point.y / content_size.y * 2.0f;
    const Mat4 inverse_view_projection =
        Inverse(camera.GetViewProjectionMatrix());
    Vec4 near_point = inverse_view_projection * Vec4(ndc_x, ndc_y, 0.0f, 1.0f);
    Vec4 far_point = inverse_view_projection * Vec4(ndc_x, ndc_y, 1.0f, 1.0f);
    near_point /= near_point.w;
    far_point /= far_point.w;
    return {
        .origin = Vec3(near_point),
        .direction = Normalize(Vec3(far_point - near_point)),
    };
}

ScenePickResult Scene::PickScreenPoint(const Camera& camera,
                                       const Vec2& content_point,
                                       const Vec2& content_size) const {
    return PickRay(ScreenPointToRay(camera, content_point, content_size),
                   camera.GetLayerMask());
}
}
