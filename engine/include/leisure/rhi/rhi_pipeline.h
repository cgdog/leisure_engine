#pragma once

#include <memory>
#include <cstdint>
#include <vector>
#include "leisure/rhi/rhi_descriptor.h"

namespace leisure {
    class IRHIDevice;
    class IRHIShader;

    enum class RHIPipelineBindPoint : uint32_t {
        Graphics,
        Compute,
    };

    /**
     * @brief Vertex input attribute description.
     */
    struct RHIVertexAttribute {
        uint32_t location = 0;      // Shader input location
        uint32_t binding = 0;       // Vertex buffer binding
        uint32_t offset = 0;        // Offset in bytes
        uint32_t format = 0;        // Format (backend-specific, e.g., VkFormat)
    };

    /**
     * @brief Vertex input binding description.
     */
    struct RHIVertexBinding {
        uint32_t binding = 0;       // Binding index
        uint32_t stride = 0;        // Stride in bytes
        uint32_t input_rate = 0;    // 0 = per-vertex, 1 = per-instance
    };

    enum class RHIDepthCompareOp : uint32_t {
        Never = 0,
        Less = 1,
        Equal = 2,
        LessOrEqual = 3,
        Greater = 4,
        NotEqual = 5,
        GreaterOrEqual = 6,
        Always = 7,
    };

    enum class RHIBlendFactor : uint32_t {
        Zero,
        One,
        SourceColor,
        OneMinusSourceColor,
        DestinationColor,
        OneMinusDestinationColor,
        SourceAlpha,
        OneMinusSourceAlpha,
        DestinationAlpha,
        OneMinusDestinationAlpha,
    };

    enum class RHIBlendOp : uint32_t {
        Add,
        Subtract,
        ReverseSubtract,
        Min,
        Max,
    };

    /**
     * @brief Pipeline creation description.
     */
    struct RHIPipelineDesc {
        IRHIShader* vertex_shader = nullptr;
        IRHIShader* fragment_shader = nullptr;
        IRHIShader* compute_shader = nullptr;
        
        // Vertex input
        std::vector<RHIVertexBinding> vertex_bindings;
        std::vector<RHIVertexAttribute> vertex_attributes;
        
        // Primitive topology (0 = triangle list, backend-specific)
        uint32_t topology = 0;
        
        // Viewport and scissor count
        uint32_t viewport_count = 1;
        uint32_t scissor_count = 1;
        
        // Rasterization state
        uint32_t polygon_mode = 0;  // 0 = fill, backend-specific
        float line_width = 1.0f;
        uint32_t cull_mode = 0;     // 0 = back, backend-specific
        uint32_t front_face = 0;    // 0 = clockwise, backend-specific
        
        // Color blend
        uint32_t color_write_mask = 0xF;  // RGBA all bits
        bool blend_enable = false;
        RHIBlendFactor source_color_blend_factor = RHIBlendFactor::SourceAlpha;
        RHIBlendFactor destination_color_blend_factor =
            RHIBlendFactor::OneMinusSourceAlpha;
        RHIBlendOp color_blend_op = RHIBlendOp::Add;
        RHIBlendFactor source_alpha_blend_factor = RHIBlendFactor::One;
        RHIBlendFactor destination_alpha_blend_factor =
            RHIBlendFactor::OneMinusSourceAlpha;
        RHIBlendOp alpha_blend_op = RHIBlendOp::Add;
        
        // Dynamic states (bitmask: bit 0 = viewport, bit 1 = scissor)
        uint32_t dynamic_states = 0x3;    // Enable viewport and scissor by default
        
        // Push constant size (0 = no push constants)
        uint32_t push_constant_size = 0;
        uint32_t push_constant_stage_flags = 0;
        uint32_t vertex_push_constant_binding = 0;
        uint32_t fragment_push_constant_binding = 0;
        uint32_t compute_push_constant_binding = 0;
        
        // Render pass attachment format (backend-specific)
        uint32_t color_attachment_format = 0;
        uint32_t color_attachment_count = 1;
        uint32_t depth_attachment_format = 0;

        bool depth_test_enable = true;
        bool depth_write_enable = true;
        RHIDepthCompareOp depth_compare_op = RHIDepthCompareOp::Less;

        // Descriptor set layout bindings
        std::vector<RHIDescriptorSetLayoutBinding> descriptor_bindings;
    };

    /**
     * @brief Abstract interface for RHI graphics pipeline.
     * 
     * Provides a backend-independent abstraction for graphics pipelines,
     * including shader stages, vertex input layout, and render state.
     */
    class IRHIPipeline {
    public:
        /**
         * @brief Virtual destructor.
         */
        virtual ~IRHIPipeline() = default;

        /**
         * @brief Gets the native pipeline handle.
         */
        virtual void* GetNativeHandle() const = 0;

        /**
         * @brief Gets the native pipeline layout handle (backend-specific).
         * 
         * @return void* Native pipeline layout handle (VkPipelineLayout for Vulkan).
         */
        virtual void* GetNativePipelineLayout() const = 0;

        /**
         * @brief Gets the native descriptor set layout handle (backend-specific).
         *
         * @return void* Native descriptor set layout handle (VkDescriptorSetLayout for Vulkan).
         */
        virtual void* GetNativeDescriptorSetLayout() const = 0;

        /**
         * @brief Gets the native descriptor set layout handle for a set index.
         */
        virtual void* GetNativeDescriptorSetLayout(uint32_t set_index) const = 0;

        virtual RHIPipelineBindPoint GetBindPoint() const = 0;

    protected:
        IRHIPipeline() = default;
    };

    /**
     * @brief Factory function to create a backend-specific graphics pipeline.
     * 
     * @param device RHI device for resource creation.
     * @param desc Pipeline creation description.
     * @return std::unique_ptr<IRHIPipeline> Backend-specific pipeline implementation.
     */
    std::unique_ptr<IRHIPipeline> CreateRHIPipeline(IRHIDevice* device, const RHIPipelineDesc& desc);
}
