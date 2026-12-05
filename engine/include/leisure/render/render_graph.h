#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <limits>
#include <memory>
#include <span>
#include <string>
#include <type_traits>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include "leisure/render/handles.h"
#include "leisure/render/render_texture.h"
#include "leisure/rhi/rhi_buffer.h"

namespace leisure {

class IRHICommandBuffer;
class IRHITimestampQueryPool;
class IRenderer;
struct RenderFrameData;
struct RenderGraphCompileResult;
class RenderGraphCompiler;
class RenderGraphExecutor;

/** Kind of external or transient resource referenced by a RenderGraph. */
enum class RenderGraphResourceType : uint8_t {
  Texture,
  TransientTexture,
  Buffer,
  TransientBuffer,
  Backbuffer,
};

/** Declared texture usage within one graph pass. */
enum class RenderGraphTextureAccess : uint8_t {
  SampledRead,
  StorageRead,
  StorageWrite,
  ColorAttachment,
  DepthRead,
  DepthWrite,
  TransferSource,
  TransferDestination,
  Present,
};

/** Texture planes addressed by a graph texture view. */
enum class RenderGraphTextureAspect : uint8_t {
  Color,
  Depth,
  Stencil,
  DepthStencil,
};

/** Half-open mip/layer interval selected from one logical texture. */
struct RenderGraphTextureSubresourceRange {
  uint32_t base_mip = 0;
  uint32_t mip_count = UINT32_MAX;
  uint32_t base_layer = 0;
  uint32_t layer_count = UINT32_MAX;
  RenderGraphTextureAspect aspect = RenderGraphTextureAspect::Color;

  bool operator==(const RenderGraphTextureSubresourceRange &) const = default;
};

/** Declared buffer usage within one graph pass. */
enum class RenderGraphBufferAccess : uint8_t {
  UniformRead,
  StorageRead,
  StorageWrite,
  VertexRead,
  IndexRead,
  IndirectRead,
  TransferSource,
  TransferDestination,
};

/** Backend-independent resource state produced by graph compilation. */
enum class RenderGraphResourceState : uint8_t {
  Unknown,
  SampledTextureRead,
  StorageTextureRead,
  StorageTextureWrite,
  ColorAttachment,
  DepthRead,
  DepthWrite,
  TransferTextureSource,
  TransferTextureDestination,
  Present,
  UniformBufferRead,
  StorageBufferRead,
  StorageBufferWrite,
  VertexBufferRead,
  IndexBufferRead,
  IndirectBufferRead,
  TransferBufferSource,
  TransferBufferDestination,
};

/** Severity of a structured RenderGraph compile diagnostic. */
enum class RenderGraphDiagnosticSeverity : uint8_t {
  Warning,
  Error,
};

/** Stable category for RenderGraph validation and compilation failures. */
enum class RenderGraphDiagnosticCode : uint8_t {
  InvalidTransientTexture,
  InvalidTransientBuffer,
  InvalidTextureDescription,
  InvalidBufferDescription,
  TransientReadBeforeWrite,
  InvalidAttachmentLoad,
  InvalidAttachmentFormat,
  InvalidTextureUsage,
  InvalidSubresourceRange,
  InvalidImportState,
  InvalidExport,
  StaleResourceVersion,
  ConflictingPassAccess,
};

/** Attachment contents operation performed before a pass. */
enum class RenderGraphLoadOp : uint8_t {
  Unspecified,
  Load,
  Clear,
  DontCare,
};

/** Attachment contents operation performed after a pass. */
enum class RenderGraphStoreOp : uint8_t {
  Unspecified,
  Store,
  DontCare,
};

/** Color or depth/stencil value used by an attachment clear operation. */
struct RenderGraphClearValue {
  /** RGBA color clear value. */
  std::array<float, 4> color = {0.0f, 0.0f, 0.0f, 0.0f};
  /** Depth clear value. */
  float depth = 1.0f;
  /** Stencil clear value. */
  uint32_t stencil = 0;

  /** Creates an RGBA color clear value. */
  static RenderGraphClearValue Color(float r, float g, float b, float a) {
    RenderGraphClearValue value;
    value.color = {r, g, b, a};
    return value;
  }

  /** Creates a depth/stencil clear value. */
  static RenderGraphClearValue Depth(float depth, uint32_t stencil = 0) {
    RenderGraphClearValue value;
    value.depth = depth;
    value.stencil = stencil;
    return value;
  }
};

/** Load, store, and clear behavior for one graph attachment use. */
struct RenderGraphAttachmentOps {
  /** Operation applied before rendering. */
  RenderGraphLoadOp load_op = RenderGraphLoadOp::Unspecified;
  /** Operation applied after rendering. */
  RenderGraphStoreOp store_op = RenderGraphStoreOp::Unspecified;
  /** Value used when load_op is Clear. */
  RenderGraphClearValue clear_value;

  /** Preserves existing contents and stores pass output. */
  static RenderGraphAttachmentOps LoadStore() {
    RenderGraphAttachmentOps ops;
    ops.load_op = RenderGraphLoadOp::Load;
    ops.store_op = RenderGraphStoreOp::Store;
    return ops;
  }

  /** Clears before rendering and stores pass output. */
  static RenderGraphAttachmentOps
  ClearStore(RenderGraphClearValue clear_value) {
    RenderGraphAttachmentOps ops;
    ops.load_op = RenderGraphLoadOp::Clear;
    ops.store_op = RenderGraphStoreOp::Store;
    ops.clear_value = clear_value;
    return ops;
  }

  /** Convenience ClearStore operation for an RGBA color. */
  static RenderGraphAttachmentOps ClearColorStore(float r, float g, float b,
                                                  float a) {
    return ClearStore(RenderGraphClearValue::Color(r, g, b, a));
  }

  /** Convenience ClearStore operation for depth/stencil. */
  static RenderGraphAttachmentOps ClearDepthStore(float depth,
                                                  uint32_t stencil = 0) {
    return ClearStore(RenderGraphClearValue::Depth(depth, stencil));
  }

  /** Discards both previous contents and pass output. */
  static RenderGraphAttachmentOps DontCare() {
    RenderGraphAttachmentOps ops;
    ops.load_op = RenderGraphLoadOp::DontCare;
    ops.store_op = RenderGraphStoreOp::DontCare;
    return ops;
  }

  /** Ignores previous contents but stores pass output. */
  static RenderGraphAttachmentOps DontCareStore() {
    RenderGraphAttachmentOps ops;
    ops.load_op = RenderGraphLoadOp::DontCare;
    ops.store_op = RenderGraphStoreOp::Store;
    return ops;
  }
};

/** Opaque handle to a transient texture declared by RenderGraph. */
struct RenderGraphTextureHandle {
  /** Graph-local identifier; max uint32 denotes no graph resource. */
  uint32_t id = std::numeric_limits<uint32_t>::max();
  /** SSA-style content version; zero is an uninitialized declaration. */
  uint32_t version = 0;

  bool IsValid() const { return id != std::numeric_limits<uint32_t>::max(); }

  bool operator==(const RenderGraphTextureHandle &other) const {
    return id == other.id && version == other.version;
  }

  bool operator!=(const RenderGraphTextureHandle &other) const {
    return !(*this == other);
  }
};

/** A pass-declared typed view of one texture version and subresource. */
struct RenderGraphTextureView {
  RenderGraphTextureHandle texture;
  TextureHandle imported_texture = INVALID_TEXTURE;
  RenderGraphTextureSubresourceRange range;
  RenderGraphTextureAccess access = RenderGraphTextureAccess::SampledRead;

  bool IsValid() const {
    return texture.IsValid() || imported_texture != INVALID_TEXTURE;
  }
  bool IsImported() const { return imported_texture != INVALID_TEXTURE; }
  bool operator==(const RenderGraphTextureView &) const = default;
};

/** Opaque handle to a transient buffer declared by RenderGraph. */
struct RenderGraphBufferHandle {
  /** Graph-local identifier; max uint32 denotes no graph resource. */
  uint32_t id = std::numeric_limits<uint32_t>::max();
  /** SSA-style content version; zero is an uninitialized declaration. */
  uint32_t version = 0;

  bool IsValid() const { return id != std::numeric_limits<uint32_t>::max(); }

  bool operator==(const RenderGraphBufferHandle &other) const {
    return id == other.id && version == other.version;
  }

  bool operator!=(const RenderGraphBufferHandle &other) const {
    return !(*this == other);
  }
};

/** Byte interval selected from one logical buffer; zero size means rest. */
struct RenderGraphBufferRange {
  size_t offset = 0;
  size_t size = 0;

  bool operator==(const RenderGraphBufferRange &) const = default;
};

/** A pass-declared typed view of one buffer version and byte range. */
struct RenderGraphBufferView {
  RenderGraphBufferHandle buffer;
  BufferHandle imported_buffer = INVALID_BUFFER;
  RenderGraphBufferRange range;
  RenderGraphBufferAccess access = RenderGraphBufferAccess::StorageRead;

  bool IsValid() const {
    return buffer.IsValid() || imported_buffer != INVALID_BUFFER;
  }
  bool IsImported() const { return imported_buffer != INVALID_BUFFER; }
  bool operator==(const RenderGraphBufferView &) const = default;
};

/** Allocation description for a transient or imported graph buffer. */
struct RenderGraphBufferDesc {
  /** Buffer capacity in bytes. */
  size_t size = 0;
  /** Required RHI usage flags. */
  RHIBufferUsage usage = RHIBufferUsage::Storage;
  /** Element stride for structured storage views. */
  uint32_t structure_stride = 0;
  /** Physical memory class required by the graph user. */
  RHIMemoryClass memory_class = RHIMemoryClass::GpuOnly;
  /** Optional backend debug label for the physical allocation. */
  std::string debug_name;
};

/** Tagged reference to a persistent, transient, or backbuffer resource. */
struct RenderGraphResource {
  /** Active resource representation. */
  RenderGraphResourceType type = RenderGraphResourceType::Texture;
  /** Persistent renderer texture when type is Texture. */
  TextureHandle texture = INVALID_TEXTURE;
  /** Graph texture when type is TransientTexture. */
  RenderGraphTextureHandle transient_texture;
  /** Persistent renderer buffer when type is Buffer. */
  BufferHandle buffer = INVALID_BUFFER;
  /** Graph buffer when type is TransientBuffer. */
  RenderGraphBufferHandle transient_buffer;

  /** Wraps a persistent renderer texture. */
  static RenderGraphResource Texture(TextureHandle handle) {
    return {RenderGraphResourceType::Texture, handle, {}, INVALID_BUFFER, {}};
  }

  /** Wraps a graph-local transient texture. */
  static RenderGraphResource TransientTexture(RenderGraphTextureHandle handle) {
    return {RenderGraphResourceType::TransientTexture,
            INVALID_TEXTURE,
            handle,
            INVALID_BUFFER,
            {}};
  }

  /** Wraps a persistent renderer buffer. */
  static RenderGraphResource Buffer(BufferHandle handle) {
    return {RenderGraphResourceType::Buffer, INVALID_TEXTURE, {}, handle, {}};
  }

  /** Wraps a graph-local transient buffer. */
  static RenderGraphResource TransientBuffer(RenderGraphBufferHandle handle) {
    return {RenderGraphResourceType::TransientBuffer,
            INVALID_TEXTURE,
            {},
            INVALID_BUFFER,
            handle};
  }

  /** Returns the swapchain backbuffer resource token. */
  static RenderGraphResource Backbuffer() {
    return {RenderGraphResourceType::Backbuffer,
            INVALID_TEXTURE,
            {},
            INVALID_BUFFER,
            {}};
  }

  bool operator==(const RenderGraphResource &other) const {
    return type == other.type && texture == other.texture &&
           transient_texture == other.transient_texture &&
           buffer == other.buffer && transient_buffer == other.transient_buffer;
  }
};

/** Scheduled pass identity included in a compile result. */
struct RenderGraphCompiledPass {
  /** Pass display name. */
  std::string name;
  /** Stable profiler label. */
  std::string profiling_label;
  /** Original insertion index. */
  uint32_t pass_index = 0;
};

/** CPU duration sample emitted while executing a pass. */
struct RenderGraphProfileSample {
  /** Pass display name. */
  std::string pass_name;
  /** Stable profiler label. */
  std::string profiling_label;
  /** Scheduled execution order. */
  uint32_t pass_order = 0;
  /** Original insertion index. */
  uint32_t pass_index = 0;
  /** CPU duration in milliseconds. */
  double cpu_time_ms = 0.0;
};

/** GPU timestamp query range assigned to one scheduled pass. */
struct RenderGraphGpuTimestampSample {
  /** Pass display name. */
  std::string pass_name;
  /** Stable profiler label. */
  std::string profiling_label;
  /** Scheduled execution order. */
  uint32_t pass_order = 0;
  /** Original insertion index. */
  uint32_t pass_index = 0;
  /** Query written before pass commands. */
  uint32_t begin_query_index = 0;
  /** Query written after pass commands. */
  uint32_t end_query_index = 0;
};

/** First/last use and state summary for one compiled resource. */
struct RenderGraphResourceLifetime {
  /** Resource whose lifetime was analyzed. */
  RenderGraphResource resource;
  /** First scheduled pass using the resource. */
  uint32_t first_use_order = 0;
  /** Last scheduled pass using the resource. */
  uint32_t last_use_order = 0;
  /** Number of declared reads. */
  uint32_t read_count = 0;
  /** Number of declared writes. */
  uint32_t write_count = 0;
  /** State assumed before graph execution. */
  RenderGraphResourceState initial_state = RenderGraphResourceState::Unknown;
  /** State required after graph execution. */
  RenderGraphResourceState final_state = RenderGraphResourceState::Unknown;
  /** State used by the first pass. */
  RenderGraphResourceState first_use_state = RenderGraphResourceState::Unknown;
  /** State used by the last pass. */
  RenderGraphResourceState last_use_state = RenderGraphResourceState::Unknown;
};

/** High-level access change between two scheduled uses. */
struct RenderGraphResourceTransition {
  /** Resource changing access. */
  RenderGraphResource resource;
  /** Previous scheduled use order. */
  uint32_t from_order = 0;
  /** Next scheduled use order. */
  uint32_t to_order = 0;
  /** Previous and next texture access when applicable. */
  RenderGraphTextureAccess before_access =
      RenderGraphTextureAccess::SampledRead;
  RenderGraphTextureAccess after_access = RenderGraphTextureAccess::SampledRead;
  /** Previous and next buffer access when applicable. */
  RenderGraphBufferAccess before_buffer_access =
      RenderGraphBufferAccess::StorageRead;
  RenderGraphBufferAccess after_buffer_access =
      RenderGraphBufferAccess::StorageRead;
  RenderGraphTextureSubresourceRange texture_range;
  RenderGraphBufferRange buffer_range;
};

/** Concrete resource-state transition emitted by the compiled graph. */
struct RenderGraphResourceBarrier {
  /** Resource requiring synchronization. */
  RenderGraphResource resource;
  /** Previous and next scheduled use orders. */
  uint32_t from_order = 0;
  uint32_t to_order = 0;
  /** State before and after the barrier. */
  RenderGraphResourceState before_state = RenderGraphResourceState::Unknown;
  RenderGraphResourceState after_state = RenderGraphResourceState::Unknown;
  RenderGraphTextureSubresourceRange texture_range;
  RenderGraphBufferRange buffer_range;
};

/** Required entry and exit states across a resource lifetime. */
struct RenderGraphResourceStateRange {
  /** Resource whose range was compiled. */
  RenderGraphResource resource;
  /** First and last scheduled use orders. */
  uint32_t first_use_order = 0;
  uint32_t last_use_order = 0;
  /** State entering and leaving the graph. */
  RenderGraphResourceState initial_state = RenderGraphResourceState::Unknown;
  RenderGraphResourceState final_state = RenderGraphResourceState::Unknown;
};

/** Whether a barrier batch executes before or after its associated pass. */
enum class RenderGraphBarrierBatchTiming : uint8_t {
  BeforePass,
  AfterPass,
};

/** Ordered barrier group emitted around one scheduled pass. */
struct RenderGraphBarrierBatch {
  /** Scheduled pass order and original index. */
  uint32_t before_pass_order = 0;
  uint32_t before_pass_index = 0;
  /** Associated pass display name. */
  std::string before_pass_name;
  /** Placement relative to the associated pass. */
  RenderGraphBarrierBatchTiming timing =
      RenderGraphBarrierBatchTiming::BeforePass;
  /** Barriers emitted in this batch. */
  std::vector<RenderGraphResourceBarrier> barriers;
};

/** Runtime allocation resolved for one transient texture. */
struct RenderGraphRuntimeTexture {
  /** Graph-local texture handle. */
  RenderGraphTextureHandle handle;
  /** Tagged resource representation. */
  RenderGraphResource resource;
  /** Renderer texture allocated for execution. */
  TextureHandle texture = INVALID_TEXTURE;
  /** Compiled reusable allocation slot. */
  uint32_t allocation_index = 0;
  /** Whether this slot is shared with another non-overlapping resource.
   */
  bool aliases_existing_allocation = false;
};

/** Runtime allocation resolved for one transient buffer. */
struct RenderGraphRuntimeBuffer {
  /** Graph-local buffer handle. */
  RenderGraphBufferHandle handle;
  /** Tagged resource representation. */
  RenderGraphResource resource;
  /** Renderer buffer allocated for execution. */
  BufferHandle buffer = INVALID_BUFFER;
  /** Compiled reusable allocation slot. */
  uint32_t allocation_index = 0;
  /** Whether this slot is shared with another non-overlapping resource.
   */
  bool aliases_existing_allocation = false;
};

/** Services and per-pass state supplied while recording one compiled pass. */
struct RenderGraphContext {
  /** Command buffer recording this graph. */
  IRHICommandBuffer *command_buffer = nullptr;
  /** Renderer executing resource and draw operations. */
  IRenderer *renderer = nullptr;
  /** Immutable frame data rendered by this graph. */
  const RenderFrameData *frame_data = nullptr;
  /** Compile plan being executed. */
  const RenderGraphCompileResult *compile_result = nullptr;
  /** Runtime transient texture and buffer mappings. */
  const std::vector<RenderGraphRuntimeTexture> *runtime_textures = nullptr;
  const std::vector<RenderGraphRuntimeBuffer> *runtime_buffers = nullptr;
  /** Swapchain image and frame-in-flight indices. */
  uint32_t image_index = 0;
  uint32_t frame_index = 0;
  /** Scheduled pass order and original insertion index. */
  uint32_t pass_order = 0;
  uint32_t pass_index = 0;
  /** Stable label used by performance tooling. */
  std::string profiling_label;
  /** Optional GPU timestamp pool for this frame. */
  IRHITimestampQueryPool *timestamp_query_pool = nullptr;
  /** Backend hook used to emit a compiled barrier batch. */
  std::function<bool(const RenderGraphBarrierBatch &)> emit_barriers;
  /** Performance hooks for CPU and GPU samples. */
  std::function<void(const RenderGraphProfileSample &)> record_profile_sample;
  std::function<void(const RenderGraphGpuTimestampSample &)>
      record_gpu_timestamp_sample;
  /** Allocates transient resources for a compiled allocation slot. */
  std::function<TextureHandle(const RenderTextureDesc &,
                              uint32_t allocation_index)>
      allocate_transient_texture;
  std::function<BufferHandle(const RenderGraphBufferDesc &,
                             uint32_t allocation_index)>
      allocate_transient_buffer;
  /** Releases transient resources after their final use. */
  std::function<void(TextureHandle)> release_transient_texture;
  std::function<void(BufferHandle)> release_transient_buffer;

  /** Returns compiled attachment operations for the current pass. */
  RenderGraphAttachmentOps
  GetAttachmentOps(RenderGraphResource resource,
                   RenderGraphTextureAccess access,
                   RenderGraphAttachmentOps fallback = {}) const;
  /** Resolves a graph texture to its renderer handle. */
  TextureHandle ResolveTexture(RenderGraphTextureHandle texture,
                               TextureHandle fallback = INVALID_TEXTURE) const;
  /** Resolves a texture view declared by the current pass. */
  TextureHandle ResolveTexture(RenderGraphTextureView view,
                               TextureHandle fallback = INVALID_TEXTURE) const;
  /** Resolves a graph buffer to its renderer handle. */
  BufferHandle ResolveBuffer(RenderGraphBufferHandle buffer,
                             BufferHandle fallback = INVALID_BUFFER) const;
  BufferHandle ResolveBuffer(RenderGraphBufferView view,
                             BufferHandle fallback = INVALID_BUFFER) const;
};

/** Entry, per-pass, and exit synchronization plan. */
struct RenderGraphCompiledBarrierPlan {
  /** State ranges for all used resources. */
  std::vector<RenderGraphResourceStateRange> resource_states;
  /** Barriers emitted before the first pass. */
  std::vector<RenderGraphResourceBarrier> entry_barriers;
  /** Flattened barriers emitted between passes. */
  std::vector<RenderGraphResourceBarrier> pass_barriers;
  /** Barriers emitted after the final pass. */
  std::vector<RenderGraphResourceBarrier> exit_barriers;
  /** Pass-associated barrier batches in execution order. */
  std::vector<RenderGraphBarrierBatch> pass_barrier_batches;
};

/** One reusable physical allocation for transient graph resources. */
struct RenderGraphTransientAllocation {
  /** Allocation slot identifier. */
  uint32_t allocation_index = 0;
  /** Texture or buffer allocation kind. */
  RenderGraphResourceType resource_type =
      RenderGraphResourceType::TransientTexture;
  /** Active texture or buffer description. */
  RenderTextureDesc texture_desc;
  RenderGraphBufferDesc buffer_desc;
  /** Combined first and last scheduled uses. */
  uint32_t first_use_order = 0;
  uint32_t last_use_order = 0;
  /** Logical resources assigned to this allocation. */
  std::vector<RenderGraphResource> resources;
};

/** Mapping from one logical transient resource to an allocation slot. */
struct RenderGraphTransientResourceAllocation {
  /** Logical graph resource. */
  RenderGraphResource resource;
  /** Assigned physical allocation slot. */
  uint32_t allocation_index = 0;
  /** Resource lifetime in scheduled pass order. */
  uint32_t first_use_order = 0;
  uint32_t last_use_order = 0;
  /** Whether the slot is reused by another logical resource. */
  bool aliases_existing_allocation = false;
};

/** Complete transient-resource aliasing plan. */
struct RenderGraphCompiledAliasingPlan {
  /** Physical allocations required for execution. */
  std::vector<RenderGraphTransientAllocation> allocations;
  /** Logical-to-physical resource mappings. */
  std::vector<RenderGraphTransientResourceAllocation> resource_allocations;
};

/** Compiled attachment use for inspection and diagnostics. */
struct RenderGraphAttachmentUse {
  /** Texture or backbuffer attachment. */
  RenderGraphResource resource;
  /** Scheduled pass order and original insertion index. */
  uint32_t pass_order = 0;
  uint32_t pass_index = 0;
  /** Color, depth, or present access. */
  RenderGraphTextureAccess access = RenderGraphTextureAccess::SampledRead;
  /** Compiled load/store operations. */
  RenderGraphAttachmentOps ops;
};

/** Declaration of a graph-local transient texture. */
struct RenderGraphTransientTexture {
  /** Graph-local handle and tagged resource. */
  RenderGraphTextureHandle handle;
  RenderGraphResource resource;
  /** Required texture allocation description. */
  RenderTextureDesc desc;
};

/** Persistent texture imported for graph dependency tracking. */
struct RenderGraphImportedTexture {
  /** Renderer texture and tagged resource. */
  TextureHandle texture = INVALID_TEXTURE;
  RenderGraphResource resource;
  /** Optional description used for compatibility validation. */
  RenderTextureDesc desc;
  /** Whether desc was supplied by the caller. */
  bool has_desc = false;
  /** Explicit graph-entry and graph-exit resource states. */
  RenderGraphResourceState initial_state = RenderGraphResourceState::Unknown;
  RenderGraphResourceState final_state = RenderGraphResourceState::Unknown;
  /** Whether initial_state/final_state form an explicit import contract.
   */
  bool has_state_contract = false;
};

/** Description and state contract for an imported persistent texture. */
struct RenderGraphTextureImportDesc {
  RenderTextureDesc texture;
  RenderGraphResourceState initial_state = RenderGraphResourceState::Unknown;
  RenderGraphResourceState final_state = RenderGraphResourceState::Unknown;
};

/** Declaration of a graph-local transient buffer. */
struct RenderGraphTransientBuffer {
  /** Graph-local handle and tagged resource. */
  RenderGraphBufferHandle handle;
  RenderGraphResource resource;
  /** Required buffer allocation description. */
  RenderGraphBufferDesc desc;
};

/** Persistent buffer imported for graph dependency tracking. */
struct RenderGraphImportedBuffer {
  /** Renderer buffer and tagged resource. */
  BufferHandle buffer = INVALID_BUFFER;
  RenderGraphResource resource;
  /** Optional description used for compatibility validation. */
  RenderGraphBufferDesc desc;
  /** Whether desc was supplied by the caller. */
  bool has_desc = false;
  /** Explicit graph-entry and graph-exit resource states. */
  RenderGraphResourceState initial_state = RenderGraphResourceState::Unknown;
  RenderGraphResourceState final_state = RenderGraphResourceState::Unknown;
  /** Whether initial_state/final_state form an explicit import contract.
   */
  bool has_state_contract = false;
};

/** Description and state contract for an imported persistent buffer. */
struct RenderGraphBufferImportDesc {
  RenderGraphBufferDesc buffer;
  RenderGraphResourceState initial_state = RenderGraphResourceState::Unknown;
  RenderGraphResourceState final_state = RenderGraphResourceState::Unknown;
};

/** One structured validation or compilation message. */
struct RenderGraphDiagnostic {
  RenderGraphDiagnosticSeverity severity = RenderGraphDiagnosticSeverity::Error;
  RenderGraphDiagnosticCode code =
      RenderGraphDiagnosticCode::InvalidTransientTexture;
  /** Pass insertion index, or UINT32_MAX for a graph-level diagnostic. */
  uint32_t pass_index = UINT32_MAX;
  /** Related logical resource when one exists. */
  RenderGraphResource resource;
  /** Human-readable detail intended for logs and graph inspection. */
  std::string message;
};

/** Immutable scheduling, lifetime, barrier, and aliasing compilation
 * output. */
struct RenderGraphCompileResult {
  /** Whether dependency analysis and validation succeeded. */
  bool valid = false;
  /** Structured validation and compilation diagnostics. */
  std::vector<RenderGraphDiagnostic> diagnostics;
  /** Declared transient and imported resources. */
  std::vector<RenderGraphTransientTexture> transient_textures;
  std::vector<RenderGraphImportedTexture> imported_textures;
  std::vector<RenderGraphTransientBuffer> transient_buffers;
  std::vector<RenderGraphImportedBuffer> imported_buffers;
  /** Passes in scheduled execution order. */
  std::vector<RenderGraphCompiledPass> passes;
  /** Passes removed because no exported root consumes their outputs. */
  std::vector<RenderGraphCompiledPass> culled_passes;
  /** Resource lifetime and transition diagnostics. */
  std::vector<RenderGraphResourceLifetime> resource_lifetimes;
  std::vector<RenderGraphResourceTransition> resource_transitions;
  std::vector<RenderGraphResourceBarrier> resource_barriers;
  /** Backend-independent synchronization plan. */
  RenderGraphCompiledBarrierPlan barrier_plan;
  /** Transient allocation reuse plan. */
  RenderGraphCompiledAliasingPlan aliasing_plan;
  /** Compiled attachment operations. */
  std::vector<RenderGraphAttachmentUse> attachment_uses;

  /** Returns a human-readable dump of the complete compile result. */
  std::string DebugDump() const;
};

/** Declares resource reads and writes for one RenderGraph pass. */
class RenderGraphPassBuilder {
public:
  /** Sets a stable profiler label distinct from the display name. */
  void SetProfilingLabel(std::string label);
  /** Declares an externally observable pass with no graph resource
   * output. */
  void SetSideEffect();
  /** Keep this pass unless transient allocation fails before any commands are recorded.
   * Consumers, backbuffer writes and explicitly exported resources remain required. */
  void SetOptionalSideEffect();
  /** Declares a sampled-texture read. */
  void ReadSampledTexture(TextureHandle texture,
                          RenderGraphTextureSubresourceRange range = {});
  RenderGraphTextureView
  ReadSampledTexture(RenderGraphTextureHandle texture,
                     RenderGraphTextureSubresourceRange range = {});
  RenderGraphTextureView ReadSampledTexture(RenderGraphTextureView texture);
  /** Tests depth without modifying it; consumes the supplied depth version.
   * The recorder must use a read-only depth attachment with Load/Store. */
  RenderGraphTextureView ReadDepthAttachment(RenderGraphTextureView texture);
  /** Declares a storage-buffer read. */
  void ReadStorageBuffer(BufferHandle buffer,
                         RenderGraphBufferRange range = {});
  RenderGraphBufferView ReadStorageBuffer(RenderGraphBufferHandle buffer,
                                          RenderGraphBufferRange range = {});
  RenderGraphBufferView ReadStorageBuffer(RenderGraphBufferView buffer);
  /** Declares a storage-buffer write. */
  void WriteStorageBuffer(BufferHandle buffer,
                          RenderGraphBufferRange range = {});
  RenderGraphBufferView WriteStorageBuffer(RenderGraphBufferView buffer);
  RenderGraphBufferView WriteStorageBuffer(RenderGraphBufferHandle buffer,
                                           RenderGraphBufferRange range = {});
  /** Declares a persistent or transient color attachment write. */
  void WriteColor(TextureHandle texture, RenderGraphAttachmentOps ops = {});
  RenderGraphTextureView WriteColor(RenderGraphTextureView texture,
                                    RenderGraphAttachmentOps ops = {});
  RenderGraphTextureView WriteColor(RenderGraphTextureHandle texture,
                                    RenderGraphAttachmentOps ops = {});
  /** Declares a persistent or transient depth attachment write. */
  void WriteDepth(TextureHandle texture, RenderGraphAttachmentOps ops = {});
  RenderGraphTextureView WriteDepth(RenderGraphTextureView texture,
                                    RenderGraphAttachmentOps ops = {});
  RenderGraphTextureView WriteDepth(RenderGraphTextureHandle texture,
                                    RenderGraphAttachmentOps ops = {});
  /** Declares a swapchain backbuffer color write. */
  void WriteBackbuffer(RenderGraphAttachmentOps ops = {});

private:
  friend class RenderGraph;
  friend class RenderGraphCompiler;

  struct ResourceUse {
    RenderGraphResource resource;
    RenderGraphTextureAccess access = RenderGraphTextureAccess::SampledRead;
    RenderGraphBufferAccess buffer_access =
        RenderGraphBufferAccess::StorageRead;
    bool buffer = false;
    RenderGraphAttachmentOps attachment_ops;
    RenderGraphTextureSubresourceRange texture_range;
    RenderGraphBufferRange buffer_range;
  };

  std::vector<ResourceUse> uses_;
  std::string profiling_label_;
  enum class SideEffect : uint8_t { None, Required, Optional };
  SideEffect side_effect_ = SideEffect::None;
  std::function<RenderGraphTextureHandle(RenderGraphTextureHandle)>
      write_texture_version_;
  std::function<RenderGraphBufferHandle(RenderGraphBufferHandle)>
      write_buffer_version_;
  std::vector<RenderGraphDiagnostic> diagnostics_;
};

/** Per-frame dependency graph for rendering and compute work. */
class RenderGraph {
public:
  /** Declares a graph-local transient texture. */
  RenderGraphTextureHandle CreateTexture(RenderTextureDesc desc);
  /** Declares a graph-local transient buffer. */
  RenderGraphBufferHandle CreateBuffer(RenderGraphBufferDesc desc);
  /** Imports a persistent texture with a known description. */
  RenderGraphTextureView ImportTexture(TextureHandle texture,
                                       RenderGraphTextureImportDesc desc);
  /** Imports a persistent buffer with a known description. */
  RenderGraphBufferView ImportBuffer(BufferHandle buffer,
                                     RenderGraphBufferImportDesc desc);
  /** Keeps the producer chain for a logical texture after graph
   * execution. */
  void ExportTexture(RenderGraphTextureHandle texture);
  void ExportTexture(RenderGraphTextureView texture);
  /** Keeps the producer chain for a logical buffer after graph execution.
   */
  void ExportBuffer(RenderGraphBufferHandle buffer);
  /** Adds a pass that does not need data shared between setup and execute. */
  template <typename Setup, typename Execute>
  void AddPass(std::string name, Setup &&setup, Execute &&execute) {
    struct EmptyPassData {};
    AddPass<EmptyPassData>(
        std::move(name),
        [setup = std::forward<Setup>(setup)](RenderGraphPassBuilder &builder,
                                             EmptyPassData &) mutable {
          setup(builder);
        },
        [execute = std::forward<Execute>(execute)](
            const EmptyPassData &, const RenderGraphContext &context) mutable {
          if constexpr (std::is_same_v<
                            std::invoke_result_t<Execute &,
                                                 const RenderGraphContext &>,
                            bool>) {
            return execute(context);
          } else {
            execute(context);
            return true;
          }
        });
  }
  /** Adds a pass whose setup and execute phases share strongly typed
   * data. */
  template <typename PassData, typename Setup, typename Execute>
  PassData AddPass(std::string name, Setup &&setup, Execute &&execute) {
    auto storage = std::make_unique<PassDataStorage<PassData>>();
    PassData *data = &storage->data;
    RenderGraphPassBuilder builder;
    ConfigureBuilder(&builder);
    std::forward<Setup>(setup)(builder, *data);
    PassData result = *data;
    pass_data_storage_.push_back(std::move(storage));
    AddBuiltPass(
        std::move(name), std::move(builder),
        [data, execute = std::forward<Execute>(execute)](
            const RenderGraphContext &context) mutable {
          if constexpr (std::is_same_v<
                            std::invoke_result_t<Execute &, const PassData &,
                                                 const RenderGraphContext &>,
                            bool>) {
            return execute(*data, context);
          } else {
            execute(*data, context);
            return true;
          }
        });
    return result;
  }
  /** Validates dependencies and builds an execution plan. */
  RenderGraphCompileResult Compile() const;
  /** Compiles and executes all passes using context services. */
  bool Execute(const RenderGraphContext &context);
  /** Removes all passes and transient/imported resource declarations. */
  void Clear();
  /** Returns whether no passes have been added. */
  bool Empty() const { return passes_.empty(); }

private:
  friend class RenderGraphCompiler;
  friend class RenderGraphExecutor;
  using ExecuteFunction = std::function<bool(const RenderGraphContext &)>;

  struct PassDataStorageBase {
    virtual ~PassDataStorageBase() = default;
  };

  template <typename T> struct PassDataStorage final : PassDataStorageBase {
    T data{};
  };

  struct Pass {
    std::string name;
    std::string profiling_label;
    std::vector<RenderGraphPassBuilder::ResourceUse> uses;
    ExecuteFunction execute;
    RenderGraphPassBuilder::SideEffect side_effect = RenderGraphPassBuilder::SideEffect::None;
  };

  using DependencyEdges = std::vector<std::unordered_set<uint32_t>>;
  DependencyEdges BuildDependencies() const;
  std::vector<bool> FindLivePasses(const DependencyEdges &edges, bool include_optional) const;
  std::vector<uint32_t>
  CompileOrder(const DependencyEdges &edges,
               const std::vector<bool> &live_passes) const;
  void ConfigureBuilder(RenderGraphPassBuilder *builder);
  void AddBuiltPass(std::string name, RenderGraphPassBuilder builder,
                    ExecuteFunction execute);
  RenderGraphTextureHandle NextTextureVersion(RenderGraphTextureHandle texture);
  RenderGraphBufferHandle NextBufferVersion(RenderGraphBufferHandle buffer);

  std::vector<RenderGraphTransientTexture> transient_textures_;
  std::vector<RenderGraphImportedTexture> imported_textures_;
  std::vector<RenderGraphTransientBuffer> transient_buffers_;
  std::vector<RenderGraphImportedBuffer> imported_buffers_;
  std::vector<Pass> passes_;
  std::vector<std::unique_ptr<PassDataStorageBase>> pass_data_storage_;
  std::vector<RenderGraphDiagnostic> build_diagnostics_;
  std::unordered_map<uint64_t, RenderGraphResource> exported_resources_;
  uint32_t next_transient_texture_id_ = 1;
  uint32_t next_transient_buffer_id_ = 1;
  std::unordered_map<uint32_t, uint32_t> texture_versions_;
  std::unordered_map<uint32_t, uint32_t> buffer_versions_;
};

/** Stateless validation, scheduling, lifetime, and barrier compiler. */
class RenderGraphCompiler {
public:
  RenderGraphCompileResult Compile(const RenderGraph &graph) const;

private:
  friend class RenderGraphExecutor;
  RenderGraphCompileResult Compile(const RenderGraph &graph, bool include_optional) const;
  bool Validate(const RenderGraph &graph,
                RenderGraphCompileResult *result) const;
  void AppendCulledPasses(const RenderGraph &graph,
                          const std::vector<bool> &live_passes,
                          RenderGraphCompileResult *result) const;
  void BuildResourcePlan(const RenderGraph &graph,
                         std::span<const uint32_t> order,
                         RenderGraphCompileResult *result) const;
  void BuildBarrierPlan(RenderGraphCompileResult *result) const;
  void BuildAliasingPlan(RenderGraphCompileResult *result) const;
};

/** Runtime allocator, synchronization, profiling, and pass executor. */
class RenderGraphExecutor {
public:
  bool Execute(RenderGraph &graph, const RenderGraphContext &context) const;
};

} // namespace leisure
