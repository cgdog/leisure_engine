#pragma once

#include "leisure/render/renderer.h"
#include <memory>
#include <vector>

namespace leisure {
    class IRHIDevice;
    class IRHISwapchain;
    class IRHICommandBuffer;

    /**
     * @brief Vulkan-based renderer implementation.
     * 
     * Implements IRenderer interface using Vulkan API with Dynamic Rendering.
     * Manages graphics pipelines, descriptor sets, and render operations.
     */
    class VulkanRenderer : public IRenderer {
    public:
        /**
         * @brief Constructs a VulkanRenderer object.
         */
        VulkanRenderer();

        /**
         * @brief Destroys the VulkanRenderer object.
         */
        ~VulkanRenderer() override;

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
        class Impl;
        std::unique_ptr<Impl> impl_;
    };
}
