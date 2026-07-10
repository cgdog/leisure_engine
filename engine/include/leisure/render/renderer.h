#ifndef LEISURE_RENDER_RENDERER_H
#define LEISURE_RENDER_RENDERER_H

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>
#include <leisure/math/math.h>
#include "leisure/render/frame_data.h"
#include "leisure/render/handles.h"
#include "leisure/render/material.h"
#include "leisure/render/render_graph.h"
#include "leisure/render/render_texture.h"
#include "leisure/render/shader.h"
#include "leisure/rhi/rhi_constants.h"
#include "leisure/rhi/rhi_buffer.h"
#include "leisure/rhi/rhi_pipeline.h"
#include "leisure/rhi/rhi_shader.h"
#include "leisure/rhi/rhi_texture.h"

namespace leisure {
    class ResourceLocator;
    class IRHIDevice;
    class IRHISwapchain;
    class IRHICommandBuffer;
    class PerformanceStats;
    class DeferredRendering;
    class PostProcessing;
    class RenderGraph;

    /**
     * @brief Vertex structure for mesh data.
     */
    struct Vertex {
        /** Object-space position and optional vertex color. */
        Vec3 position;
        Vec3 color;
        /** Texture coordinates, normal, and tangent frame. */
        Vec2 texcoord;
        Vec3 normal;
        Vec4 tangent;
        UVec4 joints = UVec4(0);
        Vec4 weights = Vec4(0.0f);
    };

    /**
     * @brief Mesh creation data.
     */
    /** Indexed/non-indexed range defining one logical submesh. */
    struct MeshSubmeshRange {
        uint32_t first_index = 0;
        uint32_t index_count = 0;
        uint32_t first_vertex = 0;
        uint32_t vertex_count = 0;
        int32_t vertex_offset = 0;
    };

    /** CPU vertex/index data and optional submesh partitions. */
    struct MeshData {
        std::vector<Vertex> vertices;
        std::vector<uint32_t> indices;
        std::vector<MeshSubmeshRange> submeshes;
    };

    /** Fragment depth comparison operation. */
    enum class DepthCompareOp : uint32_t {
        Never = 0,
        Less = 1,
        Equal = 2,
        LessOrEqual = 3,
        Greater = 4,
        NotEqual = 5,
        GreaterOrEqual = 6,
        Always = 7,
    };

    /** Source/destination factor used by color blending. */
    enum class BlendFactor : uint32_t {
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

    /** Arithmetic operation combining scaled source and destination values. */
    enum class BlendOp : uint32_t {
        Add,
        Subtract,
        ReverseSubtract,
        Min,
        Max,
    };

    /** Complete backend-independent graphics pipeline state. */
    struct GraphicsPipelineDesc {
        /** Required vertex and optional fragment shaders. */
        ShaderHandle vertex_shader = INVALID_SHADER;
        ShaderHandle fragment_shader = INVALID_SHADER;

        /** Primitive assembly, rasterization, write-mask, and dynamic state. */
        uint32_t topology = Topology::TriangleList;
        uint32_t polygon_mode = PolygonMode::Fill;
        uint32_t cull_mode = CullMode::Back;
        uint32_t front_face = FrontFace::CounterClockwise;
        uint32_t color_write_mask = ColorComponent::RGBA;
        uint32_t dynamic_states = DynamicState::Viewport | DynamicState::Scissor;
        /** Compatible color/depth attachment formats and MRT count. */
        RHIFormat color_attachment_format = Format::B8G8R8A8_SRGB;
        uint32_t color_attachment_count = 1;
        RHIFormat depth_attachment_format = Format::D32_SFLOAT;
        /** Explicit vertex buffer bindings and attributes. */
        std::vector<RHIVertexBinding> vertex_bindings;
        std::vector<RHIVertexAttribute> vertex_attributes;

        /** Depth test/write and comparison state. */
        bool depth_test_enable = true;
        bool depth_write_enable = true;
        DepthCompareOp depth_compare_op = DepthCompareOp::Less;

        /** Independent color and alpha blending state. */
        bool blend_enable = false;
        BlendFactor source_color_blend_factor = BlendFactor::SourceAlpha;
        BlendFactor destination_color_blend_factor =
            BlendFactor::OneMinusSourceAlpha;
        BlendOp color_blend_op = BlendOp::Add;
        BlendFactor source_alpha_blend_factor = BlendFactor::One;
        BlendFactor destination_alpha_blend_factor =
            BlendFactor::OneMinusSourceAlpha;
        BlendOp alpha_blend_op = BlendOp::Add;
    };

    /** Targets, view, clear/load/store, and culling for one scene pass. */
    struct SceneRenderPassDesc {
        TextureHandle color_target = BACKBUFFER_TEXTURE;
        TextureHandle depth_target = BACKBUFFER_TEXTURE;
        LayerMask layer_mask = kAllLayers;
        // Advanced compatibility path. Prefer SetViewProjection or
        // SetRenderView for application-defined scene passes.
        const FrameParams* frame_override = nullptr;
        RenderView render_view_override;
        bool use_render_view_override = false;
        Vec4 clear_color = Vec4(0.1f, 0.1f, 0.2f, 1.0f);
        RenderGraphAttachmentOps color_attachment_ops;
        RenderGraphAttachmentOps depth_attachment_ops;
        bool render_overlay = false;
        bool frustum_culling = true;

        /** Overrides the pass camera with a complete RenderView. */
        void SetRenderView(const RenderView& view) {
            render_view_override = view;
            use_render_view_override = true;
        }

        /** Overrides the pass camera using a view-projection matrix. */
        void SetViewProjection(
            const Mat4& view_projection,
            const Vec3& camera_position = Vec3(0.0f),
            float time = 0.0f,
            const RenderViewport& viewport = {},
            LayerMask view_layer_mask = kAllLayers) {
            render_view_override.frame.view_proj = view_projection;
            render_view_override.frame.camera_pos = camera_position;
            render_view_override.frame.time = time;
            render_view_override.viewport = viewport;
            render_view_override.layer_mask = view_layer_mask;
            use_render_view_override = true;
        }
    };

    /** Multi-render-target variant of SceneRenderPassDesc. */
    struct MRTSceneRenderPassDesc {
        std::vector<TextureHandle> color_targets;
        TextureHandle depth_target = INVALID_TEXTURE;
        LayerMask layer_mask = kAllLayers;
        // Advanced compatibility path. Prefer SetViewProjection or
        // SetRenderView for application-defined scene passes.
        const FrameParams* frame_override = nullptr;
        RenderView render_view_override;
        bool use_render_view_override = false;
        Vec4 clear_color = Vec4(0.0f);
        RenderGraphAttachmentOps color_attachment_ops;
        RenderGraphAttachmentOps depth_attachment_ops;
        bool frustum_culling = true;

        void SetRenderView(const RenderView& view) {
            render_view_override = view;
            use_render_view_override = true;
        }

        void SetViewProjection(
            const Mat4& view_projection,
            const Vec3& camera_position = Vec3(0.0f),
            float time = 0.0f,
            const RenderViewport& viewport = {},
            LayerMask view_layer_mask = kAllLayers) {
            render_view_override.frame.view_proj = view_projection;
            render_view_override.frame.camera_pos = camera_position;
            render_view_override.frame.time = time;
            render_view_override.viewport = viewport;
            render_view_override.layer_mask = view_layer_mask;
            use_render_view_override = true;
        }
    };

    /** Pipeline, target, material, and attachment behavior for fullscreen draw. */
    struct FullscreenPassDesc {
        PipelineHandle pipeline = INVALID_PIPELINE;
        TextureHandle color_target = BACKBUFFER_TEXTURE;
        MaterialParameters material;
        Vec4 clear_color = Vec4(0.0f);
        RenderGraphAttachmentOps color_attachment_ops;
        bool render_overlay = false;
    };

    /** Layered depth target, dimensions, draws, and parameters for shadow work. */
    struct DepthRenderPassDesc {
        PipelineHandle pipeline = INVALID_PIPELINE;
        IRHITexture* depth_texture = nullptr;
        uint32_t layer = 0;
        uint32_t width = 0;
        uint32_t height = 0;
        const std::vector<DrawCall>* draws = nullptr;
        MaterialParameters pass_parameters;
        bool use_draw_pipelines = false;
        RenderGraphAttachmentOps depth_attachment_ops =
            RenderGraphAttachmentOps::ClearDepthStore(1.0f);
    };

    /** Budgets and reuse tolerances for renderer transient-resource pooling. */
    struct RenderGraphTransientPoolPolicy {
        size_t texture_budget_bytes = size_t{64} * 1024 * 1024;
        size_t buffer_budget_bytes = size_t{16} * 1024 * 1024;
        uint64_t max_idle_releases = 120;
        bool enable_oversized_texture_reuse = false;
        size_t max_texture_reuse_waste_pixels = 0;
        size_t max_buffer_reuse_waste_bytes = size_t{1} * 1024 * 1024;
    };

    /** Current transient pool occupancy and lifetime allocation counters. */
    struct RenderGraphTransientPoolTelemetry {
        RenderGraphTransientPoolPolicy policy;
        size_t free_texture_count = 0;
        size_t free_texture_bytes = 0;
        size_t free_buffer_count = 0;
        size_t free_buffer_bytes = 0;
        size_t in_flight_texture_count = 0;
        size_t in_flight_texture_bytes = 0;
        size_t in_flight_buffer_count = 0;
        size_t in_flight_buffer_bytes = 0;
        uint64_t release_serial = 0;
        uint64_t texture_allocations = 0;
        uint64_t texture_reuses = 0;
        uint64_t texture_oversized_reuses = 0;
        uint64_t texture_sampled_oversized_reuse_rejections = 0;
        uint64_t texture_evictions = 0;
        uint64_t buffer_allocations = 0;
        uint64_t buffer_reuses = 0;
        uint64_t buffer_oversized_reuses = 0;
        uint64_t buffer_evictions = 0;
    };

    /** Worker partitioning and command-recording settings. */
    struct RenderThreadingConfig {
        bool enabled = false;
        uint32_t worker_count = 0;
        uint32_t min_draws_per_job = 128;
        uint32_t max_jobs_per_pass = 64;
        bool record_secondary_command_buffers = false;
    };

    /** Latest worker, fallback, visibility, instancing, queue, and timing data. */
    struct RenderThreadingStats {
        bool requested_enabled = false;
        bool active = false;
        bool fallback = false;
        std::string fallback_reason;
        uint32_t worker_count = 0;
        uint32_t job_count = 0;
        size_t source_draw_count = 0;
        size_t visible_draw_count = 0;
        size_t submitted_draw_count = 0;
        size_t instanced_batch_count = 0;
        size_t instanced_instance_count = 0;
        size_t draw_reduction_count = 0;
        size_t queue_high_watermark = 0;
        double prepare_cpu_time_ms = 0.0;
        double worker_wait_time_ms = 0.0;
        double auto_instancing_cpu_time_ms = 0.0;
    };

    /**
     * @brief Abstract interface for renderer management.
     */
    class IRenderer {
    public:
        /** Callback used to append late graph passes after scene rendering. */
        using LateRenderGraphCallback =
            std::function<void(RenderGraph&, const RenderFrameData&, uint32_t)>;
        using BackbufferOverlayCallback =
            std::function<void(IRHICommandBuffer*)>;

        /** Allows destruction through the renderer interface. */
        virtual ~IRenderer() = default;

        /**
         * Initializes renderer state and logical shader resolution.
         *
         * @param device Active rendering device.
         * @param swapchain Active presentation swapchain.
         * @param resource_locator Locator that must outlive the renderer.
         */
        virtual bool Initialize(IRHIDevice* device, IRHISwapchain* swapchain,
                                const ResourceLocator& resource_locator) = 0;
        /** Records and submits rendering for one extracted frame. */
        virtual bool RenderFrame(IRHICommandBuffer* command_buffer,
                                 uint32_t image_index, uint32_t frame_index,
                                 const RenderFrameData& frame_data,
                                 RenderGraph* graph = nullptr) = 0;
        /** Reclaims per-frame bindings, waits idle, or releases all resources. */
        virtual void ResetBindGroupPool(uint32_t frame_index) = 0;
        virtual void WaitIdle() = 0;
        virtual void Cleanup() = 0;
        /** Sets optional overlay and late-graph callbacks. */
        virtual void SetOverlayCallback(
            std::function<void(IRHICommandBuffer*)> callback) = 0;
        virtual void SetLateRenderGraphCallback(
            LateRenderGraphCallback callback) = 0;
        /** Sets non-owning performance/post/deferred integrations. */
        virtual void SetPerformanceStats(PerformanceStats* stats) = 0;
        virtual void SetPostProcessing(PostProcessing* post_processing) = 0;
        virtual void SetDeferredRendering(DeferredRendering* deferred_rendering) = 0;
        /** Configures and inspects transient pooling. */
        virtual void SetRenderGraphTransientPoolPolicy(
            RenderGraphTransientPoolPolicy policy) = 0;
        virtual RenderGraphTransientPoolPolicy
        GetRenderGraphTransientPoolPolicy() const = 0;
        virtual RenderGraphTransientPoolTelemetry
        GetRenderGraphTransientPoolTelemetry() const = 0;
        /** Configures and inspects render worker execution. */
        virtual void SetRenderThreadingConfig(
            RenderThreadingConfig config) = 0;
        virtual RenderThreadingConfig GetRenderThreadingConfig() const = 0;
        virtual void SetMultithreadedRenderingEnabled(bool enabled) = 0;
        virtual bool IsMultithreadedRenderingEnabled() const = 0;
        virtual RenderThreadingStats GetRenderThreadingStats() const = 0;

    protected:
        IRenderer() = default;

    public:
        // ========== Resource Management ==========

	        /** Loads a logical Slang shader resource and reflects an entry point. */
	        virtual ShaderHandle LoadShader(const std::string& resource_identifier, const std::string& entry_point) = 0;
	        /** Reflects an entry point from a logical Slang shader resource. */
	        virtual bool ReflectShaderLayout(
	            const std::string& resource_identifier,
	            const std::string& entry_point,
	            ShaderLayout* out_layout,
	            RHIShaderStage* out_stage) = 0;
	        /** Creates immutable renderer mesh data. */
	        virtual MeshHandle CreateMesh(const MeshData& mesh_data) = 0;
        /** Creates graphics or compute pipelines. */
        virtual PipelineHandle CreateGraphicsPipeline(ShaderHandle vertex_shader, ShaderHandle fragment_shader) = 0;
        virtual PipelineHandle CreateGraphicsPipeline(const GraphicsPipelineDesc& desc) = 0;
        virtual PipelineHandle CreateComputePipeline(ShaderHandle compute_shader) = 0;
        /** Creates, updates, and reads renderer buffers. */
        virtual BufferHandle CreateBuffer(size_t size, RHIBufferUsage usage,
                                          const void* data = nullptr) = 0;
        virtual bool UpdateBuffer(BufferHandle buffer, const void* data, size_t size,
                                  size_t offset = 0) = 0;
        virtual bool ReadBuffer(BufferHandle buffer, void* out_data,
                                size_t size, size_t offset = 0) const = 0;
        /** Creates, updates, or destroys instance-data buffers. */
        virtual InstanceBufferHandle CreateInstanceBuffer(
            const std::vector<InstanceData>& instances) = 0;
        virtual bool UpdateInstanceBuffer(
            InstanceBufferHandle buffer,
            const std::vector<InstanceData>& instances) = 0;
        virtual void DestroyInstanceBuffer(InstanceBufferHandle buffer) = 0;
        /** Records one compute dispatch. */
        virtual bool DispatchCompute(IRHICommandBuffer* command_buffer,
                                     PipelineHandle pipeline,
                                     uint32_t group_count_x,
                                     uint32_t group_count_y,
                                     uint32_t group_count_z,
                                     const MaterialParameters& parameters = {}) = 0;
        /** Records depth-only, scene, MRT, fullscreen, or overlay passes. */
        virtual bool RenderDepthPass(IRHICommandBuffer* command_buffer,
                                     PipelineHandle pipeline,
                                     IRHITexture* depth_texture,
                                     uint32_t layer,
                                     uint32_t width,
                                     uint32_t height,
                                     const std::vector<DrawCall>& draws,
                                     const MaterialParameters& pass_parameters = {},
                                     bool use_draw_pipelines = false) = 0;
        virtual bool RenderDepthPass(
            IRHICommandBuffer* command_buffer,
            const DepthRenderPassDesc& desc) = 0;
        virtual bool RenderScenePass(
            IRHICommandBuffer* command_buffer, uint32_t image_index,
            const SceneRenderPassDesc& desc) = 0;
        virtual bool RenderScenePassMRT(
            IRHICommandBuffer* command_buffer, uint32_t image_index,
            const MRTSceneRenderPassDesc& desc) = 0;
        virtual bool RenderFullscreenPass(
            IRHICommandBuffer* command_buffer, uint32_t image_index,
            const FullscreenPassDesc& desc) = 0;
        virtual bool RenderBackbufferOverlayPass(
            IRHICommandBuffer* command_buffer, uint32_t image_index,
            BackbufferOverlayCallback callback,
            RenderGraphAttachmentOps color_attachment_ops =
                RenderGraphAttachmentOps::LoadStore()) = 0;
        /** Destroys renderer-owned shader, mesh, pipeline, and buffer resources. */
        virtual void DestroyShader(ShaderHandle shader) = 0;
        virtual void DestroyMesh(MeshHandle mesh) = 0;
        virtual void DestroyPipeline(PipelineHandle pipeline) = 0;
        virtual void DestroyBuffer(BufferHandle buffer) = 0;
        /** Registers, creates, resizes, queries, or destroys textures. */
        virtual TextureHandle RegisterTexture(IRHITexture* texture, IRHISampler* sampler) = 0;
        virtual TextureHandle CreateRenderTexture(
            const RenderTextureDesc& desc) = 0;
        virtual bool ResizeRenderTexture(
            TextureHandle texture, uint32_t width, uint32_t height) = 0;
        virtual bool GetTextureInfo(
            TextureHandle texture, TextureInfo* info) const = 0;
        virtual bool GetTextureBinding(
            TextureHandle texture, TextureBindingInfo* binding) const = 0;
        virtual void DestroyTexture(TextureHandle texture) = 0;
        /** Returns current render extent and backbuffer format. */
        virtual uint32_t GetRenderWidth() const = 0;
        virtual uint32_t GetRenderHeight() const = 0;
        virtual RHITextureFormat GetBackbufferFormat() const = 0;

    };
}

#endif
