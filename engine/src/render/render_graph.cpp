#include "leisure/render/render_graph.h"

#include <algorithm>
#include <chrono>
#include <queue>
#include <sstream>
#include <unordered_map>
#include <unordered_set>
#include <utility>

#include <leisure/core/logger.h>
#include <leisure/rhi/rhi_command_buffer.h>

namespace leisure {
namespace {

uint64_t ResourceKey(const RenderGraphResource& resource) {
    if (resource.type == RenderGraphResourceType::Backbuffer) {
        return uint64_t{1} << 63;
    }
    if (resource.type == RenderGraphResourceType::TransientBuffer) {
        return (uint64_t{1} << 61) |
               static_cast<uint64_t>(resource.transient_buffer.id);
    }
    if (resource.type == RenderGraphResourceType::TransientTexture) {
        return (uint64_t{1} << 62) |
               static_cast<uint64_t>(resource.transient_texture.id);
    }
    if (resource.type == RenderGraphResourceType::Buffer) {
        return (uint64_t{1} << 60) | static_cast<uint64_t>(resource.buffer);
    }
    return static_cast<uint64_t>(resource.texture);
}

bool IsWrite(RenderGraphTextureAccess access) {
    return access != RenderGraphTextureAccess::Read;
}

bool IsWrite(RenderGraphBufferAccess access) {
    return access == RenderGraphBufferAccess::Write;
}

RenderGraphResourceState ResourceStateForAccess(
    RenderGraphTextureAccess access) {
    switch (access) {
        case RenderGraphTextureAccess::Read:
            return RenderGraphResourceState::ShaderRead;
        case RenderGraphTextureAccess::ColorAttachment:
            return RenderGraphResourceState::ColorAttachment;
        case RenderGraphTextureAccess::DepthAttachment:
            return RenderGraphResourceState::DepthAttachment;
        case RenderGraphTextureAccess::Present:
            return RenderGraphResourceState::Present;
    }
    return RenderGraphResourceState::Unknown;
}

RenderGraphResourceState ResourceStateForAccess(
    RenderGraphBufferAccess access) {
    switch (access) {
        case RenderGraphBufferAccess::Read:
            return RenderGraphResourceState::BufferRead;
        case RenderGraphBufferAccess::Write:
            return RenderGraphResourceState::BufferWrite;
    }
    return RenderGraphResourceState::Unknown;
}

struct CompiledResourceAccess {
    uint32_t order = 0;
    RenderGraphTextureAccess access = RenderGraphTextureAccess::Read;
    RenderGraphBufferAccess buffer_access = RenderGraphBufferAccess::Read;
    bool buffer = false;
};

const char* BoolString(bool value) {
    return value ? "true" : "false";
}

const char* ToString(RenderGraphTextureAccess access) {
    switch (access) {
        case RenderGraphTextureAccess::Read:
            return "Read";
        case RenderGraphTextureAccess::ColorAttachment:
            return "ColorAttachment";
        case RenderGraphTextureAccess::DepthAttachment:
            return "DepthAttachment";
        case RenderGraphTextureAccess::Present:
            return "Present";
    }
    return "Unknown";
}

const char* ToString(RenderGraphBufferAccess access) {
    switch (access) {
        case RenderGraphBufferAccess::Read:
            return "Read";
        case RenderGraphBufferAccess::Write:
            return "Write";
    }
    return "Unknown";
}

const char* ToString(RenderGraphResourceState state) {
    switch (state) {
        case RenderGraphResourceState::Unknown:
            return "Unknown";
        case RenderGraphResourceState::ShaderRead:
            return "ShaderRead";
        case RenderGraphResourceState::ColorAttachment:
            return "ColorAttachment";
        case RenderGraphResourceState::DepthAttachment:
            return "DepthAttachment";
        case RenderGraphResourceState::Present:
            return "Present";
        case RenderGraphResourceState::BufferRead:
            return "BufferRead";
        case RenderGraphResourceState::BufferWrite:
            return "BufferWrite";
    }
    return "Unknown";
}

const char* ToString(RenderGraphLoadOp op) {
    switch (op) {
        case RenderGraphLoadOp::Unspecified:
            return "Unspecified";
        case RenderGraphLoadOp::Load:
            return "Load";
        case RenderGraphLoadOp::Clear:
            return "Clear";
        case RenderGraphLoadOp::DontCare:
            return "DontCare";
    }
    return "Unknown";
}

const char* ToString(RenderGraphStoreOp op) {
    switch (op) {
        case RenderGraphStoreOp::Unspecified:
            return "Unspecified";
        case RenderGraphStoreOp::Store:
            return "Store";
        case RenderGraphStoreOp::DontCare:
            return "DontCare";
    }
    return "Unknown";
}

const char* ToString(RenderGraphResourceType type) {
    switch (type) {
        case RenderGraphResourceType::Texture:
            return "Texture";
        case RenderGraphResourceType::TransientTexture:
            return "TransientTexture";
        case RenderGraphResourceType::Buffer:
            return "Buffer";
        case RenderGraphResourceType::TransientBuffer:
            return "TransientBuffer";
        case RenderGraphResourceType::Backbuffer:
            return "Backbuffer";
    }
    return "Unknown";
}

std::string ResourceName(const RenderGraphResource& resource) {
    std::ostringstream out;
    switch (resource.type) {
        case RenderGraphResourceType::Texture:
            out << "Texture(" << resource.texture << ")";
            break;
        case RenderGraphResourceType::TransientTexture:
            out << "TransientTexture(" << resource.transient_texture.id << ")";
            break;
        case RenderGraphResourceType::Buffer:
            out << "Buffer(" << resource.buffer << ")";
            break;
        case RenderGraphResourceType::TransientBuffer:
            out << "TransientBuffer(" << resource.transient_buffer.id << ")";
            break;
        case RenderGraphResourceType::Backbuffer:
            out << "Backbuffer";
            break;
    }
    return out.str();
}

bool TextureDescCompatible(
    const RenderTextureDesc& a, const RenderTextureDesc& b) {
    return a.width == b.width && a.height == b.height &&
           a.format == b.format && a.sampled == b.sampled &&
           a.filter == b.filter && a.address_mode == b.address_mode;
}

bool BufferDescCompatible(
    const RenderGraphBufferDesc& a, const RenderGraphBufferDesc& b) {
    return a.size == b.size && a.usage == b.usage;
}

const RenderTextureDesc* FindTransientTextureDesc(
    const std::vector<RenderGraphTransientTexture>& textures,
    RenderGraphTextureHandle handle) {
    for (const RenderGraphTransientTexture& texture : textures) {
        if (texture.handle == handle) {
            return &texture.desc;
        }
    }
    return nullptr;
}

const RenderGraphBufferDesc* FindTransientBufferDesc(
    const std::vector<RenderGraphTransientBuffer>& buffers,
    RenderGraphBufferHandle handle) {
    for (const RenderGraphTransientBuffer& buffer : buffers) {
        if (buffer.handle == handle) {
            return &buffer.desc;
        }
    }
    return nullptr;
}

bool CanAppendToAllocation(
    const RenderGraphTransientAllocation& allocation,
    const RenderGraphResourceLifetime& lifetime) {
    return allocation.last_use_order < lifetime.first_use_order;
}

const RenderGraphTransientResourceAllocation* FindResourceAllocation(
    const RenderGraphCompiledAliasingPlan& plan,
    const RenderGraphResource& resource,
    uint32_t allocation_index) {
    for (const RenderGraphTransientResourceAllocation& allocation :
         plan.resource_allocations) {
        if (allocation.resource == resource &&
            allocation.allocation_index == allocation_index) {
            return &allocation;
        }
    }
    return nullptr;
}

bool BuildRuntimeTransientResources(
    const RenderGraphCompileResult& compiled,
    const RenderGraphContext& context,
    std::vector<RenderGraphRuntimeTexture>* out_textures,
    std::vector<RenderGraphRuntimeBuffer>* out_buffers) {
    if (!out_textures || !out_buffers) {
        return false;
    }

    std::vector<TextureHandle> created_textures;
    std::vector<BufferHandle> created_buffers;
    auto release_created = [&]() {
        if (context.release_transient_texture) {
            for (TextureHandle texture : created_textures) {
                context.release_transient_texture(texture);
            }
        }
        if (context.release_transient_buffer) {
            for (BufferHandle buffer : created_buffers) {
                context.release_transient_buffer(buffer);
            }
        }
    };

    for (const RenderGraphTransientAllocation& allocation :
         compiled.aliasing_plan.allocations) {
        if (allocation.resource_type ==
            RenderGraphResourceType::TransientTexture) {
            if (!context.allocate_transient_texture) {
                continue;
            }
            const TextureHandle texture =
                context.allocate_transient_texture(
                    allocation.texture_desc,
                    allocation.allocation_index);
            if (texture == INVALID_TEXTURE) {
                release_created();
                return false;
            }
            created_textures.push_back(texture);
            for (const RenderGraphResource& resource :
                 allocation.resources) {
                if (resource.type !=
                    RenderGraphResourceType::TransientTexture) {
                    continue;
                }
                const RenderGraphTransientResourceAllocation*
                    resource_allocation = FindResourceAllocation(
                        compiled.aliasing_plan, resource,
                        allocation.allocation_index);
                out_textures->push_back({
                    .handle = resource.transient_texture,
                    .resource = resource,
                    .texture = texture,
                    .allocation_index = allocation.allocation_index,
                    .aliases_existing_allocation =
                        resource_allocation &&
                        resource_allocation
                            ->aliases_existing_allocation,
                });
            }
        } else if (allocation.resource_type ==
                   RenderGraphResourceType::TransientBuffer) {
            if (!context.allocate_transient_buffer) {
                continue;
            }
            const BufferHandle buffer =
                context.allocate_transient_buffer(
                    allocation.buffer_desc,
                    allocation.allocation_index);
            if (buffer == INVALID_BUFFER) {
                release_created();
                return false;
            }
            created_buffers.push_back(buffer);
            for (const RenderGraphResource& resource :
                 allocation.resources) {
                if (resource.type !=
                    RenderGraphResourceType::TransientBuffer) {
                    continue;
                }
                const RenderGraphTransientResourceAllocation*
                    resource_allocation = FindResourceAllocation(
                        compiled.aliasing_plan, resource,
                        allocation.allocation_index);
                out_buffers->push_back({
                    .handle = resource.transient_buffer,
                    .resource = resource,
                    .buffer = buffer,
                    .allocation_index = allocation.allocation_index,
                    .aliases_existing_allocation =
                        resource_allocation &&
                        resource_allocation
                            ->aliases_existing_allocation,
                });
            }
        }
    }

    return true;
}

RenderGraphResource ResolveRuntimeResource(
    const RenderGraphContext& context,
    const RenderGraphResource& resource) {
    if (resource.type == RenderGraphResourceType::TransientTexture) {
        const TextureHandle texture =
            context.ResolveTexture(resource.transient_texture);
        if (texture != INVALID_TEXTURE) {
            return RenderGraphResource::Texture(texture);
        }
    } else if (resource.type == RenderGraphResourceType::TransientBuffer) {
        const BufferHandle buffer =
            context.ResolveBuffer(resource.transient_buffer);
        if (buffer != INVALID_BUFFER) {
            return RenderGraphResource::Buffer(buffer);
        }
    }
    return resource;
}

RenderGraphBarrierBatch ResolveRuntimeBarrierBatch(
    const RenderGraphContext& context,
    const RenderGraphBarrierBatch& batch) {
    RenderGraphBarrierBatch resolved = batch;
    for (RenderGraphResourceBarrier& barrier : resolved.barriers) {
        barrier.resource = ResolveRuntimeResource(context, barrier.resource);
    }
    return resolved;
}

}  // namespace

std::string RenderGraphCompileResult::DebugDump() const {
    std::ostringstream out;
    out << "RenderGraphCompileResult valid=" << BoolString(valid) << "\n";

    out << "passes (" << passes.size() << "):\n";
    for (const RenderGraphCompiledPass& pass : passes) {
        out << "  [" << pass.pass_index << "] name=\"" << pass.name
            << "\" profiling_label=\"" << pass.profiling_label << "\"\n";
    }

    out << "transient_textures (" << transient_textures.size() << "):\n";
    for (const RenderGraphTransientTexture& texture : transient_textures) {
        out << "  " << ResourceName(texture.resource)
            << " size=" << texture.desc.width << "x" << texture.desc.height
            << " format=" << static_cast<uint32_t>(texture.desc.format)
            << " sampled=" << BoolString(texture.desc.sampled) << "\n";
    }

    out << "imported_textures (" << imported_textures.size() << "):\n";
    for (const RenderGraphImportedTexture& texture : imported_textures) {
        out << "  " << ResourceName(texture.resource)
            << " has_desc=" << BoolString(texture.has_desc);
        if (texture.has_desc) {
            out << " size=" << texture.desc.width << "x"
                << texture.desc.height
                << " format=" << static_cast<uint32_t>(texture.desc.format)
                << " sampled=" << BoolString(texture.desc.sampled);
        }
        out << "\n";
    }

    out << "transient_buffers (" << transient_buffers.size() << "):\n";
    for (const RenderGraphTransientBuffer& buffer : transient_buffers) {
        out << "  " << ResourceName(buffer.resource)
            << " size=" << buffer.desc.size
            << " usage=" << static_cast<uint32_t>(buffer.desc.usage) << "\n";
    }

    out << "imported_buffers (" << imported_buffers.size() << "):\n";
    for (const RenderGraphImportedBuffer& buffer : imported_buffers) {
        out << "  " << ResourceName(buffer.resource)
            << " has_desc=" << BoolString(buffer.has_desc);
        if (buffer.has_desc) {
            out << " size=" << buffer.desc.size
                << " usage=" << static_cast<uint32_t>(buffer.desc.usage);
        }
        out << "\n";
    }

    out << "resource_lifetimes (" << resource_lifetimes.size() << "):\n";
    for (const RenderGraphResourceLifetime& lifetime : resource_lifetimes) {
        out << "  " << ResourceName(lifetime.resource)
            << " first=" << lifetime.first_use_order
            << " last=" << lifetime.last_use_order
            << " reads=" << lifetime.read_count
            << " writes=" << lifetime.write_count
            << " initial=" << ToString(lifetime.initial_state)
            << " final=" << ToString(lifetime.final_state)
            << " first_use=" << ToString(lifetime.first_use_state)
            << " last_use=" << ToString(lifetime.last_use_state)
            << "\n";
    }

    out << "resource_transitions (" << resource_transitions.size() << "):\n";
    for (const RenderGraphResourceTransition& transition :
         resource_transitions) {
        out << "  " << ResourceName(transition.resource)
            << " " << transition.from_order << "->" << transition.to_order;
        if (transition.resource.type == RenderGraphResourceType::Buffer ||
            transition.resource.type ==
                RenderGraphResourceType::TransientBuffer) {
            out << " " << ToString(transition.before_buffer_access)
                << "->" << ToString(transition.after_buffer_access);
        } else {
            out << " " << ToString(transition.before_access)
                << "->" << ToString(transition.after_access);
        }
        out << "\n";
    }

    out << "resource_barriers (" << resource_barriers.size() << "):\n";
    for (const RenderGraphResourceBarrier& barrier : resource_barriers) {
        out << "  " << ResourceName(barrier.resource)
            << " " << barrier.from_order << "->" << barrier.to_order
            << " " << ToString(barrier.before_state)
            << "->" << ToString(barrier.after_state) << "\n";
    }

    out << "barrier_plan resources ("
        << barrier_plan.resource_states.size() << "):\n";
    for (const RenderGraphResourceStateRange& state :
         barrier_plan.resource_states) {
        out << "  " << ResourceName(state.resource)
            << " first=" << state.first_use_order
            << " last=" << state.last_use_order
            << " initial=" << ToString(state.initial_state)
            << " final=" << ToString(state.final_state) << "\n";
    }

    out << "barrier_plan entry_barriers ("
        << barrier_plan.entry_barriers.size() << "):\n";
    for (const RenderGraphResourceBarrier& barrier :
         barrier_plan.entry_barriers) {
        out << "  " << ResourceName(barrier.resource)
            << " " << barrier.from_order << "->" << barrier.to_order
            << " " << ToString(barrier.before_state)
            << "->" << ToString(barrier.after_state) << "\n";
    }

    out << "barrier_plan barriers ("
        << barrier_plan.pass_barriers.size() << "):\n";
    for (const RenderGraphResourceBarrier& barrier :
         barrier_plan.pass_barriers) {
        out << "  " << ResourceName(barrier.resource)
            << " " << barrier.from_order << "->" << barrier.to_order
            << " " << ToString(barrier.before_state)
            << "->" << ToString(barrier.after_state) << "\n";
    }

    out << "barrier_plan exit_barriers ("
        << barrier_plan.exit_barriers.size() << "):\n";
    for (const RenderGraphResourceBarrier& barrier :
         barrier_plan.exit_barriers) {
        out << "  " << ResourceName(barrier.resource)
            << " " << barrier.from_order << "->" << barrier.to_order
            << " " << ToString(barrier.before_state)
            << "->" << ToString(barrier.after_state) << "\n";
    }

    out << "barrier_plan batches ("
        << barrier_plan.pass_barrier_batches.size() << "):\n";
    for (const RenderGraphBarrierBatch& batch :
         barrier_plan.pass_barrier_batches) {
        out << "  before_order=" << batch.before_pass_order
            << " before_pass=" << batch.before_pass_index
            << " name=\"" << batch.before_pass_name << "\""
            << " barriers=" << batch.barriers.size() << "\n";
        for (const RenderGraphResourceBarrier& barrier : batch.barriers) {
            out << "    " << ResourceName(barrier.resource)
                << " " << barrier.from_order << "->" << barrier.to_order
                << " " << ToString(barrier.before_state)
                << "->" << ToString(barrier.after_state) << "\n";
        }
    }

    out << "aliasing_plan allocations ("
        << aliasing_plan.allocations.size() << "):\n";
    for (const RenderGraphTransientAllocation& allocation :
         aliasing_plan.allocations) {
        out << "  [" << allocation.allocation_index << "]"
            << " type=" << ToString(allocation.resource_type)
            << " first=" << allocation.first_use_order
            << " last=" << allocation.last_use_order
            << " resources=" << allocation.resources.size();
        if (allocation.resource_type ==
            RenderGraphResourceType::TransientTexture) {
            out << " size=" << allocation.texture_desc.width << "x"
                << allocation.texture_desc.height
                << " format="
                << static_cast<uint32_t>(allocation.texture_desc.format)
                << " sampled="
                << BoolString(allocation.texture_desc.sampled);
        } else if (allocation.resource_type ==
                   RenderGraphResourceType::TransientBuffer) {
            out << " size=" << allocation.buffer_desc.size
                << " usage="
                << static_cast<uint32_t>(allocation.buffer_desc.usage);
        }
        out << "\n";
        for (const RenderGraphResource& resource : allocation.resources) {
            out << "    " << ResourceName(resource) << "\n";
        }
    }

    out << "aliasing_plan resource_allocations ("
        << aliasing_plan.resource_allocations.size() << "):\n";
    for (const RenderGraphTransientResourceAllocation& allocation :
         aliasing_plan.resource_allocations) {
        out << "  " << ResourceName(allocation.resource)
            << " allocation=" << allocation.allocation_index
            << " first=" << allocation.first_use_order
            << " last=" << allocation.last_use_order
            << " aliases="
            << BoolString(allocation.aliases_existing_allocation) << "\n";
    }

    out << "attachment_uses (" << attachment_uses.size() << "):\n";
    for (const RenderGraphAttachmentUse& use : attachment_uses) {
        out << "  " << ResourceName(use.resource)
            << " pass_order=" << use.pass_order
            << " pass_index=" << use.pass_index
            << " access=" << ToString(use.access)
            << " load=" << ToString(use.ops.load_op)
            << " store=" << ToString(use.ops.store_op);
        if (use.ops.load_op == RenderGraphLoadOp::Clear) {
            out << " clear_color=("
                << use.ops.clear_value.color[0] << ","
                << use.ops.clear_value.color[1] << ","
                << use.ops.clear_value.color[2] << ","
                << use.ops.clear_value.color[3] << ")"
                << " clear_depth=" << use.ops.clear_value.depth
                << " clear_stencil=" << use.ops.clear_value.stencil;
        }
        out << "\n";
    }

    return out.str();
}

RenderGraphAttachmentOps RenderGraphContext::GetAttachmentOps(
    RenderGraphResource resource,
    RenderGraphTextureAccess access,
    RenderGraphAttachmentOps fallback) const {
    if (!compile_result) {
        return fallback;
    }
    for (const RenderGraphAttachmentUse& use :
         compile_result->attachment_uses) {
        if (use.pass_order == pass_order &&
            use.pass_index == pass_index &&
            use.resource == resource &&
            use.access == access) {
            return use.ops;
        }
    }
    return fallback;
}

TextureHandle RenderGraphContext::ResolveTexture(
    RenderGraphTextureHandle texture,
    TextureHandle fallback) const {
    if (!texture.IsValid() || !runtime_textures) {
        return fallback;
    }
    for (const RenderGraphRuntimeTexture& runtime_texture :
         *runtime_textures) {
        if (runtime_texture.handle == texture) {
            return runtime_texture.texture;
        }
    }
    return fallback;
}

BufferHandle RenderGraphContext::ResolveBuffer(
    RenderGraphBufferHandle buffer,
    BufferHandle fallback) const {
    if (!buffer.IsValid() || !runtime_buffers) {
        return fallback;
    }
    for (const RenderGraphRuntimeBuffer& runtime_buffer :
         *runtime_buffers) {
        if (runtime_buffer.handle == buffer) {
            return runtime_buffer.buffer;
        }
    }
    return fallback;
}

void RenderGraphPassBuilder::SetProfilingLabel(std::string label) {
    profiling_label_ = std::move(label);
}

void RenderGraphPassBuilder::ReadTexture(TextureHandle texture) {
    if (texture != INVALID_TEXTURE) {
        uses_.push_back({
            .resource = RenderGraphResource::Texture(texture),
            .access = RenderGraphTextureAccess::Read,
        });
    }
}

void RenderGraphPassBuilder::ReadTexture(RenderGraphTextureHandle texture) {
    if (texture.IsValid()) {
        uses_.push_back({
            .resource = RenderGraphResource::TransientTexture(texture),
            .access = RenderGraphTextureAccess::Read,
        });
    }
}

void RenderGraphPassBuilder::ReadBuffer(BufferHandle buffer) {
    if (buffer != INVALID_BUFFER) {
        uses_.push_back({
            .resource = RenderGraphResource::Buffer(buffer),
            .buffer_access = RenderGraphBufferAccess::Read,
            .buffer = true,
        });
    }
}

void RenderGraphPassBuilder::ReadBuffer(RenderGraphBufferHandle buffer) {
    if (buffer.IsValid()) {
        uses_.push_back({
            .resource = RenderGraphResource::TransientBuffer(buffer),
            .buffer_access = RenderGraphBufferAccess::Read,
            .buffer = true,
        });
    }
}

void RenderGraphPassBuilder::WriteBuffer(BufferHandle buffer) {
    if (buffer != INVALID_BUFFER) {
        uses_.push_back({
            .resource = RenderGraphResource::Buffer(buffer),
            .buffer_access = RenderGraphBufferAccess::Write,
            .buffer = true,
        });
    }
}

void RenderGraphPassBuilder::WriteBuffer(RenderGraphBufferHandle buffer) {
    if (buffer.IsValid()) {
        uses_.push_back({
            .resource = RenderGraphResource::TransientBuffer(buffer),
            .buffer_access = RenderGraphBufferAccess::Write,
            .buffer = true,
        });
    }
}

void RenderGraphPassBuilder::WriteColor(TextureHandle texture,
                                        RenderGraphAttachmentOps ops) {
    if (texture != INVALID_TEXTURE) {
        uses_.push_back({
            .resource = RenderGraphResource::Texture(texture),
            .access = RenderGraphTextureAccess::ColorAttachment,
            .attachment_ops = ops,
        });
    }
}

void RenderGraphPassBuilder::WriteColor(RenderGraphTextureHandle texture,
                                        RenderGraphAttachmentOps ops) {
    if (texture.IsValid()) {
        uses_.push_back({
            .resource = RenderGraphResource::TransientTexture(texture),
            .access = RenderGraphTextureAccess::ColorAttachment,
            .attachment_ops = ops,
        });
    }
}

void RenderGraphPassBuilder::WriteDepth(TextureHandle texture,
                                        RenderGraphAttachmentOps ops) {
    if (texture != INVALID_TEXTURE) {
        uses_.push_back({
            .resource = RenderGraphResource::Texture(texture),
            .access = RenderGraphTextureAccess::DepthAttachment,
            .attachment_ops = ops,
        });
    }
}

void RenderGraphPassBuilder::WriteDepth(RenderGraphTextureHandle texture,
                                        RenderGraphAttachmentOps ops) {
    if (texture.IsValid()) {
        uses_.push_back({
            .resource = RenderGraphResource::TransientTexture(texture),
            .access = RenderGraphTextureAccess::DepthAttachment,
            .attachment_ops = ops,
        });
    }
}

void RenderGraphPassBuilder::WriteBackbuffer(RenderGraphAttachmentOps ops) {
    uses_.push_back({
        .resource = RenderGraphResource::Backbuffer(),
        .access = RenderGraphTextureAccess::ColorAttachment,
        .attachment_ops = ops,
    });
}

RenderGraphTextureHandle RenderGraph::CreateTexture(RenderTextureDesc desc) {
    if (next_transient_texture_id_ == INVALID_TEXTURE) {
        LOG_ERROR("RenderGraph transient texture handle space exhausted");
        return {};
    }

    RenderGraphTextureHandle handle{next_transient_texture_id_++};
    transient_textures_.push_back({
        .handle = handle,
        .resource = RenderGraphResource::TransientTexture(handle),
        .desc = desc,
    });
    return handle;
}

RenderGraphBufferHandle RenderGraph::CreateBuffer(RenderGraphBufferDesc desc) {
    if (next_transient_buffer_id_ == INVALID_BUFFER) {
        LOG_ERROR("RenderGraph transient buffer handle space exhausted");
        return {};
    }

    RenderGraphBufferHandle handle{next_transient_buffer_id_++};
    transient_buffers_.push_back({
        .handle = handle,
        .resource = RenderGraphResource::TransientBuffer(handle),
        .desc = desc,
    });
    return handle;
}

void RenderGraph::ImportTexture(TextureHandle texture, RenderTextureDesc desc) {
    if (texture == INVALID_TEXTURE) {
        return;
    }

    for (RenderGraphImportedTexture& imported : imported_textures_) {
        if (imported.texture == texture) {
            imported.desc = desc;
            imported.has_desc = true;
            return;
        }
    }

    imported_textures_.push_back({
        .texture = texture,
        .resource = RenderGraphResource::Texture(texture),
        .desc = desc,
        .has_desc = true,
    });
}

void RenderGraph::ImportBuffer(BufferHandle buffer, RenderGraphBufferDesc desc) {
    if (buffer == INVALID_BUFFER) {
        return;
    }

    for (RenderGraphImportedBuffer& imported : imported_buffers_) {
        if (imported.buffer == buffer) {
            imported.desc = desc;
            imported.has_desc = true;
            return;
        }
    }

    imported_buffers_.push_back({
        .buffer = buffer,
        .resource = RenderGraphResource::Buffer(buffer),
        .desc = desc,
        .has_desc = true,
    });
}

void RenderGraph::AddPass(std::string name, SetupCallback setup,
                          ExecuteCallback execute) {
    RenderGraphPassBuilder builder;
    if (setup) {
        setup(builder);
    }
    std::string profiling_label = builder.profiling_label_.empty() ?
        name : std::move(builder.profiling_label_);
    passes_.push_back({
        .name = std::move(name),
        .profiling_label = std::move(profiling_label),
        .uses = std::move(builder.uses_),
        .execute = std::move(execute),
    });
}

std::vector<uint32_t> RenderGraph::CompileOrder() const {
    const uint32_t pass_count = static_cast<uint32_t>(passes_.size());
    std::vector<std::unordered_set<uint32_t>> edges(pass_count);
    std::vector<uint32_t> indegree(pass_count, 0);
    std::unordered_map<uint64_t, uint32_t> last_writer;
    std::unordered_map<uint64_t, std::vector<uint32_t>> readers;

    auto add_edge = [&](uint32_t from, uint32_t to) {
        if (from == to || !edges[from].insert(to).second) {
            return;
        }
        ++indegree[to];
    };

    for (uint32_t pass_index = 0; pass_index < pass_count; ++pass_index) {
        for (const auto& use : passes_[pass_index].uses) {
            const uint64_t key = ResourceKey(use.resource);
            const bool use_writes =
                use.buffer ? IsWrite(use.buffer_access) : IsWrite(use.access);
            const auto writer = last_writer.find(key);
            if (writer != last_writer.end()) {
                add_edge(writer->second, pass_index);
            }

            if (use_writes) {
                auto reader_it = readers.find(key);
                if (reader_it != readers.end()) {
                    for (uint32_t reader : reader_it->second) {
                        add_edge(reader, pass_index);
                    }
                    reader_it->second.clear();
                }
                last_writer[key] = pass_index;
            } else {
                readers[key].push_back(pass_index);
            }
        }
    }

    std::priority_queue<uint32_t, std::vector<uint32_t>,
                        std::greater<uint32_t>>
        ready;
    for (uint32_t i = 0; i < pass_count; ++i) {
        if (indegree[i] == 0) {
            ready.push(i);
        }
    }

    std::vector<uint32_t> order;
    order.reserve(pass_count);
    while (!ready.empty()) {
        const uint32_t pass_index = ready.top();
        ready.pop();
        order.push_back(pass_index);
        for (uint32_t dependent : edges[pass_index]) {
            if (--indegree[dependent] == 0) {
                ready.push(dependent);
            }
        }
    }

    if (order.size() != pass_count) {
        LOG_ERROR("RenderGraph contains a dependency cycle");
        return {};
    }
    return order;
}

RenderGraphCompileResult RenderGraph::Compile() const {
    RenderGraphCompileResult result;
    const std::vector<uint32_t> order = CompileOrder();
    if (order.size() != passes_.size()) {
        return result;
    }

    result.valid = true;
    result.transient_textures = transient_textures_;
    result.transient_buffers = transient_buffers_;
    result.passes.reserve(order.size());
    result.resource_lifetimes.reserve(passes_.size());
    result.resource_transitions.reserve(passes_.size());
    result.resource_barriers.reserve(passes_.size());
    result.attachment_uses.reserve(passes_.size());

    std::unordered_map<uint64_t, size_t> lifetime_indices;
    std::unordered_map<uint64_t, CompiledResourceAccess> last_access;
    std::unordered_set<uint64_t> imported_texture_keys;
    std::unordered_set<uint64_t> imported_buffer_keys;
    auto imported_texture_desc =
        [this](TextureHandle texture) -> RenderGraphImportedTexture {
            for (const RenderGraphImportedTexture& imported :
                 imported_textures_) {
                if (imported.texture == texture) {
                    return imported;
                }
            }
            return {
                .texture = texture,
                .resource = RenderGraphResource::Texture(texture),
            };
        };
    auto imported_buffer_desc =
        [this](BufferHandle buffer) -> RenderGraphImportedBuffer {
            for (const RenderGraphImportedBuffer& imported :
                 imported_buffers_) {
                if (imported.buffer == buffer) {
                    return imported;
                }
            }
            return {
                .buffer = buffer,
                .resource = RenderGraphResource::Buffer(buffer),
            };
        };

    for (uint32_t order_index = 0; order_index < order.size();
         ++order_index) {
        const uint32_t pass_index = order[order_index];
        const Pass& pass = passes_[pass_index];
        result.passes.push_back({
            .name = pass.name,
            .profiling_label = pass.profiling_label,
            .pass_index = pass_index,
        });

        for (const auto& use : pass.uses) {
            const uint64_t key = ResourceKey(use.resource);
            const bool use_writes =
                use.buffer ? IsWrite(use.buffer_access) : IsWrite(use.access);
            const RenderGraphResourceState use_state =
                use.buffer ? ResourceStateForAccess(use.buffer_access) :
                             ResourceStateForAccess(use.access);
            const bool external_present_resource =
                use.resource.type == RenderGraphResourceType::Backbuffer;
            const RenderGraphResourceState initial_state =
                external_present_resource ? RenderGraphResourceState::Present :
                                            use_state;
            const RenderGraphResourceState final_state =
                external_present_resource ? RenderGraphResourceState::Present :
                                            use_state;
            if (use.resource.type == RenderGraphResourceType::Texture &&
                imported_texture_keys.insert(key).second) {
                result.imported_textures.push_back(
                    imported_texture_desc(use.resource.texture));
            }
            if (use.resource.type == RenderGraphResourceType::Buffer &&
                imported_buffer_keys.insert(key).second) {
                result.imported_buffers.push_back(
                    imported_buffer_desc(use.resource.buffer));
            }

            if (!use.buffer && use_writes) {
                result.attachment_uses.push_back({
                    .resource = use.resource,
                    .pass_order = order_index,
                    .pass_index = pass_index,
                    .access = use.access,
                    .ops = use.attachment_ops,
                });
            }

            auto [it, inserted] =
                lifetime_indices.emplace(
                    key, result.resource_lifetimes.size());
            if (inserted) {
                result.resource_lifetimes.push_back({
                    .resource = use.resource,
                    .first_use_order = order_index,
                    .last_use_order = order_index,
                    .read_count = 0,
                    .write_count = 0,
                    .initial_state = initial_state,
                    .final_state = final_state,
                    .first_use_state = use_state,
                    .last_use_state = use_state,
                });
            }

            RenderGraphResourceLifetime& lifetime =
                result.resource_lifetimes[it->second];
            lifetime.last_use_order = order_index;
            lifetime.final_state = final_state;
            lifetime.last_use_state = use_state;
            if (use_writes) {
                ++lifetime.write_count;
            } else {
                ++lifetime.read_count;
            }

            const auto last_access_it = last_access.find(key);
            if (last_access_it != last_access.end() &&
                last_access_it->second.order != order_index &&
                ((last_access_it->second.buffer ?
                      IsWrite(last_access_it->second.buffer_access) :
                      IsWrite(last_access_it->second.access)) ||
                 use_writes)) {
                result.resource_transitions.push_back({
                    .resource = use.resource,
                    .from_order = last_access_it->second.order,
                    .to_order = order_index,
                    .before_access = last_access_it->second.access,
                    .after_access = use.access,
                    .before_buffer_access =
                        last_access_it->second.buffer_access,
                    .after_buffer_access = use.buffer_access,
                });
                result.resource_barriers.push_back({
                    .resource = use.resource,
                    .from_order = last_access_it->second.order,
                    .to_order = order_index,
                    .before_state =
                        last_access_it->second.buffer ?
                            ResourceStateForAccess(
                                last_access_it->second.buffer_access) :
                            ResourceStateForAccess(
                                last_access_it->second.access),
                    .after_state = use_state,
                });
            }
            last_access[key] = {
                .order = order_index,
                .access = use.access,
                .buffer_access = use.buffer_access,
                .buffer = use.buffer,
            };
        }
    }

    result.barrier_plan.pass_barriers = result.resource_barriers;
    result.barrier_plan.resource_states.reserve(
        result.resource_lifetimes.size());
    for (const RenderGraphResourceLifetime& lifetime :
         result.resource_lifetimes) {
        result.barrier_plan.resource_states.push_back({
            .resource = lifetime.resource,
            .first_use_order = lifetime.first_use_order,
            .last_use_order = lifetime.last_use_order,
            .initial_state = lifetime.initial_state,
            .final_state = lifetime.final_state,
        });
        if (lifetime.initial_state != lifetime.first_use_state) {
            result.barrier_plan.entry_barriers.push_back({
                .resource = lifetime.resource,
                .from_order = lifetime.first_use_order,
                .to_order = lifetime.first_use_order,
                .before_state = lifetime.initial_state,
                .after_state = lifetime.first_use_state,
            });
        }
        if (lifetime.last_use_state != lifetime.final_state) {
            result.barrier_plan.exit_barriers.push_back({
                .resource = lifetime.resource,
                .from_order = lifetime.last_use_order,
                .to_order = lifetime.last_use_order,
                .before_state = lifetime.last_use_state,
                .after_state = lifetime.final_state,
            });
        }
    }
    for (const RenderGraphResourceBarrier& barrier :
         result.barrier_plan.pass_barriers) {
        if (barrier.to_order >= result.passes.size()) {
            continue;
        }
        const RenderGraphCompiledPass& pass = result.passes[barrier.to_order];
        if (result.barrier_plan.pass_barrier_batches.empty() ||
            result.barrier_plan.pass_barrier_batches.back()
                    .before_pass_order != barrier.to_order) {
            result.barrier_plan.pass_barrier_batches.push_back({
                .before_pass_order = barrier.to_order,
                .before_pass_index = pass.pass_index,
                .before_pass_name = pass.name,
            });
        }
        result.barrier_plan.pass_barrier_batches.back()
            .barriers.push_back(barrier);
    }

    uint32_t next_allocation_index = 0;
    for (const RenderGraphResourceLifetime& lifetime :
         result.resource_lifetimes) {
        if (lifetime.resource.type ==
            RenderGraphResourceType::TransientTexture) {
            const RenderTextureDesc* desc = FindTransientTextureDesc(
                result.transient_textures,
                lifetime.resource.transient_texture);
            if (!desc) {
                continue;
            }

            RenderGraphTransientAllocation* target_allocation = nullptr;
            for (RenderGraphTransientAllocation& allocation :
                 result.aliasing_plan.allocations) {
                if (allocation.resource_type !=
                        RenderGraphResourceType::TransientTexture ||
                    !CanAppendToAllocation(allocation, lifetime) ||
                    !TextureDescCompatible(
                        allocation.texture_desc, *desc)) {
                    continue;
                }
                target_allocation = &allocation;
                break;
            }

            bool aliases_existing_allocation = false;
            if (!target_allocation) {
                result.aliasing_plan.allocations.push_back({
                    .allocation_index = next_allocation_index++,
                    .resource_type =
                        RenderGraphResourceType::TransientTexture,
                    .texture_desc = *desc,
                    .first_use_order = lifetime.first_use_order,
                    .last_use_order = lifetime.last_use_order,
                });
                target_allocation =
                    &result.aliasing_plan.allocations.back();
            } else {
                aliases_existing_allocation =
                    !target_allocation->resources.empty();
                target_allocation->first_use_order = std::min(
                    target_allocation->first_use_order,
                    lifetime.first_use_order);
                target_allocation->last_use_order = std::max(
                    target_allocation->last_use_order,
                    lifetime.last_use_order);
            }
            target_allocation->resources.push_back(lifetime.resource);
            result.aliasing_plan.resource_allocations.push_back({
                .resource = lifetime.resource,
                .allocation_index = target_allocation->allocation_index,
                .first_use_order = lifetime.first_use_order,
                .last_use_order = lifetime.last_use_order,
                .aliases_existing_allocation =
                    aliases_existing_allocation,
            });
        } else if (lifetime.resource.type ==
                   RenderGraphResourceType::TransientBuffer) {
            const RenderGraphBufferDesc* desc = FindTransientBufferDesc(
                result.transient_buffers,
                lifetime.resource.transient_buffer);
            if (!desc) {
                continue;
            }

            RenderGraphTransientAllocation* target_allocation = nullptr;
            for (RenderGraphTransientAllocation& allocation :
                 result.aliasing_plan.allocations) {
                if (allocation.resource_type !=
                        RenderGraphResourceType::TransientBuffer ||
                    !CanAppendToAllocation(allocation, lifetime) ||
                    !BufferDescCompatible(
                        allocation.buffer_desc, *desc)) {
                    continue;
                }
                target_allocation = &allocation;
                break;
            }

            bool aliases_existing_allocation = false;
            if (!target_allocation) {
                result.aliasing_plan.allocations.push_back({
                    .allocation_index = next_allocation_index++,
                    .resource_type =
                        RenderGraphResourceType::TransientBuffer,
                    .buffer_desc = *desc,
                    .first_use_order = lifetime.first_use_order,
                    .last_use_order = lifetime.last_use_order,
                });
                target_allocation =
                    &result.aliasing_plan.allocations.back();
            } else {
                aliases_existing_allocation =
                    !target_allocation->resources.empty();
                target_allocation->first_use_order = std::min(
                    target_allocation->first_use_order,
                    lifetime.first_use_order);
                target_allocation->last_use_order = std::max(
                    target_allocation->last_use_order,
                    lifetime.last_use_order);
            }
            target_allocation->resources.push_back(lifetime.resource);
            result.aliasing_plan.resource_allocations.push_back({
                .resource = lifetime.resource,
                .allocation_index = target_allocation->allocation_index,
                .first_use_order = lifetime.first_use_order,
                .last_use_order = lifetime.last_use_order,
                .aliases_existing_allocation =
                    aliases_existing_allocation,
            });
        }
    }

    return result;
}

bool RenderGraph::Execute(const RenderGraphContext& context) {
    const RenderGraphCompileResult compiled = Compile();
    if (!compiled.valid) {
        return false;
    }
    std::vector<RenderGraphRuntimeTexture> runtime_textures;
    std::vector<RenderGraphRuntimeBuffer> runtime_buffers;
    if (!BuildRuntimeTransientResources(
            compiled, context, &runtime_textures, &runtime_buffers)) {
        LOG_ERROR("RenderGraph transient resource allocation failed");
        return false;
    }

    RenderGraphContext runtime_context = context;
    runtime_context.compile_result = &compiled;
    runtime_context.runtime_textures = &runtime_textures;
    runtime_context.runtime_buffers = &runtime_buffers;
    const uint32_t timestamp_query_count =
        static_cast<uint32_t>(compiled.passes.size() * 2u);
    const bool timestamp_queries_active =
        runtime_context.command_buffer &&
        runtime_context.timestamp_query_pool &&
        timestamp_query_count > 0 &&
        runtime_context.command_buffer->ResetTimestampQueries(
            runtime_context.timestamp_query_pool, 0,
            timestamp_query_count);

    auto emit_runtime_barrier_batch =
        [&](const RenderGraphBarrierBatch& batch) -> bool {
            const RenderGraphBarrierBatch resolved_batch =
                ResolveRuntimeBarrierBatch(runtime_context, batch);
            if (runtime_context.emit_barriers &&
                !runtime_context.emit_barriers(resolved_batch)) {
                LOG_ERROR(
                    "RenderGraph barrier emission failed around pass: {}",
                    batch.before_pass_name);
                return false;
            }
            return true;
        };

    auto lifecycle_barrier_batch =
        [](const std::vector<RenderGraphResourceBarrier>& barriers,
           uint32_t order_index, uint32_t pass_index,
           const std::string& pass_name,
           RenderGraphBarrierBatchTiming timing)
            -> RenderGraphBarrierBatch {
            RenderGraphBarrierBatch batch;
            batch.before_pass_order = order_index;
            batch.before_pass_index = pass_index;
            batch.before_pass_name = pass_name;
            batch.timing = timing;
            for (const RenderGraphResourceBarrier& barrier : barriers) {
                if ((timing == RenderGraphBarrierBatchTiming::BeforePass &&
                     barrier.to_order == order_index) ||
                    (timing == RenderGraphBarrierBatchTiming::AfterPass &&
                     barrier.from_order == order_index)) {
                    batch.barriers.push_back(barrier);
                }
            }
            return batch;
        };

    size_t next_barrier_batch = 0;
    for (uint32_t order_index = 0;
         order_index < static_cast<uint32_t>(compiled.passes.size());
         ++order_index) {
        const RenderGraphCompiledPass& compiled_pass =
            compiled.passes[order_index];
        const Pass& pass = passes_[compiled_pass.pass_index];

        const RenderGraphBarrierBatch entry_batch =
            lifecycle_barrier_batch(
                compiled.barrier_plan.entry_barriers, order_index,
                compiled_pass.pass_index, compiled_pass.name,
                RenderGraphBarrierBatchTiming::BeforePass);
        if (!entry_batch.barriers.empty() &&
            !emit_runtime_barrier_batch(entry_batch)) {
            return false;
        }

        while (next_barrier_batch <
                   compiled.barrier_plan.pass_barrier_batches.size() &&
               compiled.barrier_plan.pass_barrier_batches[next_barrier_batch]
                       .before_pass_order == order_index) {
            const RenderGraphBarrierBatch& batch =
                compiled.barrier_plan.pass_barrier_batches[next_barrier_batch];
            if (!emit_runtime_barrier_batch(batch)) {
                return false;
            }
            ++next_barrier_batch;
        }

        RenderGraphContext pass_context = runtime_context;
        pass_context.pass_order = order_index;
        pass_context.pass_index = compiled_pass.pass_index;
        pass_context.profiling_label = compiled_pass.profiling_label;
        bool debug_label_open = false;
        if (pass_context.command_buffer &&
            !pass_context.profiling_label.empty()) {
            debug_label_open =
                pass_context.command_buffer->BeginDebugLabel(
                    pass_context.profiling_label);
            if (!debug_label_open) {
                LOG_WARN(
                    "RenderGraph debug label begin failed: {}",
                    pass_context.profiling_label);
            }
        }
        const uint32_t begin_query_index = order_index * 2u;
        const uint32_t end_query_index = begin_query_index + 1u;
        bool timestamp_begin_written = false;
        bool timestamp_end_written = false;
        if (timestamp_queries_active) {
            timestamp_begin_written =
                pass_context.command_buffer->WriteTimestamp(
                    pass_context.timestamp_query_pool,
                    begin_query_index);
        }
        const auto pass_start = std::chrono::steady_clock::now();
        const bool pass_succeeded = !pass.execute || pass.execute(pass_context);
        const auto pass_end = std::chrono::steady_clock::now();
        if (timestamp_queries_active) {
            timestamp_end_written =
                pass_context.command_buffer->WriteTimestamp(
                    pass_context.timestamp_query_pool,
                    end_query_index);
        }
        if (debug_label_open &&
            !pass_context.command_buffer->EndDebugLabel()) {
            LOG_WARN(
                "RenderGraph debug label end failed: {}",
                pass_context.profiling_label);
        }
        if (pass_context.record_profile_sample) {
            pass_context.record_profile_sample({
                .pass_name = compiled_pass.name,
                .profiling_label = compiled_pass.profiling_label,
                .pass_order = order_index,
                .pass_index = compiled_pass.pass_index,
                .cpu_time_ms =
                    std::chrono::duration<double, std::milli>(
                        pass_end - pass_start)
                        .count(),
            });
        }
        if (timestamp_begin_written && timestamp_end_written &&
            pass_context.record_gpu_timestamp_sample) {
            pass_context.record_gpu_timestamp_sample({
                .pass_name = compiled_pass.name,
                .profiling_label = compiled_pass.profiling_label,
                .pass_order = order_index,
                .pass_index = compiled_pass.pass_index,
                .begin_query_index = begin_query_index,
                .end_query_index = end_query_index,
            });
        }
        if (!pass_succeeded) {
            LOG_ERROR("RenderGraph pass failed: {}", pass.name);
            return false;
        }

        RenderGraphBarrierBatch exit_batch =
            lifecycle_barrier_batch(
                compiled.barrier_plan.exit_barriers, order_index,
                compiled_pass.pass_index, compiled_pass.name,
                RenderGraphBarrierBatchTiming::AfterPass);
        if (!exit_batch.barriers.empty() &&
            !emit_runtime_barrier_batch(exit_batch)) {
            return false;
        }
    }
    return true;
}

void RenderGraph::Clear() {
    transient_textures_.clear();
    imported_textures_.clear();
    transient_buffers_.clear();
    imported_buffers_.clear();
    passes_.clear();
    next_transient_texture_id_ = 1;
    next_transient_buffer_id_ = 1;
}

}  // namespace leisure
