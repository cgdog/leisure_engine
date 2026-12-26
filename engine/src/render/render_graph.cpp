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

uint64_t ResourceKey(const RenderGraphResource &resource) {
  if (resource.type == RenderGraphResourceType::Backbuffer) {
    return uint64_t{1} << 63;
  }
  if (resource.type == RenderGraphResourceType::TransientBuffer) {
    return (uint64_t{1} << 61) |
           ((static_cast<uint64_t>(resource.transient_buffer.id) &
             0x1FFFFFFFull)
            << 32) |
           resource.transient_buffer.version;
  }
  if (resource.type == RenderGraphResourceType::TransientTexture) {
    return (uint64_t{1} << 62) |
           ((static_cast<uint64_t>(resource.transient_texture.id) &
             0x3FFFFFFFull)
            << 32) |
           resource.transient_texture.version;
  }
  if (resource.type == RenderGraphResourceType::Buffer) {
    return (uint64_t{1} << 60) | static_cast<uint64_t>(resource.buffer);
  }
  return static_cast<uint64_t>(resource.texture);
}

bool IsWrite(RenderGraphTextureAccess access) {
  return access == RenderGraphTextureAccess::StorageWrite ||
         access == RenderGraphTextureAccess::ColorAttachment ||
         access == RenderGraphTextureAccess::DepthWrite ||
         access == RenderGraphTextureAccess::TransferDestination ||
         access == RenderGraphTextureAccess::Present;
}

bool IsWrite(RenderGraphBufferAccess access) {
  return access == RenderGraphBufferAccess::StorageWrite ||
         access == RenderGraphBufferAccess::TransferDestination;
}

RenderGraphResourceState
ResourceStateForAccess(RenderGraphTextureAccess access) {
  switch (access) {
  case RenderGraphTextureAccess::SampledRead:
    return RenderGraphResourceState::SampledTextureRead;
  case RenderGraphTextureAccess::StorageRead:
    return RenderGraphResourceState::StorageTextureRead;
  case RenderGraphTextureAccess::StorageWrite:
    return RenderGraphResourceState::StorageTextureWrite;
  case RenderGraphTextureAccess::ColorAttachment:
    return RenderGraphResourceState::ColorAttachment;
  case RenderGraphTextureAccess::DepthRead:
    return RenderGraphResourceState::DepthRead;
  case RenderGraphTextureAccess::DepthWrite:
    return RenderGraphResourceState::DepthWrite;
  case RenderGraphTextureAccess::TransferSource:
    return RenderGraphResourceState::TransferTextureSource;
  case RenderGraphTextureAccess::TransferDestination:
    return RenderGraphResourceState::TransferTextureDestination;
  case RenderGraphTextureAccess::Present:
    return RenderGraphResourceState::Present;
  }
  return RenderGraphResourceState::Unknown;
}

RenderGraphResourceState
ResourceStateForAccess(RenderGraphBufferAccess access) {
  switch (access) {
  case RenderGraphBufferAccess::UniformRead:
    return RenderGraphResourceState::UniformBufferRead;
  case RenderGraphBufferAccess::StorageRead:
    return RenderGraphResourceState::StorageBufferRead;
  case RenderGraphBufferAccess::StorageWrite:
    return RenderGraphResourceState::StorageBufferWrite;
  case RenderGraphBufferAccess::VertexRead:
    return RenderGraphResourceState::VertexBufferRead;
  case RenderGraphBufferAccess::IndexRead:
    return RenderGraphResourceState::IndexBufferRead;
  case RenderGraphBufferAccess::IndirectRead:
    return RenderGraphResourceState::IndirectBufferRead;
  case RenderGraphBufferAccess::TransferSource:
    return RenderGraphResourceState::TransferBufferSource;
  case RenderGraphBufferAccess::TransferDestination:
    return RenderGraphResourceState::TransferBufferDestination;
  }
  return RenderGraphResourceState::Unknown;
}

struct CompiledResourceAccess {
  uint32_t order = 0;
  RenderGraphTextureAccess access = RenderGraphTextureAccess::SampledRead;
  RenderGraphBufferAccess buffer_access = RenderGraphBufferAccess::StorageRead;
  bool buffer = false;
};

const char *BoolString(bool value) { return value ? "true" : "false"; }

const char *ToString(RenderGraphTextureAccess access) {
  switch (access) {
  case RenderGraphTextureAccess::SampledRead:
    return "SampledRead";
  case RenderGraphTextureAccess::StorageRead:
    return "StorageRead";
  case RenderGraphTextureAccess::StorageWrite:
    return "StorageWrite";
  case RenderGraphTextureAccess::ColorAttachment:
    return "ColorAttachment";
  case RenderGraphTextureAccess::DepthRead:
    return "DepthRead";
  case RenderGraphTextureAccess::DepthWrite:
    return "DepthWrite";
  case RenderGraphTextureAccess::TransferSource:
    return "TransferSource";
  case RenderGraphTextureAccess::TransferDestination:
    return "TransferDestination";
  case RenderGraphTextureAccess::Present:
    return "Present";
  }
  return "Unknown";
}

const char *ToString(RenderGraphBufferAccess access) {
  switch (access) {
  case RenderGraphBufferAccess::UniformRead:
    return "UniformRead";
  case RenderGraphBufferAccess::StorageRead:
    return "StorageRead";
  case RenderGraphBufferAccess::StorageWrite:
    return "StorageWrite";
  case RenderGraphBufferAccess::VertexRead:
    return "VertexRead";
  case RenderGraphBufferAccess::IndexRead:
    return "IndexRead";
  case RenderGraphBufferAccess::IndirectRead:
    return "IndirectRead";
  case RenderGraphBufferAccess::TransferSource:
    return "TransferSource";
  case RenderGraphBufferAccess::TransferDestination:
    return "TransferDestination";
  }
  return "Unknown";
}

const char *ToString(RenderGraphResourceState state) {
  switch (state) {
  case RenderGraphResourceState::Unknown:
    return "Unknown";
  case RenderGraphResourceState::SampledTextureRead:
    return "SampledTextureRead";
  case RenderGraphResourceState::StorageTextureRead:
    return "StorageTextureRead";
  case RenderGraphResourceState::StorageTextureWrite:
    return "StorageTextureWrite";
  case RenderGraphResourceState::ColorAttachment:
    return "ColorAttachment";
  case RenderGraphResourceState::DepthRead:
    return "DepthRead";
  case RenderGraphResourceState::DepthWrite:
    return "DepthWrite";
  case RenderGraphResourceState::TransferTextureSource:
    return "TransferTextureSource";
  case RenderGraphResourceState::TransferTextureDestination:
    return "TransferTextureDestination";
  case RenderGraphResourceState::Present:
    return "Present";
  case RenderGraphResourceState::UniformBufferRead:
    return "UniformBufferRead";
  case RenderGraphResourceState::StorageBufferRead:
    return "StorageBufferRead";
  case RenderGraphResourceState::StorageBufferWrite:
    return "StorageBufferWrite";
  case RenderGraphResourceState::VertexBufferRead:
    return "VertexBufferRead";
  case RenderGraphResourceState::IndexBufferRead:
    return "IndexBufferRead";
  case RenderGraphResourceState::IndirectBufferRead:
    return "IndirectBufferRead";
  case RenderGraphResourceState::TransferBufferSource:
    return "TransferBufferSource";
  case RenderGraphResourceState::TransferBufferDestination:
    return "TransferBufferDestination";
  }
  return "Unknown";
}

const char *ToString(RenderGraphLoadOp op) {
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

const char *ToString(RenderGraphStoreOp op) {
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

const char *ToString(RenderGraphResourceType type) {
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

const char *ToString(RenderGraphDiagnosticSeverity severity) {
  switch (severity) {
  case RenderGraphDiagnosticSeverity::Warning:
    return "Warning";
  case RenderGraphDiagnosticSeverity::Error:
    return "Error";
  }
  return "Unknown";
}

const char *ToString(RenderGraphDiagnosticCode code) {
  switch (code) {
  case RenderGraphDiagnosticCode::InvalidTransientTexture:
    return "InvalidTransientTexture";
  case RenderGraphDiagnosticCode::InvalidTransientBuffer:
    return "InvalidTransientBuffer";
  case RenderGraphDiagnosticCode::InvalidTextureDescription:
    return "InvalidTextureDescription";
  case RenderGraphDiagnosticCode::InvalidBufferDescription:
    return "InvalidBufferDescription";
  case RenderGraphDiagnosticCode::TransientReadBeforeWrite:
    return "TransientReadBeforeWrite";
  case RenderGraphDiagnosticCode::InvalidAttachmentLoad:
    return "InvalidAttachmentLoad";
  case RenderGraphDiagnosticCode::InvalidAttachmentFormat:
    return "InvalidAttachmentFormat";
  case RenderGraphDiagnosticCode::InvalidTextureUsage:
    return "InvalidTextureUsage";
  case RenderGraphDiagnosticCode::InvalidSubresourceRange:
    return "InvalidSubresourceRange";
  case RenderGraphDiagnosticCode::InvalidImportState:
    return "InvalidImportState";
  case RenderGraphDiagnosticCode::InvalidExport:
    return "InvalidExport";
  case RenderGraphDiagnosticCode::StaleResourceVersion:
    return "StaleResourceVersion";
  case RenderGraphDiagnosticCode::ConflictingPassAccess:
    return "ConflictingPassAccess";
  }
  return "Unknown";
}

std::string ResourceName(const RenderGraphResource &resource) {
  std::ostringstream out;
  switch (resource.type) {
  case RenderGraphResourceType::Texture:
    out << "Texture(" << resource.texture << ")";
    break;
  case RenderGraphResourceType::TransientTexture:
    out << "TransientTexture(" << resource.transient_texture.id << ":v"
        << resource.transient_texture.version << ")";
    break;
  case RenderGraphResourceType::Buffer:
    out << "Buffer(" << resource.buffer << ")";
    break;
  case RenderGraphResourceType::TransientBuffer:
    out << "TransientBuffer(" << resource.transient_buffer.id << ":v"
        << resource.transient_buffer.version << ")";
    break;
  case RenderGraphResourceType::Backbuffer:
    out << "Backbuffer";
    break;
  }
  return out.str();
}

bool TextureDescCompatible(const RenderTextureDesc &a,
                           const RenderTextureDesc &b) {
  return a.width == b.width && a.height == b.height &&
         a.mip_levels == b.mip_levels && a.array_layers == b.array_layers &&
         a.format == b.format && a.sampled == b.sampled &&
         a.filter == b.filter && a.address_mode == b.address_mode &&
         a.optimized_clear_value == b.optimized_clear_value;
}

bool BufferDescCompatible(const RenderGraphBufferDesc &a,
                          const RenderGraphBufferDesc &b) {
  return a.size == b.size && a.usage == b.usage &&
         a.structure_stride == b.structure_stride &&
         a.memory_class == b.memory_class;
}

const RenderTextureDesc *FindTransientTextureDesc(
    const std::vector<RenderGraphTransientTexture> &textures,
    RenderGraphTextureHandle handle) {
  for (const RenderGraphTransientTexture &texture : textures) {
    if (texture.handle.id == handle.id) {
      return &texture.desc;
    }
  }
  return nullptr;
}

const RenderGraphBufferDesc *
FindTransientBufferDesc(const std::vector<RenderGraphTransientBuffer> &buffers,
                        RenderGraphBufferHandle handle) {
  for (const RenderGraphTransientBuffer &buffer : buffers) {
    if (buffer.handle.id == handle.id) {
      return &buffer.desc;
    }
  }
  return nullptr;
}

bool CanAppendToAllocation(const RenderGraphTransientAllocation &allocation,
                           const RenderGraphResourceLifetime &lifetime) {
  return allocation.last_use_order < lifetime.first_use_order;
}

const RenderGraphTransientResourceAllocation *
FindResourceAllocation(const RenderGraphCompiledAliasingPlan &plan,
                       const RenderGraphResource &resource,
                       uint32_t allocation_index) {
  for (const RenderGraphTransientResourceAllocation &allocation :
       plan.resource_allocations) {
    if (allocation.resource == resource &&
        allocation.allocation_index == allocation_index) {
      return &allocation;
    }
  }
  return nullptr;
}

bool BuildRuntimeTransientResources(
    const RenderGraphCompileResult &compiled, const RenderGraphContext &context,
    std::vector<RenderGraphRuntimeTexture> *out_textures,
    std::vector<RenderGraphRuntimeBuffer> *out_buffers) {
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

  for (const RenderGraphTransientAllocation &allocation :
       compiled.aliasing_plan.allocations) {
    if (allocation.resource_type == RenderGraphResourceType::TransientTexture) {
      if (!context.allocate_transient_texture) {
        continue;
      }
      const TextureHandle texture = context.allocate_transient_texture(
          allocation.texture_desc, allocation.allocation_index);
      if (texture == INVALID_TEXTURE) {
        release_created();
        return false;
      }
      created_textures.push_back(texture);
      for (const RenderGraphResource &resource : allocation.resources) {
        if (resource.type != RenderGraphResourceType::TransientTexture) {
          continue;
        }
        const RenderGraphTransientResourceAllocation *resource_allocation =
            FindResourceAllocation(compiled.aliasing_plan, resource,
                                   allocation.allocation_index);
        out_textures->push_back({
            .handle = resource.transient_texture,
            .resource = resource,
            .texture = texture,
            .allocation_index = allocation.allocation_index,
            .aliases_existing_allocation =
                resource_allocation &&
                resource_allocation->aliases_existing_allocation,
        });
      }
    } else if (allocation.resource_type ==
               RenderGraphResourceType::TransientBuffer) {
      if (!context.allocate_transient_buffer) {
        continue;
      }
      const BufferHandle buffer = context.allocate_transient_buffer(
          allocation.buffer_desc, allocation.allocation_index);
      if (buffer == INVALID_BUFFER) {
        release_created();
        return false;
      }
      created_buffers.push_back(buffer);
      for (const RenderGraphResource &resource : allocation.resources) {
        if (resource.type != RenderGraphResourceType::TransientBuffer) {
          continue;
        }
        const RenderGraphTransientResourceAllocation *resource_allocation =
            FindResourceAllocation(compiled.aliasing_plan, resource,
                                   allocation.allocation_index);
        out_buffers->push_back({
            .handle = resource.transient_buffer,
            .resource = resource,
            .buffer = buffer,
            .allocation_index = allocation.allocation_index,
            .aliases_existing_allocation =
                resource_allocation &&
                resource_allocation->aliases_existing_allocation,
        });
      }
    }
  }

  return true;
}

RenderGraphResource
ResolveRuntimeResource(const RenderGraphContext &context,
                       const RenderGraphResource &resource) {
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

RenderGraphBarrierBatch
ResolveRuntimeBarrierBatch(const RenderGraphContext &context,
                           const RenderGraphBarrierBatch &batch) {
  RenderGraphBarrierBatch resolved = batch;
  for (RenderGraphResourceBarrier &barrier : resolved.barriers) {
    barrier.resource = ResolveRuntimeResource(context, barrier.resource);
  }
  return resolved;
}

} // namespace

namespace {

void AppendCompiledPassSummary(std::ostringstream &out,
                               const RenderGraphCompileResult &result) {
  out << "diagnostics (" << result.diagnostics.size() << "):\n";
  for (const RenderGraphDiagnostic &diagnostic : result.diagnostics) {
    out << "  severity=" << ToString(diagnostic.severity)
        << " code=" << ToString(diagnostic.code);
    if (diagnostic.pass_index != UINT32_MAX) {
      out << " pass=" << diagnostic.pass_index;
    }
    out << " resource=" << ResourceName(diagnostic.resource) << " message=\""
        << diagnostic.message << "\"\n";
  }

  out << "passes (" << result.passes.size() << "):\n";
  for (const RenderGraphCompiledPass &pass : result.passes) {
    out << "  [" << pass.pass_index << "] name=\"" << pass.name
        << "\" profiling_label=\"" << pass.profiling_label << "\"\n";
  }

  out << "culled_passes (" << result.culled_passes.size() << "):\n";
  for (const RenderGraphCompiledPass &pass : result.culled_passes) {
    out << "  [" << pass.pass_index << "] name=\"" << pass.name
        << "\" profiling_label=\"" << pass.profiling_label << "\"\n";
  }
}

void AppendCompiledResources(std::ostringstream &out,
                             const RenderGraphCompileResult &result) {
  out << "transient_textures (" << result.transient_textures.size() << "):\n";
  for (const RenderGraphTransientTexture &texture :
       result.transient_textures) {
    out << "  " << ResourceName(texture.resource)
        << " size=" << texture.desc.width << "x" << texture.desc.height
        << " format=" << static_cast<uint32_t>(texture.desc.format)
        << " sampled=" << BoolString(texture.desc.sampled) << "\n";
  }

  out << "imported_textures (" << result.imported_textures.size() << "):\n";
  for (const RenderGraphImportedTexture &texture :
       result.imported_textures) {
    out << "  " << ResourceName(texture.resource)
        << " has_desc=" << BoolString(texture.has_desc);
    if (texture.has_desc) {
      out << " size=" << texture.desc.width << "x" << texture.desc.height
          << " format=" << static_cast<uint32_t>(texture.desc.format)
          << " sampled=" << BoolString(texture.desc.sampled);
    }
    if (texture.has_state_contract) {
      out << " initial=" << ToString(texture.initial_state)
          << " final=" << ToString(texture.final_state);
    }
    out << "\n";
  }

  out << "transient_buffers (" << result.transient_buffers.size() << "):\n";
  for (const RenderGraphTransientBuffer &buffer : result.transient_buffers) {
    out << "  " << ResourceName(buffer.resource) << " size=" << buffer.desc.size
        << " usage=" << static_cast<uint32_t>(buffer.desc.usage) << "\n";
  }

  out << "imported_buffers (" << result.imported_buffers.size() << "):\n";
  for (const RenderGraphImportedBuffer &buffer : result.imported_buffers) {
    out << "  " << ResourceName(buffer.resource)
        << " has_desc=" << BoolString(buffer.has_desc);
    if (buffer.has_desc) {
      out << " size=" << buffer.desc.size
          << " usage=" << static_cast<uint32_t>(buffer.desc.usage);
    }
    if (buffer.has_state_contract) {
      out << " initial=" << ToString(buffer.initial_state)
          << " final=" << ToString(buffer.final_state);
    }
    out << "\n";
  }
}

void AppendCompiledLifetimesAndBarriers(
    std::ostringstream &out, const RenderGraphCompileResult &result) {
  out << "resource_lifetimes (" << result.resource_lifetimes.size() << "):\n";
  for (const RenderGraphResourceLifetime &lifetime :
       result.resource_lifetimes) {
    out << "  " << ResourceName(lifetime.resource)
        << " first=" << lifetime.first_use_order
        << " last=" << lifetime.last_use_order
        << " reads=" << lifetime.read_count
        << " writes=" << lifetime.write_count
        << " initial=" << ToString(lifetime.initial_state)
        << " final=" << ToString(lifetime.final_state)
        << " first_use=" << ToString(lifetime.first_use_state)
        << " last_use=" << ToString(lifetime.last_use_state) << "\n";
  }

  out << "resource_transitions (" << result.resource_transitions.size()
      << "):\n";
  for (const RenderGraphResourceTransition &transition :
       result.resource_transitions) {
    out << "  " << ResourceName(transition.resource) << " "
        << transition.from_order << "->" << transition.to_order;
    if (transition.resource.type == RenderGraphResourceType::Buffer ||
        transition.resource.type == RenderGraphResourceType::TransientBuffer) {
      out << " " << ToString(transition.before_buffer_access) << "->"
          << ToString(transition.after_buffer_access);
    } else {
      out << " " << ToString(transition.before_access) << "->"
          << ToString(transition.after_access);
    }
    out << "\n";
  }

  out << "resource_barriers (" << result.resource_barriers.size() << "):\n";
  for (const RenderGraphResourceBarrier &barrier :
       result.resource_barriers) {
    out << "  " << ResourceName(barrier.resource) << " " << barrier.from_order
        << "->" << barrier.to_order << " " << ToString(barrier.before_state)
        << "->" << ToString(barrier.after_state) << "\n";
  }
}

void AppendCompiledBarrierPlan(std::ostringstream &out,
                               const RenderGraphCompileResult &result) {
  const RenderGraphCompiledBarrierPlan &barrier_plan = result.barrier_plan;
  out << "barrier_plan resources (" << barrier_plan.resource_states.size()
      << "):\n";
  for (const RenderGraphResourceStateRange &state :
       barrier_plan.resource_states) {
    out << "  " << ResourceName(state.resource)
        << " first=" << state.first_use_order
        << " last=" << state.last_use_order
        << " initial=" << ToString(state.initial_state)
        << " final=" << ToString(state.final_state) << "\n";
  }

  out << "barrier_plan entry_barriers (" << barrier_plan.entry_barriers.size()
      << "):\n";
  for (const RenderGraphResourceBarrier &barrier :
       barrier_plan.entry_barriers) {
    out << "  " << ResourceName(barrier.resource) << " " << barrier.from_order
        << "->" << barrier.to_order << " " << ToString(barrier.before_state)
        << "->" << ToString(barrier.after_state) << "\n";
  }

  out << "barrier_plan barriers (" << barrier_plan.pass_barriers.size()
      << "):\n";
  for (const RenderGraphResourceBarrier &barrier :
       barrier_plan.pass_barriers) {
    out << "  " << ResourceName(barrier.resource) << " " << barrier.from_order
        << "->" << barrier.to_order << " " << ToString(barrier.before_state)
        << "->" << ToString(barrier.after_state) << "\n";
  }

  out << "barrier_plan exit_barriers (" << barrier_plan.exit_barriers.size()
      << "):\n";
  for (const RenderGraphResourceBarrier &barrier :
       barrier_plan.exit_barriers) {
    out << "  " << ResourceName(barrier.resource) << " " << barrier.from_order
        << "->" << barrier.to_order << " " << ToString(barrier.before_state)
        << "->" << ToString(barrier.after_state) << "\n";
  }

  out << "barrier_plan batches (" << barrier_plan.pass_barrier_batches.size()
      << "):\n";
  for (const RenderGraphBarrierBatch &batch :
       barrier_plan.pass_barrier_batches) {
    out << "  before_order=" << batch.before_pass_order
        << " before_pass=" << batch.before_pass_index << " name=\""
        << batch.before_pass_name << "\""
        << " barriers=" << batch.barriers.size() << "\n";
    for (const RenderGraphResourceBarrier &barrier : batch.barriers) {
      out << "    " << ResourceName(barrier.resource) << " "
          << barrier.from_order << "->" << barrier.to_order << " "
          << ToString(barrier.before_state) << "->"
          << ToString(barrier.after_state) << "\n";
    }
  }
}

void AppendCompiledAliasing(std::ostringstream &out,
                            const RenderGraphCompileResult &result) {
  const RenderGraphCompiledAliasingPlan &aliasing_plan = result.aliasing_plan;
  out << "aliasing_plan allocations (" << aliasing_plan.allocations.size()
      << "):\n";
  for (const RenderGraphTransientAllocation &allocation :
       aliasing_plan.allocations) {
    out << "  [" << allocation.allocation_index << "]"
        << " type=" << ToString(allocation.resource_type)
        << " first=" << allocation.first_use_order
        << " last=" << allocation.last_use_order
        << " resources=" << allocation.resources.size();
    if (allocation.resource_type == RenderGraphResourceType::TransientTexture) {
      out << " size=" << allocation.texture_desc.width << "x"
          << allocation.texture_desc.height
          << " format=" << static_cast<uint32_t>(allocation.texture_desc.format)
          << " sampled=" << BoolString(allocation.texture_desc.sampled);
    } else if (allocation.resource_type ==
               RenderGraphResourceType::TransientBuffer) {
      out << " size=" << allocation.buffer_desc.size
          << " usage=" << static_cast<uint32_t>(allocation.buffer_desc.usage);
    }
    out << "\n";
    for (const RenderGraphResource &resource : allocation.resources) {
      out << "    " << ResourceName(resource) << "\n";
    }
  }

  out << "aliasing_plan resource_allocations ("
      << aliasing_plan.resource_allocations.size() << "):\n";
  for (const RenderGraphTransientResourceAllocation &allocation :
       aliasing_plan.resource_allocations) {
    out << "  " << ResourceName(allocation.resource)
        << " allocation=" << allocation.allocation_index
        << " first=" << allocation.first_use_order
        << " last=" << allocation.last_use_order
        << " aliases=" << BoolString(allocation.aliases_existing_allocation)
        << "\n";
  }
}

void AppendCompiledAttachmentUses(std::ostringstream &out,
                                  const RenderGraphCompileResult &result) {
  out << "attachment_uses (" << result.attachment_uses.size() << "):\n";
  for (const RenderGraphAttachmentUse &use : result.attachment_uses) {
    out << "  " << ResourceName(use.resource)
        << " pass_order=" << use.pass_order << " pass_index=" << use.pass_index
        << " access=" << ToString(use.access)
        << " load=" << ToString(use.ops.load_op)
        << " store=" << ToString(use.ops.store_op);
    if (use.ops.load_op == RenderGraphLoadOp::Clear) {
      out << " clear_color=(" << use.ops.clear_value.color[0] << ","
          << use.ops.clear_value.color[1] << "," << use.ops.clear_value.color[2]
          << "," << use.ops.clear_value.color[3] << ")"
          << " clear_depth=" << use.ops.clear_value.depth
          << " clear_stencil=" << use.ops.clear_value.stencil;
    }
    out << "\n";
  }
}

} // namespace

std::string RenderGraphCompileResult::DebugDump() const {
  std::ostringstream out;
  out << "RenderGraphCompileResult valid=" << BoolString(valid) << "\n";
  AppendCompiledPassSummary(out, *this);
  AppendCompiledResources(out, *this);
  AppendCompiledLifetimesAndBarriers(out, *this);
  AppendCompiledBarrierPlan(out, *this);
  AppendCompiledAliasing(out, *this);
  AppendCompiledAttachmentUses(out, *this);
  return out.str();
}


RenderGraphAttachmentOps
RenderGraphContext::GetAttachmentOps(RenderGraphResource resource,
                                     RenderGraphTextureAccess access,
                                     RenderGraphAttachmentOps fallback) const {
  if (!compile_result) {
    return fallback;
  }
  for (const RenderGraphAttachmentUse &use : compile_result->attachment_uses) {
    if (use.pass_order == pass_order && use.pass_index == pass_index &&
        use.resource == resource && use.access == access) {
      return use.ops;
    }
  }
  return fallback;
}

TextureHandle
RenderGraphContext::ResolveTexture(RenderGraphTextureHandle texture,
                                   TextureHandle fallback) const {
  if (!texture.IsValid() || !runtime_textures) {
    return fallback;
  }
  for (const RenderGraphRuntimeTexture &runtime_texture : *runtime_textures) {
    if (runtime_texture.handle == texture) {
      return runtime_texture.texture;
    }
  }
  return fallback;
}

TextureHandle RenderGraphContext::ResolveTexture(RenderGraphTextureView view,
                                                 TextureHandle fallback) const {
  if (view.imported_texture != INVALID_TEXTURE) {
    return view.imported_texture;
  }
  return ResolveTexture(view.texture, fallback);
}

BufferHandle RenderGraphContext::ResolveBuffer(RenderGraphBufferHandle buffer,
                                               BufferHandle fallback) const {
  if (!buffer.IsValid() || !runtime_buffers) {
    return fallback;
  }
  for (const RenderGraphRuntimeBuffer &runtime_buffer : *runtime_buffers) {
    if (runtime_buffer.handle == buffer) {
      return runtime_buffer.buffer;
    }
  }
  return fallback;
}

BufferHandle RenderGraphContext::ResolveBuffer(RenderGraphBufferView view,
                                               BufferHandle fallback) const {
  if (view.imported_buffer != INVALID_BUFFER) {
    return view.imported_buffer;
  }
  return ResolveBuffer(view.buffer, fallback);
}

void RenderGraphPassBuilder::SetProfilingLabel(std::string label) {
  profiling_label_ = std::move(label);
}

void RenderGraphPassBuilder::SetSideEffect() { side_effect_ = SideEffect::Required; }
void RenderGraphPassBuilder::SetOptionalSideEffect() {
  if (side_effect_ == SideEffect::None)
    side_effect_ = SideEffect::Optional;
}

void RenderGraphPassBuilder::ReadSampledTexture(
    TextureHandle texture, RenderGraphTextureSubresourceRange range) {
  if (texture != INVALID_TEXTURE) {
    uses_.push_back({
        .resource = RenderGraphResource::Texture(texture),
        .access = RenderGraphTextureAccess::SampledRead,
        .texture_range = range,
    });
  }
}

RenderGraphTextureView RenderGraphPassBuilder::ReadSampledTexture(
    RenderGraphTextureHandle texture,
    RenderGraphTextureSubresourceRange range) {
  if (texture.IsValid()) {
    uses_.push_back({
        .resource = RenderGraphResource::TransientTexture(texture),
        .access = RenderGraphTextureAccess::SampledRead,
        .texture_range = range,
    });
  }
  return {
      .texture = texture,
      .range = range,
      .access = RenderGraphTextureAccess::SampledRead,
  };
}

RenderGraphTextureView
RenderGraphPassBuilder::ReadSampledTexture(RenderGraphTextureView texture) {
  if (texture.IsImported()) {
    ReadSampledTexture(texture.imported_texture, texture.range);
    texture.access = RenderGraphTextureAccess::SampledRead;
    return texture;
  }
  return ReadSampledTexture(texture.texture, texture.range);
}

RenderGraphTextureView RenderGraphPassBuilder::ReadDepthAttachment(RenderGraphTextureView texture) {
  if (texture.IsValid()) {
    uses_.push_back({
      .resource = texture.IsImported() ? RenderGraphResource::Texture(texture.imported_texture)
                                      : RenderGraphResource::TransientTexture(texture.texture),
      .access = RenderGraphTextureAccess::DepthRead,
      .attachment_ops = RenderGraphAttachmentOps::LoadStore(),
      .texture_range = texture.range,
    });
  }
  texture.access = RenderGraphTextureAccess::DepthRead;
  return texture;
}

void RenderGraphPassBuilder::ReadStorageBuffer(BufferHandle buffer,
                                               RenderGraphBufferRange range) {
  if (buffer != INVALID_BUFFER) {
    uses_.push_back({
        .resource = RenderGraphResource::Buffer(buffer),
        .buffer_access = RenderGraphBufferAccess::StorageRead,
        .buffer = true,
        .buffer_range = range,
    });
  }
}

RenderGraphBufferView
RenderGraphPassBuilder::ReadStorageBuffer(RenderGraphBufferHandle buffer,
                                          RenderGraphBufferRange range) {
  if (buffer.IsValid()) {
    uses_.push_back({
        .resource = RenderGraphResource::TransientBuffer(buffer),
        .buffer_access = RenderGraphBufferAccess::StorageRead,
        .buffer = true,
        .buffer_range = range,
    });
  }
  return {
      .buffer = buffer,
      .range = range,
      .access = RenderGraphBufferAccess::StorageRead,
  };
}

RenderGraphBufferView
RenderGraphPassBuilder::ReadStorageBuffer(RenderGraphBufferView buffer) {
  if (buffer.IsImported()) {
    ReadStorageBuffer(buffer.imported_buffer, buffer.range);
    buffer.access = RenderGraphBufferAccess::StorageRead;
    return buffer;
  }
  return ReadStorageBuffer(buffer.buffer, buffer.range);
}

void RenderGraphPassBuilder::WriteStorageBuffer(BufferHandle buffer,
                                                RenderGraphBufferRange range) {
  if (buffer != INVALID_BUFFER) {
    uses_.push_back({
        .resource = RenderGraphResource::Buffer(buffer),
        .buffer_access = RenderGraphBufferAccess::StorageWrite,
        .buffer = true,
        .buffer_range = range,
    });
  }
}

RenderGraphBufferView
RenderGraphPassBuilder::WriteStorageBuffer(RenderGraphBufferView buffer) {
  if (buffer.IsImported()) {
    WriteStorageBuffer(buffer.imported_buffer, buffer.range);
    buffer.access = RenderGraphBufferAccess::StorageWrite;
    return buffer;
  }
  return WriteStorageBuffer(buffer.buffer, buffer.range);
}

RenderGraphBufferView
RenderGraphPassBuilder::WriteStorageBuffer(RenderGraphBufferHandle buffer,
                                           RenderGraphBufferRange range) {
  const RenderGraphBufferHandle output =
      write_buffer_version_ ? write_buffer_version_(buffer) : buffer;
  if (buffer.IsValid() && !output.IsValid()) {
    diagnostics_.push_back({
        .severity = RenderGraphDiagnosticSeverity::Error,
        .code = RenderGraphDiagnosticCode::StaleResourceVersion,
        .resource = RenderGraphResource::TransientBuffer(buffer),
        .message = "Transient buffer writes must consume the latest version",
    });
  }
  if (output.IsValid()) {
    uses_.push_back({
        .resource = RenderGraphResource::TransientBuffer(output),
        .buffer_access = RenderGraphBufferAccess::StorageWrite,
        .buffer = true,
        .buffer_range = range,
    });
  }
  return {
      .buffer = output,
      .range = range,
      .access = RenderGraphBufferAccess::StorageWrite,
  };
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

RenderGraphTextureView
RenderGraphPassBuilder::WriteColor(RenderGraphTextureView texture,
                                   RenderGraphAttachmentOps ops) {
  if (texture.IsImported()) {
    WriteColor(texture.imported_texture, ops);
    texture.access = RenderGraphTextureAccess::ColorAttachment;
    return texture;
  }
  return WriteColor(texture.texture, ops);
}

RenderGraphTextureView
RenderGraphPassBuilder::WriteColor(RenderGraphTextureHandle texture,
                                   RenderGraphAttachmentOps ops) {
  const RenderGraphTextureHandle output =
      write_texture_version_ ? write_texture_version_(texture) : texture;
  if (texture.IsValid() && !output.IsValid()) {
    diagnostics_.push_back({
        .severity = RenderGraphDiagnosticSeverity::Error,
        .code = RenderGraphDiagnosticCode::StaleResourceVersion,
        .resource = RenderGraphResource::TransientTexture(texture),
        .message = "Transient texture writes must consume the latest version",
    });
  }
  if (output.IsValid()) {
    uses_.push_back({
        .resource = RenderGraphResource::TransientTexture(output),
        .access = RenderGraphTextureAccess::ColorAttachment,
        .attachment_ops = ops,
    });
  }
  return {
      .texture = output,
      .range = {},
      .access = RenderGraphTextureAccess::ColorAttachment,
  };
}

void RenderGraphPassBuilder::WriteDepth(TextureHandle texture,
                                        RenderGraphAttachmentOps ops) {
  if (texture != INVALID_TEXTURE) {
    uses_.push_back({
        .resource = RenderGraphResource::Texture(texture),
        .access = RenderGraphTextureAccess::DepthWrite,
        .attachment_ops = ops,
        .texture_range = {.aspect = RenderGraphTextureAspect::Depth},
    });
  }
}

RenderGraphTextureView
RenderGraphPassBuilder::WriteDepth(RenderGraphTextureView texture,
                                   RenderGraphAttachmentOps ops) {
  if (texture.IsImported()) {
    WriteDepth(texture.imported_texture, ops);
    texture.access = RenderGraphTextureAccess::DepthWrite;
    return texture;
  }
  return WriteDepth(texture.texture, ops);
}

RenderGraphTextureView
RenderGraphPassBuilder::WriteDepth(RenderGraphTextureHandle texture,
                                   RenderGraphAttachmentOps ops) {
  const RenderGraphTextureHandle output =
      write_texture_version_ ? write_texture_version_(texture) : texture;
  if (output.IsValid()) {
    uses_.push_back({
        .resource = RenderGraphResource::TransientTexture(output),
        .access = RenderGraphTextureAccess::DepthWrite,
        .attachment_ops = ops,
        .texture_range = {.aspect = RenderGraphTextureAspect::Depth},
    });
  }
  return {
      .texture = output,
      .range = {.aspect = RenderGraphTextureAspect::Depth},
      .access = RenderGraphTextureAccess::DepthWrite,
  };
}

void RenderGraphPassBuilder::WriteBackbuffer(RenderGraphAttachmentOps ops) {
  uses_.push_back({
      .resource = RenderGraphResource::Backbuffer(),
      .access = RenderGraphTextureAccess::ColorAttachment,
      .attachment_ops = ops,
  });
}

RenderGraphTextureHandle RenderGraph::CreateTexture(RenderTextureDesc desc) {
  if (next_transient_texture_id_ > 0x3FFFFFFFu) {
    LOG_ERROR("RenderGraph transient texture handle space exhausted");
    return {};
  }

  RenderGraphTextureHandle handle{next_transient_texture_id_++};
  texture_versions_[handle.id] = 0;
  transient_textures_.push_back({
      .handle = handle,
      .resource = RenderGraphResource::TransientTexture(handle),
      .desc = desc,
  });
  return handle;
}

RenderGraphBufferHandle RenderGraph::CreateBuffer(RenderGraphBufferDesc desc) {
  if (next_transient_buffer_id_ > 0x1FFFFFFFu) {
    LOG_ERROR("RenderGraph transient buffer handle space exhausted");
    return {};
  }

  RenderGraphBufferHandle handle{next_transient_buffer_id_++};
  buffer_versions_[handle.id] = 0;
  transient_buffers_.push_back({
      .handle = handle,
      .resource = RenderGraphResource::TransientBuffer(handle),
      .desc = desc,
  });
  return handle;
}

RenderGraphTextureView
RenderGraph::ImportTexture(TextureHandle texture,
                           RenderGraphTextureImportDesc desc) {
  if (texture == INVALID_TEXTURE) {
    return {};
  }

  for (RenderGraphImportedTexture &imported : imported_textures_) {
    if (imported.texture == texture) {
      imported.desc = desc.texture;
      imported.has_desc = true;
      imported.initial_state = desc.initial_state;
      imported.final_state = desc.final_state;
      imported.has_state_contract = true;
      return {.imported_texture = texture};
    }
  }

  imported_textures_.push_back({
      .texture = texture,
      .resource = RenderGraphResource::Texture(texture),
      .desc = desc.texture,
      .has_desc = true,
      .initial_state = desc.initial_state,
      .final_state = desc.final_state,
      .has_state_contract = true,
  });
  return {.imported_texture = texture};
}

RenderGraphBufferView
RenderGraph::ImportBuffer(BufferHandle buffer,
                          RenderGraphBufferImportDesc desc) {
  if (buffer == INVALID_BUFFER) {
    return {};
  }

  for (RenderGraphImportedBuffer &imported : imported_buffers_) {
    if (imported.buffer == buffer) {
      imported.desc = desc.buffer;
      imported.has_desc = true;
      imported.initial_state = desc.initial_state;
      imported.final_state = desc.final_state;
      imported.has_state_contract = true;
      return {.imported_buffer = buffer};
    }
  }

  imported_buffers_.push_back({
      .buffer = buffer,
      .resource = RenderGraphResource::Buffer(buffer),
      .desc = desc.buffer,
      .has_desc = true,
      .initial_state = desc.initial_state,
      .final_state = desc.final_state,
      .has_state_contract = true,
  });
  return {.imported_buffer = buffer};
}

void RenderGraph::ExportTexture(RenderGraphTextureHandle texture) {
  if (texture.IsValid()) {
    const RenderGraphResource resource =
        RenderGraphResource::TransientTexture(texture);
    exported_resources_.insert_or_assign(ResourceKey(resource), resource);
  }
}

void RenderGraph::ExportTexture(RenderGraphTextureView texture) {
  ExportTexture(texture.texture);
}

void RenderGraph::ExportBuffer(RenderGraphBufferHandle buffer) {
  if (buffer.IsValid()) {
    const RenderGraphResource resource =
        RenderGraphResource::TransientBuffer(buffer);
    exported_resources_.insert_or_assign(ResourceKey(resource), resource);
  }
}

void RenderGraph::ConfigureBuilder(RenderGraphPassBuilder *builder) {
  if (!builder) {
    return;
  }
  builder->write_texture_version_ = [this](RenderGraphTextureHandle texture) {
    return NextTextureVersion(texture);
  };
  builder->write_buffer_version_ = [this](RenderGraphBufferHandle buffer) {
    return NextBufferVersion(buffer);
  };
}

void RenderGraph::AddBuiltPass(std::string name, RenderGraphPassBuilder builder,
                               ExecuteFunction execute) {
  const uint32_t pass_index = static_cast<uint32_t>(passes_.size());
  for (RenderGraphDiagnostic &diagnostic : builder.diagnostics_) {
    diagnostic.pass_index = pass_index;
    build_diagnostics_.push_back(std::move(diagnostic));
  }
  std::string profiling_label = builder.profiling_label_.empty()
                                    ? name
                                    : std::move(builder.profiling_label_);
  passes_.push_back({
      .name = std::move(name),
      .profiling_label = std::move(profiling_label),
      .uses = std::move(builder.uses_),
      .execute = std::move(execute),
      .side_effect = builder.side_effect_,
  });
}

RenderGraphTextureHandle
RenderGraph::NextTextureVersion(RenderGraphTextureHandle texture) {
  const auto version = texture_versions_.find(texture.id);
  if (!texture.IsValid() || version == texture_versions_.end() ||
      version->second != texture.version || version->second == UINT32_MAX) {
    return {};
  }
  ++version->second;
  return {.id = texture.id, .version = version->second};
}

RenderGraphBufferHandle
RenderGraph::NextBufferVersion(RenderGraphBufferHandle buffer) {
  const auto version = buffer_versions_.find(buffer.id);
  if (!buffer.IsValid() || version == buffer_versions_.end() ||
      version->second != buffer.version || version->second == UINT32_MAX) {
    return {};
  }
  ++version->second;
  return {.id = buffer.id, .version = version->second};
}

RenderGraph::DependencyEdges RenderGraph::BuildDependencies() const {
  const uint32_t pass_count = static_cast<uint32_t>(passes_.size());
  DependencyEdges edges(pass_count);
  std::unordered_map<uint64_t, uint32_t> last_writer;
  std::unordered_map<uint64_t, std::vector<uint32_t>> readers;

  auto add_edge = [&](uint32_t from, uint32_t to) {
    if (from != to) {
      edges[from].insert(to);
    }
  };

  for (uint32_t pass_index = 0; pass_index < pass_count; ++pass_index) {
    for (const auto &use : passes_[pass_index].uses) {
      const uint64_t key = ResourceKey(use.resource);
      const bool use_writes =
          use.buffer ? IsWrite(use.buffer_access) : IsWrite(use.access);
      const auto writer = last_writer.find(key);
      if (writer != last_writer.end()) {
        add_edge(writer->second, pass_index);
      }
      if (use.resource.type == RenderGraphResourceType::TransientTexture &&
          use_writes &&
          use.attachment_ops.load_op == RenderGraphLoadOp::Load &&
          use.resource.transient_texture.version > 0) {
        RenderGraphResource predecessor = use.resource;
        --predecessor.transient_texture.version;
        const auto predecessor_writer =
            last_writer.find(ResourceKey(predecessor));
        if (predecessor_writer != last_writer.end()) {
          add_edge(predecessor_writer->second, pass_index);
        }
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
  return edges;
}

std::vector<bool> RenderGraph::FindLivePasses(const DependencyEdges &edges,
                                              bool include_optional) const {
  const uint32_t pass_count = static_cast<uint32_t>(passes_.size());
  DependencyEdges reverse_edges(pass_count);
  for (uint32_t producer = 0; producer < pass_count; ++producer) {
    for (uint32_t consumer : edges[producer]) {
      reverse_edges[consumer].insert(producer);
    }
  }

  std::vector<bool> live(pass_count, false);
  std::vector<uint32_t> stack;
  for (uint32_t pass_index = 0; pass_index < pass_count; ++pass_index) {
    const auto side_effect = passes_[pass_index].side_effect;
    bool root = side_effect == RenderGraphPassBuilder::SideEffect::Required ||
                (include_optional && side_effect == RenderGraphPassBuilder::SideEffect::Optional);
    for (const RenderGraphPassBuilder::ResourceUse &use :
         passes_[pass_index].uses) {
      const bool writes =
          use.buffer ? IsWrite(use.buffer_access) : IsWrite(use.access);
      if (writes && (use.resource.type == RenderGraphResourceType::Backbuffer ||
                     exported_resources_.contains(ResourceKey(use.resource)))) {
        root = true;
      }
    }
    if (root) {
      live[pass_index] = true;
      stack.push_back(pass_index);
    }
  }
  while (!stack.empty()) {
    const uint32_t consumer = stack.back();
    stack.pop_back();
    for (uint32_t producer : reverse_edges[consumer]) {
      if (!live[producer]) {
        live[producer] = true;
        stack.push_back(producer);
      }
    }
  }
  return live;
}

std::vector<uint32_t>
RenderGraph::CompileOrder(const DependencyEdges &edges,
                          const std::vector<bool> &live_passes) const {
  const uint32_t pass_count = static_cast<uint32_t>(passes_.size());
  std::vector<uint32_t> indegree(pass_count, 0);
  uint32_t live_count = 0;
  for (uint32_t producer = 0; producer < pass_count; ++producer) {
    if (!live_passes[producer]) {
      continue;
    }
    ++live_count;
    for (uint32_t consumer : edges[producer]) {
      if (live_passes[consumer]) {
        ++indegree[consumer];
      }
    }
  }

  std::priority_queue<uint32_t, std::vector<uint32_t>, std::greater<uint32_t>>
      ready;
  for (uint32_t i = 0; i < pass_count; ++i) {
    if (live_passes[i] && indegree[i] == 0) {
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
      if (live_passes[dependent] && --indegree[dependent] == 0) {
        ready.push(dependent);
      }
    }
  }

  if (order.size() != live_count) {
    LOG_ERROR("RenderGraph contains a dependency cycle");
    return {};
  }
  return order;
}

RenderGraphCompileResult
RenderGraphCompiler::Compile(const RenderGraph &graph) const {
  return Compile(graph, true);
}

RenderGraphCompileResult RenderGraphCompiler::Compile(const RenderGraph &graph,
                                                      bool include_optional) const {
  RenderGraphCompileResult result;
  result.diagnostics = graph.build_diagnostics_;
  result.transient_textures = graph.transient_textures_;
  result.transient_buffers = graph.transient_buffers_;
  if (!Validate(graph, &result)) {
    return result;
  }

  const RenderGraph::DependencyEdges dependencies = graph.BuildDependencies();
  const std::vector<bool> live_passes = graph.FindLivePasses(dependencies, include_optional);
  const std::vector<uint32_t> order =
      graph.CompileOrder(dependencies, live_passes);
  const size_t live_count = static_cast<size_t>(
      std::count(live_passes.begin(), live_passes.end(), true));
  if (order.size() != live_count) {
    return result;
  }

  AppendCulledPasses(graph, live_passes, &result);
  result.valid = true;
  BuildResourcePlan(graph, order, &result);
  BuildBarrierPlan(&result);
  BuildAliasingPlan(&result);
  return result;
}

namespace {

struct ResourceValidationState {
  std::unordered_set<uint32_t> declared_transient_textures;
  std::unordered_set<uint32_t> declared_transient_buffers;
  std::unordered_map<uint32_t, RenderTextureDesc> transient_texture_descs;
  std::unordered_map<uint32_t, RenderGraphBufferDesc> transient_buffer_descs;
  std::unordered_map<TextureHandle, RenderTextureDesc> imported_texture_descs;
  std::unordered_map<BufferHandle, RenderGraphBufferDesc> imported_buffer_descs;
  std::unordered_set<uint64_t> initialized_transients;
  std::unordered_map<uint64_t, bool> pass_accesses;
};

void AddValidationError(RenderGraphCompileResult &result,
                        RenderGraphDiagnosticCode code, uint32_t pass_index,
                        RenderGraphResource resource, std::string message) {
  result.diagnostics.push_back({
      .severity = RenderGraphDiagnosticSeverity::Error,
      .code = code,
      .pass_index = pass_index,
      .resource = resource,
      .message = std::move(message),
  });
}

template <typename TransientTextures, typename TransientBuffers,
          typename ImportedTextures, typename ImportedBuffers>
void CollectValidationTables(
    const TransientTextures &transient_textures_,
    const TransientBuffers &transient_buffers_,
    const ImportedTextures &imported_textures_,
    const ImportedBuffers &imported_buffers_,
    RenderGraphCompileResult &result, ResourceValidationState &state) {
  auto &declared_transient_textures = state.declared_transient_textures;
  auto &declared_transient_buffers = state.declared_transient_buffers;
  auto &transient_texture_descs = state.transient_texture_descs;
  auto &transient_buffer_descs = state.transient_buffer_descs;
  auto &imported_texture_descs = state.imported_texture_descs;
  auto &imported_buffer_descs = state.imported_buffer_descs;
  declared_transient_textures.reserve(transient_textures_.size());
  declared_transient_buffers.reserve(transient_buffers_.size());
  transient_texture_descs.reserve(transient_textures_.size());
  transient_buffer_descs.reserve(transient_buffers_.size());
  imported_texture_descs.reserve(imported_textures_.size());
  imported_buffer_descs.reserve(imported_buffers_.size());
  for (const RenderGraphTransientTexture &texture : transient_textures_) {
    declared_transient_textures.insert(texture.handle.id);
    transient_texture_descs.emplace(texture.handle.id, texture.desc);
    if (texture.desc.width == 0 || texture.desc.height == 0 ||
        texture.desc.mip_levels == 0 || texture.desc.array_layers == 0) {
      AddValidationError(result, RenderGraphDiagnosticCode::InvalidTextureDescription,
                UINT32_MAX, texture.resource,
                "Transient texture dimensions must be greater than zero");
    }
  }
  for (const RenderGraphTransientBuffer &buffer : transient_buffers_) {
    declared_transient_buffers.insert(buffer.handle.id);
    transient_buffer_descs.emplace(buffer.handle.id, buffer.desc);
    if (buffer.desc.size == 0) {
      AddValidationError(result, RenderGraphDiagnosticCode::InvalidBufferDescription, UINT32_MAX,
                buffer.resource,
                "Transient buffer size must be greater than zero");
    }
  }
  for (const RenderGraphImportedTexture &texture : imported_textures_) {
    if (texture.has_desc) {
      imported_texture_descs[texture.texture] = texture.desc;
    }
    if (!texture.has_state_contract ||
        texture.initial_state == RenderGraphResourceState::Unknown ||
        texture.final_state == RenderGraphResourceState::Unknown) {
      AddValidationError(result, RenderGraphDiagnosticCode::InvalidImportState, UINT32_MAX,
                texture.resource,
                "Imported textures require known initial and final states");
    }
  }
  for (const RenderGraphImportedBuffer &buffer : imported_buffers_) {
    if (buffer.has_desc) {
      imported_buffer_descs[buffer.buffer] = buffer.desc;
    }
    if (!buffer.has_state_contract ||
        buffer.initial_state == RenderGraphResourceState::Unknown ||
        buffer.final_state == RenderGraphResourceState::Unknown) {
      AddValidationError(result, RenderGraphDiagnosticCode::InvalidImportState, UINT32_MAX,
                buffer.resource,
                "Imported buffers require known initial and final states");
    }
  }
  state.initialized_transients.reserve(
      transient_textures_.size() + transient_buffers_.size());
}

template <typename Passes>
void ValidatePassUses(const Passes &passes_, RenderGraphCompileResult &result,
                      ResourceValidationState &state) {
  auto &declared_transient_textures = state.declared_transient_textures;
  auto &declared_transient_buffers = state.declared_transient_buffers;
  auto &transient_texture_descs = state.transient_texture_descs;
  auto &transient_buffer_descs = state.transient_buffer_descs;
  auto &imported_texture_descs = state.imported_texture_descs;
  auto &imported_buffer_descs = state.imported_buffer_descs;
  auto &initialized_transients = state.initialized_transients;
  auto &pass_accesses = state.pass_accesses;
  for (uint32_t pass_index = 0;
       pass_index < static_cast<uint32_t>(passes_.size()); ++pass_index) {
    const auto &pass = passes_[pass_index];
    // Reuse buckets across passes; this validation runs every frame and most
    // passes have a similarly small resource-use set.
    pass_accesses.clear();
    pass_accesses.reserve(pass.uses.size());
    for (const auto &use : pass.uses) {
      const uint64_t key = ResourceKey(use.resource);
      const bool transient_texture =
          use.resource.type == RenderGraphResourceType::TransientTexture;
      const bool transient_buffer =
          use.resource.type == RenderGraphResourceType::TransientBuffer;
      const bool use_writes =
          use.buffer ? IsWrite(use.buffer_access) : IsWrite(use.access);

      if (transient_texture && !declared_transient_textures.contains(
                                   use.resource.transient_texture.id)) {
        AddValidationError(result, RenderGraphDiagnosticCode::InvalidTransientTexture,
                  pass_index, use.resource,
                  "Pass references a transient texture not created by "
                  "this graph");
        continue;
      }
      if (transient_buffer && !declared_transient_buffers.contains(
                                  use.resource.transient_buffer.id)) {
        AddValidationError(result, RenderGraphDiagnosticCode::InvalidTransientBuffer, pass_index,
                  use.resource,
                  "Pass references a transient buffer not created by "
                  "this graph");
        continue;
      }
      const bool imported_buffer =
          use.resource.type == RenderGraphResourceType::Buffer;
      if (transient_buffer ||
          (imported_buffer &&
           imported_buffer_descs.contains(use.resource.buffer))) {
        const size_t capacity =
            transient_buffer
                ? transient_buffer_descs.at(use.resource.transient_buffer.id)
                      .size
                : imported_buffer_descs.at(use.resource.buffer).size;
        const size_t range_size =
            use.buffer_range.size == 0
                ? capacity - std::min(use.buffer_range.offset, capacity)
                : use.buffer_range.size;
        if (range_size == 0 || use.buffer_range.offset >= capacity ||
            range_size > capacity - use.buffer_range.offset) {
          AddValidationError(result, RenderGraphDiagnosticCode::InvalidSubresourceRange,
                    pass_index, use.resource,
                    "Buffer view byte range exceeds its buffer "
                    "description");
        }
      }

      const auto [access_it, inserted] = pass_accesses.emplace(key, use_writes);
      if (!inserted && (access_it->second || use_writes)) {
        AddValidationError(result, RenderGraphDiagnosticCode::ConflictingPassAccess, pass_index,
                  use.resource,
                  "A pass may not declare multiple accesses when any "
                  "access writes the resource");
      }

      const bool transient = transient_texture || transient_buffer;
      if (transient && !use_writes && !initialized_transients.contains(key)) {
        AddValidationError(result, RenderGraphDiagnosticCode::TransientReadBeforeWrite,
                  pass_index, use.resource,
                  "Transient resource is read before any pass "
                  "initializes it");
      }
      if (transient_texture && use_writes &&
          use.attachment_ops.load_op == RenderGraphLoadOp::Load &&
          !initialized_transients.contains(key)) {
        RenderGraphResource predecessor = use.resource;
        bool predecessor_initialized = false;
        if (predecessor.transient_texture.version > 0) {
          --predecessor.transient_texture.version;
          predecessor_initialized =
              initialized_transients.contains(ResourceKey(predecessor));
        }
        if (predecessor_initialized) {
          initialized_transients.insert(key);
        } else {
          AddValidationError(result, RenderGraphDiagnosticCode::InvalidAttachmentLoad,
                    pass_index, use.resource,
                    "A transient attachment cannot Load before it has "
                    "defined contents");
        }
      }
      const bool imported_texture =
          use.resource.type == RenderGraphResourceType::Texture;
      if (transient_texture ||
          (imported_texture &&
           imported_texture_descs.contains(use.resource.texture))) {
        const RenderTextureDesc &desc =
            transient_texture
                ? transient_texture_descs.at(use.resource.transient_texture.id)
                : imported_texture_descs.at(use.resource.texture);
        const uint32_t mip_count =
            use.texture_range.mip_count == UINT32_MAX
                ? desc.mip_levels -
                      std::min(use.texture_range.base_mip, desc.mip_levels)
                : use.texture_range.mip_count;
        const uint32_t layer_count =
            use.texture_range.layer_count == UINT32_MAX
                ? desc.array_layers -
                      std::min(use.texture_range.base_layer, desc.array_layers)
                : use.texture_range.layer_count;
        if (mip_count == 0 || layer_count == 0 ||
            use.texture_range.base_mip >= desc.mip_levels ||
            mip_count > desc.mip_levels - use.texture_range.base_mip ||
            use.texture_range.base_layer >= desc.array_layers ||
            layer_count > desc.array_layers - use.texture_range.base_layer) {
          AddValidationError(result, RenderGraphDiagnosticCode::InvalidSubresourceRange,
                    pass_index, use.resource,
                    "Texture view mip/layer range exceeds its "
                    "texture description");
        }
        const bool depth_format = desc.format == RHIFormat::D32_SFLOAT;
        const bool depth_aspect =
            use.texture_range.aspect == RenderGraphTextureAspect::Depth ||
            use.texture_range.aspect == RenderGraphTextureAspect::DepthStencil;
        const bool attachment_access =
            use.access == RenderGraphTextureAccess::ColorAttachment ||
            use.access == RenderGraphTextureAccess::DepthWrite ||
            use.access == RenderGraphTextureAccess::DepthRead;
        if (!attachment_access && depth_aspect != depth_format) {
          AddValidationError(result, RenderGraphDiagnosticCode::InvalidSubresourceRange,
                    pass_index, use.resource,
                    "Texture view aspect is incompatible with its "
                    "texture format");
        }
        if (use.access == RenderGraphTextureAccess::ColorAttachment &&
            depth_format) {
          AddValidationError(result, RenderGraphDiagnosticCode::InvalidAttachmentFormat,
                    pass_index, use.resource,
                    "A depth-format texture cannot be used as a color "
                    "attachment");
        }
        if (use.access == RenderGraphTextureAccess::DepthWrite &&
            !depth_format) {
          AddValidationError(result, RenderGraphDiagnosticCode::InvalidAttachmentFormat,
                    pass_index, use.resource,
                    "A color-format texture cannot be used as a depth "
                    "attachment");
        }
        if (use.access == RenderGraphTextureAccess::SampledRead &&
            !desc.sampled) {
          AddValidationError(result, RenderGraphDiagnosticCode::InvalidTextureUsage, pass_index,
                    use.resource,
                    "A transient texture read requires sampled=true");
        }
      }
      if (transient && use_writes) {
        initialized_transients.insert(key);
      }
    }
  }
}

template <typename ExportedResources>
void ValidateExportedResources(
    const ExportedResources &exported_resources_,
    RenderGraphCompileResult &result, const ResourceValidationState &state) {
  const auto &initialized_transients = state.initialized_transients;
  for (const auto &[exported, resource] : exported_resources_) {
    if (!initialized_transients.contains(exported)) {
      AddValidationError(result, RenderGraphDiagnosticCode::InvalidExport, UINT32_MAX, resource,
                "Exported transient resource has no producer in this "
                "graph");
    }
  }
}

}  // namespace

bool RenderGraphCompiler::Validate(
    const RenderGraph &graph, RenderGraphCompileResult *output) const {
  RenderGraphCompileResult &result = *output;
  ResourceValidationState state;
  CollectValidationTables(
      graph.transient_textures_, graph.transient_buffers_,
      graph.imported_textures_, graph.imported_buffers_, result, state);
  ValidatePassUses(graph.passes_, result, state);
  ValidateExportedResources(graph.exported_resources_, result, state);
  const bool has_validation_error = std::any_of(
      result.diagnostics.begin(), result.diagnostics.end(),
      [](const RenderGraphDiagnostic &diagnostic) {
        return diagnostic.severity == RenderGraphDiagnosticSeverity::Error;
      });
  return !has_validation_error;
}

void RenderGraphCompiler::AppendCulledPasses(
    const RenderGraph &graph, const std::vector<bool> &live_passes,
    RenderGraphCompileResult *output) const {
  RenderGraphCompileResult &result = *output;
  const auto &passes_ = graph.passes_;
  for (uint32_t pass_index = 0;
       pass_index < static_cast<uint32_t>(passes_.size()); ++pass_index) {
    if (!live_passes[pass_index]) {
      const RenderGraph::Pass &pass = passes_[pass_index];
      result.culled_passes.push_back({
          .name = pass.name,
          .profiling_label = pass.profiling_label,
          .pass_index = pass_index,
      });
    }
  }
}

namespace {

struct ResourcePlanLookupState {
  std::unordered_map<uint64_t, size_t> lifetime_indices;
  std::unordered_map<uint64_t, CompiledResourceAccess> last_access;
  std::unordered_set<uint64_t> imported_texture_keys;
  std::unordered_set<uint64_t> imported_buffer_keys;
  std::unordered_map<TextureHandle, RenderGraphImportedTexture>
      imported_texture_by_handle;
  std::unordered_map<BufferHandle, RenderGraphImportedBuffer>
      imported_buffer_by_handle;
};

ResourcePlanLookupState BuildResourcePlanLookupState(
    size_t resource_use_count,
    const std::vector<RenderGraphImportedTexture> &imported_textures,
    const std::vector<RenderGraphImportedBuffer> &imported_buffers) {
  ResourcePlanLookupState state;
  state.lifetime_indices.reserve(resource_use_count);
  state.last_access.reserve(resource_use_count);
  state.imported_texture_keys.reserve(imported_textures.size());
  state.imported_buffer_keys.reserve(imported_buffers.size());
  state.imported_texture_by_handle.reserve(imported_textures.size());
  state.imported_buffer_by_handle.reserve(imported_buffers.size());
  for (const RenderGraphImportedTexture &imported : imported_textures) {
    // Preserve the graph's original first-import-wins lookup semantics while
    // avoiding a linear search for every resource use.
    state.imported_texture_by_handle.try_emplace(imported.texture, imported);
  }
  for (const RenderGraphImportedBuffer &imported : imported_buffers) {
    state.imported_buffer_by_handle.try_emplace(imported.buffer, imported);
  }
  return state;
}

RenderGraphImportedTexture ResolveImportedTexture(
    const std::unordered_map<TextureHandle, RenderGraphImportedTexture>
        &by_handle,
    TextureHandle texture) {
  const auto found = by_handle.find(texture);
  return found != by_handle.end()
      ? found->second
      : RenderGraphImportedTexture{
            .texture = texture,
            .resource = RenderGraphResource::Texture(texture),
        };
}

RenderGraphImportedBuffer ResolveImportedBuffer(
    const std::unordered_map<BufferHandle, RenderGraphImportedBuffer>
        &by_handle,
    BufferHandle buffer) {
  const auto found = by_handle.find(buffer);
  return found != by_handle.end()
      ? found->second
      : RenderGraphImportedBuffer{
            .buffer = buffer,
            .resource = RenderGraphResource::Buffer(buffer),
        };
}

struct ResourcePlanUseContext {
  ResourcePlanLookupState *lookup = nullptr;
  RenderGraphCompileResult *result = nullptr;
  uint32_t order_index = 0;
  uint32_t pass_index = 0;
};

template <typename ResourceUse>
void RecordResourcePlanUse(const ResourceUse &use,
                           const ResourcePlanUseContext &context) {
  ResourcePlanLookupState &state = *context.lookup;
  RenderGraphCompileResult &result = *context.result;
  const uint32_t order_index = context.order_index;
  const uint32_t pass_index = context.pass_index;
  auto &lifetime_indices = state.lifetime_indices;
  auto &last_access = state.last_access;
  auto &imported_texture_keys = state.imported_texture_keys;
  auto &imported_buffer_keys = state.imported_buffer_keys;
  const uint64_t key = ResourceKey(use.resource);
  const bool use_writes =
      use.buffer ? IsWrite(use.buffer_access) : IsWrite(use.access);
  const RenderGraphResourceState use_state =
      use.buffer ? ResourceStateForAccess(use.buffer_access)
                 : ResourceStateForAccess(use.access);
  const bool external_present_resource =
      use.resource.type == RenderGraphResourceType::Backbuffer;
  RenderGraphImportedTexture imported_texture;
  RenderGraphImportedBuffer imported_buffer;
  if (use.resource.type == RenderGraphResourceType::Texture) {
    imported_texture = ResolveImportedTexture(state.imported_texture_by_handle, use.resource.texture);
    if (imported_texture_keys.insert(key).second) {
      result.imported_textures.push_back(imported_texture);
    }
  }
  if (use.resource.type == RenderGraphResourceType::Buffer) {
    imported_buffer = ResolveImportedBuffer(state.imported_buffer_by_handle, use.resource.buffer);
    if (imported_buffer_keys.insert(key).second) {
      result.imported_buffers.push_back(imported_buffer);
    }
  }
  const bool has_import_contract = imported_texture.has_state_contract ||
                                   imported_buffer.has_state_contract;
  const RenderGraphResourceState imported_initial_state =
      imported_texture.has_state_contract ? imported_texture.initial_state
                                          : imported_buffer.initial_state;
  const RenderGraphResourceState imported_final_state =
      imported_texture.has_state_contract ? imported_texture.final_state
                                          : imported_buffer.final_state;
  const RenderGraphResourceState initial_state =
      external_present_resource ? RenderGraphResourceState::Present
      : has_import_contract     ? imported_initial_state
                                : use_state;
  const RenderGraphResourceState final_state =
      external_present_resource ? RenderGraphResourceState::Present
      : has_import_contract     ? imported_final_state
                                : use_state;

  if (!use.buffer && (use_writes || use.access == RenderGraphTextureAccess::DepthRead)) {
    result.attachment_uses.push_back({
        .resource = use.resource,
        .pass_order = order_index,
        .pass_index = pass_index,
        .access = use.access,
        .ops = use.attachment_ops,
    });
  }

  auto [it, inserted] =
      lifetime_indices.emplace(key, result.resource_lifetimes.size());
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

  RenderGraphResourceLifetime &lifetime =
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
      ((last_access_it->second.buffer
            ? IsWrite(last_access_it->second.buffer_access)
            : IsWrite(last_access_it->second.access)) ||
       use_writes)) {
    result.resource_transitions.push_back({
        .resource = use.resource,
        .from_order = last_access_it->second.order,
        .to_order = order_index,
        .before_access = last_access_it->second.access,
        .after_access = use.access,
        .before_buffer_access = last_access_it->second.buffer_access,
        .after_buffer_access = use.buffer_access,
        .texture_range = use.texture_range,
        .buffer_range = use.buffer_range,
    });
    result.resource_barriers.push_back({
        .resource = use.resource,
        .from_order = last_access_it->second.order,
        .to_order = order_index,
        .before_state =
            last_access_it->second.buffer
                ? ResourceStateForAccess(
                      last_access_it->second.buffer_access)
                : ResourceStateForAccess(last_access_it->second.access),
        .after_state = use_state,
        .texture_range = use.texture_range,
        .buffer_range = use.buffer_range,
    });
  }
  last_access[key] = {
      .order = order_index,
      .access = use.access,
      .buffer_access = use.buffer_access,
      .buffer = use.buffer,
  };

}

}  // namespace

void RenderGraphCompiler::BuildResourcePlan(
    const RenderGraph &graph, std::span<const uint32_t> order,
    RenderGraphCompileResult *output) const {
  RenderGraphCompileResult &result = *output;
  const auto &passes_ = graph.passes_;
  size_t resource_use_count = 0;
  for (uint32_t pass_index : order) {
    resource_use_count += passes_[pass_index].uses.size();
  }
  result.passes.reserve(order.size());
  result.resource_lifetimes.reserve(resource_use_count);
  result.resource_transitions.reserve(resource_use_count);
  result.resource_barriers.reserve(resource_use_count);
  result.attachment_uses.reserve(resource_use_count);

  ResourcePlanLookupState lookup = BuildResourcePlanLookupState(
      resource_use_count, graph.imported_textures_, graph.imported_buffers_);
  for (uint32_t order_index = 0; order_index < order.size(); ++order_index) {
    const uint32_t pass_index = order[order_index];
    const RenderGraph::Pass &pass = passes_[pass_index];
    result.passes.push_back({
        .name = pass.name,
        .profiling_label = pass.profiling_label,
        .pass_index = pass_index,
    });
    const ResourcePlanUseContext context{
        &lookup, &result, order_index, pass_index};
    for (const auto &use : pass.uses) {
      RecordResourcePlanUse(use, context);
    }
  }
}


void RenderGraphCompiler::BuildBarrierPlan(
    RenderGraphCompileResult *output) const {
  RenderGraphCompileResult &result = *output;
  result.barrier_plan.pass_barriers = result.resource_barriers;
  result.barrier_plan.resource_states.reserve(result.resource_lifetimes.size());
  for (const RenderGraphResourceLifetime &lifetime :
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
  for (const RenderGraphResourceBarrier &barrier :
       result.barrier_plan.pass_barriers) {
    if (barrier.to_order >= result.passes.size()) {
      continue;
    }
    const RenderGraphCompiledPass &pass = result.passes[barrier.to_order];
    if (result.barrier_plan.pass_barrier_batches.empty() ||
        result.barrier_plan.pass_barrier_batches.back().before_pass_order !=
            barrier.to_order) {
      result.barrier_plan.pass_barrier_batches.push_back({
          .before_pass_order = barrier.to_order,
          .before_pass_index = pass.pass_index,
          .before_pass_name = pass.name,
      });
    }
    result.barrier_plan.pass_barrier_batches.back().barriers.push_back(barrier);
  }
}

namespace {

RenderGraphTransientAllocation *FindTextureAliasingAllocation(
    const RenderGraphResourceLifetime &lifetime,
    const RenderTextureDesc &desc, RenderGraphCompileResult &result) {
  RenderGraphTransientAllocation *target_allocation = nullptr;
  const bool loads_predecessor = std::any_of(
      result.attachment_uses.begin(), result.attachment_uses.end(),
      [&lifetime](const RenderGraphAttachmentUse &use) {
        return use.resource == lifetime.resource &&
               use.ops.load_op == RenderGraphLoadOp::Load;
      });
  if (loads_predecessor &&
      lifetime.resource.transient_texture.version > 0) {
    RenderGraphResource predecessor = lifetime.resource;
    --predecessor.transient_texture.version;
    const auto predecessor_mapping = std::find_if(
        result.aliasing_plan.resource_allocations.begin(),
        result.aliasing_plan.resource_allocations.end(),
        [&predecessor](
            const RenderGraphTransientResourceAllocation &mapping) {
          return mapping.resource == predecessor;
        });
    if (predecessor_mapping !=
        result.aliasing_plan.resource_allocations.end()) {
      const auto predecessor_allocation = std::find_if(
          result.aliasing_plan.allocations.begin(),
          result.aliasing_plan.allocations.end(),
          [&predecessor_mapping](
              const RenderGraphTransientAllocation &allocation) {
            return allocation.allocation_index ==
                   predecessor_mapping->allocation_index;
          });
      if (predecessor_allocation !=
              result.aliasing_plan.allocations.end() &&
          predecessor_allocation->resource_type ==
              RenderGraphResourceType::TransientTexture &&
          CanAppendToAllocation(*predecessor_allocation, lifetime) &&
          TextureDescCompatible(predecessor_allocation->texture_desc,
                                desc)) {
        // A Load attachment consumes the bytes stored by the preceding
        // version of the same logical texture. Generic first-fit aliasing
        // may otherwise pick an unrelated, compatible allocation whose
        // lifetime ended earlier and silently load those stale bytes.
        target_allocation = &*predecessor_allocation;
      }
    }
  }
  for (RenderGraphTransientAllocation &allocation :
       result.aliasing_plan.allocations) {
    if (target_allocation) {
      break;
    }
    if (allocation.resource_type !=
            RenderGraphResourceType::TransientTexture ||
        !CanAppendToAllocation(allocation, lifetime) ||
        !TextureDescCompatible(allocation.texture_desc, desc)) {
      continue;
    }
    target_allocation = &allocation;
    break;
  }
  return target_allocation;
}

RenderGraphTransientAllocation *FindBufferAliasingAllocation(
    const RenderGraphResourceLifetime &lifetime,
    const RenderGraphBufferDesc &desc, RenderGraphCompileResult &result) {
  for (RenderGraphTransientAllocation &allocation :
       result.aliasing_plan.allocations) {
    if (allocation.resource_type !=
            RenderGraphResourceType::TransientBuffer ||
        !CanAppendToAllocation(allocation, lifetime) ||
        !BufferDescCompatible(allocation.buffer_desc, desc)) {
      continue;
    }
    return &allocation;
  }
  return nullptr;
}

RenderGraphTransientAllocation *AppendAliasingAllocation(
    RenderGraphCompileResult &result,
    const RenderGraphResourceLifetime &lifetime,
    uint32_t &next_allocation_index,
    RenderGraphTransientAllocation *target_allocation,
    const RenderTextureDesc *texture_desc,
    const RenderGraphBufferDesc *buffer_desc) {
  const bool aliases_existing_allocation =
      target_allocation != nullptr &&
      !target_allocation->resources.empty();
  if (!target_allocation) {
    RenderGraphTransientAllocation allocation;
    allocation.allocation_index = next_allocation_index++;
    allocation.resource_type = lifetime.resource.type;
    if (texture_desc) {
      allocation.texture_desc = *texture_desc;
    }
    if (buffer_desc) {
      allocation.buffer_desc = *buffer_desc;
    }
    allocation.first_use_order = lifetime.first_use_order;
    allocation.last_use_order = lifetime.last_use_order;
    result.aliasing_plan.allocations.push_back(std::move(allocation));
    target_allocation = &result.aliasing_plan.allocations.back();
  } else {
    target_allocation->first_use_order = std::min(
        target_allocation->first_use_order, lifetime.first_use_order);
    target_allocation->last_use_order = std::max(
        target_allocation->last_use_order, lifetime.last_use_order);
  }
  target_allocation->resources.push_back(lifetime.resource);
  result.aliasing_plan.resource_allocations.push_back({
      .resource = lifetime.resource,
      .allocation_index = target_allocation->allocation_index,
      .first_use_order = lifetime.first_use_order,
      .last_use_order = lifetime.last_use_order,
      .aliases_existing_allocation = aliases_existing_allocation,
  });
  return target_allocation;
}

}  // namespace

void RenderGraphCompiler::BuildAliasingPlan(
    RenderGraphCompileResult *output) const {
  RenderGraphCompileResult &result = *output;
  result.aliasing_plan.allocations.reserve(result.resource_lifetimes.size());
  result.aliasing_plan.resource_allocations.reserve(
      result.resource_lifetimes.size());
  uint32_t next_allocation_index = 0;
  for (const RenderGraphResourceLifetime &lifetime :
       result.resource_lifetimes) {
    if (lifetime.resource.type == RenderGraphResourceType::TransientTexture) {
      const RenderTextureDesc *desc = FindTransientTextureDesc(
          result.transient_textures, lifetime.resource.transient_texture);
      if (!desc) {
        continue;
      }
      RenderGraphTransientAllocation *target_allocation =
          FindTextureAliasingAllocation(lifetime, *desc, result);
      AppendAliasingAllocation(
          result, lifetime, next_allocation_index, target_allocation, desc,
          nullptr);
    } else if (lifetime.resource.type ==
               RenderGraphResourceType::TransientBuffer) {
      const RenderGraphBufferDesc *desc = FindTransientBufferDesc(
          result.transient_buffers, lifetime.resource.transient_buffer);
      if (!desc) {
        continue;
      }
      RenderGraphTransientAllocation *target_allocation =
          FindBufferAliasingAllocation(lifetime, *desc, result);
      AppendAliasingAllocation(
          result, lifetime, next_allocation_index, target_allocation, nullptr,
          desc);
    }
  }
}

RenderGraphCompileResult RenderGraph::Compile() const {
  return RenderGraphCompiler{}.Compile(*this);
}

namespace {

template <typename Pass, typename PassContext>
bool ExecuteRenderGraphPass(const RenderGraphCompiledPass &compiled_pass,
                            const Pass &pass, PassContext &pass_context,
                            uint32_t order_index,
                            bool timestamp_queries_active) {
  bool debug_label_open = false;
  if (pass_context.command_buffer && !pass_context.profiling_label.empty()) {
    debug_label_open = pass_context.command_buffer->BeginDebugLabel(
        pass_context.profiling_label);
    if (!debug_label_open) {
      LOG_WARN("RenderGraph debug label begin failed: {}",
               pass_context.profiling_label);
    }
  }
  const uint32_t begin_query_index = order_index * 2u;
  const uint32_t end_query_index = begin_query_index + 1u;
  bool timestamp_begin_written = false;
  bool timestamp_end_written = false;
  if (timestamp_queries_active) {
    timestamp_begin_written = pass_context.command_buffer->WriteTimestamp(
        pass_context.timestamp_query_pool, begin_query_index);
  }
  const auto pass_start = std::chrono::steady_clock::now();
  const bool pass_succeeded = !pass.execute || pass.execute(pass_context);
  const auto pass_end = std::chrono::steady_clock::now();
  if (timestamp_queries_active) {
    timestamp_end_written = pass_context.command_buffer->WriteTimestamp(
        pass_context.timestamp_query_pool, end_query_index);
  }
  if (debug_label_open && !pass_context.command_buffer->EndDebugLabel()) {
    LOG_WARN("RenderGraph debug label end failed: {}",
             pass_context.profiling_label);
  }
  if (pass_context.record_profile_sample) {
    pass_context.record_profile_sample({
        .pass_name = compiled_pass.name,
        .profiling_label = compiled_pass.profiling_label,
        .pass_order = order_index,
        .pass_index = compiled_pass.pass_index,
        .cpu_time_ms =
            std::chrono::duration<double, std::milli>(pass_end - pass_start)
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
  return true;
}

}  // namespace

namespace {

void LogRenderGraphCompileDiagnostics(const RenderGraphCompileResult &compiled) {
  for (const RenderGraphDiagnostic &diagnostic : compiled.diagnostics) {
    (void)diagnostic;
    LOG_ERROR("RenderGraph compile {} {} pass={} resource={}: {}",
              ToString(diagnostic.severity), ToString(diagnostic.code),
              diagnostic.pass_index, ResourceName(diagnostic.resource),
              diagnostic.message);
  }
}

bool EmitRuntimeBarrierBatch(const RenderGraphContext &context,
                             const RenderGraphBarrierBatch &batch) {
  const RenderGraphBarrierBatch resolved_batch =
      ResolveRuntimeBarrierBatch(context, batch);
  if (context.emit_barriers && !context.emit_barriers(resolved_batch)) {
    LOG_ERROR("RenderGraph barrier emission failed around pass: {}",
              batch.before_pass_name);
    return false;
  }
  return true;
}

RenderGraphBarrierBatch BuildLifecycleBarrierBatch(
    const std::vector<RenderGraphResourceBarrier> &barriers,
    uint32_t order_index, uint32_t pass_index,
    const std::string &pass_name, RenderGraphBarrierBatchTiming timing) {
  RenderGraphBarrierBatch batch;
  batch.before_pass_order = order_index;
  batch.before_pass_index = pass_index;
  batch.before_pass_name = pass_name;
  batch.timing = timing;
  for (const RenderGraphResourceBarrier &barrier : barriers) {
    if ((timing == RenderGraphBarrierBatchTiming::BeforePass &&
         barrier.to_order == order_index) ||
        (timing == RenderGraphBarrierBatchTiming::AfterPass &&
         barrier.from_order == order_index)) {
      batch.barriers.push_back(barrier);
    }
  }
  return batch;
}

}  // namespace

bool RenderGraphExecutor::Execute(RenderGraph &graph,
                                  const RenderGraphContext &context) const {
  const auto &passes_ = graph.passes_;
  RenderGraphCompileResult compiled = RenderGraphCompiler{}.Compile(graph);
  if (!compiled.valid) {
    LogRenderGraphCompileDiagnostics(compiled);
    return false;
  }
  std::vector<RenderGraphRuntimeTexture> runtime_textures;
  std::vector<RenderGraphRuntimeBuffer> runtime_buffers;
  RenderGraphContext runtime_context = context;
  if (!BuildRuntimeTransientResources(compiled, context, &runtime_textures, &runtime_buffers)) {
    // The allocator already released everything it acquired. No barriers, timestamp
    // resets, pass callbacks or queue submissions have occurred for this graph yet.
    const auto full_pass_count = compiled.passes.size();
    compiled = RenderGraphCompiler{}.Compile(graph, false);
    runtime_textures.clear();
    runtime_buffers.clear();
    if (!compiled.valid || compiled.passes.size() >= full_pass_count ||
        !BuildRuntimeTransientResources(compiled, context, &runtime_textures, &runtime_buffers)) {
      LOG_ERROR("RenderGraph transient resource allocation failed");
      return false;
    }
    // The query pool was prepared for the larger graph. Skip the sample to avoid
    // collecting unwritten timestamps on Vulkan, then resume profiling next frame.
    runtime_context.timestamp_query_pool = nullptr;
    LOG_WARN("RenderGraph dropped optional outputs after transient allocation failure");
  }
  runtime_context.compile_result = &compiled;
  runtime_context.runtime_textures = &runtime_textures;
  runtime_context.runtime_buffers = &runtime_buffers;
  const uint32_t timestamp_query_count =
      static_cast<uint32_t>(compiled.passes.size() * 2u);
  const bool timestamp_queries_active =
      runtime_context.command_buffer && runtime_context.timestamp_query_pool &&
      timestamp_query_count > 0 &&
      runtime_context.command_buffer->ResetTimestampQueries(
          runtime_context.timestamp_query_pool, 0, timestamp_query_count);

  size_t next_barrier_batch = 0;
  for (uint32_t order_index = 0;
       order_index < static_cast<uint32_t>(compiled.passes.size());
       ++order_index) {
    const RenderGraphCompiledPass &compiled_pass = compiled.passes[order_index];
    const RenderGraph::Pass &pass = passes_[compiled_pass.pass_index];

    const RenderGraphBarrierBatch entry_batch = BuildLifecycleBarrierBatch(
        compiled.barrier_plan.entry_barriers, order_index,
        compiled_pass.pass_index, compiled_pass.name,
        RenderGraphBarrierBatchTiming::BeforePass);
    if (!entry_batch.barriers.empty() &&
        !EmitRuntimeBarrierBatch(runtime_context, entry_batch)) {
      return false;
    }

    while (next_barrier_batch <
               compiled.barrier_plan.pass_barrier_batches.size() &&
           compiled.barrier_plan.pass_barrier_batches[next_barrier_batch]
                   .before_pass_order == order_index) {
      const RenderGraphBarrierBatch &batch =
          compiled.barrier_plan.pass_barrier_batches[next_barrier_batch];
      if (!EmitRuntimeBarrierBatch(runtime_context, batch)) {
        return false;
      }
      ++next_barrier_batch;
    }

    RenderGraphContext pass_context = runtime_context;
    pass_context.pass_order = order_index;
    pass_context.pass_index = compiled_pass.pass_index;
    pass_context.profiling_label = compiled_pass.profiling_label;
    if (!ExecuteRenderGraphPass(compiled_pass, pass, pass_context, order_index,
                                timestamp_queries_active)) {
      return false;
    }
    RenderGraphBarrierBatch exit_batch = BuildLifecycleBarrierBatch(
        compiled.barrier_plan.exit_barriers, order_index,
        compiled_pass.pass_index, compiled_pass.name,
        RenderGraphBarrierBatchTiming::AfterPass);
    if (!exit_batch.barriers.empty() &&
        !EmitRuntimeBarrierBatch(runtime_context, exit_batch)) {
      return false;
    }
  }
  if (timestamp_queries_active &&
      !runtime_context.command_buffer->ResolveTimestampQueries(
          runtime_context.timestamp_query_pool, 0, timestamp_query_count)) {
    LOG_WARN("RenderGraph timestamp query resolve failed");
    return false;
  }
  return true;
}

bool RenderGraph::Execute(const RenderGraphContext &context) {
  return RenderGraphExecutor{}.Execute(*this, context);
}

void RenderGraph::Clear() {
  transient_textures_.clear();
  imported_textures_.clear();
  transient_buffers_.clear();
  imported_buffers_.clear();
  passes_.clear();
  pass_data_storage_.clear();
  build_diagnostics_.clear();
  exported_resources_.clear();
  next_transient_texture_id_ = 1;
  next_transient_buffer_id_ = 1;
  texture_versions_.clear();
  buffer_versions_.clear();
}

} // namespace leisure
