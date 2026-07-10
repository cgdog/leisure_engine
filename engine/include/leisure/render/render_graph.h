#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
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
    Read,
    ColorAttachment,
    DepthAttachment,
    Present,
};

/** Declared buffer usage within one graph pass. */
enum class RenderGraphBufferAccess : uint8_t {
    Read,
    Write,
};

/** Backend-independent resource state produced by graph compilation. */
enum class RenderGraphResourceState : uint8_t {
    Unknown,
    ShaderRead,
    ColorAttachment,
    DepthAttachment,
    Present,
    BufferRead,
    BufferWrite,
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
    static RenderGraphClearValue Color(
        float r, float g, float b, float a) {
        RenderGraphClearValue value;
        value.color = {r, g, b, a};
        return value;
    }

    /** Creates a depth/stencil clear value. */
    static RenderGraphClearValue Depth(float depth,
                                       uint32_t stencil = 0) {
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
    static RenderGraphAttachmentOps ClearStore(
        RenderGraphClearValue clear_value) {
        RenderGraphAttachmentOps ops;
        ops.load_op = RenderGraphLoadOp::Clear;
        ops.store_op = RenderGraphStoreOp::Store;
        ops.clear_value = clear_value;
        return ops;
    }

    /** Convenience ClearStore operation for an RGBA color. */
    static RenderGraphAttachmentOps ClearColorStore(
        float r, float g, float b, float a) {
        return ClearStore(RenderGraphClearValue::Color(r, g, b, a));
    }

    /** Convenience ClearStore operation for depth/stencil. */
    static RenderGraphAttachmentOps ClearDepthStore(
        float depth, uint32_t stencil = 0) {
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
    /** Graph-local identifier, or INVALID_TEXTURE. */
    uint32_t id = INVALID_TEXTURE;

    bool IsValid() const {
        return id != INVALID_TEXTURE;
    }

    bool operator==(const RenderGraphTextureHandle& other) const {
        return id == other.id;
    }

    bool operator!=(const RenderGraphTextureHandle& other) const {
        return !(*this == other);
    }
};

/** Opaque handle to a transient buffer declared by RenderGraph. */
struct RenderGraphBufferHandle {
    /** Graph-local identifier, or INVALID_BUFFER. */
    uint32_t id = INVALID_BUFFER;

    bool IsValid() const {
        return id != INVALID_BUFFER;
    }

    bool operator==(const RenderGraphBufferHandle& other) const {
        return id == other.id;
    }

    bool operator!=(const RenderGraphBufferHandle& other) const {
        return !(*this == other);
    }
};

/** Allocation description for a transient or imported graph buffer. */
struct RenderGraphBufferDesc {
    /** Buffer capacity in bytes. */
    size_t size = 0;
    /** Required RHI usage flags. */
    RHIBufferUsage usage = RHIBufferUsage::Storage;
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
        return {RenderGraphResourceType::Texture, handle, {}, INVALID_BUFFER,
                {}};
    }

    /** Wraps a graph-local transient texture. */
    static RenderGraphResource TransientTexture(
        RenderGraphTextureHandle handle) {
        return {RenderGraphResourceType::TransientTexture, INVALID_TEXTURE,
                handle, INVALID_BUFFER, {}};
    }

    /** Wraps a persistent renderer buffer. */
    static RenderGraphResource Buffer(BufferHandle handle) {
        return {RenderGraphResourceType::Buffer, INVALID_TEXTURE, {}, handle,
                {}};
    }

    /** Wraps a graph-local transient buffer. */
    static RenderGraphResource TransientBuffer(
        RenderGraphBufferHandle handle) {
        return {RenderGraphResourceType::TransientBuffer, INVALID_TEXTURE, {},
                INVALID_BUFFER, handle};
    }

    /** Returns the swapchain backbuffer resource token. */
    static RenderGraphResource Backbuffer() {
        return {RenderGraphResourceType::Backbuffer, INVALID_TEXTURE, {},
                INVALID_BUFFER, {}};
    }

    bool operator==(const RenderGraphResource& other) const {
        return type == other.type && texture == other.texture &&
               transient_texture == other.transient_texture &&
               buffer == other.buffer &&
               transient_buffer == other.transient_buffer;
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
    RenderGraphResourceState first_use_state =
        RenderGraphResourceState::Unknown;
    /** State used by the last pass. */
    RenderGraphResourceState last_use_state =
        RenderGraphResourceState::Unknown;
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
    RenderGraphTextureAccess before_access = RenderGraphTextureAccess::Read;
    RenderGraphTextureAccess after_access = RenderGraphTextureAccess::Read;
    /** Previous and next buffer access when applicable. */
    RenderGraphBufferAccess before_buffer_access =
        RenderGraphBufferAccess::Read;
    RenderGraphBufferAccess after_buffer_access =
        RenderGraphBufferAccess::Read;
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
    /** Whether this slot is shared with another non-overlapping resource. */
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
    /** Whether this slot is shared with another non-overlapping resource. */
    bool aliases_existing_allocation = false;
};

/** Services and per-pass state supplied to ExecuteCallback. */
struct RenderGraphContext {
    /** Command buffer recording this graph. */
    IRHICommandBuffer* command_buffer = nullptr;
    /** Renderer executing resource and draw operations. */
    IRenderer* renderer = nullptr;
    /** Immutable frame data rendered by this graph. */
    const RenderFrameData* frame_data = nullptr;
    /** Compile plan being executed. */
    const RenderGraphCompileResult* compile_result = nullptr;
    /** Runtime transient texture and buffer mappings. */
    const std::vector<RenderGraphRuntimeTexture>* runtime_textures = nullptr;
    const std::vector<RenderGraphRuntimeBuffer>* runtime_buffers = nullptr;
    /** Swapchain image and frame-in-flight indices. */
    uint32_t image_index = 0;
    uint32_t frame_index = 0;
    /** Scheduled pass order and original insertion index. */
    uint32_t pass_order = 0;
    uint32_t pass_index = 0;
    /** Stable label used by performance tooling. */
    std::string profiling_label;
    /** Optional GPU timestamp pool for this frame. */
    IRHITimestampQueryPool* timestamp_query_pool = nullptr;
    /** Backend hook used to emit a compiled barrier batch. */
    std::function<bool(const RenderGraphBarrierBatch&)> emit_barriers;
    /** Performance hooks for CPU and GPU samples. */
    std::function<void(const RenderGraphProfileSample&)>
        record_profile_sample;
    std::function<void(const RenderGraphGpuTimestampSample&)>
        record_gpu_timestamp_sample;
    /** Allocates transient resources for a compiled allocation slot. */
    std::function<TextureHandle(
        const RenderTextureDesc&, uint32_t allocation_index)>
        allocate_transient_texture;
    std::function<BufferHandle(
        const RenderGraphBufferDesc&, uint32_t allocation_index)>
        allocate_transient_buffer;
    /** Releases transient resources after their final use. */
    std::function<void(TextureHandle)> release_transient_texture;
    std::function<void(BufferHandle)> release_transient_buffer;

    /** Returns compiled attachment operations for the current pass. */
    RenderGraphAttachmentOps GetAttachmentOps(
        RenderGraphResource resource,
        RenderGraphTextureAccess access,
        RenderGraphAttachmentOps fallback = {}) const;
    /** Resolves a graph texture to its renderer handle. */
    TextureHandle ResolveTexture(
        RenderGraphTextureHandle texture,
        TextureHandle fallback = INVALID_TEXTURE) const;
    /** Resolves a graph buffer to its renderer handle. */
    BufferHandle ResolveBuffer(
        RenderGraphBufferHandle buffer,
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
    RenderGraphTextureAccess access = RenderGraphTextureAccess::Read;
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
};

/** Immutable scheduling, lifetime, barrier, and aliasing compilation output. */
struct RenderGraphCompileResult {
    /** Whether dependency analysis and validation succeeded. */
    bool valid = false;
    /** Declared transient and imported resources. */
    std::vector<RenderGraphTransientTexture> transient_textures;
    std::vector<RenderGraphImportedTexture> imported_textures;
    std::vector<RenderGraphTransientBuffer> transient_buffers;
    std::vector<RenderGraphImportedBuffer> imported_buffers;
    /** Passes in scheduled execution order. */
    std::vector<RenderGraphCompiledPass> passes;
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
    /** Declares a persistent or transient texture shader read. */
    void ReadTexture(TextureHandle texture);
    void ReadTexture(RenderGraphTextureHandle texture);
    /** Declares a persistent or transient buffer read. */
    void ReadBuffer(BufferHandle buffer);
    void ReadBuffer(RenderGraphBufferHandle buffer);
    /** Declares a persistent or transient buffer write. */
    void WriteBuffer(BufferHandle buffer);
    void WriteBuffer(RenderGraphBufferHandle buffer);
    /** Declares a persistent or transient color attachment write. */
    void WriteColor(TextureHandle texture,
                    RenderGraphAttachmentOps ops = {});
    void WriteColor(RenderGraphTextureHandle texture,
                    RenderGraphAttachmentOps ops = {});
    /** Declares a persistent or transient depth attachment write. */
    void WriteDepth(TextureHandle texture,
                    RenderGraphAttachmentOps ops = {});
    void WriteDepth(RenderGraphTextureHandle texture,
                    RenderGraphAttachmentOps ops = {});
    /** Declares a swapchain backbuffer color write. */
    void WriteBackbuffer(RenderGraphAttachmentOps ops = {});

private:
    friend class RenderGraph;

    struct ResourceUse {
        RenderGraphResource resource;
        RenderGraphTextureAccess access = RenderGraphTextureAccess::Read;
        RenderGraphBufferAccess buffer_access = RenderGraphBufferAccess::Read;
        bool buffer = false;
        RenderGraphAttachmentOps attachment_ops;
    };

    std::vector<ResourceUse> uses_;
    std::string profiling_label_;
};

/** Per-frame dependency graph for rendering and compute work. */
class RenderGraph {
public:
    /** Callback that declares one pass's resource usage. */
    using SetupCallback = std::function<void(RenderGraphPassBuilder&)>;
    /** Callback that records one scheduled pass. */
    using ExecuteCallback = std::function<bool(const RenderGraphContext&)>;

    /** Declares a graph-local transient texture. */
    RenderGraphTextureHandle CreateTexture(RenderTextureDesc desc);
    /** Declares a graph-local transient buffer. */
    RenderGraphBufferHandle CreateBuffer(RenderGraphBufferDesc desc);
    /** Imports a persistent texture with a known description. */
    void ImportTexture(TextureHandle texture, RenderTextureDesc desc);
    /** Imports a persistent buffer with a known description. */
    void ImportBuffer(BufferHandle buffer, RenderGraphBufferDesc desc);
    /** Adds a named pass with setup and execution callbacks. */
    void AddPass(std::string name, SetupCallback setup,
                 ExecuteCallback execute);
    /** Validates dependencies and builds an execution plan. */
    RenderGraphCompileResult Compile() const;
    /** Compiles and executes all passes using context services. */
    bool Execute(const RenderGraphContext& context);
    /** Removes all passes and transient/imported resource declarations. */
    void Clear();
    /** Returns whether no passes have been added. */
    bool Empty() const { return passes_.empty(); }

private:
    struct Pass {
        std::string name;
        std::string profiling_label;
        std::vector<RenderGraphPassBuilder::ResourceUse> uses;
        ExecuteCallback execute;
    };

    std::vector<uint32_t> CompileOrder() const;

    std::vector<RenderGraphTransientTexture> transient_textures_;
    std::vector<RenderGraphImportedTexture> imported_textures_;
    std::vector<RenderGraphTransientBuffer> transient_buffers_;
    std::vector<RenderGraphImportedBuffer> imported_buffers_;
    std::vector<Pass> passes_;
    uint32_t next_transient_texture_id_ = 1;
    uint32_t next_transient_buffer_id_ = 1;
};

}  // namespace leisure
