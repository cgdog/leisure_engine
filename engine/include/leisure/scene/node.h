#pragma once

#include "leisure/core/transform.h"
#include "leisure/render/renderer.h"
#include <string>
#include <vector>
#include <memory>
#include <functional>

namespace leisure {
    /**
     * @brief Scene node representing an entity in the scene hierarchy.
     * 
     * A SceneNode combines a Transform component with rendering data (mesh, material, etc.)
     * and optional user-defined update logic. It forms a tree structure for spatial organization.
     */
    class SceneNode {
    public:
        /**
         * @brief Constructs a SceneNode with optional name.
         * 
         * @param name Node name for identification (default: empty).
         */
        explicit SceneNode(const std::string& name = "");

        /**
         * @brief Destroys the SceneNode.
         */
        ~SceneNode();

        /**
         * @brief Gets the node name.
         * 
         * @return const std::string& Node name.
         */
        const std::string& GetName() const { return name_; }

        /**
         * @brief Sets the node name.
         * 
         * @param name New node name.
         */
        void SetName(const std::string& name) { name_ = name; }

        /**
         * @brief Gets the transform component.
         * 
         * @return Transform& Reference to the transform.
         */
        Transform& GetTransform() { return transform_; }

        /**
         * @brief Gets the transform component (const version).
         * 
         * @return const Transform& Const reference to the transform.
         */
        const Transform& GetTransform() const { return transform_; }

        /**
         * @brief Sets the mesh handle for rendering.
         * 
         * @param mesh Mesh handle from renderer.
         */
        void SetMesh(MeshHandle mesh) { mesh_ = mesh; }

        /**
         * @brief Gets the mesh handle.
         * 
         * @return MeshHandle Current mesh handle.
         */
        MeshHandle GetMesh() const { return mesh_; }

        /**
         * @brief Sets the pipeline handle for rendering.
         * 
         * @param pipeline Pipeline handle from renderer.
         */
        void SetPipeline(PipelineHandle pipeline) { pipeline_ = pipeline; }

        /**
         * @brief Gets the pipeline handle.
         * 
         * @return PipelineHandle Current pipeline handle.
         */
        PipelineHandle GetPipeline() const { return pipeline_; }

        /**
         * @brief Sets the material parameters.
         * 
         * @param material Material parameters for rendering.
         */
        void SetMaterial(const MaterialParams& material) { material_ = material; }

        /**
         * @brief Gets the material parameters.
         * 
         * @return const MaterialParams& Current material parameters.
         */
        const MaterialParams& GetMaterial() const { return material_; }

        /**
         * @brief Sets whether this node is visible.
         * 
         * @param visible Visibility flag.
         */
        void SetVisible(bool visible) { visible_ = visible; }

        /**
         * @brief Gets visibility status.
         * 
         * @return true if node is visible, false otherwise.
         */
        bool IsVisible() const { return visible_; }

        /**
         * @brief Sets a custom update callback.
         * 
         * The callback is called every frame before rendering, allowing
         * per-node animation or logic updates.
         * 
         * @param callback Update function taking delta_time as parameter.
         */
        void SetUpdateCallback(std::function<void(float delta_time)> callback) {
            update_callback_ = std::move(callback);
        }

        /**
         * @brief Updates the node (calls custom update callback if set).
         * 
         * @param delta_time Time elapsed since last frame in seconds.
         */
        void Update(float delta_time);

        /**
         * @brief Creates a DrawCall from this node's data.
         * 
         * @return DrawCall Draw call ready for submission to renderer.
         */
        DrawCall CreateDrawCall() const;

        /**
         * @brief Adds a child node.
         * 
         * @param child Shared pointer to child node.
         */
        void AddChild(std::shared_ptr<SceneNode> child);

        /**
         * @brief Removes a child node.
         * 
         * @param child Pointer to child node to remove.
         */
        void RemoveChild(SceneNode* child);

        /**
         * @brief Gets all children.
         * 
         * @return const std::vector<std::shared_ptr<SceneNode>>& Children list.
         */
        const std::vector<std::shared_ptr<SceneNode>>& GetChildren() const { return children_; }

        /**
         * @brief Gets the parent node.
         * 
         * @return SceneNode* Parent node (nullptr if root).
         */
        SceneNode* GetParent() const { return parent_; }

        /**
         * @brief Checks if this node is a root node (no parent).
         * 
         * @return true if root node, false otherwise.
         */
        bool IsRoot() const { return parent_ == nullptr; }

    private:
        std::string name_;
        Transform transform_;
        
        // Rendering data
        MeshHandle mesh_ = INVALID_MESH;
        PipelineHandle pipeline_ = INVALID_PIPELINE;
        MaterialParams material_;
        bool visible_ = true;
        
        // Update logic
        std::function<void(float delta_time)> update_callback_;
        
        // Hierarchy
        SceneNode* parent_ = nullptr;
        std::vector<std::shared_ptr<SceneNode>> children_;
    };
}
