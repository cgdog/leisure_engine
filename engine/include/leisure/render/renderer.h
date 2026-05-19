#ifndef LEISURE_RENDER_RENDERER_H
#define LEISURE_RENDER_RENDERER_H

#include <cstdint>
#include <memory>
#include <string>
#include <vector>
#include <glm/glm.hpp>
#include "leisure/core/transform.h"

namespace leisure {
    class IRHIDevice;
    class IRHISwapchain;
    class IRHICommandBuffer;

    /**
     * @brief Opaque handle types for renderer resources.
     */
    using ShaderHandle = uint32_t;
    using MeshHandle = uint32_t;
    using PipelineHandle = uint32_t;
    using MaterialHandle = uint32_t;
    
    constexpr ShaderHandle INVALID_SHADER = 0xFFFFFFFF;
    constexpr MeshHandle INVALID_MESH = 0xFFFFFFFF;
    constexpr PipelineHandle INVALID_PIPELINE = 0xFFFFFFFF;
    constexpr MaterialHandle INVALID_MATERIAL = 0xFFFFFFFF;

    /**
     * @brief Vertex structure for mesh data.
     */
    struct Vertex {
        glm::vec3 position;
        glm::vec3 color;
        glm::vec2 texcoord;
        glm::vec3 normal;
    };

    /**
     * @brief Mesh creation data.
     */
    struct MeshData {
        std::vector<Vertex> vertices;
        std::vector<uint32_t> indices;
    };

    /**
     * @brief Material parameters for PBR rendering.
     */
    struct MaterialParams {
        glm::vec4 base_color = glm::vec4(1.0f);
        float metallic = 0.0f;
        float roughness = 0.5f;
        float ao = 1.0f;
    };

    /**
     * @brief Draw call submission data.
     */
    struct DrawCall {
        PipelineHandle pipeline;
        MeshHandle mesh;
        Transform transform;
        MaterialParams material;
    };

    /**
     * @brief Abstract interface for renderer management.
     * 
     * Provides a backend-independent abstraction for:
     * - Graphics pipeline creation and management
     * - Render pass/framebuffer setup
     * - Descriptor set management
     * - Drawing commands orchestration
     */
    class IRenderer {
    public:
        /**
         * @brief Virtual destructor.
         */
        virtual ~IRenderer() = default;

        /**
         * @brief Initializes the renderer with device and swapchain.
         * 
         * @param device RHI device for resource creation.
         * @param swapchain Swapchain for presentation targets.
         * @return true if initialization succeeds.
         */
        virtual bool Initialize(IRHIDevice* device, IRHISwapchain* swapchain) = 0;

        /**
         * @brief Renders a frame to the specified image.
         * 
         * This method processes all pending draw calls and submits them to the GPU.
         * Application code should call SubmitDraw() before RenderFrame() to queue draws.
         * 
         * @param command_buffer Command buffer to record rendering commands.
         * @param image_index Swapchain image index to render to.
         * @return true if rendering succeeds.
         */
        virtual bool RenderFrame(IRHICommandBuffer* command_buffer, uint32_t image_index) = 0;

        /**
         * @brief Flushes pending draw calls submitted after RenderFrame.
         * 
         * This method allows application to submit additional draw calls
         * during the render callback, which will be processed immediately.
         * 
         * @param command_buffer Command buffer to record rendering commands.
         * @param image_index Swapchain image index to render to.
         */
        virtual void FlushDrawCalls(IRHICommandBuffer* command_buffer, uint32_t image_index) = 0;

        /**
         * @brief Waits for all GPU operations to complete.
         */
        virtual void WaitIdle() = 0;

        /**
         * @brief Cleans up all renderer resources.
         */
        virtual void Cleanup() = 0;

    protected:
        IRenderer() = default;

    public:
        // ========== Resource Management ==========

        /**
         * @brief Loads and compiles a shader from file.
         * 
         * @param file_path Path to shader source file (.slang).
         * @param entry_point Entry point function name (e.g., "main").
         * @return ShaderHandle handle to the compiled shader, or INVALID_SHADER on failure.
         */
        virtual ShaderHandle LoadShader(const std::string& file_path, const std::string& entry_point) = 0;

        /**
         * @brief Creates a mesh from vertex and index data.
         * 
         * @param mesh_data Vertex and index buffers.
         * @return MeshHandle handle to the created mesh, or INVALID_MESH on failure.
         */
        virtual MeshHandle CreateMesh(const MeshData& mesh_data) = 0;

        /**
         * @brief Creates a graphics pipeline.
         * 
         * @param vertex_shader Handle to vertex shader.
         * @param fragment_shader Handle to fragment shader.
         * @return PipelineHandle handle to the created pipeline, or INVALID_PIPELINE on failure.
         */
        virtual PipelineHandle CreateGraphicsPipeline(ShaderHandle vertex_shader, ShaderHandle fragment_shader) = 0;

        /**
         * @brief Submits a draw call for rendering in the next frame.
         * 
         * Draw calls are queued and processed during RenderFrame().
         * 
         * @param draw_call Draw call description (pipeline, mesh, transform, material).
         */
        virtual void SubmitDraw(const DrawCall& draw_call) = 0;

        /**
         * @brief Destroys a shader resource.
         * 
         * @param shader Handle to shader to destroy.
         */
        virtual void DestroyShader(ShaderHandle shader) = 0;

        /**
         * @brief Destroys a mesh resource.
         * 
         * @param mesh Handle to mesh to destroy.
         */
        virtual void DestroyMesh(MeshHandle mesh) = 0;

        /**
         * @brief Destroys a pipeline resource.
         * 
         * @param pipeline Handle to pipeline to destroy.
         */
        virtual void DestroyPipeline(PipelineHandle pipeline) = 0;

    };
}

#endif
