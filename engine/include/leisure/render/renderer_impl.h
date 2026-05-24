#pragma once

#include "leisure/render/renderer.h"
#include "leisure/rhi/rhi_buffer.h"
#include "leisure/rhi/rhi_shader.h"
#include "leisure/rhi/rhi_pipeline.h"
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
     * 
     * This renderer is platform-independent and works with any RHI backend
     * (Vulkan, Metal, D3D12) through abstract RHI interfaces.
     */
    class Renderer : public IRenderer {
    public:
        /**
         * @brief Constructs a Renderer object.
         */
        Renderer();

        /**
         * @brief Destroys the Renderer object.
         */
        ~Renderer() override;

        /**
         * @brief Initializes the renderer with device and swapchain.
         * 
         * @param device RHI device for resource creation.
         * @param swapchain Swapchain for presentation targets.
         * @return true if initialization succeeds.
         */
        bool Initialize(IRHIDevice* device, IRHISwapchain* swapchain) override;

        /**
         * @brief Renders a frame to the specified image.
         * 
         * @param command_buffer Command buffer to record rendering commands.
         * @param image_index Swapchain image index to render to.
         * @return true if rendering succeeds.
         */
        bool RenderFrame(IRHICommandBuffer* command_buffer, uint32_t image_index) override;

        /**
         * @brief Flushes pending draw calls submitted after RenderFrame.
         */
        void FlushDrawCalls(IRHICommandBuffer* command_buffer, uint32_t image_index) override;

        /**
         * @brief Waits for all GPU operations to complete.
         */
        void WaitIdle() override;

        /**
         * @brief Cleans up all renderer resources.
         */
        void Cleanup() override;

        // ========== Resource Management (IRenderer interface) ==========

        ShaderHandle LoadShader(const std::string& file_path, const std::string& entry_point) override;
        MeshHandle CreateMesh(const MeshData& mesh_data) override;
        PipelineHandle CreateGraphicsPipeline(ShaderHandle vertex_shader, ShaderHandle fragment_shader) override;
        void SubmitDraw(const DrawCall& draw_call) override;
        void DestroyShader(ShaderHandle shader) override;
        void DestroyMesh(MeshHandle mesh) override;
        void DestroyPipeline(PipelineHandle pipeline) override;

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
        };

    private:
        /**
         * @brief Creates default vertex layout for standard Vertex structure.
         */
        void CreateDefaultVertexLayout(RHIVertexBinding& binding, std::vector<RHIVertexAttribute>& attributes);

        /**
         * @brief Executes a single draw call.
         */
        void ExecuteDrawCall(IRHICommandBuffer* command_buffer, const DrawCall& draw_call);

    private:
        IRHIDevice* device_ = nullptr;
        IRHISwapchain* swapchain_ = nullptr;
        
        // Resource management
        std::unordered_map<ShaderHandle, ShaderResource> shaders_;
        std::unordered_map<MeshHandle, MeshResource> meshes_;
        std::unordered_map<PipelineHandle, PipelineResource> pipelines_;
        
        // Handle generation
        ShaderHandle next_shader_id_ = 1;
        MeshHandle next_mesh_id_ = 1;
        PipelineHandle next_pipeline_id_ = 1;
        
        // Pending draw calls
        std::vector<DrawCall> pending_draws_;
        
        // Default vertex layout cache
        RHIVertexBinding default_vertex_binding_;
        std::vector<RHIVertexAttribute> default_vertex_attributes_;
        bool default_layout_initialized_ = false;
    };
}
