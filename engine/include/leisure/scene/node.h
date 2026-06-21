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
     */
    class SceneNode {
    public:
        explicit SceneNode(const std::string& name = "");
        ~SceneNode();

        const std::string& GetName() const { return name_; }
        void SetName(const std::string& name) { name_ = name; }

        Transform& GetTransform() { return transform_; }
        const Transform& GetTransform() const { return transform_; }

        void SetMesh(MeshHandle mesh) { mesh_ = mesh; }
        MeshHandle GetMesh() const { return mesh_; }

        void SetPipeline(PipelineHandle pipeline) { pipeline_ = pipeline; }
        PipelineHandle GetPipeline() const { return pipeline_; }

        void SetTexture(TextureHandle texture) { texture_ = texture; }
        TextureHandle GetTexture() const { return texture_; }

        void SetLighting(const LightingParams& lighting) { lighting_ = lighting; }
        const LightingParams& GetLighting() const { return lighting_; }

        void SetPBRLighting(const PBRLightingParams& lighting) { pbr_lighting_ = lighting; }
        const PBRLightingParams& GetPBRLighting() const { return pbr_lighting_; }

        void SetPBRMaterial(const PBRMaterialParams& material) { pbr_material_ = material; }
        const PBRMaterialParams& GetPBRMaterial() const { return pbr_material_; }

        void SetFrameParams(const FrameParams& frame) { frame_ = frame; }
        const FrameParams& GetFrameParams() const { return frame_; }

        void SetVisible(bool visible) { visible_ = visible; }
        bool IsVisible() const { return visible_; }

        void SetUpdateCallback(std::function<void(float delta_time)> callback) {
            update_callback_ = std::move(callback);
        }

        void SetSubmeshIndex(uint32_t index) { submesh_index_ = index; }
        uint32_t GetSubmeshIndex() const { return submesh_index_; }

        void SetIBLIrradiance(TextureHandle handle) { ibl_irradiance_ = handle; }
        void SetIBLPrefiltered(TextureHandle handle) { ibl_prefiltered_ = handle; }
        void SetIBLBRDFLUT(TextureHandle handle) { ibl_brdf_lut_ = handle; }

        void Update(float delta_time);
        DrawCall CreateDrawCall() const;

        void AddChild(std::shared_ptr<SceneNode> child);
        void RemoveChild(SceneNode* child);
        const std::vector<std::shared_ptr<SceneNode>>& GetChildren() const { return children_; }
        SceneNode* GetParent() const { return parent_; }
        bool IsRoot() const { return parent_ == nullptr; }

    private:
        std::string name_;
        Transform transform_;
        
        // Rendering data
        MeshHandle mesh_ = INVALID_MESH;
        PipelineHandle pipeline_ = INVALID_PIPELINE;
        TextureHandle texture_ = INVALID_TEXTURE;
        PBRMaterialParams pbr_material_;
        LightingParams lighting_;
        PBRLightingParams pbr_lighting_;
        FrameParams frame_;
        bool visible_ = true;
        uint32_t submesh_index_ = 0;

        // IBL textures
        TextureHandle ibl_irradiance_ = INVALID_TEXTURE;
        TextureHandle ibl_prefiltered_ = INVALID_TEXTURE;
        TextureHandle ibl_brdf_lut_ = INVALID_TEXTURE;
        
        // Update logic
        std::function<void(float delta_time)> update_callback_;
        
        // Hierarchy
        SceneNode* parent_ = nullptr;
        std::vector<std::shared_ptr<SceneNode>> children_;
    };
}
