#ifndef LEISURE_RENDER_RENDERER_H
#define LEISURE_RENDER_RENDERER_H

#include "leisure/render/frame_data.h"
#include "leisure/render/frame_pipeline.h"
#include "leisure/render/handles.h"
#include "leisure/render/material.h"
#include "leisure/render/render_graph.h"
#include "leisure/render/render_texture.h"
#include "leisure/render/shader.h"
#include "leisure/render/still_photo.h"
#include "leisure/rhi/rhi_buffer.h"
#include "leisure/rhi/rhi_image_readback.h"
#include "leisure/rhi/rhi_constants.h"
#include "leisure/rhi/rhi_pipeline.h"
#include "leisure/rhi/rhi_shader.h"
#include "leisure/rhi/rhi_texture.h"
#include <cstddef>
#include <cstdint>
#include <functional>
#include <leisure/math/math.h>
#include <memory>
#include <string>
#include <variant>
#include <vector>

namespace leisure {
class Material;
class MaterialInstance;
class ResourceLocator;
class IRHIDevice;
class IRHISwapchain;
struct RHISwapchainCapture;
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

/** Complete backend-independent graphics pipeline state. */
struct GraphicsPipelineDesc {
  /** Required vertex and optional fragment shaders. */
  ShaderModuleHandle vertex_shader = INVALID_SHADER_MODULE;
  ShaderModuleHandle fragment_shader = INVALID_SHADER_MODULE;

  /** Primitive assembly, rasterization, write-mask, and dynamic state. */
  uint32_t topology = Topology::TriangleList;
  uint32_t polygon_mode = PolygonMode::Fill;
  uint32_t cull_mode = CullMode::Back;
  uint32_t front_face = FrontFace::CounterClockwise;
  uint32_t color_write_mask = ColorComponent::RGBA;
  uint32_t dynamic_states = DynamicState::Viewport | DynamicState::Scissor;
  /** Compatible color/depth attachment formats and MRT count. */
  RHIFormat color_attachment_format = RHIFormat::B8G8R8A8_SRGB;
  uint32_t color_attachment_count = 1;
  RHIFormat depth_attachment_format = RHIFormat::D32_SFLOAT;
  /** Rasterization sample count participating in PSO compatibility. */
  uint32_t sample_count = 1;
  /** Backend/device compatibility bits participating in PSO identity. */
  uint64_t backend_compatibility_bits = 0;
  /** Scene ordering metadata; ignored by the RHI pipeline object. */
  RenderQueue render_queue = RenderQueue::Opaque;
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
  BlendFactor destination_color_blend_factor = BlendFactor::OneMinusSourceAlpha;
  BlendOp color_blend_op = BlendOp::Add;
  BlendFactor source_alpha_blend_factor = BlendFactor::One;
  BlendFactor destination_alpha_blend_factor = BlendFactor::OneMinusSourceAlpha;
  BlendOp alpha_blend_op = BlendOp::Add;
};

/** Render-context identity for one concrete graphics pipeline variant. */
struct PipelineVariantKey {
  RHIFormat color_attachment_format = RHIFormat::B8G8R8A8_SRGB;
  uint32_t color_attachment_count = 1;
  RHIFormat depth_attachment_format = RHIFormat::D32_SFLOAT;
  std::vector<RHIVertexBinding> vertex_bindings;
  std::vector<RHIVertexAttribute> vertex_attributes;
  uint32_t sample_count = 1;
  uint64_t backend_compatibility_bits = 0;
  /** Material state participating in the concrete PSO identity. */
  RenderState render_state;

  bool operator==(const PipelineVariantKey &) const = default;
};

/** Stable hash used by Shader pass and low-level pipeline variant maps. */
struct PipelineVariantKeyHash {
  size_t operator()(const PipelineVariantKey &key) const noexcept;
};

/** Semantic rendering stage implemented by a high-level Shader pass. */
enum class ShaderPassType : uint8_t {
  Forward,
  ShadowCaster,
  DepthOnly,
  GBuffer,
  Overlay,
  Custom,
};

/** Renderer-produced frame resources explicitly required by a Shader. */
enum class ShaderFrameInput : uint32_t {
  SceneColor = 1u << 0,
  /** Opaque-scene device depth copied before transparent composition. */
  SceneDepth = 1u << 1,
  /** Color composed through all lower transparent-priority layers. */
  CompositedSceneColor = 1u << 2,
};

using ShaderFrameInputMask = uint32_t;

constexpr ShaderFrameInputMask ShaderFrameInputBit(ShaderFrameInput input) {
  return static_cast<ShaderFrameInputMask>(input);
}

/** Logical source identifier and entry point for one shader stage. */
struct ShaderStageSource {
  std::string resource_identifier;
  std::string entry_point = "main";
};

/** One named, semantically selectable pass of a high-level Shader. */
struct ShaderPassDesc {
  std::string name;
  ShaderPassType type = ShaderPassType::Forward;
  ShaderStageSource vertex;
  ShaderStageSource fragment;
};

/** In-memory description used to create a high-level Shader resource. */
using ShaderPropertyDefault = std::variant<std::monostate, float, int32_t, Vec2,
                                           Vec3, Vec4, Mat4, std::string>;

/** Material-facing property declaration stored by a Shader asset. */
struct ShaderPropertyDesc {
  std::string name;
  ShaderPropertyType type = ShaderPropertyType::Unknown;
  ShaderPropertyDefault default_value;
  ParameterId id;
};

/** In-memory description used to create a high-level Shader resource. */
struct ShaderDesc {
  std::string name;
  std::vector<ShaderPropertyDesc> properties;
  std::vector<std::string> keywords;
  std::vector<ShaderPassDesc> passes;
  ShaderFrameInputMask required_frame_inputs = 0;
};

/** Optional material queue subset rendered by a scene pass. */
enum class SceneRenderQueueFilter : uint8_t {
  All,
  Opaque,
  Transparent,
};

/** Targets, view, clear/load/store, and culling for one scene pass. */
struct SceneRenderPassDesc {
  TextureHandle color_target = BACKBUFFER_TEXTURE;
  TextureHandle depth_target = BACKBUFFER_TEXTURE;
  LayerMask layer_mask = kAllLayers;
  // Advanced compatibility path. Prefer SetViewProjection or
  // SetRenderView for application-defined scene passes.
  const FrameParams *frame_override = nullptr;
  RenderView render_view_override;
  bool use_render_view_override = false;
  Vec4 clear_color = Vec4(0.1f, 0.1f, 0.2f, 1.0f);
  RenderGraphAttachmentOps color_attachment_ops;
  RenderGraphAttachmentOps depth_attachment_ops;
  bool render_overlay = false;
  bool frustum_culling = true;
  ShaderPassType shader_pass = ShaderPassType::Forward;
  SceneRenderQueueFilter queue_filter = SceneRenderQueueFilter::All;
  /** Restricts a transparent pass to one exact material priority. */
  bool use_transparent_priority_filter = false;
  int32_t transparent_priority = 0;

  /** Overrides the pass camera with a complete RenderView. */
  void SetRenderView(const RenderView &view) {
    render_view_override = view;
    use_render_view_override = true;
  }

  /** Overrides the pass camera using a view-projection matrix. */
  void SetViewProjection(const Mat4 &view_projection,
                         const Vec3 &camera_position = Vec3(0.0f),
                         float time = 0.0f, const RenderViewport &viewport = {},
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
  const FrameParams *frame_override = nullptr;
  RenderView render_view_override;
  bool use_render_view_override = false;
  Vec4 clear_color = Vec4(0.0f);
  RenderGraphAttachmentOps color_attachment_ops;
  RenderGraphAttachmentOps depth_attachment_ops;
  bool frustum_culling = true;
  ShaderPassType shader_pass = ShaderPassType::GBuffer;

  void SetRenderView(const RenderView &view) {
    render_view_override = view;
    use_render_view_override = true;
  }

  void SetViewProjection(const Mat4 &view_projection,
                         const Vec3 &camera_position = Vec3(0.0f),
                         float time = 0.0f, const RenderViewport &viewport = {},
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
  TechniqueHandle technique = INVALID_TECHNIQUE;
  TextureHandle color_target = BACKBUFFER_TEXTURE;
  PassParameters parameters;
  Vec4 clear_color = Vec4(0.0f);
  RenderGraphAttachmentOps color_attachment_ops;
  bool render_overlay = false;
};

/** Layered depth target, dimensions, draws, and parameters for shadow work. */
struct DepthRenderPassDesc {
  TechniqueHandle technique = INVALID_TECHNIQUE;
  TechniqueHandle instanced_technique = INVALID_TECHNIQUE;
  /** Optional alpha-tested depth pipeline for MaterialAlphaMode::Mask. */
  TechniqueHandle masked_technique = INVALID_TECHNIQUE;
  /** Instanced variant of masked_technique. */
  TechniqueHandle masked_instanced_technique = INVALID_TECHNIQUE;
  IRHITexture *depth_texture = nullptr;
  uint32_t layer = 0;
  uint32_t width = 0;
  uint32_t height = 0;
  const std::vector<DrawCall> *draws = nullptr;
  /** Enables bounding-sphere rejection for this depth-only pass. */
  bool frustum_culling = false;
  /** View-projection matrix defining the depth pass culling volume. */
  Mat4 culling_view_projection = Mat4(1.0f);
  PassParameters pass_parameters;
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

/** Worker partitioning settings for visibility and graphics command recording. */
struct RenderThreadingConfig {
  /** Enables worker-assisted visibility preparation and command recording. */
  bool enabled = false;
  /** Worker count, or zero to reserve two hardware threads automatically. */
  uint32_t worker_count = 0;
  /** Minimum source draws assigned to a useful worker job. */
  uint32_t min_draws_per_job = 128;
  /** Hard upper bound for jobs emitted by one scene pass. */
  uint32_t max_jobs_per_pass = 64;
  /** Records prepared graphics draws into backend-native secondary lists. */
  bool record_secondary_command_buffers = true;
  /** Minimum prepared draws assigned to one secondary recording job. */
  uint32_t min_draws_per_recording_job = 64;
  /** Hard upper bound for secondary command buffers emitted by one pass. */
  uint32_t max_secondary_command_buffers_per_pass = 8;
};

/** Latest worker, fallback, visibility, instancing, queue, and timing data. */
struct RenderThreadingStats {
  bool requested_enabled = false;
  bool active = false;
  bool fallback = false;
  std::string fallback_reason;
  uint32_t worker_count = 0;
  /** Visibility jobs completed this frame. */
  uint32_t visibility_job_count = 0;
  /** Secondary graphics recording jobs completed this frame. */
  uint32_t command_recording_job_count = 0;
  /** Total worker jobs retained for compatibility with existing tooling. */
  uint32_t job_count = 0;
  size_t source_draw_count = 0;
  size_t visible_draw_count = 0;
  size_t submitted_draw_count = 0;
  size_t instanced_batch_count = 0;
  size_t instanced_instance_count = 0;
  size_t draw_reduction_count = 0;
  size_t queue_high_watermark = 0;
  size_t prepared_draw_count = 0;
  size_t secondary_command_buffer_count = 0;
  /** Serial or worker-assisted visibility preparation wall time. */
  double prepare_cpu_time_ms = 0.0;
  /** Calling-thread wait/help interval; included in prepare_cpu_time_ms. */
  double worker_wait_time_ms = 0.0;
  /** Calling-thread automatic-instancing and transient-upload wall time. */
  double auto_instancing_cpu_time_ms = 0.0;
  /** Main-thread pipeline, descriptor, and push-data preparation wall time. */
  double command_prepare_cpu_time_ms = 0.0;
  /** Parallel secondary recording wall time, including caller wait/help. */
  double command_record_cpu_time_ms = 0.0;
  /** Caller wait/help interval for secondary recording jobs. */
  double command_record_wait_time_ms = 0.0;
};

/**
 * @brief Abstract interface for renderer management.
 */
class IRenderer {
public:
  /** Uploads an immutable Gaussian asset. Failure returns an invalid handle.
   * Call on the renderer owner thread, outside frame recording. */
  virtual GaussianHandle CreateGaussianAsset(const struct GaussianAssetData &) { return {}; }
  /** Retires GPU storage. Caller must first drain CPU frame snapshots referencing
   * this handle, and detach/replace components. */
  virtual void DestroyGaussianAsset(GaussianHandle) {}
  /** Appends the Gaussian composite to explicit HDR/depth graph outputs.
   * Offscreen callers provide real target dimensions and complete view/projection
   * matrices in frame.views. Call after opaque and before ordinary transparency.
   * Default Forward scenes invoke this automatically. */
  virtual SceneRenderGraphOutputs AddGaussianSplatPasses(RenderGraph &, uint32_t,
      const RenderFrameData &, SceneRenderGraphOutputs inputs, uint32_t, uint32_t) { return inputs; }
  /** Callback used to append late graph passes after scene rendering. */
  using LateRenderGraphCallback =
      std::function<void(RenderGraph &, const RenderFrameData &, uint32_t)>;
  using BackbufferOverlayCallback = std::function<void(IRHICommandBuffer *)>;

  /** Allows destruction through the renderer interface. */
  virtual ~IRenderer() = default;

  /**
   * Initializes renderer state and logical shader resolution.
   *
   * @param device Active rendering device.
   * @param swapchain Active presentation swapchain.
   * @param resource_locator Locator that must outlive the renderer.
   */
  virtual bool Initialize(IRHIDevice *device, IRHISwapchain *swapchain,
                          const ResourceLocator &resource_locator) = 0;
  /** Records and submits rendering for one extracted frame. */
  virtual bool RenderFrame(IRHICommandBuffer *command_buffer,
                           uint32_t image_index, uint32_t frame_index,
                           const RenderFrameData &frame_data,
                           RenderGraph *graph = nullptr) = 0;
  /** Reclaims per-frame bindings, waits idle, or releases all resources. */
  virtual void ResetBindGroupPool(uint32_t frame_index) = 0;
  virtual void WaitIdle() = 0;
  /** Name of the adapter actually selected by the active RHI device. */
  virtual std::string GetDeviceName() const { return {}; }
  virtual void Cleanup() = 0;
  /** Sets optional overlay and late-graph callbacks. */
  virtual void
  SetOverlayCallback(std::function<void(IRHICommandBuffer *)> callback) = 0;
  virtual void SetLateRenderGraphCallback(LateRenderGraphCallback callback) = 0;
  /** Sets non-owning performance/post/deferred integrations. */
  virtual void SetPerformanceStats(PerformanceStats *stats) = 0;
  virtual void SetPostProcessing(PostProcessing *post_processing) = 0;
  virtual void SetDeferredRendering(DeferredRendering *deferred_rendering) = 0;
  /** Configures and inspects transient pooling. */
  virtual void
  SetRenderGraphTransientPoolPolicy(RenderGraphTransientPoolPolicy policy) = 0;
  virtual RenderGraphTransientPoolPolicy
  GetRenderGraphTransientPoolPolicy() const = 0;
  virtual RenderGraphTransientPoolTelemetry
  GetRenderGraphTransientPoolTelemetry() const = 0;
  /** Configures and inspects render worker execution. */
  virtual void SetRenderThreadingConfig(RenderThreadingConfig config) = 0;
  virtual RenderThreadingConfig GetRenderThreadingConfig() const = 0;
  virtual void SetMultithreadedRenderingEnabled(bool enabled) = 0;
  virtual bool IsMultithreadedRenderingEnabled() const = 0;
  virtual RenderThreadingStats GetRenderThreadingStats() const = 0;
  /**
   * Enables or disables conservative CPU automatic instancing.
   *
   * This optimization is independent of worker-assisted rendering. Disabling
   * it preserves one submitted draw per visible source draw, which is useful
   * for profiling native command-recording scalability.
   */
  virtual void SetAutomaticInstancingEnabled(bool enabled) = 0;
  /** Returns whether conservative CPU automatic instancing is enabled. */
  virtual bool IsAutomaticInstancingEnabled() const = 0;

protected:
  IRenderer() = default;

public:
  // ========== Resource Management ==========

  /** Loads a logical Slang shader resource and reflects an entry point. */
  virtual ShaderModuleHandle
  LoadShaderModule(const std::string &resource_identifier,
                   const std::string &entry_point,
                   const std::vector<RHIShaderDefine> &defines = {},
                   bool force_runtime_compile = false) = 0;
  /** Reflects an entry point from a logical Slang shader resource. */
  virtual bool ReflectShaderModuleLayout(
      const std::string &resource_identifier, const std::string &entry_point,
      ShaderLayout *out_layout, RHIShaderStage *out_stage,
      const std::vector<RHIShaderDefine> &defines = {}) = 0;
  /** Creates a material-facing Shader and all declared pass programs. */
  virtual ShaderHandle CreateShader(const ShaderDesc &desc) = 0;
  /** Atomically replaces a Shader description while preserving its handle. */
  virtual bool ReloadShader(ShaderHandle shader, const ShaderDesc &desc) = 0;
  /** Returns the monotonically increasing version of a Shader handle. */
  virtual uint64_t GetShaderVersion(ShaderHandle shader) const = 0;
  /** Creates a stable renderer-owned Material resource. */
  virtual MaterialHandle CreateMaterialResource(const Material &material) = 0;
  virtual bool UpdateMaterialResource(MaterialHandle handle,
                                      const Material &material) = 0;
  virtual Material *GetMaterialResource(MaterialHandle handle) = 0;
  virtual const Material *GetMaterialResource(MaterialHandle handle) const = 0;
  virtual void DestroyMaterialResource(MaterialHandle handle) = 0;
  virtual MaterialHandle
  CreateMaterialInstanceResource(const MaterialInstance &instance) = 0;
  virtual bool
  UpdateMaterialInstanceResource(MaterialHandle handle,
                                 const MaterialInstance &instance) = 0;
  virtual const MaterialInstance *
  GetMaterialInstanceResource(MaterialHandle handle) const = 0;
  virtual bool ResolveMaterialResource(MaterialHandle handle,
                                       Material *resolved) const = 0;
  /** Resolves a pass pipeline from Material code, keywords, and state. */
  virtual PipelineHandle GetMaterialPassPipeline(MaterialHandle material,
                                                 ShaderPassType pass_type) = 0;
  virtual PipelineHandle
  GetMaterialPassPipeline(MaterialHandle material,
                          const std::string &pass_name) = 0;
  /** Returns immutable metadata for a high-level Shader. */
  virtual const ShaderDesc *GetShaderDesc(ShaderHandle shader) const = 0;
  /** Releases a high-level Shader resource. */
  virtual void DestroyShader(ShaderHandle shader) = 0;
  /** Creates immutable renderer mesh data. */
  virtual MeshHandle CreateMesh(const MeshData &mesh_data) = 0;
  /** Creates graphics or compute pipelines. */
  virtual PipelineHandle
  CreateGraphicsPipeline(ShaderModuleHandle vertex_shader,
                         ShaderModuleHandle fragment_shader) = 0;
  virtual PipelineHandle
  CreateGraphicsPipeline(const GraphicsPipelineDesc &desc) = 0;
  virtual PipelineHandle
  CreateComputePipeline(ShaderModuleHandle compute_shader) = 0;
  TechniqueHandle CreateGraphicsTechnique(const GraphicsPipelineDesc &desc) {
    return {CreateGraphicsPipeline(desc)};
  }
  TechniqueHandle CreateComputeTechnique(ShaderModuleHandle compute_shader) {
    return {CreateComputePipeline(compute_shader)};
  }
  /** Creates, updates, and reads renderer buffers. */
  virtual BufferHandle CreateBuffer(const RHIBufferDesc &desc) = 0;
  virtual bool UpdateBuffer(BufferHandle buffer, const void *data, size_t size,
                            size_t offset = 0) = 0;
  virtual bool ReadBuffer(BufferHandle buffer, void *out_data, size_t size,
                          size_t offset = 0) const = 0;
  /** Creates, updates, or destroys instance-data buffers. */
  virtual InstanceBufferHandle
  CreateInstanceBuffer(const std::vector<InstanceData> &instances) = 0;
  virtual bool
  UpdateInstanceBuffer(InstanceBufferHandle buffer,
                       const std::vector<InstanceData> &instances) = 0;
  virtual void DestroyInstanceBuffer(InstanceBufferHandle buffer) = 0;
  /** Records one compute dispatch. */
  virtual bool DispatchCompute(IRHICommandBuffer *command_buffer,
                               TechniqueHandle technique,
                               uint32_t group_count_x, uint32_t group_count_y,
                               uint32_t group_count_z,
                               const PassParameters &parameters = {}) = 0;
  /** Records depth-only, scene, MRT, fullscreen, or overlay passes. */
  virtual bool RenderDepthPass(IRHICommandBuffer *command_buffer,
                               TechniqueHandle technique,
                               IRHITexture *depth_texture, uint32_t layer,
                               uint32_t width, uint32_t height,
                               const std::vector<DrawCall> &draws,
                               const PassParameters &pass_parameters = {}) = 0;
  virtual bool RenderDepthPass(IRHICommandBuffer *command_buffer,
                               const DepthRenderPassDesc &desc) = 0;
  virtual bool RenderScenePass(IRHICommandBuffer *command_buffer,
                               uint32_t image_index,
                               const SceneRenderPassDesc &desc) = 0;
  virtual bool RenderScenePassMRT(IRHICommandBuffer *command_buffer,
                                  uint32_t image_index,
                                  const MRTSceneRenderPassDesc &desc) = 0;
  virtual bool RenderFullscreenPass(IRHICommandBuffer *command_buffer,
                                    uint32_t image_index,
                                    const FullscreenPassDesc &desc) = 0;
  virtual bool
  RenderBackbufferOverlayPass(IRHICommandBuffer *command_buffer,
                              uint32_t image_index,
                              BackbufferOverlayCallback callback,
                              RenderGraphAttachmentOps color_attachment_ops =
                                  RenderGraphAttachmentOps::LoadStore()) = 0;
  /** Destroys renderer-owned shader, mesh, pipeline, and buffer resources. */
  virtual void DestroyShaderModule(ShaderModuleHandle shader) = 0;
  virtual void DestroyMesh(MeshHandle mesh) = 0;
  virtual void DestroyPipeline(PipelineHandle pipeline) = 0;
  void DestroyTechnique(TechniqueHandle technique) {
    if (technique.IsValid()) {
      DestroyPipeline(technique.pipeline);
    }
  }
  virtual void DestroyBuffer(BufferHandle buffer) = 0;
  /** Invalidates a buffer handle immediately and retains its native storage
   * until every previously used frame slot has crossed a GPU completion fence.
   * Use when replacing a buffer between frames instead of waiting for GPU idle.
   * Stop referring to the old handle before calling this; already submitted
   * commands remain valid, but an unexecuted graph must not resolve that handle.
   * Before the renderer has used any frame slot, release is immediate.
   * Calls follow the renderer's ordinary single-owner resource API contract.
   */
  virtual void RetireBuffer(BufferHandle buffer) = 0;
  /**
   * Adopts exclusive ownership of an uploaded texture and sampler.
   *
   * The renderer keeps both RHI objects alive until DestroyTexture or renderer
   * shutdown. Ordinary asset loading must use this ownership-transfer path.
   */
  virtual TextureHandle
  AdoptTexture(std::unique_ptr<IRHITexture> texture,
               std::unique_ptr<IRHISampler> sampler) = 0;
  /**
   * Registers externally owned texture objects without taking ownership.
   *
   * The caller must keep both objects alive until the returned handle is
   * destroyed. This is reserved for tightly scoped renderer helpers whose
   * native resources have an explicit enclosing lifetime.
   */
  virtual TextureHandle RegisterBorrowedTexture(IRHITexture *texture,
                                                IRHISampler *sampler) = 0;
  virtual TextureHandle CreateRenderTexture(const RenderTextureDesc &desc) = 0;
  virtual bool ResizeRenderTexture(TextureHandle texture, uint32_t width,
                                   uint32_t height) = 0;
  virtual bool GetTextureInfo(TextureHandle texture,
                              TextureInfo *info) const = 0;
  virtual bool GetTextureBinding(TextureHandle texture,
                                 TextureBindingInfo *binding) const = 0;
  virtual void DestroyTexture(TextureHandle texture) = 0;
  /** Invalidates a texture handle while retaining owned native texture/sampler
   * resources until previously used frame slots complete. Same between-frame
   * lifetime contract as RetireBuffer; borrowed native objects still require
   * their external owner to outlive all GPU uses. */
  virtual void RetireTexture(TextureHandle texture) = 0;
  /** Returns current render extent and backbuffer format. */
  virtual uint32_t GetRenderWidth() const = 0;
  virtual uint32_t GetRenderHeight() const = 0;
  virtual RHIFormat GetBackbufferFormat() const = 0;
  /** Arm only the next extracted frame. The caller reads the image after its fence. */
  virtual bool SupportsStillPhoto(const RenderFrameData &) { return false; }
  virtual void PrepareStillPhoto(const StillPhotoSettings &) {}
  /** Consume the recorded target on success. A null result leaves it
   * available to ReadStillPhoto after waiting for this frame. */
  virtual std::unique_ptr<IRHIImageReadback>
  RecordStillPhotoReadback(IRHICommandBuffer &) { return {}; }
  virtual bool ReadStillPhoto(RHISwapchainCapture &) { return false; }
};
} // namespace leisure

#endif
