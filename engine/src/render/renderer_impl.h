#pragma once

#include "leisure/core/material.h"
#include "leisure/render/frame_pipeline.h"
#include "leisure/render/renderer.h"
#include "leisure/render/shader_asset.h"
#include "leisure/rhi/rhi_buffer.h"
#include "leisure/rhi/rhi_command_buffer.h"
#include "leisure/rhi/rhi_constants.h"
#include "leisure/rhi/rhi_descriptor.h"
#include "leisure/rhi/rhi_device.h"
#include "leisure/rhi/rhi_pipeline.h"
#include "leisure/rhi/rhi_shader.h"
#include "leisure/rhi/rhi_texture.h"
#include "leisure/rhi/rhi_vertex_layout.h"
#include "buffer_retirement_queue.h"
#include "shader_artifact.h"
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace leisure {
class IRHICommandBuffer;
class IRHITimestampQueryPool;
class DeferredRendering;
class GaussianSplatRenderer;
class RenderGraphPassBuilder;
struct RenderGraphBarrierBatch;
struct RenderGraphResourceBarrier;
struct RenderGraphGpuTimestampSample;
struct RuntimeOverlayDrawData;

/**
 * @brief Private generic renderer implementation using RHI interfaces.
 *
 * This concrete composition type is intentionally kept outside the public
 * include tree. Runtime clients depend on IRenderer; only engine composition
 * code and focused implementation tests may include this header.
 */
class Renderer : public IRenderer {
  friend class GaussianSplatRenderer;
  std::unique_ptr<GaussianSplatRenderer> gaussian_renderer_;
  GaussianHandle AllocateGaussianHandle();
  void ReleaseGaussianHandle(GaussianHandle handle);
public:
  GaussianHandle CreateGaussianAsset(const GaussianAssetData &data) override;
  void DestroyGaussianAsset(GaussianHandle handle) override;
  SceneRenderGraphOutputs AddGaussianSplatPasses(RenderGraph &graph, uint32_t image_index,
      const RenderFrameData &frame, SceneRenderGraphOutputs inputs, uint32_t width, uint32_t height) override;
  /** Creates a renderer whose runtime dependencies are not initialized.
   */
  Renderer();
  /**
   * Creates a renderer with logical-resource resolution for CPU-only
   * shader reflection and tooling operations.
   */
  explicit Renderer(const ResourceLocator &resource_locator);
  /** Releases renderer-owned resources. */
  ~Renderer() override;

  bool Initialize(IRHIDevice *device, IRHISwapchain *swapchain,
                  const ResourceLocator &resource_locator) override;
  bool RenderFrame(IRHICommandBuffer *command_buffer, uint32_t image_index,
                   uint32_t frame_index, const RenderFrameData &frame_data,
                   RenderGraph *graph = nullptr) override;
  void ResetBindGroupPool(uint32_t frame_index) override;
  void WaitIdle() override;
  std::string GetDeviceName() const override { return device_ ? device_->GetDeviceName() : std::string{}; }
  void RetireBuffer(BufferHandle buffer) override;
  void Cleanup() override;
  void SetOverlayCallback(
      std::function<void(IRHICommandBuffer *)> callback) override {
    overlay_callback_ = std::move(callback);
  }
  void SetLateRenderGraphCallback(LateRenderGraphCallback callback) override {
    late_render_graph_callback_ = std::move(callback);
  }
  void SetPerformanceStats(PerformanceStats *stats) override {
    performance_stats_ = stats;
  }
  void SetPostProcessing(PostProcessing *post_processing) override {
    post_processing_ = post_processing;
  }
  void SetDeferredRendering(DeferredRendering *deferred_rendering) override {
    deferred_rendering_ = deferred_rendering;
  }
  void SetRenderGraphTransientPoolPolicy(
      RenderGraphTransientPoolPolicy policy) override;
  RenderGraphTransientPoolPolicy
  GetRenderGraphTransientPoolPolicy() const override {
    return transient_pool_policy_;
  }
  RenderGraphTransientPoolTelemetry
  GetRenderGraphTransientPoolTelemetry() const override;
  void SetRenderThreadingConfig(RenderThreadingConfig config) override;
  RenderThreadingConfig GetRenderThreadingConfig() const override {
    return render_threading_config_;
  }
  void SetMultithreadedRenderingEnabled(bool enabled) override;
  bool IsMultithreadedRenderingEnabled() const override {
    return render_threading_config_.enabled;
  }
  RenderThreadingStats GetRenderThreadingStats() const override {
    return render_threading_stats_;
  }
  void SetAutomaticInstancingEnabled(bool enabled) override {
    automatic_instancing_enabled_ = enabled;
  }
  bool IsAutomaticInstancingEnabled() const override {
    return automatic_instancing_enabled_;
  }

  // ========== Resource Management (IRenderer interface) ==========

  ShaderModuleHandle
  LoadShaderModule(const std::string &file_path, const std::string &entry_point,
                   const std::vector<RHIShaderDefine> &defines = {},
                   bool force_runtime_compile = false) override;
  bool ReflectShaderModuleLayout(
      const std::string &file_path, const std::string &entry_point,
      ShaderLayout *out_layout, RHIShaderStage *out_stage,
      const std::vector<RHIShaderDefine> &defines = {}) override;
  /** Reflects layout for an explicit code-generation backend. This supports
   * offline tooling that has no initialized render device. */
  bool ReflectShaderModuleLayoutForBackend(
      const std::string &file_path, const std::string &entry_point,
      RHIBackend backend, ShaderLayout *out_layout, RHIShaderStage *out_stage,
      const std::vector<RHIShaderDefine> &defines = {});
  ShaderHandle CreateShader(const ShaderDesc &desc) override;
  bool ReloadShader(ShaderHandle shader, const ShaderDesc &desc) override;
  uint64_t GetShaderVersion(ShaderHandle shader) const override;
  MaterialHandle CreateMaterialResource(const Material &material) override;
  bool UpdateMaterialResource(MaterialHandle handle,
                              const Material &material) override;
  Material *GetMaterialResource(MaterialHandle handle) override;
  const Material *GetMaterialResource(MaterialHandle handle) const override;
  void DestroyMaterialResource(MaterialHandle handle) override;
  MaterialHandle
  CreateMaterialInstanceResource(const MaterialInstance &instance) override;
  bool
  UpdateMaterialInstanceResource(MaterialHandle handle,
                                 const MaterialInstance &instance) override;
  const MaterialInstance *
  GetMaterialInstanceResource(MaterialHandle handle) const override;
  bool ResolveMaterialResource(MaterialHandle handle,
                               Material *resolved) const override;
  PipelineHandle GetMaterialPassPipeline(MaterialHandle material,
                                         ShaderPassType pass_type) override;
  PipelineHandle GetMaterialPassPipeline(MaterialHandle material,
                                         const std::string &pass_name) override;
  const ShaderDesc *GetShaderDesc(ShaderHandle shader) const override;
  void DestroyShader(ShaderHandle shader) override;
  MeshHandle CreateMesh(const MeshData &mesh_data) override;
  PipelineHandle
  CreateGraphicsPipeline(ShaderModuleHandle vertex_shader,
                         ShaderModuleHandle fragment_shader) override;
  PipelineHandle
  CreateGraphicsPipeline(const GraphicsPipelineDesc &desc) override;
  PipelineHandle
  CreateComputePipeline(ShaderModuleHandle compute_shader) override;
  BufferHandle CreateBuffer(const RHIBufferDesc &desc) override;
  bool UpdateBuffer(BufferHandle buffer, const void *data, size_t size,
                    size_t offset = 0) override;
  bool ReadBuffer(BufferHandle buffer, void *out_data, size_t size,
                  size_t offset = 0) const override;
  InstanceBufferHandle
  CreateInstanceBuffer(const std::vector<InstanceData> &instances) override;
  bool
  UpdateInstanceBuffer(InstanceBufferHandle buffer,
                       const std::vector<InstanceData> &instances) override;
  void DestroyInstanceBuffer(InstanceBufferHandle buffer) override;
  bool DispatchCompute(IRHICommandBuffer *command_buffer,
                       TechniqueHandle technique, uint32_t group_count_x,
                       uint32_t group_count_y, uint32_t group_count_z,
                       const PassParameters &parameters = {}) override;
  bool RenderDepthPass(IRHICommandBuffer *command_buffer,
                       TechniqueHandle technique, IRHITexture *depth_texture,
                       uint32_t layer, uint32_t width, uint32_t height,
                       const std::vector<DrawCall> &draws,
                       const PassParameters &pass_parameters = {}) override;
  bool RenderDepthPass(IRHICommandBuffer *command_buffer,
                       const DepthRenderPassDesc &desc) override;
  bool RenderScenePass(IRHICommandBuffer *command_buffer, uint32_t image_index,
                       const SceneRenderPassDesc &desc) override;
  bool RenderScenePassMRT(IRHICommandBuffer *command_buffer,
                          uint32_t image_index,
                          const MRTSceneRenderPassDesc &desc) override;
  bool RenderFullscreenPass(IRHICommandBuffer *command_buffer,
                            uint32_t image_index,
                            const FullscreenPassDesc &desc) override;
  bool RenderBackbufferOverlayPass(
      IRHICommandBuffer *command_buffer, uint32_t image_index,
      BackbufferOverlayCallback callback,
      RenderGraphAttachmentOps color_attachment_ops =
          RenderGraphAttachmentOps::LoadStore()) override;
  bool RenderRuntimeOverlay(IRHICommandBuffer *command_buffer,
                            uint32_t image_index,
                            const RuntimeOverlayDrawData &draw_data,
                            RenderGraphAttachmentOps color_attachment_ops =
                                RenderGraphAttachmentOps::LoadStore());
  void DestroyShaderModule(ShaderModuleHandle shader) override;
  void DestroyMesh(MeshHandle mesh) override;
  void DestroyPipeline(PipelineHandle pipeline) override;
  void DestroyBuffer(BufferHandle buffer) override;
  TextureHandle AdoptTexture(std::unique_ptr<IRHITexture> texture,
                             std::unique_ptr<IRHISampler> sampler) override;
  TextureHandle RegisterBorrowedTexture(IRHITexture *texture,
                                        IRHISampler *sampler) override;
  TextureHandle CreateRenderTexture(const RenderTextureDesc &desc) override;
  bool SupportsStillPhoto(const RenderFrameData &frame) override;
  void PrepareStillPhoto(const StillPhotoSettings &settings) override;
  std::unique_ptr<IRHIImageReadback>
  RecordStillPhotoReadback(IRHICommandBuffer &command) override;
  bool ReadStillPhoto(RHISwapchainCapture &out) override;
  bool ResizeRenderTexture(TextureHandle texture, uint32_t width,
                           uint32_t height) override;
  bool GetTextureInfo(TextureHandle texture, TextureInfo *info) const override;
  bool GetTextureBinding(TextureHandle texture,
                         TextureBindingInfo *binding) const override;
  void DestroyTexture(TextureHandle texture) override;
  void RetireTexture(TextureHandle texture) override;
  uint32_t GetRenderWidth() const override;
  uint32_t GetRenderHeight() const override;
  RHIFormat GetBackbufferFormat() const override;

private:
  // Internal resource structures
  struct ShaderModuleResource {
    std::unique_ptr<IRHIShader> shader;
    std::string source_path;
    std::string entry_point;
    std::string artifact_cache_key;
    size_t binding_layout_hash = 0;
    ShaderLayout layout;
  };

  struct GraphicsPipelineShaders {
    const ShaderModuleResource *vertex = nullptr;
    const ShaderModuleResource *fragment = nullptr;
  };

  struct MaterialShaderResource {
    struct Pass {
      struct Variant {
        std::vector<ShaderModuleHandle> modules;
        std::unordered_map<PipelineVariantKey, PipelineHandle,
                           PipelineVariantKeyHash>
            pipelines;
      };

      ShaderPassDesc desc;
      std::unordered_map<std::string, Variant> variants;
    };

    ShaderDesc desc;
    std::vector<Pass> passes;
    uint64_t version = 1;
  };

  struct RetiredMaterialShaderResource {
    MaterialShaderResource resource;
    FrameSlotRetirement retirement;
  };

  struct MeshResource {
    struct SubmeshRange {
      uint32_t first_index = 0;
      uint32_t index_count = 0;
      uint32_t first_vertex = 0;
      uint32_t vertex_count = 0;
      int32_t vertex_offset = 0;
      BoundingSphere bounds;
    };

    std::unique_ptr<IRHIBuffer> vertex_buffer;
    std::unique_ptr<IRHIBuffer> index_buffer;
    uint32_t vertex_count = 0;
    uint32_t index_count = 0;
    BoundingSphere bounds;
    std::vector<SubmeshRange> submeshes;
  };

  struct PipelineResource {
    std::unique_ptr<IRHIPipeline> pipeline;
    std::unordered_map<PipelineVariantKey, std::unique_ptr<IRHIPipeline>,
                       PipelineVariantKeyHash>
        variants;
    ShaderModuleHandle vertex_shader;
    ShaderModuleHandle fragment_shader;
    ShaderModuleHandle compute_shader = INVALID_SHADER_MODULE;
    ShaderLayout layout;
    GraphicsPipelineDesc graphics_desc;
    PipelineVariantKey variant_key;
    RenderQueue render_queue = RenderQueue::Opaque;
    bool blend_enable = false;
    uint32_t topology = Topology::TriangleList;
  };

  struct TextureResource {
    IRHITexture *rhi_texture = nullptr;
    IRHISampler *rhi_sampler = nullptr;
    std::unique_ptr<IRHITexture> owned_texture;
    std::unique_ptr<IRHISampler> owned_sampler;
    RenderTextureDesc render_desc;
    RHITextureUsage extra_usage{};
    bool render_texture = false;
  };

  struct BufferResource {
    std::unique_ptr<IRHIBuffer> buffer;
  };

  struct RetiredTextureResource {
    TextureResource resource;
    FrameSlotRetirement retirement;
  };

  struct PooledTransientTexture {
    TextureHandle texture = INVALID_TEXTURE;
    RenderTextureDesc desc;
    size_t estimated_bytes = 0;
    uint64_t last_used_serial = 0;
  };

  struct PooledTransientBuffer {
    BufferHandle buffer = INVALID_BUFFER;
    RenderGraphBufferDesc desc;
    size_t estimated_bytes = 0;
    uint64_t last_used_serial = 0;
  };

  struct FrameTransientResources {
    std::vector<PooledTransientTexture> textures;
    std::vector<PooledTransientBuffer> buffers;
  };

  struct RenderGraphGpuTimestampPass {
    std::string pass_name;
    std::string profiling_label;
    uint32_t pass_order = 0;
    uint32_t pass_index = 0;
    uint32_t begin_query_index = 0;
    uint32_t end_query_index = 0;
  };

  struct FrameGpuTimestampResources {
    std::unique_ptr<IRHITimestampQueryPool> query_pool;
    std::vector<RenderGraphGpuTimestampPass> passes;
    uint32_t query_count = 0;
    bool pending = false;
  };

  struct AutoInstanceBatchResult {
    size_t instanced_batch_count = 0;
    size_t instanced_instance_count = 0;
    size_t draw_reduction_count = 0;
  };

  struct PreparedDrawChunk;
  struct PrepareDrawContext;
  struct ResourceHandleAllocators;
  struct PreparedBindGroup;
  struct PreparedDrawCommand;
  struct RecordDrawContext;
  struct SecondaryFramePool;
  struct AutoInstanceScratch;
  class RenderWorkerPool;

private:
  void CreateDefaultVertexLayout(RHIVertexBinding &binding,
                                 std::vector<RHIVertexAttribute> &attributes);
  void ExecuteDrawCall(IRHICommandBuffer *command_buffer,
                       const DrawCall &draw_call, uint32_t render_width,
                       uint32_t render_height, const RenderViewport &viewport,
                       const FrameParams *frame_override,
                       RHIFormat color_format,
                       uint32_t color_attachment_count, bool has_depth,
                       ShaderPassType shader_pass = ShaderPassType::Forward,
                       PipelineHandle technique_pipeline = INVALID_PIPELINE);
  bool PrepareDrawCommand(const DrawCall &draw_call, uint32_t render_width,
                          uint32_t render_height,
                          const RenderViewport &viewport,
                          const FrameParams *frame_override,
                          RHIFormat color_format,
                          uint32_t color_attachment_count, bool has_depth,
                          ShaderPassType shader_pass,
                          PipelineHandle technique_pipeline,
                          PreparedDrawCommand *prepared);
  const DrawCall *ResolveDrawMaterial(const DrawCall &draw_call,
                                      DrawCall *material_draw);
  bool ResolveDrawInstanceCount(const DrawCall &draw,
                                MaterialParameters *draw_material,
                                uint32_t *instance_count);
  bool RecordPreparedDrawCommand(IRHICommandBuffer *command_buffer,
                                 const PreparedDrawCommand &prepared) const;
  GraphicsPipelineDesc NormalizeGraphicsPipelineDesc(
      const GraphicsPipelineDesc &pipeline_desc) const;
  GraphicsPipelineShaders ResolveGraphicsPipelineShaders(
      const GraphicsPipelineDesc &pipeline_desc) const;
  PipelineVariantKey MakeGraphicsPipelineVariantKey(
      const GraphicsPipelineDesc &pipeline_desc) const;
  std::unique_ptr<IRHIPipeline>
  CreateGraphicsRHIPipeline(const GraphicsPipelineDesc &pipeline_desc,
                            const ShaderLayout &pipeline_layout);
  IRHIPipeline *ResolveGraphicsPipeline(PipelineResource *resource,
                                        RHIFormat color_format,
                                        uint32_t color_attachment_count,
                                        bool has_depth);
  bool MergeShaderLayouts(ShaderLayout &merged,
                          const ShaderLayout &fragment_layout) const;
  void FillBuiltinPushConstants(std::vector<uint8_t> &push_data,
                                const ShaderLayout &layout,
                                const DrawCall &draw_call,
                                const FrameParams *frame_override) const;
  void ApplyMaterialPushConstants(std::vector<uint8_t> &push_data,
                                  const ShaderLayout &layout,
                                  const ShaderParameterBlock &parameters) const;
  TextureHandle
  ResolveMaterialTextureBinding(const ShaderParameterBlock &parameters,
                                ParameterId id, const std::string &name,
                                bool use_environment_fallback) const;
  ShaderParameterBlock BuildParametersWithTextureSamplingTransforms(
      ShaderParameterBlock parameters,
      const PipelineResource &pipeline_resource,
      bool use_environment_fallback) const;
  bool BindMaterialResources(IRHICommandBuffer *command_buffer,
                             const ShaderParameterBlock &parameters,
                             const PipelineResource &pipeline_resource,
                             IRHIPipeline *pipeline,
                             bool use_environment_fallback);
  bool PrepareMaterialResources(
      const ShaderParameterBlock &parameters,
      const PipelineResource &pipeline_resource, IRHIPipeline *pipeline,
      bool use_environment_fallback,
      std::vector<PreparedBindGroup> *prepared_bind_groups);
  bool ResolveMaterialBufferBinding(
      const ShaderParameterBlock &parameters,
      const ShaderDescriptorBinding &binding, bool use_environment_fallback,
      MaterialBufferBinding *out) const;
  IRHITexture *ResolveTexture(TextureHandle texture) const;
  bool GetTextureLogicalExtent(TextureHandle texture, uint32_t *width,
                               uint32_t *height) const;
  IRHIBuffer *ResolveBuffer(BufferHandle buffer) const;
  RHIFormat ResolveTargetFormat(TextureHandle texture) const;
  bool BeginColorPass(IRHICommandBuffer *command_buffer, uint32_t image_index,
                      TextureHandle color_target, TextureHandle depth_target,
                      const Vec4 &clear_color,
                      const RenderGraphAttachmentOps &color_ops,
                      const RenderGraphAttachmentOps &depth_ops,
                      uint32_t *width, uint32_t *height,
                      RHIRenderingContents contents =
                          RHIRenderingContents::Inline);
  bool BeginColorPassMRT(IRHICommandBuffer *command_buffer,
                         const std::vector<TextureHandle> &color_targets,
                         TextureHandle depth_target, const Vec4 &clear_color,
                         const RenderGraphAttachmentOps &color_ops,
                         const RenderGraphAttachmentOps &depth_ops,
                         uint32_t *width, uint32_t *height,
                         RHIRenderingContents contents =
                             RHIRenderingContents::Inline);
  bool EndColorPass(IRHICommandBuffer *command_buffer, uint32_t image_index,
                    TextureHandle color_target, TextureHandle depth_target);
  bool EndColorPassMRT(IRHICommandBuffer *command_buffer,
                       const std::vector<TextureHandle> &color_targets,
                       TextureHandle depth_target);
  bool RenderScenePassInternal(
      IRHICommandBuffer *command_buffer, uint32_t image_index,
      const std::vector<TextureHandle> &color_targets,
      TextureHandle depth_target, LayerMask layer_mask,
      const FrameParams *frame_override, const RenderView *render_view_override,
      const Vec4 &clear_color, const RenderGraphAttachmentOps &color_ops,
      const RenderGraphAttachmentOps &depth_ops, bool render_overlay,
      bool frustum_culling, ShaderPassType shader_pass,
      SceneRenderQueueFilter queue_filter,
      bool use_transparent_priority_filter,
      int32_t transparent_priority);
  struct ScenePassRenderContext {
    IRHICommandBuffer *command_buffer = nullptr;
    uint32_t width = 0;
    uint32_t height = 0;
    RHIFormat color_format = RHIFormat::B8G8R8A8_SRGB;
    uint32_t color_attachment_count = 1;
    bool has_depth = false;
    bool secondary_contents = false;
    RHIRenderingInheritanceInfo rendering_inheritance;
    LayerMask layer_mask = 0;
    bool frustum_culling = false;
    ShaderPassType shader_pass = ShaderPassType::Forward;
    SceneRenderQueueFilter queue_filter = SceneRenderQueueFilter::All;
    bool use_transparent_priority_filter = false;
    int32_t transparent_priority = 0;
  };
  bool RenderSceneView(const ScenePassRenderContext &pass,
                       const RenderViewport &viewport,
                       LayerMask view_layer_mask,
                       const FrameParams *view_frame);
  void PrepareSceneViewDraws(const ScenePassRenderContext &pass,
                             LayerMask view_layer_mask,
                             const FrameParams *view_frame,
                             std::vector<const DrawCall *> *visible_draws);
  std::vector<DrawCall> BuildSceneViewDraws(
      const ScenePassRenderContext &pass,
      const std::vector<const DrawCall *> &visible_draws);
  bool RecordSceneViewSecondaryDraws(
      const ScenePassRenderContext &pass, const RenderViewport &viewport,
      const FrameParams *view_frame, const std::vector<DrawCall> &render_draws);
  bool RenderSceneOverlay(IRHICommandBuffer *command_buffer,
                          const RHIRenderingInheritanceInfo &rendering_inheritance,
                          bool secondary_contents);
  // Inputs required by at least one draw in the current frame. Resolving the
  // material once for all inputs avoids re-walking every draw for each bit.
  struct ForwardSceneInputs {
    bool uses_scene_color = false;
    bool uses_scene_depth = false;
    bool uses_layered_transparency = false;
    std::vector<int32_t> boundary_priorities;
    std::vector<int32_t> draw_priorities;
    std::vector<int32_t> all_priorities;
  };
  std::optional<ForwardSceneInputs> ResolveForwardSceneInputs() const;
  ShaderFrameInputMask FrameRequiredInputs() const;
  std::vector<int32_t> FrameTransparentPriorities() const;
  bool TransparentPriorityUsesInput(int32_t priority,
                                     ShaderFrameInput input) const;
  bool IsDrawVisible(const DrawCall &draw, const MeshResource &mesh,
                     const FrameParams &frame) const;
  void PrepareVisibleDrawsSerial(LayerMask view_layer_mask,
                                 LayerMask pass_layer_mask,
                                 const FrameParams *view_frame,
                                 bool frustum_culling,
                                 std::vector<const DrawCall *> *visible_draws,
                                 size_t *visible_count);
  bool PrepareVisibleDrawsParallel(LayerMask view_layer_mask,
                                   LayerMask pass_layer_mask,
                                   const FrameParams *view_frame,
                                   bool frustum_culling,
                                   std::vector<const DrawCall *> *visible_draws,
                                   size_t *visible_count);
  PrepareDrawContext &ConfigurePrepareDrawContext(
      LayerMask view_layer_mask, LayerMask pass_layer_mask,
      const FrameParams *view_frame, bool frustum_culling,
      size_t source_draw_count, uint32_t job_count);
  void EnqueuePrepareDrawJobs(PrepareDrawContext &context, uint32_t job_count,
                              uint32_t *enqueued_jobs,
                              size_t *queue_high_watermark);
  bool ExecutePrepareDrawJob(PrepareDrawContext *context, uint32_t job_index);
  bool ExecuteRecordDrawJob(RecordDrawContext *context, uint32_t job_index);
  bool BeginRecordDrawJobs(
      IRHICommandBuffer *primary,
      const RHIRenderingInheritanceInfo &inheritance,
      const std::vector<PreparedDrawCommand> &prepared_draws,
      uint32_t job_count,
      std::vector<IRHICommandBuffer *> *executed_secondaries);
  bool RecordPreparedDrawsParallel(
      IRHICommandBuffer *primary,
      const std::vector<PreparedDrawCommand> &prepared_draws,
      const RHIRenderingInheritanceInfo &inheritance,
      std::vector<IRHICommandBuffer *> *executed_secondaries);
  IRHICommandBuffer *AcquireSecondaryCommandBuffer(uint32_t frame_index);
  bool CanAutoInstanceDraw(const DrawCall &draw,
                           PipelineHandle pipeline,
                           bool ignore_material_buffers) const;
  AutoInstanceBatchResult
  BuildAutoInstancedDraws(const std::vector<const DrawCall *> &visible_draws,
                          ShaderPassType pass_type, RHIFormat color_format,
                          uint32_t color_attachment_count, bool has_depth,
                          std::vector<DrawCall> *render_draws,
                          PipelineHandle pipeline_override = INVALID_PIPELINE,
                          bool ignore_material_state = false);
  void CollectAutoInstanceBatches(
      const std::vector<const DrawCall *> &visible_draws,
      ShaderPassType pass_type, RHIFormat color_format,
      uint32_t color_attachment_count, bool has_depth,
      PipelineHandle pipeline_override, bool ignore_material_state,
      AutoInstanceScratch &scratch);
  void EmitAutoInstancedDraws(const std::vector<const DrawCall *> &visible_draws,
                              AutoInstanceScratch &scratch,
                              std::vector<DrawCall> *render_draws);
  std::vector<MeshResource::SubmeshRange>
  BuildSubmeshRanges(const MeshData &mesh_data,
                     const BoundingSphere &full_bounds) const;
  const MeshResource::SubmeshRange &
  ResolveDrawRange(const MeshResource &mesh, uint32_t submesh_index) const;
  PipelineHandle ResolveDrawPipelineHandle(
      const DrawCall &draw, ShaderPassType pass_type = ShaderPassType::Forward,
      RHIFormat color_format = RHIFormat::B8G8R8A8_SRGB,
      uint32_t color_attachment_count = 1, bool has_depth = true);
  RenderQueue ResolveDrawRenderQueue(const DrawCall &draw) const;
  int32_t ResolveDrawTransparentPriority(const DrawCall &draw) const;
  bool ValidateShaderDeclarations(const ShaderDesc &desc);
  bool BuildShaderPasses(const ShaderDesc &desc,
                         MaterialShaderResource &resource,
                         std::vector<ShaderLayout> &pass_layouts);
  PipelineHandle ResolveShaderPassVariant(
      MaterialShaderResource &shader, MaterialShaderResource::Pass &pass,
      const std::vector<std::string> &keywords, const RenderState &render_state,
      const PipelineVariantKey &pipeline_key);
  bool LoadShaderPassVariantModules(
      MaterialShaderResource &shader, MaterialShaderResource::Pass &pass,
      const std::vector<std::string> &normalized,
      MaterialShaderResource::Pass::Variant &variant);
  GraphicsPipelineDesc BuildShaderPassPipelineDesc(
      const MaterialShaderResource::Pass::Variant &variant,
      const RenderState &render_state, const PipelineVariantKey &pipeline_key);
  PipelineVariantKey BuildPipelineVariantKey(
      RHIFormat color_format, uint32_t color_attachment_count,
      bool has_depth,
      const GraphicsPipelineDesc *pipeline_desc = nullptr) const;
  PipelineHandle ResolveErrorShaderPipeline(ShaderPassType requested_pass,
                                            RHIFormat color_format,
                                            uint32_t color_attachment_count,
                                            bool has_depth);
  void ReportShaderDiagnosticOnce(const std::string &key,
                                  const std::string &message);
  void ReportMaterialMigrationOnce(const std::string &key,
                                   const std::string &message);
  void RetireMaterialShaderResource(MaterialShaderResource resource);
  void ReleaseRetiredShaderResources(uint32_t frame_index);
  void DestroyMaterialShaderResource(MaterialShaderResource *resource);
  const Material *FindRootMaterial(MaterialHandle material) const;
  void MigrateMaterialsToReloadedShader(
      ShaderHandle shader, const MaterialShaderResource &resource);
  void MigrateMaterialInstancesToReloadedShader(
      ShaderHandle shader, const MaterialShaderResource &resource);
  bool ResolveMaterialResourceRecursive(
      MaterialHandle handle, Material *resolved,
      std::unordered_set<MaterialHandle> *resolving) const;
  bool
  BeginBackbufferLoadPass(IRHICommandBuffer *command_buffer,
                          uint32_t image_index,
                          const RenderGraphAttachmentOps &color_attachment_ops,
                          uint32_t *width, uint32_t *height);
  bool EndBackbufferPass(IRHICommandBuffer *command_buffer,
                         uint32_t image_index);
  void UpdateForwardPlusBuffers();
  void EnsureForwardPlusBuffer(BufferHandle &handle, size_t &capacity,
                               size_t size, RHIBufferUsage usage,
                               uint32_t structure_stride,
                               const void *data);
  void DeclareFrameSampledTextures(RenderGraphPassBuilder &builder) const;
  void AddDefaultFramePasses(RenderGraph *graph, uint32_t image_index);
  SceneRenderGraphOutputs AddForwardScenePasses(RenderGraph *graph, uint32_t image_index,
                                                std::optional<FrameParams> lens = {});
  struct ForwardScenePassContext {
    RenderGraph *graph = nullptr;
    uint32_t image_index = 0;
    std::optional<FrameParams> lens;
    std::optional<RenderFrameData> aperture_frame;
    RenderGraphTextureHandle color_hdr;
    RenderGraphTextureHandle depth;
    RenderTextureDesc color_desc;
    ForwardSceneInputs forward_inputs;
  };
  SceneRenderGraphOutputs AddSnapshotForwardScenePasses(
      const ForwardScenePassContext &context);
  struct ForwardOpaquePassOutputs {
    RenderGraphTextureView color;
    RenderGraphTextureView depth;
  };
  ForwardOpaquePassOutputs AddForwardOpaqueSnapshotPass(
      const ForwardScenePassContext &context,
      RenderGraphTextureHandle scene_snapshot, RenderGraphTextureHandle depth);
  RenderGraphTextureView AddSceneDepthSnapshot(
      const ForwardScenePassContext &context,
      const RenderGraphTextureView &opaque_depth);
  SceneRenderGraphOutputs AddForwardTransparentPass(
      const ForwardScenePassContext &context,
      const ForwardOpaquePassOutputs &opaque,
      const RenderGraphTextureView &gaussian_color,
      const RenderGraphTextureView &copied_scene_depth);
  SceneRenderGraphOutputs AddDirectForwardScenePass(
      const ForwardScenePassContext &context);
  struct LayeredTransparentPassContext {
    RenderGraphTextureView scene_color;
    RenderGraphTextureView current_color;
    RenderGraphTextureView current_depth;
    RenderGraphTextureView copied_scene_depth;
    RenderTextureDesc color_desc;
    std::vector<int32_t> boundary_priorities;
    std::vector<int32_t> draw_priorities;
    std::vector<int32_t> all_priorities;
    std::optional<RenderFrameData> aperture_frame;
  };
  SceneRenderGraphOutputs AddLayeredTransparentPasses(
      RenderGraph *graph, uint32_t image_index, std::optional<FrameParams> lens,
      LayeredTransparentPassContext context);
  bool AddTransparentBoundaryPass(RenderGraph *graph, uint32_t image_index,
                                  const std::optional<FrameParams> &lens,
                                  LayeredTransparentPassContext &context,
                                  int32_t priority);
  bool AddTransparentPriorityPass(RenderGraph *graph, uint32_t image_index,
                                  const std::optional<FrameParams> &lens,
                                  LayeredTransparentPassContext &context,
                                  int32_t priority);
  RenderGraphTextureView AddSnapshotPass(
      RenderGraph *graph, uint32_t image_index,
      RenderGraphTextureView source, RenderGraphTextureHandle output,
      TechniqueHandle technique, const std::string &pass_name);
  TextureHandle CreateRenderTextureWithUsage(const RenderTextureDesc &desc, RHITextureUsage extra);
  void RetireTextureResource(TextureResource resource);
  void AddStillPhotoPasses(RenderGraph *graph, uint32_t image_index,
                           const SceneRenderGraphOutputs &center);
  bool CollectStillPhotoSamples(
      RenderGraph *graph, uint32_t image_index, const StillPhotoSettings &optics,
      const SceneRenderGraphOutputs &center,
      std::array<RenderGraphTextureView, 5> *inputs);
  RenderGraphTextureView AddStillPhotoFilmPass(
      RenderGraph *graph, uint32_t image_index,
      const std::array<RenderGraphTextureView, 5> &inputs, unsigned count);
  void AddStillPhotoOffscreenCopy(RenderGraph *graph, uint32_t image_index,
                                  const DisplayRenderGraphOutput &display,
                                  unsigned count,
                                  const StillPhotoSettings &optics);
  bool AddPresentationPass(RenderGraph *graph, uint32_t image_index,
                           DisplayRenderGraphOutput display_output);
  bool EmitRenderGraphBarriers(IRHICommandBuffer *command_buffer,
                               uint32_t image_index,
                               const RenderGraphBarrierBatch &batch);
  bool AppendRenderGraphTextureBarrier(
      const RenderGraphResourceBarrier &barrier,
      const std::string &before_pass_name,
      std::vector<RHITextureBarrier> &texture_barriers);
  bool AppendRenderGraphBufferBarrier(
      const RenderGraphResourceBarrier &barrier,
      const std::string &before_pass_name,
      std::vector<RHIBufferBarrier> &buffer_barriers);
  bool AppendRenderGraphBackbufferBarrier(
      const RenderGraphResourceBarrier &barrier, uint32_t image_index,
      std::vector<RHIBackbufferBarrier> &backbuffer_barriers);
  bool EmitBackbufferBarrier(IRHICommandBuffer *command_buffer,
                             uint32_t image_index, RHITextureState before_state,
                             RHITextureState after_state);
  TextureHandle
  AllocateRenderGraphTransientTexture(const RenderTextureDesc &desc);
  BufferHandle
  AllocateRenderGraphTransientBuffer(const RenderGraphBufferDesc &desc);
  void DiscardRenderGraphTransientTexture(TextureHandle texture);
  void DiscardRenderGraphTransientBuffer(BufferHandle buffer);
  void ReleaseFrameTransientResources(uint32_t frame_index);
  void PruneTransientResourcePool();
  void PruneTransientTexturePool();
  void PruneTransientBufferPool();
  void DestroyTransientResourcePool();
  IRHITimestampQueryPool *PrepareFrameGpuTimestamps(RenderGraph &graph,
                                                    uint32_t frame_index);
  void
  RecordFrameGpuTimestampSample(uint32_t frame_index,
                                const RenderGraphGpuTimestampSample &sample);
  void CollectFrameGpuTimestamps(uint32_t frame_index);
  void DestroyGpuTimestampResources();
  void EnsureRenderWorkerPool();
  bool InitializeFallbackResources();
  bool InitializeBuiltInPipelines();
  void DestroyRenderWorkerPool();
  void ReleaseFrameRenderResources();
  void ReleaseMaterialPipelineResources();
  void ReleaseMeshAndShaderResources();
  void ReleaseResourceTables();

private:
  IRHIDevice *device_ = nullptr;
  IRHISwapchain *swapchain_ = nullptr;
  const ResourceLocator *resource_locator_ = nullptr;

  // Resource management
  std::unordered_map<ShaderModuleHandle, ShaderModuleResource> shaders_;
  std::unordered_map<ShaderHandle, MaterialShaderResource> material_shaders_;
  std::unordered_map<MaterialHandle, Material> materials_;
  std::unordered_map<MaterialHandle, MaterialInstance> material_instances_;
  std::unordered_map<MeshHandle, MeshResource> meshes_;
  std::unordered_map<PipelineHandle, PipelineResource> pipelines_;
  std::unordered_map<TextureHandle, TextureResource> textures_;
  std::vector<RetiredTextureResource> retired_textures_;
  std::unordered_map<BufferHandle, BufferResource> buffers_;
  BufferRetirementQueue retired_buffers_;
  std::unordered_map<std::string, PipelineHandle> pipeline_cache_;
  render_detail::ShaderReflectionCache shader_reflection_cache_;
  std::unordered_set<std::string> shader_diagnostics_;
  ShaderHandle error_shader_ = INVALID_SHADER;
  ShaderModuleHandle presentation_vertex_ = INVALID_SHADER_MODULE;
  ShaderModuleHandle presentation_fragment_ = INVALID_SHADER_MODULE;
  ShaderModuleHandle depth_snapshot_fragment_ = INVALID_SHADER_MODULE;
  TechniqueHandle presentation_pipeline_ = INVALID_TECHNIQUE;
  TechniqueHandle depth_snapshot_pipeline_ = INVALID_TECHNIQUE;
  std::vector<RetiredMaterialShaderResource> retired_material_shaders_;

  // RHI-level bind-group pool (backend-independent)
  std::unique_ptr<IRHIBindGroupPool> bind_group_pool_;
  std::unique_ptr<IRHITexture> fallback_texture_2d_;
  std::unique_ptr<IRHITexture> fallback_texture_cube_;
  std::unique_ptr<IRHISampler> fallback_sampler_;

  // Handle generation
  std::unique_ptr<ResourceHandleAllocators> handle_allocators_;
  BufferHandle default_skinning_buffer_ = INVALID_BUFFER;
  BufferHandle default_instance_buffer_ = INVALID_BUFFER;
  BufferHandle forward_plus_frame_buffer_ = INVALID_BUFFER;
  BufferHandle forward_plus_lights_buffer_ = INVALID_BUFFER;
  BufferHandle forward_plus_tiles_buffer_ = INVALID_BUFFER;
  BufferHandle forward_plus_indices_buffer_ = INVALID_BUFFER;
  size_t forward_plus_frame_capacity_ = 0;
  size_t forward_plus_lights_capacity_ = 0;
  size_t forward_plus_tiles_capacity_ = 0;
  size_t forward_plus_indices_capacity_ = 0;

  // Valid only while RenderFrame synchronously records the frame.
  const RenderFrameData *current_frame_data_ = nullptr;
  TextureHandle active_scene_color_texture_ = INVALID_TEXTURE;
  TextureHandle active_scene_depth_texture_ = INVALID_TEXTURE;

  // Per-frame bind-group tracking (for deferred freeing)
  // Indexed by frame-in-flight slot; freed when fence for that slot
  // completes.
  std::vector<std::vector<std::unique_ptr<IRHIBindGroup>>> frame_bind_groups_;
  std::vector<FrameTransientResources> frame_transient_resources_;
  std::vector<FrameGpuTimestampResources> frame_gpu_timestamps_;
  std::vector<PooledTransientTexture> free_transient_textures_;
  std::vector<PooledTransientBuffer> free_transient_buffers_;
  RenderGraphTransientPoolPolicy transient_pool_policy_;
  RenderThreadingConfig render_threading_config_;
  RenderThreadingStats render_threading_stats_;
  bool automatic_instancing_enabled_ = true;
  std::unique_ptr<RenderWorkerPool> render_worker_pool_;
  std::unique_ptr<PrepareDrawContext> prepare_draw_context_;
  std::unique_ptr<RecordDrawContext> record_draw_context_;
  std::vector<SecondaryFramePool> secondary_frame_pools_;
  std::unique_ptr<AutoInstanceScratch> auto_instance_scratch_;
  // Select secondary recording from the prior frame's real post-instancing
  // workload so thousands of source objects that collapse into a few draws
  // stay on the cheaper inline path.
  size_t previous_frame_max_post_batch_draw_count_ = 0;
  size_t current_frame_max_post_batch_draw_count_ = 0;
  size_t free_transient_texture_bytes_ = 0;
  size_t free_transient_buffer_bytes_ = 0;
  uint64_t transient_pool_release_serial_ = 0;
  uint64_t transient_texture_allocations_ = 0;
  uint64_t transient_texture_reuses_ = 0;
  uint64_t transient_texture_oversized_reuses_ = 0;
  uint64_t transient_texture_sampled_oversized_reuse_rejections_ = 0;
  uint64_t transient_texture_evictions_ = 0;
  uint64_t transient_buffer_allocations_ = 0;
  uint64_t transient_buffer_reuses_ = 0;
  uint64_t transient_buffer_oversized_reuses_ = 0;
  uint64_t transient_buffer_evictions_ = 0;
  bool render_graph_backbuffer_barriers_active_ = false;
  uint32_t current_frame_slot_ = 0;

  // Default vertex layout cache
  RHIVertexBinding default_vertex_binding_;
  std::vector<RHIVertexAttribute> default_vertex_attributes_;
  bool default_layout_initialized_ = false;
  std::function<void(IRHICommandBuffer *)> overlay_callback_;
  LateRenderGraphCallback late_render_graph_callback_;
  PerformanceStats *performance_stats_ = nullptr;
  PostProcessing *post_processing_ = nullptr;
  DeferredRendering *deferred_rendering_ = nullptr;
  std::optional<StillPhotoSettings> still_photo_;
  TechniqueHandle aperture_resolve_ = INVALID_TECHNIQUE;
  TextureHandle still_target_ = INVALID_TEXTURE;
  bool still_output_recorded_ = false;
};
} // namespace leisure
