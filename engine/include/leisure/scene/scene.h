#pragma once

#include "node.h"
#include "leisure/core/camera.h"
#include "leisure/render/frame_data.h"
#include <vector>
#include <memory>
#include <string>
#include <functional>

namespace leisure {
    class IRenderer;
    class LightComponent;
    enum class LightComponentType;

    /** World-space ray used for CPU scene queries. */
    struct SceneRay {
        Vec3 origin = Vec3(0.0f);
        Vec3 direction = Vec3(0.0f, 0.0f, -1.0f);
    };

    /** Closest scene-node intersection returned by picking. */
    struct ScenePickResult {
        SceneNodeHandle node;
        float distance = 0.0f;
        Vec3 position = Vec3(0.0f);
        explicit operator bool() const { return node.IsValid(); }
    };

    /**
     * @brief Scene manager that organizes and renders scene hierarchies.
     * 
     * The Scene class manages a collection of SceneNodes in a tree structure,
     * handles update traversal, and submits draw calls to the renderer.
     */
    class Scene {
    public:
        /**
         * @brief Constructs an empty Scene.
         */
        Scene();

        /**
         * @brief Destroys the Scene and all nodes.
         */
        ~Scene();

        /**
         * @brief Creates a new scene node and adds it to the root level.
         *
         * @param name Node name (optional).
         * @return Stable handle for the created node.
         */
        SceneNodeHandle CreateNode(const std::string& name = "");

        /**
         * @brief Creates a node and returns a short-lived setup observer.
         *
         * Prefer CreateNode for long-lived references. This helper exists for
         * immediate configuration before storing or discarding the handle.
         */
        SceneNode* CreateNodeForSetup(const std::string& name = "");
        /** Resolves handles/pointers and tests handle validity. */
        SceneNode* GetNode(SceneNodeHandle handle);
        const SceneNode* GetNode(SceneNodeHandle handle) const;
        SceneNodeHandle GetNodeHandle(const SceneNode* node) const;
        bool IsNodeHandleValid(SceneNodeHandle handle) const;

        /**
         * @brief Moves an owned node to the scene root level.
         */
        void AddNode(SceneNode* node);
        void AddNode(SceneNodeHandle handle);

        /**
         * @brief Creates a scene node with a LightComponent attached.
         *
         * The scene owns both the node and component. Resolve the returned
         * handle with GetLight when the component is needed.
         */
        SceneNodeHandle CreateLight(
            const std::string& name, LightComponentType type);
        LightComponent* CreateLightForSetup(
            const std::string& name, LightComponentType type);
        LightComponent* GetLight(SceneNodeHandle handle);
        const LightComponent* GetLight(SceneNodeHandle handle) const;

        /**
         * @brief Creates a node with a simple SceneUpdateScript attached.
         * @return Stable handle for the node that owns the script.
         */
        SceneNodeHandle CreateUpdateScript(
            const std::string& name, SceneUpdateScript::Callback callback);

        /**
         * @brief Removes a node from the scene.
         * 
         * @param node Pointer to node to remove.
         * @return true if node was found and removed, false otherwise.
         */
        bool RemoveNode(SceneNode* node);
        bool RemoveNode(SceneNodeHandle handle);

        /**
         * @brief Detaches a node from its parent or scene root without
         * destroying it.
         */
        SceneNode* DetachNode(SceneNode* node);
        SceneNodeHandle DetachNode(SceneNodeHandle handle);

        /** Visits each current root node without transferring ownership. */
        template <typename Visitor>
        void ForEachRootNode(Visitor&& visitor) {
            for (SceneNode* root : root_nodes_) {
                if (root) {
                    visitor(*root);
                }
            }
        }

        template <typename Visitor>
        void ForEachRootNode(Visitor&& visitor) const {
            for (const SceneNode* root : root_nodes_) {
                if (root) {
                    visitor(*root);
                }
            }
        }

        /**
         * @brief Finds a node by name (depth-first search).
         * 
         * @param name Node name to search for.
         * @return SceneNode* Found node (nullptr if not found).
         */
        SceneNode* FindNodeByName(const std::string& name);

        /**
         * @brief Clears all nodes from the scene.
         */
        void Clear();

        /**
         * @brief Gets the total number of nodes in the scene.
         * 
         * @return size_t Total node count.
         */
        size_t GetNodeCount() const;

        /**
         * @brief Updates all nodes in the scene (calls their update callbacks).
         * 
         * @param delta_time Time elapsed since last frame in seconds.
         */
        void Update(float delta_time);

        /**
         * @brief Extracts renderable scene state into frame data.
         */
        void BuildRenderFrameData(RenderFrameData* frame_data) const;

        /** Returns the closest visible node whose picking sphere hits a ray. */
        ScenePickResult PickRay(
            const SceneRay& ray,
            LayerMask layer_mask = kAllLayers) const;
        /** Builds a world ray from top-left-origin content coordinates. */
        static SceneRay ScreenPointToRay(const Camera& camera,
                                         const Vec2& content_point,
                                         const Vec2& content_size);
        /** Converts a screen point and returns the closest camera-layer hit. */
        ScenePickResult PickScreenPoint(const Camera& camera,
                                        const Vec2& content_point,
                                        const Vec2& content_size) const;

        /** Sets legacy scene-wide camera frame parameters. */
        void SetViewProjection(const Mat4& view_projection,
                               const Vec3& camera_position = Vec3(0.0f),
                               float time = 0.0f);

        /**
         * @brief Sets the scene's default render camera.
         *
         * The scene does not own the camera. When auto render view is enabled,
         * Engine updates this camera's aspect ratio from the current render
         * target and submits it as the scene's render view each frame.
         */
        void SetActiveCamera(Camera* camera);
        /** Returns the non-owning active camera. */
        Camera* GetActiveCamera() const { return active_camera_; }
        void SetMainCamera(Camera* camera) { SetActiveCamera(camera); }
        Camera* GetMainCamera() const { return GetActiveCamera(); }

        /**
         * @brief Controls whether Engine should derive the scene render view
         * from the active camera automatically.
         */
        void SetAutoRenderViewEnabled(bool enabled) {
            auto_render_view_enabled_ = enabled;
        }
        /** Returns whether Engine automatically submits the active camera. */
        bool IsAutoRenderViewEnabled() const {
            return auto_render_view_enabled_;
        }
        void UpdateActiveCameraRenderView(uint32_t render_width,
                                          uint32_t render_height,
                                          float time);

        /** Replaces, sets, appends, clears, or queries render views. */
        void SetRenderViews(std::vector<RenderView> views) {
            render_views_ = std::move(views);
        }
        void SetRenderView(const RenderView& view) { render_views_ = {view}; }
        void SetRenderView(const Camera& camera, float time = 0.0f);
        void SetRenderView(const Camera& camera,
                           const RenderViewport& viewport,
                           LayerMask layer_mask,
                           float time = 0.0f);
        void SetRenderView(const Mat4& view_projection,
                           const Vec3& camera_position = Vec3(0.0f),
                           float time = 0.0f,
                           const RenderViewport& viewport = {},
                           LayerMask layer_mask = kAllLayers);
        void AddRenderView(const RenderView& view) { render_views_.push_back(view); }
        void AddRenderView(const Camera& camera, float time = 0.0f);
        void AddRenderView(const Camera& camera,
                           const RenderViewport& viewport,
                           LayerMask layer_mask,
                           float time = 0.0f);
        void ClearRenderViews() { render_views_.clear(); }
        const std::vector<RenderView>& GetRenderViews() const { return render_views_; }

        /** Sets/gets scene-wide ambient and fog settings. */
        void SetAmbientLight(const AmbientLight& ambient) { ambient_ = ambient; }
        const AmbientLight& GetAmbientLight() const { return ambient_; }

        void SetFog(const FogParams& fog) { fog_ = fog; }
        const FogParams& GetFog() const { return fog_; }
        void SetFogEnabled(bool enabled) { fog_.enabled = enabled; }
        /** Sets the scene clear color, including alpha for transparent hosts. */
        void SetClearColor(const Vec4& color) { clear_color_ = color; }
        const Vec4& GetClearColor() const { return clear_color_; }
        /** Sets/queries quality controls copied into each Gaussian frame snapshot. */
        void SetGaussianSettings(const GaussianRenderSettings& settings) { gaussian_settings_ = settings; }
        const GaussianRenderSettings& GetGaussianSettings() const { return gaussian_settings_; }

        /** Manages scene-level directional, point, spot, and area lights. */
        void ClearDirectionalLights() { directional_lights_.clear(); }
        void AddDirectionalLight(const DirectionalLight& light) { directional_lights_.push_back(light); }
        const std::vector<DirectionalLight>& GetDirectionalLights() const { return directional_lights_; }

        void ClearPointLights() { point_lights_.clear(); }
        void AddPointLight(const PointLight& light) { point_lights_.push_back(light); }
        const std::vector<PointLight>& GetPointLights() const { return point_lights_; }

        void ClearSpotLights() { spot_lights_.clear(); }
        void AddSpotLight(const SpotLight& light) { spot_lights_.push_back(light); }
        const std::vector<SpotLight>& GetSpotLights() const { return spot_lights_; }

        void ClearAreaLights() { area_lights_.clear(); }
        void AddAreaLight(const AreaLight& light) { area_lights_.push_back(light); }
        const std::vector<AreaLight>& GetAreaLights() const { return area_lights_; }

        void ClearLocalLights() {
            point_lights_.clear();
            spot_lights_.clear();
            area_lights_.clear();
        }

        /** Returns or replaces Forward+ local-light culling settings. */
        ForwardPlusConfig& GetForwardPlusConfig() { return forward_plus_; }
        const ForwardPlusConfig& GetForwardPlusConfig() const { return forward_plus_; }
        void SetForwardPlusConfig(const ForwardPlusConfig& config) {
            forward_plus_ = config;
        }

        /** Controls scene-wide frustum culling. */
        void SetFrustumCullingEnabled(bool enabled) {
            frustum_culling_enabled_ = enabled;
        }
        bool IsFrustumCullingEnabled() const {
            return frustum_culling_enabled_;
        }

        /** Sets/gets skybox and image-based-lighting textures. */
        void SetEnvironment(const RenderEnvironment& environment) { environment_ = environment; }
        const RenderEnvironment& GetEnvironment() const { return environment_; }

        /**
         * @brief Sets a custom traversal filter.
         * 
         * The filter determines which nodes should be processed during
         * update and render-frame extraction. Default accepts all nodes.
         * 
         * @param filter Filter function taking a node reference, returning true to include.
         */
        void SetTraversalFilter(std::function<bool(const SceneNode&)> filter) {
            traversal_filter_ = std::move(filter);
        }

    private:
        /**
         * @brief Recursively updates a node and its children.
         * 
         * @param node Node to update.
         * @param delta_time Time elapsed since last frame.
         */
        void UpdateNodeRecursive(SceneNode& node, float delta_time);
        void CollectCameraComponentsRecursive(
            const SceneNode& node, uint32_t render_width,
            uint32_t render_height, float time,
            std::vector<RenderView>* views) const;

        void CollectFrameDataRecursive(
            const SceneNode& node, RenderFrameData* frame_data) const;

        /**
         * @brief Counts nodes recursively.
         * 
         * @param node Starting node.
         * @return size_t Total count including this node and all descendants.
         */
        size_t CountNodesRecursive(const SceneNode& node) const;

        /**
         * @brief Recursively finds a node by name.
         * 
         * @param node Starting node for search.
         * @param name Node name to search for.
         * @return SceneNode* Found node (nullptr if not found).
         */
        SceneNode* FindNodeByNameRecursive(SceneNode& node, const std::string& name);

    private:
        friend class SceneNode;

        struct NodeSlot {
            std::unique_ptr<SceneNode> node;
            uint32_t generation = 1;
        };

        bool OwnsNode(const SceneNode* node) const;
        SceneNode* AllocateNode(const std::string& name);
        void ReleaseNodeSlot(SceneNode* node);
        bool IsRootNode(const SceneNode* node) const;
        void DetachRootNode(SceneNode* node);
        void CollectSubtree(SceneNode* node,
                            std::vector<SceneNode*>* subtree) const;

        std::vector<NodeSlot> nodes_;
        std::vector<uint32_t> free_node_slots_;
        std::vector<SceneNode*> root_nodes_;
        std::function<bool(const SceneNode&)> traversal_filter_;
        FrameParams frame_;
        AmbientLight ambient_;
        FogParams fog_;
        Vec4 clear_color_ = Vec4(0.1f, 0.1f, 0.2f, 1.0f);
        GaussianRenderSettings gaussian_settings_;
        std::vector<DirectionalLight> directional_lights_;
        std::vector<PointLight> point_lights_;
        std::vector<SpotLight> spot_lights_;
        std::vector<AreaLight> area_lights_;
        ForwardPlusConfig forward_plus_;
        bool frustum_culling_enabled_ = true;
        RenderEnvironment environment_;
        std::vector<RenderView> render_views_;
        Camera* active_camera_ = nullptr;
        bool auto_render_view_enabled_ = true;
    };
}
