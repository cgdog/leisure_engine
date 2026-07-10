#pragma once

#include <memory>
#include <cstdint>
#include <vector>
#include "leisure/rhi/rhi_constants.h"
#include "leisure/rhi/rhi_descriptor.h"

namespace leisure {
    class IRHIDevice;
    class IRHIShader;

    /** Command encoder domain targeted by an RHI pipeline. */
    enum class RHIPipelineBindPoint : uint32_t {
        Graphics,
        Compute,
    };

    /**
     * @brief Vertex input attribute description.
     */
    struct RHIVertexAttribute {
        /** Shader input location. */
        uint32_t location = 0;
        /** Source vertex-buffer binding. */
        uint32_t binding = 0;
        /** Byte offset within one element. */
        uint32_t offset = 0;
        /** Attribute storage format. */
        RHIFormat format = RHIFormat::Undefined;

        bool operator==(const RHIVertexAttribute&) const = default;
    };

    /**
     * @brief Vertex input binding description.
     */
    struct RHIVertexBinding {
        /** Vertex-buffer binding index. */
        uint32_t binding = 0;
        /** Element stride in bytes. */
        uint32_t stride = 0;
        /** Zero for per-vertex, one for per-instance input. */
        uint32_t input_rate = 0;

        bool operator==(const RHIVertexBinding&) const = default;
    };

    /** Backend-independent depth comparison operation. */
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

    /** Backend-independent blend factor. */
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

    /** Backend-independent blend arithmetic operation. */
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
        /** Graphics stages or compute stage; mutually exclusive domains. */
        IRHIShader* vertex_shader = nullptr;
        IRHIShader* fragment_shader = nullptr;
        IRHIShader* compute_shader = nullptr;
        
        /** Vertex input bindings and shader attributes. */
        std::vector<RHIVertexBinding> vertex_bindings;
        std::vector<RHIVertexAttribute> vertex_attributes;
        
        /** Primitive topology encoded with RHI constants. */
        uint32_t topology = 0;
        
        // Viewport and scissor count
        uint32_t viewport_count = 1;
        uint32_t scissor_count = 1;
        
        /** Rasterization fill, line, culling, and winding state. */
        uint32_t polygon_mode = 0;  // 0 = fill, backend-specific
        float line_width = 1.0f;
        uint32_t cull_mode = 0;     // 0 = back, backend-specific
        uint32_t front_face = 0;    // 0 = clockwise, backend-specific
        
        /** Color write mask and independent color/alpha blending. */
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
        
        /** Push-constant size, visibility, and backend binding indices. */
        uint32_t push_constant_size = 0;
        uint32_t push_constant_stage_flags = 0;
        uint32_t vertex_push_constant_binding = 0;
        uint32_t fragment_push_constant_binding = 0;
        uint32_t compute_push_constant_binding = 0;
        
        /** Compatible color/depth formats and color attachment count. */
        RHIFormat color_attachment_format = RHIFormat::Undefined;
        uint32_t color_attachment_count = 1;
        RHIFormat depth_attachment_format = RHIFormat::Undefined;
        /** Rasterization sample count; currently render targets use one sample. */
        uint32_t sample_count = 1;
        /** Renderer-defined backend compatibility feature bits. */
        uint64_t backend_compatibility_bits = 0;

        /** Depth test/write and comparison state. */
        bool depth_test_enable = true;
        bool depth_write_enable = true;
        RHIDepthCompareOp depth_compare_op = RHIDepthCompareOp::Less;

        /** Descriptor bindings required by all shader stages. */
        std::vector<RHIBindGroupLayoutBinding> bind_group_bindings;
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
         * @brief Returns whether the backend pipeline was created successfully.
         */
        virtual bool IsValid() const = 0;

        /** Returns whether commands bind this pipeline for graphics or compute. */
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
