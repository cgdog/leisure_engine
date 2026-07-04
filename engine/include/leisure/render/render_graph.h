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

enum class RenderGraphResourceType : uint8_t {
    Texture,
    TransientTexture,
    Buffer,
    TransientBuffer,
    Backbuffer,
};

enum class RenderGraphTextureAccess : uint8_t {
    Read,
    ColorAttachment,
    DepthAttachment,
    Present,
};

enum class RenderGraphBufferAccess : uint8_t {
    Read,
    Write,
};

enum class RenderGraphResourceState : uint8_t {
    Unknown,
    ShaderRead,
    ColorAttachment,
    DepthAttachment,
    Present,
    BufferRead,
    BufferWrite,
};

enum class RenderGraphLoadOp : uint8_t {
    Unspecified,
    Load,
    Clear,
    DontCare,
};

enum class RenderGraphStoreOp : uint8_t {
    Unspecified,
    Store,
    DontCare,
};

struct RenderGraphClearValue {
    std::array<float, 4> color = {0.0f, 0.0f, 0.0f, 0.0f};
    float depth = 1.0f;
    uint32_t stencil = 0;

    static RenderGraphClearValue Color(
        float r, float g, float b, float a) {
        RenderGraphClearValue value;
        value.color = {r, g, b, a};
        return value;
    }

    static RenderGraphClearValue Depth(float depth,
                                       uint32_t stencil = 0) {
        RenderGraphClearValue value;
        value.depth = depth;
        value.stencil = stencil;
        return value;
    }
};

struct RenderGraphAttachmentOps {
    RenderGraphLoadOp load_op = RenderGraphLoadOp::Unspecified;
    RenderGraphStoreOp store_op = RenderGraphStoreOp::Unspecified;
    RenderGraphClearValue clear_value;

    static RenderGraphAttachmentOps LoadStore() {
        RenderGraphAttachmentOps ops;
        ops.load_op = RenderGraphLoadOp::Load;
        ops.store_op = RenderGraphStoreOp::Store;
        return ops;
    }

    static RenderGraphAttachmentOps ClearStore(
        RenderGraphClearValue clear_value) {
        RenderGraphAttachmentOps ops;
        ops.load_op = RenderGraphLoadOp::Clear;
        ops.store_op = RenderGraphStoreOp::Store;
        ops.clear_value = clear_value;
        return ops;
    }

    static RenderGraphAttachmentOps ClearColorStore(
        float r, float g, float b, float a) {
        return ClearStore(RenderGraphClearValue::Color(r, g, b, a));
    }

    static RenderGraphAttachmentOps ClearDepthStore(
        float depth, uint32_t stencil = 0) {
        return ClearStore(RenderGraphClearValue::Depth(depth, stencil));
    }

    static RenderGraphAttachmentOps DontCare() {
        RenderGraphAttachmentOps ops;
        ops.load_op = RenderGraphLoadOp::DontCare;
        ops.store_op = RenderGraphStoreOp::DontCare;
        return ops;
    }

    static RenderGraphAttachmentOps DontCareStore() {
        RenderGraphAttachmentOps ops;
        ops.load_op = RenderGraphLoadOp::DontCare;
        ops.store_op = RenderGraphStoreOp::Store;
        return ops;
    }
};

struct RenderGraphTextureHandle {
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

struct RenderGraphBufferHandle {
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

struct RenderGraphBufferDesc {
    size_t size = 0;
    RHIBufferUsage usage = RHIBufferUsage::Storage;
};

struct RenderGraphResource {
    RenderGraphResourceType type = RenderGraphResourceType::Texture;
    TextureHandle texture = INVALID_TEXTURE;
    RenderGraphTextureHandle transient_texture;
    BufferHandle buffer = INVALID_BUFFER;
    RenderGraphBufferHandle transient_buffer;

    static RenderGraphResource Texture(TextureHandle handle) {
        return {RenderGraphResourceType::Texture, handle, {}, INVALID_BUFFER,
                {}};
    }

    static RenderGraphResource TransientTexture(
        RenderGraphTextureHandle handle) {
        return {RenderGraphResourceType::TransientTexture, INVALID_TEXTURE,
                handle, INVALID_BUFFER, {}};
    }

    static RenderGraphResource Buffer(BufferHandle handle) {
        return {RenderGraphResourceType::Buffer, INVALID_TEXTURE, {}, handle,
                {}};
    }

    static RenderGraphResource TransientBuffer(
        RenderGraphBufferHandle handle) {
        return {RenderGraphResourceType::TransientBuffer, INVALID_TEXTURE, {},
                INVALID_BUFFER, handle};
    }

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

struct RenderGraphCompiledPass {
    std::string name;
    std::string profiling_label;
    uint32_t pass_index = 0;
};

struct RenderGraphProfileSample {
    std::string pass_name;
    std::string profiling_label;
    uint32_t pass_order = 0;
    uint32_t pass_index = 0;
    double cpu_time_ms = 0.0;
};

struct RenderGraphGpuTimestampSample {
    std::string pass_name;
    std::string profiling_label;
    uint32_t pass_order = 0;
    uint32_t pass_index = 0;
    uint32_t begin_query_index = 0;
    uint32_t end_query_index = 0;
};

struct RenderGraphResourceLifetime {
    RenderGraphResource resource;
    uint32_t first_use_order = 0;
    uint32_t last_use_order = 0;
    uint32_t read_count = 0;
    uint32_t write_count = 0;
    RenderGraphResourceState initial_state = RenderGraphResourceState::Unknown;
    RenderGraphResourceState final_state = RenderGraphResourceState::Unknown;
    RenderGraphResourceState first_use_state =
        RenderGraphResourceState::Unknown;
    RenderGraphResourceState last_use_state =
        RenderGraphResourceState::Unknown;
};

struct RenderGraphResourceTransition {
    RenderGraphResource resource;
    uint32_t from_order = 0;
    uint32_t to_order = 0;
    RenderGraphTextureAccess before_access = RenderGraphTextureAccess::Read;
    RenderGraphTextureAccess after_access = RenderGraphTextureAccess::Read;
    RenderGraphBufferAccess before_buffer_access =
        RenderGraphBufferAccess::Read;
    RenderGraphBufferAccess after_buffer_access =
        RenderGraphBufferAccess::Read;
};

struct RenderGraphResourceBarrier {
    RenderGraphResource resource;
    uint32_t from_order = 0;
    uint32_t to_order = 0;
    RenderGraphResourceState before_state = RenderGraphResourceState::Unknown;
    RenderGraphResourceState after_state = RenderGraphResourceState::Unknown;
};

struct RenderGraphResourceStateRange {
    RenderGraphResource resource;
    uint32_t first_use_order = 0;
    uint32_t last_use_order = 0;
    RenderGraphResourceState initial_state = RenderGraphResourceState::Unknown;
    RenderGraphResourceState final_state = RenderGraphResourceState::Unknown;
};

enum class RenderGraphBarrierBatchTiming : uint8_t {
    BeforePass,
    AfterPass,
};

struct RenderGraphBarrierBatch {
    uint32_t before_pass_order = 0;
    uint32_t before_pass_index = 0;
    std::string before_pass_name;
    RenderGraphBarrierBatchTiming timing =
        RenderGraphBarrierBatchTiming::BeforePass;
    std::vector<RenderGraphResourceBarrier> barriers;
};

struct RenderGraphRuntimeTexture {
    RenderGraphTextureHandle handle;
    RenderGraphResource resource;
    TextureHandle texture = INVALID_TEXTURE;
    uint32_t allocation_index = 0;
    bool aliases_existing_allocation = false;
};

struct RenderGraphRuntimeBuffer {
    RenderGraphBufferHandle handle;
    RenderGraphResource resource;
    BufferHandle buffer = INVALID_BUFFER;
    uint32_t allocation_index = 0;
    bool aliases_existing_allocation = false;
};

struct RenderGraphContext {
    IRHICommandBuffer* command_buffer = nullptr;
    IRenderer* renderer = nullptr;
    const RenderFrameData* frame_data = nullptr;
    const RenderGraphCompileResult* compile_result = nullptr;
    const std::vector<RenderGraphRuntimeTexture>* runtime_textures = nullptr;
    const std::vector<RenderGraphRuntimeBuffer>* runtime_buffers = nullptr;
    uint32_t image_index = 0;
    uint32_t frame_index = 0;
    uint32_t pass_order = 0;
    uint32_t pass_index = 0;
    std::string profiling_label;
    IRHITimestampQueryPool* timestamp_query_pool = nullptr;
    std::function<bool(const RenderGraphBarrierBatch&)> emit_barriers;
    std::function<void(const RenderGraphProfileSample&)>
        record_profile_sample;
    std::function<void(const RenderGraphGpuTimestampSample&)>
        record_gpu_timestamp_sample;
    std::function<TextureHandle(
        const RenderTextureDesc&, uint32_t allocation_index)>
        allocate_transient_texture;
    std::function<BufferHandle(
        const RenderGraphBufferDesc&, uint32_t allocation_index)>
        allocate_transient_buffer;
    std::function<void(TextureHandle)> release_transient_texture;
    std::function<void(BufferHandle)> release_transient_buffer;

    RenderGraphAttachmentOps GetAttachmentOps(
        RenderGraphResource resource,
        RenderGraphTextureAccess access,
        RenderGraphAttachmentOps fallback = {}) const;
    TextureHandle ResolveTexture(
        RenderGraphTextureHandle texture,
        TextureHandle fallback = INVALID_TEXTURE) const;
    BufferHandle ResolveBuffer(
        RenderGraphBufferHandle buffer,
        BufferHandle fallback = INVALID_BUFFER) const;
};

struct RenderGraphCompiledBarrierPlan {
    std::vector<RenderGraphResourceStateRange> resource_states;
    std::vector<RenderGraphResourceBarrier> entry_barriers;
    std::vector<RenderGraphResourceBarrier> pass_barriers;
    std::vector<RenderGraphResourceBarrier> exit_barriers;
    std::vector<RenderGraphBarrierBatch> pass_barrier_batches;
};

struct RenderGraphTransientAllocation {
    uint32_t allocation_index = 0;
    RenderGraphResourceType resource_type =
        RenderGraphResourceType::TransientTexture;
    RenderTextureDesc texture_desc;
    RenderGraphBufferDesc buffer_desc;
    uint32_t first_use_order = 0;
    uint32_t last_use_order = 0;
    std::vector<RenderGraphResource> resources;
};

struct RenderGraphTransientResourceAllocation {
    RenderGraphResource resource;
    uint32_t allocation_index = 0;
    uint32_t first_use_order = 0;
    uint32_t last_use_order = 0;
    bool aliases_existing_allocation = false;
};

struct RenderGraphCompiledAliasingPlan {
    std::vector<RenderGraphTransientAllocation> allocations;
    std::vector<RenderGraphTransientResourceAllocation> resource_allocations;
};

struct RenderGraphAttachmentUse {
    RenderGraphResource resource;
    uint32_t pass_order = 0;
    uint32_t pass_index = 0;
    RenderGraphTextureAccess access = RenderGraphTextureAccess::Read;
    RenderGraphAttachmentOps ops;
};

struct RenderGraphTransientTexture {
    RenderGraphTextureHandle handle;
    RenderGraphResource resource;
    RenderTextureDesc desc;
};

struct RenderGraphImportedTexture {
    TextureHandle texture = INVALID_TEXTURE;
    RenderGraphResource resource;
    RenderTextureDesc desc;
    bool has_desc = false;
};

struct RenderGraphTransientBuffer {
    RenderGraphBufferHandle handle;
    RenderGraphResource resource;
    RenderGraphBufferDesc desc;
};

struct RenderGraphImportedBuffer {
    BufferHandle buffer = INVALID_BUFFER;
    RenderGraphResource resource;
    RenderGraphBufferDesc desc;
    bool has_desc = false;
};

struct RenderGraphCompileResult {
    bool valid = false;
    std::vector<RenderGraphTransientTexture> transient_textures;
    std::vector<RenderGraphImportedTexture> imported_textures;
    std::vector<RenderGraphTransientBuffer> transient_buffers;
    std::vector<RenderGraphImportedBuffer> imported_buffers;
    std::vector<RenderGraphCompiledPass> passes;
    std::vector<RenderGraphResourceLifetime> resource_lifetimes;
    std::vector<RenderGraphResourceTransition> resource_transitions;
    std::vector<RenderGraphResourceBarrier> resource_barriers;
    RenderGraphCompiledBarrierPlan barrier_plan;
    RenderGraphCompiledAliasingPlan aliasing_plan;
    std::vector<RenderGraphAttachmentUse> attachment_uses;

    std::string DebugDump() const;
};

class RenderGraphPassBuilder {
public:
    void SetProfilingLabel(std::string label);
    void ReadTexture(TextureHandle texture);
    void ReadTexture(RenderGraphTextureHandle texture);
    void ReadBuffer(BufferHandle buffer);
    void ReadBuffer(RenderGraphBufferHandle buffer);
    void WriteBuffer(BufferHandle buffer);
    void WriteBuffer(RenderGraphBufferHandle buffer);
    void WriteColor(TextureHandle texture,
                    RenderGraphAttachmentOps ops = {});
    void WriteColor(RenderGraphTextureHandle texture,
                    RenderGraphAttachmentOps ops = {});
    void WriteDepth(TextureHandle texture,
                    RenderGraphAttachmentOps ops = {});
    void WriteDepth(RenderGraphTextureHandle texture,
                    RenderGraphAttachmentOps ops = {});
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

class RenderGraph {
public:
    using SetupCallback = std::function<void(RenderGraphPassBuilder&)>;
    using ExecuteCallback = std::function<bool(const RenderGraphContext&)>;

    RenderGraphTextureHandle CreateTexture(RenderTextureDesc desc);
    RenderGraphBufferHandle CreateBuffer(RenderGraphBufferDesc desc);
    void ImportTexture(TextureHandle texture, RenderTextureDesc desc);
    void ImportBuffer(BufferHandle buffer, RenderGraphBufferDesc desc);
    void AddPass(std::string name, SetupCallback setup,
                 ExecuteCallback execute);
    RenderGraphCompileResult Compile() const;
    bool Execute(const RenderGraphContext& context);
    void Clear();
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
