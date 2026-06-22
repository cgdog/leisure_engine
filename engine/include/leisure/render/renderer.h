#ifndef LEISURE_RENDER_RENDERER_H
#define LEISURE_RENDER_RENDERER_H

#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <unordered_map>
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

    enum class ShaderPropertyType : uint8_t {
        Float,
        Int,
        Vector2,
        Vector3,
        Vector4,
        Matrix4,
        Unknown
    };

    struct ShaderProperty {
        std::string name;
        ShaderPropertyType type = ShaderPropertyType::Unknown;
        uint32_t offset = 0;
        uint32_t size = 0;
    };

    struct ShaderTextureBinding {
        std::string name;
        uint32_t binding = 0;
        uint32_t set = 0;
    };

    struct ShaderLayout {
        std::vector<ShaderProperty> push_constant_properties;
        std::vector<ShaderTextureBinding> texture_bindings;
        uint32_t push_constant_size = 0;
    };

    struct MaterialValue {
        ShaderPropertyType type = ShaderPropertyType::Unknown;
        std::vector<uint8_t> data;
    };

    class MaterialParameters {
    public:
        void SetFloat(const std::string& name, float value) {
            SetValue(name, ShaderPropertyType::Float, &value, sizeof(value));
        }

        void SetInt(const std::string& name, int32_t value) {
            SetValue(name, ShaderPropertyType::Int, &value, sizeof(value));
        }

        void SetVector2(const std::string& name, const glm::vec2& value) {
            SetValue(name, ShaderPropertyType::Vector2, &value, sizeof(value));
        }

        void SetVector3(const std::string& name, const glm::vec3& value) {
            SetValue(name, ShaderPropertyType::Vector3, &value, sizeof(value));
        }

        void SetVector4(const std::string& name, const glm::vec4& value) {
            SetValue(name, ShaderPropertyType::Vector4, &value, sizeof(value));
        }

        void SetVector(const std::string& name, const glm::vec4& value) {
            SetVector4(name, value);
        }

        void SetMatrix4(const std::string& name, const glm::mat4& value) {
            SetValue(name, ShaderPropertyType::Matrix4, &value, sizeof(value));
        }

        void SetTexture(const std::string& name, TextureHandle texture) {
            textures_[name] = texture;
        }

        const MaterialValue* GetValue(const std::string& name) const {
            auto it = values_.find(name);
            return it == values_.end() ? nullptr : &it->second;
        }

        TextureHandle GetTexture(const std::string& name) const {
            auto it = textures_.find(name);
            return it == textures_.end() ? INVALID_TEXTURE : it->second;
        }

        const std::unordered_map<std::string, MaterialValue>& GetValues() const { return values_; }
        const std::unordered_map<std::string, TextureHandle>& GetTextures() const { return textures_; }

    private:
        void SetValue(const std::string& name, ShaderPropertyType type, const void* data, size_t size) {
            MaterialValue value;
            value.type = type;
            value.data.resize(size);
            std::memcpy(value.data.data(), data, size);
            values_[name] = std::move(value);
        }

        std::unordered_map<std::string, MaterialValue> values_;
        std::unordered_map<std::string, TextureHandle> textures_;
    };

    /**
     * @brief Lighting parameters used by legacy example helpers.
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
        MaterialParameters material;
        FrameParams frame;
        uint32_t submesh_index = 0;  // For glTF multi-mesh models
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

    };
}

#endif
