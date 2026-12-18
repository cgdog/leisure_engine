#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "leisure/rhi/rhi_buffer.h"
#include "leisure/rhi/rhi_image_readback.h"
#include "leisure/rhi/rhi_texture.h"

namespace leisure {

class IRHIPipeline;
class IRHIBindGroup;
class IRHISwapchain;
class IRHITimestampQueryPool;
class IRHICommandBuffer;
enum class RHIPipelineBindPoint : uint32_t;

/** Native recording level hidden behind the backend-neutral RHI. */
enum class RHICommandBufferLevel : uint8_t {
  /** Queue-submittable command buffer that owns pass and barrier commands. */
  Primary,
  /** Graphics-only command buffer executed by an active primary render pass. */
  Secondary,
};

/** Immutable command-buffer allocation request. */
struct RHICommandBufferDesc {
  /** Primary buffers are queue-submittable; secondary buffers are not. */
  RHICommandBufferLevel level = RHICommandBufferLevel::Primary;
  /** Optional backend object/debug label. */
  std::string debug_name;
};

/** Declares where draw commands for an active render pass are recorded. */
enum class RHIRenderingContents : uint8_t {
  /** Draw commands are recorded directly into the primary command buffer. */
  Inline,
  /** Draw commands come only from executed secondary command buffers. */
  SecondaryCommandBuffers,
};

/** Render-target compatibility inherited by one secondary command buffer. */
struct RHIRenderingInheritanceInfo {
  /** Ordered color attachment formats for the active render pass. */
  std::vector<RHIFormat> color_attachment_formats;
  /** Active depth format, or Undefined when no depth attachment is bound. */
  RHIFormat depth_attachment_format = RHIFormat::Undefined;
  /** Rasterization sample count shared by attachments and pipelines. */
  uint32_t sample_count = 1;
  /** Multiview mask; zero selects ordinary single-view rendering. */
  uint32_t view_mask = 0;
};

/** Begin parameters for a primary or secondary command buffer. */
struct RHICommandBufferBeginInfo {
  /** Active primary owner; required only for secondary recording. */
  IRHICommandBuffer *primary = nullptr;
  /** Active render-target compatibility for secondary recording. */
  RHIRenderingInheritanceInfo rendering;
};

enum class RHIBufferState : uint8_t {
  Undefined,
  VertexRead,
  IndexRead,
  ConstantRead,
  ShaderRead,
  ShaderWrite,
  CopySource,
  CopyDestination,
  IndirectArgument,
};

enum class RHIAttachmentLoadOp : uint8_t {
  Load,
  Clear,
  DontCare,
};

enum class RHIAttachmentStoreOp : uint8_t {
  Store,
  DontCare,
};

struct RHIAttachmentClearValue {
  std::array<float, 4> color = {0.0f, 0.0f, 0.0f, 0.0f};
  float depth = 1.0f;
  uint32_t stencil = 0;
};

struct RHIAttachmentOps {
  /** Depth attachment is tested only. Requires Load/Store and a non-writing PSO.
   * Ignored for color attachments; native depth view/state must be read-only. */
  bool depth_read_only = false;
  RHIAttachmentLoadOp load_op = RHIAttachmentLoadOp::Load;
  RHIAttachmentStoreOp store_op = RHIAttachmentStoreOp::Store;
  RHIAttachmentClearValue clear_value;

  static RHIAttachmentOps LoadStore() { return {}; }

  static RHIAttachmentOps ClearColorStore(float r, float g, float b, float a) {
    RHIAttachmentOps ops;
    ops.load_op = RHIAttachmentLoadOp::Clear;
    ops.store_op = RHIAttachmentStoreOp::Store;
    ops.clear_value.color = {r, g, b, a};
    return ops;
  }

  static RHIAttachmentOps ClearDepthStore(float depth, uint32_t stencil = 0) {
    RHIAttachmentOps ops;
    ops.load_op = RHIAttachmentLoadOp::Clear;
    ops.store_op = RHIAttachmentStoreOp::Store;
    ops.clear_value.depth = depth;
    ops.clear_value.stencil = stencil;
    return ops;
  }

  static RHIAttachmentOps DontCare() {
    RHIAttachmentOps ops;
    ops.load_op = RHIAttachmentLoadOp::DontCare;
    ops.store_op = RHIAttachmentStoreOp::DontCare;
    return ops;
  }
};

enum class RHITextureAspect : uint8_t {
  Color,
  Depth,
  Stencil,
  DepthStencil,
};

struct RHITextureBarrier {
  IRHITexture *texture = nullptr;
  RHITextureState before_state = RHITextureState::Undefined;
  RHITextureState after_state = RHITextureState::Undefined;
  uint32_t base_mip = 0;
  /** Zero selects every remaining mip level. */
  uint32_t mip_count = 0;
  uint32_t base_layer = 0;
  /** Zero selects every remaining array layer. */
  uint32_t layer_count = 1;
  RHITextureAspect aspect = RHITextureAspect::Color;
};

struct RHIBackbufferBarrier {
  IRHISwapchain *swapchain = nullptr;
  uint32_t image_index = 0;
  RHITextureState before_state = RHITextureState::Present;
  RHITextureState after_state = RHITextureState::Present;
};

struct RHIBufferBarrier {
  IRHIBuffer *buffer = nullptr;
  RHIBufferState before_state = RHIBufferState::Undefined;
  RHIBufferState after_state = RHIBufferState::Undefined;
  size_t offset = 0;
  /** Zero selects every remaining byte. */
  size_t size = 0;
};

/**
 * @brief Abstract interface for command buffer management.
 *
 * Provides a backend-independent abstraction for:
 * - Command buffer allocation and deallocation
 * - Recording rendering commands (clear, draw, bind pipeline, etc.)
 * - Submitting commands to GPU queues
 * - Synchronization with semaphores and fences
 */
class IRHICommandBuffer : public IRHIObject {
public:
  /**
   * Secondary buffers are graphics-only: debug labels, graphics pipeline and
   * resource binding, dynamic viewport/scissor state, transient shader data,
   * and draw calls are valid. Render-pass ownership, clears, barriers,
   * compute dispatch, and timestamp commands remain primary-only.
   */
  /**
   * @brief Virtual destructor.
   */
  virtual ~IRHICommandBuffer() = default;

  /**
   * @brief Begins recording commands into the command buffer.
   *
   * @return true if recording begins successfully.
   */
  virtual bool Begin(const RHICommandBufferBeginInfo &begin_info = {}) = 0;

  /** Returns the immutable allocation level of this command buffer. */
  virtual RHICommandBufferLevel GetLevel() const = 0;

  /** Record a copy outside rendering on a primary command buffer. Restore
   * the source state. A null result records nothing and permits fallback.
   * The source must belong to this device and survive GPU execution. */
  virtual std::unique_ptr<IRHIImageReadback>
  RecordImageReadback(const RHIImageReadbackSource &) { return {}; }

  /**
   * @brief Ends recording commands.
   *
   * @return true if recording ends successfully.
   */
  virtual bool End() = 0;

  /**
   * @brief Clears the render target with specified color.
   *
   * @param clear_color RGBA color values (0.0 - 1.0).
   * @return true if clear command is recorded successfully.
   */
  virtual bool Clear(const float clear_color[4]) = 0;

  /**
   * @brief Begins a backend debug/profiling label scope.
   *
   * Implementations should treat unsupported debug marker extensions as
   * a successful no-op so instrumentation does not change rendering
   * behavior.
   */
  virtual bool BeginDebugLabel(std::string_view label) = 0;

  /**
   * @brief Ends the current backend debug/profiling label scope.
   */
  virtual bool EndDebugLabel() = 0;

  /**
   * @brief Begins rendering into a swapchain image.
   *
   * This is the preferred backend-neutral path for backbuffer passes.
   */
  virtual bool BeginSwapchainRendering(IRHISwapchain *swapchain,
                                       uint32_t image_index,
                                       const float clear_color[4] = nullptr,
                                       bool use_depth_attachment = false,
                                       RHIRenderingContents contents =
                                           RHIRenderingContents::Inline) = 0;
  virtual bool
  BeginSwapchainRendering(IRHISwapchain *swapchain, uint32_t image_index,
                          const RHIAttachmentOps &color_ops,
                          bool use_depth_attachment = false,
                          const RHIAttachmentOps &depth_ops =
                              RHIAttachmentOps::ClearDepthStore(1.0f),
                          RHIRenderingContents contents =
                              RHIRenderingContents::Inline) = 0;

  /**
   * @brief Ends rendering into a swapchain image.
   */
  virtual bool EndSwapchainRendering(IRHISwapchain *swapchain,
                                     uint32_t image_index) = 0;

  /** Executes closed secondary buffers in the supplied draw order. */
  virtual bool ExecuteSecondaryCommandBuffers(
      const std::vector<IRHICommandBuffer *> &command_buffers) = 0;

  /**
   * @brief Sets or clears the active swapchain depth attachment.
   *
   * This keeps ordinary engine code on the typed swapchain path.
   */
  virtual void SetSwapchainDepthAttachment(IRHISwapchain *swapchain,
                                           bool enabled = true) = 0;

  /**
   * @brief Binds a backend-owned pipeline object.
   *
   * This is the preferred backend-neutral path for ordinary rendering
   * and conformance code.
   */
  virtual bool BindPipeline(IRHIPipeline *pipeline) = 0;

  /**
   * @brief Binds a vertex buffer.
   *
   * @param binding Binding index.
   * @param buffer Backend-neutral RHI buffer.
   * @param offset Offset in bytes from the start of the buffer.
   * @return true if binding succeeds.
   */
  virtual bool BindVertexBuffer(uint32_t binding, IRHIBuffer *buffer,
                                uint64_t offset) = 0;

  /**
   * @brief Binds an index buffer.
   *
   * @param buffer Backend-neutral RHI buffer.
   * @param offset Offset in bytes from the start of the buffer.
   * @return true if binding succeeds.
   */
  virtual bool BindIndexBuffer(IRHIBuffer *buffer, uint64_t offset) = 0;

  /**
   * @brief Sets the viewport state.
   *
   * @param x Viewport x offset.
   * @param y Viewport y offset.
   * @param width Viewport width.
   * @param height Viewport height.
   * @param min_depth Minimum depth value (0.0 to 1.0).
   * @param max_depth Maximum depth value (0.0 to 1.0).
   * @return true if setting succeeds.
   */
  virtual bool SetViewport(float x, float y, float width, float height,
                           float min_depth = 0.0f, float max_depth = 1.0f) = 0;

  /**
   * @brief Sets the scissor rectangle.
   *
   * @param x Scissor x offset.
   * @param y Scissor y offset.
   * @param width Scissor width.
   * @param height Scissor height.
   * @return true if setting succeeds.
   */
  virtual bool SetScissor(int32_t x, int32_t y, uint32_t width,
                          uint32_t height) = 0;

  /**
   * @brief Binds short-lived per-draw or per-dispatch shader data.
   *
   * The bytes remain an engine-level transient-data contract. Backends may use
   * native push constants, set-bytes storage, or frame-local constant buffers;
   * callers must not infer a native binding mechanism from this operation.
   */
  virtual bool SetTransientShaderData(IRHIPipeline *pipeline,
                                      uint32_t stage_flags, uint32_t offset,
                                      uint32_t size, const void *data) = 0;

  /**
   * @brief Executes a draw command.
   *
   * @param vertex_count Number of vertices to draw.
   * @param instance_count Number of instances to draw (default: 1).
   * @param first_vertex Index of the first vertex (default: 0).
   * @param first_instance Index of the first instance (default: 0).
   * @return true if draw command is recorded successfully.
   */
  virtual bool Draw(uint32_t vertex_count, uint32_t instance_count = 1,
                    uint32_t first_vertex = 0, uint32_t first_instance = 0) = 0;

  /**
   * @brief Executes a draw command with indexed vertices.
   *
   * @param index_count Number of indices to draw.
   * @param instance_count Number of instances to draw (default: 1).
   * @param first_index Index of the first index (default: 0).
   * @param vertex_offset Value added to the vertex index before indexing into
   * the vertex buffer (default: 0).
   * @param first_instance Index of the first instance (default: 0).
   * @return true if draw command is recorded successfully.
   */
  virtual bool DrawIndexed(uint32_t index_count, uint32_t instance_count = 1,
                           uint32_t first_index = 0, int32_t vertex_offset = 0,
                           uint32_t first_instance = 0) = 0;

  /**
   * @brief Binds a typed bind group using the pipeline object's layout.
   */
  virtual bool BindBindGroup(IRHIPipeline *pipeline, IRHIBindGroup *bind_group,
                             uint32_t set_index = 0) = 0;

  /**
   * @brief Dispatches compute workgroups.
   */
  virtual bool Dispatch(uint32_t group_count_x, uint32_t group_count_y,
                        uint32_t group_count_z) = 0;

  /**
   * @brief Makes compute shader writes visible to subsequent GPU commands.
   */
  virtual bool ComputeMemoryBarrier() = 0;

  /**
   * @brief Applies explicit backend-neutral resource barriers.
   *
   * This is the RenderGraph-facing synchronization path. Texture and
   * backbuffer barriers transition backend image state, while buffer
   * barriers make read/write memory dependencies visible to later
   * commands.
   */
  virtual bool ResourceBarrier(
      const std::vector<RHITextureBarrier> &texture_barriers,
      const std::vector<RHIBufferBarrier> &buffer_barriers,
      const std::vector<RHIBackbufferBarrier> &backbuffer_barriers = {}) = 0;

  /**
   * @brief Resets a timestamp query range before writing timestamps.
   */
  virtual bool ResetTimestampQueries(IRHITimestampQueryPool *query_pool,
                                     uint32_t first_query = 0,
                                     uint32_t query_count = 0) {
    (void)query_pool;
    (void)first_query;
    (void)query_count;
    return false;
  }

  /**
   * @brief Writes a timestamp at the current point in command execution.
   */
  virtual bool WriteTimestamp(IRHITimestampQueryPool *query_pool,
                              uint32_t query_index) {
    (void)query_pool;
    (void)query_index;
    return false;
  }

  /**
   * @brief Resolves a completed timestamp range for later CPU readback.
   *
   * Backends whose query results are directly readable may keep the default
   * no-op. Backends such as D3D12 override this to batch one resolve after all
   * timestamps have been written instead of resolving every individual query.
   */
  virtual bool ResolveTimestampQueries(IRHITimestampQueryPool *query_pool,
                                       uint32_t first_query = 0,
                                       uint32_t query_count = 0) {
    (void)query_pool;
    (void)first_query;
    (void)query_count;
    return true;
  }

  /**
   * @brief Begins a depth-only rendering pass targeting one texture layer.
   */
  virtual bool BeginDepthRendering(IRHITexture *texture, uint32_t layer,
                                   uint32_t width, uint32_t height,
                                   float clear_depth = 1.0f,
                                   RHIRenderingContents contents =
                                       RHIRenderingContents::Inline) = 0;
  virtual bool BeginDepthRendering(IRHITexture *texture, uint32_t layer,
                                   uint32_t width, uint32_t height,
                                   const RHIAttachmentOps &depth_ops,
                                   RHIRenderingContents contents =
                                       RHIRenderingContents::Inline) = 0;

  /**
   * @brief Ends a depth-only pass and makes the layer shader-readable.
   */
  virtual bool EndDepthRendering(IRHITexture *texture, uint32_t layer) = 0;

  /**
   * @brief Begins rendering into engine-owned color/depth textures.
   */
  virtual bool BeginTextureRendering(IRHITexture *color_texture,
                                     IRHITexture *depth_texture, uint32_t width,
                                     uint32_t height,
                                     const float clear_color[4] = nullptr,
                                     float clear_depth = 1.0f,
                                     RHIRenderingContents contents =
                                         RHIRenderingContents::Inline) = 0;
  virtual bool
  BeginTextureRendering(IRHITexture *color_texture, IRHITexture *depth_texture,
                        uint32_t width, uint32_t height,
                        const RHIAttachmentOps &color_ops,
                        const RHIAttachmentOps &depth_ops =
                            RHIAttachmentOps::ClearDepthStore(1.0f),
                        RHIRenderingContents contents =
                            RHIRenderingContents::Inline) = 0;
  virtual bool
  BeginTextureRendering(const std::vector<IRHITexture *> &color_textures,
                        IRHITexture *depth_texture, uint32_t width,
                        uint32_t height, const float clear_color[4] = nullptr,
                        float clear_depth = 1.0f,
                        RHIRenderingContents contents =
                            RHIRenderingContents::Inline) = 0;
  virtual bool
  BeginTextureRendering(const std::vector<IRHITexture *> &color_textures,
                        IRHITexture *depth_texture, uint32_t width,
                        uint32_t height, const RHIAttachmentOps &color_ops,
                        const RHIAttachmentOps &depth_ops =
                            RHIAttachmentOps::ClearDepthStore(1.0f),
                        RHIRenderingContents contents =
                            RHIRenderingContents::Inline) = 0;

  /**
   * @brief Ends texture rendering and makes written attachments readable.
   */
  virtual bool EndTextureRendering(IRHITexture *color_texture,
                                   IRHITexture *depth_texture) = 0;
  virtual bool
  EndTextureRendering(const std::vector<IRHITexture *> &color_textures,
                      IRHITexture *depth_texture) = 0;

  /**
   * @brief Resets the command buffer to initial state.
   *
   * This should be called before Begin() to ensure the command buffer
   * is in a valid state for recording new commands.
   */
  virtual void Reset() = 0;

protected:
  IRHICommandBuffer() = default;
};
} // namespace leisure
