#include "metal_rhi_backend.h"
#include "metal_rhi_utils.h"

#include <leisure/core/logger.h>

#include <algorithm>
#include <unordered_map>
#include <utility>

namespace leisure {

MetalRHIBindGroupLayout::MetalRHIBindGroupLayout(
    std::vector<RHIBindGroupLayoutBinding> bindings)
    : bindings_(std::move(bindings)) {}

MetalRHIBindGroupPool::MetalRHIBindGroupPool(
    IRHIDevice *, uint32_t, const std::vector<RHIDescriptorType> &) {}

MetalRHIBindGroupPool::~MetalRHIBindGroupPool() = default;

MetalDescriptorSet *
MetalRHIBindGroupPool::AllocateDescriptorSet(MetalRHIBindGroupLayout *layout) {
  if (!layout) {
    return nullptr;
  }
  allocated_sets_.push_back(std::make_unique<MetalDescriptorSet>(layout));
  return allocated_sets_.back().get();
}

std::unique_ptr<IRHIBindGroup>
MetalRHIBindGroupPool::AllocateBindGroupWithNativeLayout(
    MetalRHIBindGroupLayout *layout) {
  MetalDescriptorSet *descriptor_set = AllocateDescriptorSet(layout);
  if (!descriptor_set) {
    return nullptr;
  }
  return std::make_unique<MetalRHIBindGroup>(descriptor_set);
}

std::unique_ptr<IRHIBindGroup>
MetalRHIBindGroupPool::AllocateBindGroup(IRHIBindGroupLayout *layout) {
  auto *metal_layout = AsMetal<MetalRHIBindGroupLayout>(layout);
  if (!metal_layout || !metal_layout->IsValid()) {
    return nullptr;
  }
  return AllocateBindGroupWithNativeLayout(metal_layout->NativeLayout());
}

std::unique_ptr<IRHIBindGroup>
MetalRHIBindGroupPool::AllocateBindGroup(IRHIPipeline *pipeline,
                                         uint32_t set_index) {
  if (!pipeline) {
    return nullptr;
  }
  auto *metal_pipeline = AsMetal<MetalRHIPipeline>(pipeline);
  if (!metal_pipeline) {
    return nullptr;
  }
  return AllocateBindGroupWithNativeLayout(
      metal_pipeline->NativeBindGroupLayout(set_index));
}

void MetalRHIBindGroupPool::WriteImageSampler(IRHIBindGroup *bind_group,
                                              uint32_t binding,
                                              IRHITexture *texture,
                                              IRHISampler *sampler) {
  auto *metal_bind_group = AsMetal<MetalRHIBindGroup>(bind_group);
  if (!metal_bind_group || !metal_bind_group->IsValid()) {
    return;
  }
  WriteImageSampler(metal_bind_group->NativeDescriptorSet(), binding, texture,
                    sampler);
}

void MetalRHIBindGroupPool::WriteImageSampler(
    MetalDescriptorSet *descriptor_set, uint32_t binding, IRHITexture *texture,
    IRHISampler *sampler) {
  if (!descriptor_set) {
    return;
  }
  const uint64_t key =
      (static_cast<uint64_t>(RHIDescriptorType::CombinedImageSampler) << 32) |
      binding;
  descriptor_set->resources()[key] = MetalDescriptorResource{
      .binding = binding,
      .type = RHIDescriptorType::CombinedImageSampler,
      .texture = texture,
      .sampler = sampler,
  };
}

void MetalRHIBindGroupPool::WriteBuffer(IRHIBindGroup *bind_group,
                                        uint32_t binding, IRHIBuffer *buffer,
                                        size_t offset, size_t range,
                                        RHIDescriptorType descriptor_type) {
  auto *metal_bind_group = AsMetal<MetalRHIBindGroup>(bind_group);
  if (!metal_bind_group || !metal_bind_group->IsValid()) {
    return;
  }
  WriteBuffer(metal_bind_group->NativeDescriptorSet(), binding, buffer, offset,
              range, descriptor_type);
}

void MetalRHIBindGroupPool::WriteBuffer(MetalDescriptorSet *descriptor_set,
                                        uint32_t binding, IRHIBuffer *buffer,
                                        size_t offset, size_t range,
                                        RHIDescriptorType descriptor_type) {
  if (!descriptor_set) {
    return;
  }
  const uint64_t key = (static_cast<uint64_t>(descriptor_type) << 32) |
                       binding;
  descriptor_set->resources()[key] = MetalDescriptorResource{
      .binding = binding,
      .type = descriptor_type,
      .buffer = buffer,
      .offset = offset,
      .range = range,
  };
}

void MetalRHIBindGroupPool::Reset() { allocated_sets_.clear(); }

void MetalRHIBindGroupPool::FreeBindGroup(IRHIBindGroup *bind_group) {
  auto *metal_bind_group = AsMetal<MetalRHIBindGroup>(bind_group);
  if (!metal_bind_group) {
    return;
  }
  FreeDescriptorSet(metal_bind_group->ReleaseNativeDescriptorSet());
}

void MetalRHIBindGroupPool::FreeDescriptorSet(MetalDescriptorSet *set) {
  auto it =
      std::find_if(allocated_sets_.begin(), allocated_sets_.end(),
                   [set](const std::unique_ptr<MetalDescriptorSet> &candidate) {
                     return candidate.get() == set;
                   });
  if (it != allocated_sets_.end()) {
    allocated_sets_.erase(it);
  }
}

MetalRHIPipeline::MetalRHIPipeline(IRHIDevice *device,
                                   const RHIPipelineDesc &desc) {
  auto *metal_device = AsMetalDevice(device);
  if (!metal_device) {
    return;
  }
  vertex_push_constant_binding_ = desc.vertex_transient_data_binding;
  fragment_push_constant_binding_ = desc.fragment_transient_data_binding;
  compute_push_constant_binding_ = desc.compute_transient_data_binding;

  std::unordered_map<uint32_t, std::vector<RHIBindGroupLayoutBinding>>
      bindings_by_set;
  for (const auto &binding : desc.bind_group_bindings) {
    bindings_by_set[binding.set].push_back(binding);
  }
  for (auto &[set, bindings] : bindings_by_set) {
    if (set >= descriptor_layouts_.size()) {
      descriptor_layouts_.resize(set + 1);
    }
    descriptor_layouts_[set] =
        std::make_unique<MetalRHIBindGroupLayout>(std::move(bindings));
  }

  if (desc.compute_shader) {
    bind_point_ = RHIPipelineBindPoint::Compute;
    auto *shader = AsMetal<MetalRHIShader>(desc.compute_shader);
    if (!shader || !shader->NativeFunction()) {
      return;
    }
    NS::Error *error = nullptr;
    compute_pipeline_.reset(
        metal_device->NativeDevice()->newComputePipelineState(
            shader->NativeFunction(), &error));
    if (!compute_pipeline_) {
      LOG_ERROR("Failed to create Metal compute pipeline: {}", ToString(error));
    }
    return;
  }

  bind_point_ = RHIPipelineBindPoint::Graphics;
  auto *vertex_shader = AsMetal<MetalRHIShader>(desc.vertex_shader);
  auto *fragment_shader = AsMetal<MetalRHIShader>(desc.fragment_shader);
  if (!vertex_shader || !vertex_shader->NativeFunction()) {
    return;
  }

  MetalPtr<MTL::RenderPipelineDescriptor> pipeline_desc(
      MTL::RenderPipelineDescriptor::alloc()->init());
  pipeline_desc->setVertexFunction(vertex_shader->NativeFunction());
  if (fragment_shader && fragment_shader->NativeFunction()) {
    pipeline_desc->setFragmentFunction(fragment_shader->NativeFunction());
  }
  pipeline_desc->setSampleCount(std::max(1u, desc.sample_count));
  pipeline_desc->setDepthAttachmentPixelFormat(
      ToMetalPixelFormat(desc.depth_attachment_format));

  for (size_t i = 0; i < desc.color_attachments.size(); ++i) {
    const RHIColorAttachmentDesc &attachment = desc.color_attachments[i];
    auto *color_attachment = pipeline_desc->colorAttachments()->object(i);
    color_attachment->setPixelFormat(
        ToMetalPixelFormat(attachment.format));
    color_attachment->setWriteMask(
        ToMetalColorWriteMask(attachment.write_mask));
    color_attachment->setBlendingEnabled(attachment.blend_enable);
    if (attachment.blend_enable) {
      color_attachment->setSourceRGBBlendFactor(
          ToMetalBlendFactor(attachment.source_color_blend_factor));
      color_attachment->setDestinationRGBBlendFactor(
          ToMetalBlendFactor(attachment.destination_color_blend_factor));
      color_attachment->setRgbBlendOperation(
          ToMetalBlendOperation(attachment.color_blend_op));
      color_attachment->setSourceAlphaBlendFactor(
          ToMetalBlendFactor(attachment.source_alpha_blend_factor));
      color_attachment->setDestinationAlphaBlendFactor(
          ToMetalBlendFactor(attachment.destination_alpha_blend_factor));
      color_attachment->setAlphaBlendOperation(
          ToMetalBlendOperation(attachment.alpha_blend_op));
    }
  }

  MetalPtr<MTL::VertexDescriptor> vertex_desc(
      MTL::VertexDescriptor::alloc()->init());
  for (const RHIVertexBinding &binding : desc.vertex_bindings) {
    const uint32_t metal_slot = kMetalVertexBufferSlotBase + binding.binding;
    auto *layout = vertex_desc->layouts()->object(metal_slot);
    layout->setStride(binding.stride);
    layout->setStepRate(1);
    layout->setStepFunction(binding.input_rate == InputRate::Instance
                                ? MTL::VertexStepFunctionPerInstance
                                : MTL::VertexStepFunctionPerVertex);
  }
  for (const RHIVertexAttribute &attribute : desc.vertex_attributes) {
    auto *attr = vertex_desc->attributes()->object(attribute.location);
    attr->setFormat(ToMetalAttributeFormat(attribute.format));
    attr->setOffset(attribute.offset);
    attr->setBufferIndex(kMetalVertexBufferSlotBase + attribute.binding);
  }
  pipeline_desc->setVertexDescriptor(vertex_desc.get());

  NS::Error *error = nullptr;
  render_pipeline_.reset(metal_device->NativeDevice()->newRenderPipelineState(
      pipeline_desc.get(), &error));
  if (!render_pipeline_) {
    LOG_ERROR("Failed to create Metal render pipeline: {}", ToString(error));
  }

  MetalPtr<MTL::DepthStencilDescriptor> depth_desc(
      MTL::DepthStencilDescriptor::alloc()->init());
  depth_desc->setDepthCompareFunction(
      desc.depth_test_enable ? ToMetalCompareFunction(desc.depth_compare_op)
                             : MTL::CompareFunctionAlways);
  depth_desc->setDepthWriteEnabled(desc.depth_write_enable);
  depth_stencil_state_.reset(
      metal_device->NativeDevice()->newDepthStencilState(depth_desc.get()));
  primitive_type_ = ToMetalPrimitiveType(desc.topology);
  cull_mode_ = ToMetalCullMode(desc.cull_mode);
  front_facing_winding_ = ToMetalWinding(desc.front_face);
}

MetalRHIPipeline::~MetalRHIPipeline() = default;

bool MetalRHIPipeline::IsValid() const {
  return NativePipelineHandle() != nullptr;
}

void *MetalRHIPipeline::NativePipelineHandle() const {
  const bool has_pipeline = bind_point_ == RHIPipelineBindPoint::Compute
                                ? compute_pipeline_.get() != nullptr
                                : render_pipeline_.get() != nullptr;
  return has_pipeline ? const_cast<MetalRHIPipeline *>(this) : nullptr;
}

MetalRHIBindGroupLayout *
MetalRHIPipeline::NativeBindGroupLayout(uint32_t set_index) const {
  if (set_index >= descriptor_layouts_.size() ||
      !descriptor_layouts_[set_index]) {
    return nullptr;
  }
  return descriptor_layouts_[set_index].get();
}

} // namespace leisure

