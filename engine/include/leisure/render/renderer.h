#ifndef LEISURE_RENDER_RENDERER_H
#define LEISURE_RENDER_RENDERER_H

#include <cstdint>
#include <memory>
#include <string>
#include <vector>
#include <glm/glm.hpp>
#include "leisure/core/transform.h"
#include "leisure/rhi/rhi_texture.h"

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
    using TextureHandle = uint32_t;
    using MaterialHandle = uint32_t;
    
    constexpr ShaderHandle INVALID_SHADER = 0xFFFFFFFF;
    constexpr MeshHandle INVALID_MESH = 0xFFFFFFFF;
    constexpr PipelineHandle INVALID_PIPELINE = 0xFFFFFFFF;
    constexpr TextureHandle INVALID_TEXTURE = 0xFFFFFFFF;
    constexpr MaterialHandle INVALID_MATERIAL = 0xFFFFFFFF;

    /**
     * @brief Vertex structure for mesh data.
     */
    struct Vertex {
        glm::vec3 position;
        glm::vec3 color;
        glm::vec2 texcoord;
        glm::vec3 normal;
        glm::vec4 tangent;
    };

    /**
     * @brief Mesh creation data.
     */
    struct MeshData {
        std::vector<Vertex> vertices;
        std::vector<uint32_t> indices;
    };

    /**
     * @brief PBR material parameters.
     */
    struct PBRMaterialParams {
        // ---- Shader push constant portion (72 bytes, must match pbr.frag.slang layout) ----
        glm::vec4 base_color = glm::vec4(1.0f);
        float metallic = 1.0f;
        float roughness = 1.0f;
        float occlusion_strength = 1.0f;
        float emissive_strength = 0.0f;
        float ibl_intensity = 1.0f;
        int32_t use_albedo_texture = 0;
        int32_t use_normal_texture = 0;
        int32_t use_metallic_roughness_texture = 0;
        int32_t use_occlusion_texture = 0;
        int32_t use_emissive_texture = 0;
        int32_t use_ibl = 0;
        glm::vec2 padding = glm::vec2(0.0f);

        // ---- Texture handles (for binding, NOT pushed as constants) ----
        TextureHandle albedo_texture = INVALID_TEXTURE;
        TextureHandle normal_texture = INVALID_TEXTURE;
        TextureHandle metallic_roughness_texture = INVALID_TEXTURE;
        TextureHandle occlusion_texture = INVALID_TEXTURE;
        TextureHandle emissive_texture = INVALID_TEXTURE;
    };

    /**
     * @brief Lighting parameters for PBR rendering.
     *
     * Packed as push constants after the model matrix.
     * Total size: 80 bytes (aligned to 16-byte boundaries).
     */
    struct LightingParams {
        glm::vec3 light_dir = glm::vec3(0.5f, 1.0f, 0.8f);
        float padding1 = 0.0f;
        glm::vec3 light_color = glm::vec3(1.0f, 0.95f, 0.9f);
        float light_intensity = 1.0f;
        glm::vec3 ambient_color = glm::vec3(0.15f, 0.15f, 0.2f);
        float padding3 = 0.0f;
        glm::vec3 camera_pos = glm::vec3(0.0f, 0.0f, 3.0f);
        float padding4 = 0.0f;
        float shininess = 64.0f;
        int32_t use_texture = 1;
        glm::vec2 padding5 = glm::vec2(0.0f);
    };

    static_assert(sizeof(LightingParams) == 80,
                  "LightingParams must be 80 bytes (5 * vec4)");

    /**
     * @brief PBR lighting parameters (larger, for PBR shader).
     *
     * Packed as push constants after model/view-proj matrices.
     */
    struct PBRLightingParams {
        glm::vec3 light_dir = glm::vec3(0.5f, 1.0f, 0.8f);
        float padding1 = 0.0f;
        glm::vec3 light_color = glm::vec3(1.0f, 0.95f, 0.9f);
        float light_intensity = 2.0f;
        glm::vec3 ambient_color = glm::vec3(0.1f, 0.1f, 0.15f);
        float padding3 = 0.0f;
        glm::vec3 camera_pos = glm::vec3(0.0f, 0.0f, 3.0f);
        float padding4 = 0.0f;
    };

    /**
     * @brief Per-frame parameters (view-projection matrix).
     */
    struct FrameParams {
        glm::mat4 view_proj = glm::mat4(1.0f);
    };

    static_assert(sizeof(FrameParams) == 64,
                  "FrameParams must be 64 bytes (one mat4)");

    /**
     * @brief Draw call submission data.
     */
    struct DrawCall {
        PipelineHandle pipeline;
        MeshHandle mesh;
        Transform transform;
        PBRMaterialParams pbr_material;
        TextureHandle texture = INVALID_TEXTURE;
        LightingParams lighting;
        PBRLightingParams pbr_lighting;
        FrameParams frame;
        uint32_t submesh_index = 0;  // For glTF multi-mesh models

        // IBL textures (scene-wide, shared across all nodes)
        TextureHandle ibl_irradiance = INVALID_TEXTURE;
        TextureHandle ibl_prefiltered = INVALID_TEXTURE;
        TextureHandle ibl_brdf_lut = INVALID_TEXTURE;
    };

    /**
     * @brief Abstract interface for renderer management.
     */
    class IRenderer {
    public:
        virtual ~IRenderer() = default;

        virtual bool Initialize(IRHIDevice* device, IRHISwapchain* swapchain) = 0;
        virtual bool RenderFrame(IRHICommandBuffer* command_buffer, uint32_t image_index, uint32_t frame_index) = 0;
        virtual void FlushDrawCalls(IRHICommandBuffer* command_buffer, uint32_t image_index) = 0;
        virtual void ResetDescriptorPool(uint32_t frame_index) = 0;
        virtual void WaitIdle() = 0;
        virtual void Cleanup() = 0;

    protected:
        IRenderer() = default;

    public:
        // ========== Resource Management ==========

        virtual ShaderHandle LoadShader(const std::string& file_path, const std::string& entry_point) = 0;
        virtual MeshHandle CreateMesh(const MeshData& mesh_data) = 0;
        virtual PipelineHandle CreateGraphicsPipeline(ShaderHandle vertex_shader, ShaderHandle fragment_shader) = 0;
        virtual void SubmitDraw(const DrawCall& draw_call) = 0;
        virtual void DestroyShader(ShaderHandle shader) = 0;
        virtual void DestroyMesh(MeshHandle mesh) = 0;
        virtual void DestroyPipeline(PipelineHandle pipeline) = 0;
        virtual TextureHandle RegisterTexture(IRHITexture* texture, IRHISampler* sampler) = 0;
        virtual void DestroyTexture(TextureHandle texture) = 0;

        /**
         * @brief Creates a PBR graphics pipeline with multiple texture descriptor sets.
         */
        virtual PipelineHandle CreatePBRPipeline(ShaderHandle vertex_shader, ShaderHandle fragment_shader) = 0;
    };
}

#endif
