#pragma once

#include "leisure/render/renderer.h"
#include "leisure/rhi/rhi_buffer.h"
#include "leisure/rhi/rhi_shader.h"
#include "leisure/rhi/rhi_pipeline.h"
#include "leisure/rhi/rhi_texture.h"
#include "leisure/rhi/rhi_descriptor.h"
#include "leisure/rhi/rhi_vertex_layout.h"
#include "leisure/rhi/rhi_constants.h"
#include <unordered_map>
#include <vector>
#include <memory>
#include <string>

namespace leisure {
    class IRHICommandBuffer;

    /**
     * @brief Generic renderer implementation using RHI interfaces.
     */
    class Renderer : public IRenderer {
    public:
        Renderer();
        ~Renderer() override;

        bool Initialize(IRHIDevice* device, IRHISwapchain* swapchain) override;
        bool RenderFrame(IRHICommandBuffer* command_buffer, uint32_t image_index, uint32_t frame_index) override;
        void FlushDrawCalls(IRHICommandBuffer* command_buffer, uint32_t image_index) override;
        void ResetDescriptorPool(uint32_t frame_index) override;
        void WaitIdle() override;
        void Cleanup() override;

        // ========== Resource Management (IRenderer interface) ==========

        ShaderHandle LoadShader(const std::string& file_path, const std::string& entry_point) override;
        MeshHandle CreateMesh(const MeshData& mesh_data) override;
        PipelineHandle CreateGraphicsPipeline(ShaderHandle vertex_shader, ShaderHandle fragment_shader) override;
        PipelineHandle CreatePBRPipeline(ShaderHandle vertex_shader, ShaderHandle fragment_shader) override;
        void SubmitDraw(const DrawCall& draw_call) override;
        void DestroyShader(ShaderHandle shader) override;
        void DestroyMesh(MeshHandle mesh) override;
        void DestroyPipeline(PipelineHandle pipeline) override;
        TextureHandle RegisterTexture(IRHITexture* texture, IRHISampler* sampler) override;
        void DestroyTexture(TextureHandle texture) override;

    private:
        // Internal resource structures
        struct ShaderResource {
            std::unique_ptr<IRHIShader> shader;
            std::string source_path;
            std::string entry_point;
        };

        struct MeshResource {
            std::unique_ptr<IRHIBuffer> vertex_buffer;
            std::unique_ptr<IRHIBuffer> index_buffer;
            uint32_t vertex_count = 0;
            uint32_t index_count = 0;
        };

        struct PipelineResource {
            std::unique_ptr<IRHIPipeline> pipeline;
            ShaderHandle vertex_shader;
            ShaderHandle fragment_shader;
            bool is_pbr = false;
        };

        struct TextureResource {
            IRHITexture* rhi_texture = nullptr;
            IRHISampler* rhi_sampler = nullptr;
            // Cache descriptor sets per pipeline layout
            std::unordered_map<void*, void*> descriptor_sets;
        };

    private:
        void CreateDefaultVertexLayout(RHIVertexBinding& binding, std::vector<RHIVertexAttribute>& attributes);
        void ExecuteDrawCall(IRHICommandBuffer* command_buffer, const DrawCall& draw_call);
        void* CreateDescriptorSetForTexture(IRHITexture* texture, IRHISampler* sampler, void* descriptor_set_layout);

        // PBR-specific: bind multiple textures
        void BindPBRTextures(IRHICommandBuffer* command_buffer, const DrawCall& draw_call,
                             const PipelineResource& pipeline_resource);

    private:
        IRHIDevice* device_ = nullptr;
        IRHISwapchain* swapchain_ = nullptr;

        // Resource management
        std::unordered_map<ShaderHandle, ShaderResource> shaders_;
        std::unordered_map<MeshHandle, MeshResource> meshes_;
        std::unordered_map<PipelineHandle, PipelineResource> pipelines_;
        std::unordered_map<TextureHandle, TextureResource> textures_;

        // RHI-level descriptor pool (backend-independent)
        std::unique_ptr<IRHIDescriptorPool> descriptor_pool_;
        std::unique_ptr<IRHIDescriptorSetLayout> descriptor_set_layout_;

        // PBR descriptor set layout (8 combined image sampler bindings)
        std::unique_ptr<IRHIDescriptorSetLayout> pbr_descriptor_set_layout_;

        // Handle generation
        ShaderHandle next_shader_id_ = 1;
        MeshHandle next_mesh_id_ = 1;
        PipelineHandle next_pipeline_id_ = 1;
        TextureHandle next_texture_id_ = 1;

        // Pending draw calls
        std::vector<DrawCall> pending_draws_;

        // Per-frame descriptor set tracking (for deferred freeing)
        // Indexed by frame-in-flight slot; freed when fence for that slot completes.
        std::vector<std::vector<void*>> frame_descriptor_sets_;
        uint32_t current_frame_slot_ = 0;

        // Default vertex layout cache
        RHIVertexBinding default_vertex_binding_;
        std::vector<RHIVertexAttribute> default_vertex_attributes_;
        bool default_layout_initialized_ = false;
    };
}
